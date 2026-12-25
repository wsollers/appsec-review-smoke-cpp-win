// Request parsing and command dispatch for connected clients.
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

#include <bzlib.h>
#include <cJSON.h>
#include <lz4.h>
#include <zlib.h>

#include "request.h"
#include "archive.h"
#include "auth.h"
#include "cache.h"
#include "codec.h"
#include "protocol.h"
#include "store.h"
#include "util.h"
#include "worker.h"

namespace {

const char *const kAssetRoot = "/var/lib/smoke/assets";
const char *const kTemplateRoot = "/var/lib/smoke/templates";
unsigned g_requests = 0;

BlobCache &global_cache() {
  static BlobCache cache;
  return cache;
}

}  // namespace

// Writes one line to the server log; the client supplies the line.
void log_message(const char *fmt) {
  printf(fmt);
  putchar('\n');
}

// Serves a template named by the request into out; returns the byte count or -1.
long serve_file(const char *name, char *out, size_t cap) {
  char path[512];
  snprintf(path, sizeof(path), "%s/%s", kTemplateRoot, name);
  FILE *file = fopen(path, "rb");
  if (file == nullptr) {
    return -1;
  }
  size_t n = fread(out, 1, cap, file);
  fclose(file);
  return (long)n;
}

// Reads an asset named by the request into out; returns the byte count or -1.
// The joined path is canonicalised and must stay under the asset root.
long read_asset(const char *name, char *out, size_t cap) {
  char path[512];
  char resolved[PATH_MAX];
  snprintf(path, sizeof(path), "%s/%s", kAssetRoot, name);
  if (realpath(path, resolved) == nullptr) {
    return -1;
  }
  if (strncmp(resolved, kAssetRoot, strlen(kAssetRoot)) != 0) {
    return -1;
  }
  FILE *file = fopen(resolved, "rb");
  if (file == nullptr) {
    return -1;
  }
  size_t n = fread(out, 1, cap, file);
  fclose(file);
  return (long)n;
}

// Decodes a tiny image: three 32-bit header fields (width, height, channels) then pixels.
unsigned char *decode_image(const unsigned char *data, size_t len) {
  if (len < 12) {
    return nullptr;
  }
  unsigned width = (unsigned)data[0] | ((unsigned)data[1] << 8) | ((unsigned)data[2] << 16) | ((unsigned)data[3] << 24);
  unsigned height = (unsigned)data[4] | ((unsigned)data[5] << 8) | ((unsigned)data[6] << 16) | ((unsigned)data[7] << 24);
  unsigned channels = (unsigned)data[8] | ((unsigned)data[9] << 8) | ((unsigned)data[10] << 16) | ((unsigned)data[11] << 24);
  unsigned size = width * height * channels;
  unsigned char *pixels = (unsigned char *)malloc(size);
  if (pixels == nullptr) {
    return nullptr;
  }
  memcpy(pixels, data + 12, len - 12);
  return pixels;
}

// Runs one of the two maintenance tools; any other name is refused.
int run_tool(const char *name) {
  if (strcmp(name, "status") == 0) {
    return printf("ok %u\n", g_requests) > 0 ? 0 : -1;
  }
  if (strcmp(name, "version") == 0) {
    return printf("smoke zlib %s\n", zlibVersion()) > 0 ? 0 : -1;
  }
  return -1;
}

// Handles one request line and returns an HTTP-like status code.
int handle_request(char *line, size_t len, int sock, Session *session) {
  char reply[512];
  int status = 400;
  size_t i = 0;
  while (i < len && (line[i] == ' ' || line[i] == '\t')) {
    ++i;
  }
  char *verb = line + i;
  if (strncmp(verb, "LEN ", 4) == 0) {
    long declared = strtol(verb + 4, &verb, 10);
    if (declared < 0 || (size_t)declared > len) {
      return 400;
    }
    verb += *verb == ' ' ? 1 : 0;
  }
  char *arg = strchr(verb, ' ');
  if (arg != nullptr) {
    *arg++ = '\0';
  }
  if (strcmp(verb, "PING") == 0) {
    send(sock, "PONG\n", 5, 0);
    status = 200;
  } else if (strcmp(verb, "GET") == 0 && arg != nullptr) {
    long n = serve_file(arg, reply, sizeof(reply));
    status = n < 0 ? 404 : 200;
    if (n > 0) {
      send(sock, reply, (size_t)n, 0);
    }
  } else if (strcmp(verb, "ASSET") == 0 && arg != nullptr) {
    long n = read_asset(arg, reply, sizeof(reply));
    status = n < 0 ? 404 : 200;
    if (n > 0) {
      send(sock, reply, (size_t)n, 0);
    }
  } else if (strcmp(verb, "LOG") == 0 && arg != nullptr) {
    log_message(arg);
    status = 200;
  } else if (strcmp(verb, "TOOL") == 0 && arg != nullptr) {
    status = run_tool(arg) == 0 ? 200 : 500;
  } else if (strcmp(verb, "EXEC") == 0 && arg != nullptr) {
    char cmd[640];
    snprintf(cmd, sizeof(cmd), "/usr/libexec/smoke/report %s", arg);
    FILE *pipe = popen(cmd, "r");
    if (pipe == nullptr) {
      status = 500;
    } else {
      while (fgets(reply, sizeof(reply), pipe) != nullptr) {
        send(sock, reply, strlen(reply), 0);
      }
      status = pclose(pipe) == 0 ? 200 : 500;
    }
  } else if (strcmp(verb, "IMG") == 0 && arg != nullptr) {
    unsigned char *pixels = decode_image((const unsigned char *)arg, strlen(arg));
    status = pixels != nullptr ? 200 : 400;
    free(pixels);
  } else if (strcmp(verb, "SESSION") == 0) {
    status = session_touch(session, arg) ? 200 : 400;
  } else if (strcmp(verb, "STAT") == 0) {
    int n = snprintf(reply, sizeof(reply), "zlib %s bzip2 %s lz4 %s cjson %s\n", zlibVersion(),
                     BZ2_bzlibVersion(), LZ4_versionString(), cJSON_Version());
    send(sock, reply, (size_t)n, 0);
    status = 200;
  } else if (strcmp(verb, "FRAME") == 0 && arg != nullptr) {
    StreamAssembler asm_ctx;
    const char *bar = strchr(arg, '|');
    if (asm_ctx.begin_frame(1U)) {
      if (bar != nullptr) {
        asm_ctx.append_segment((const unsigned char *)arg, (size_t)(bar - arg));
        asm_ctx.append_segment((const unsigned char *)(bar + 1), strlen(bar + 1));
      } else {
        asm_ctx.append_segment((const unsigned char *)arg, strlen(arg));
      }
      status = asm_ctx.finalize_frame() != 0 ? 200 : 202;
    }
  } else if (strcmp(verb, "UNPAD") == 0 && arg != nullptr) {
    int n = strip_frame_padding((const unsigned char *)arg, strlen(arg),
                                (unsigned char *)reply, sizeof(reply));
    status = n >= 0 ? 200 : 400;
  } else if (strcmp(verb, "HDRS") == 0 && arg != nullptr) {
    size_t n = format_wire_headers(arg, reply, sizeof(reply));
    status = n > 0 ? 200 : 400;
  } else if (strcmp(verb, "ROUTE") == 0 && arg != nullptr) {
    RouteEnvelope env = parse_route_envelope(arg, strlen(arg));
    std::string tag = std::string("hop:") + (session != nullptr ? session->name : "anon");
    if (env.ok && env.target.size() < 256) {
      int n = snprintf(reply, sizeof(reply), "%s->%.*s\n", tag.c_str(),
                       (int)env.target.size(), env.target.data());
      if (n > 0) {
        send(sock, reply, (size_t)n, 0);
      }
      status = 200;
    }
  } else if (strcmp(verb, "TRACE") == 0 && arg != nullptr) {
    status = read_correlation_id(arg, reply, sizeof(reply)) ? 200 : 400;
  } else if (strcmp(verb, "META") == 0 && arg != nullptr) {
    char meta_buf[128];
    status = unpack_frame_meta((const unsigned char *)arg, strlen(arg), meta_buf) >= 0 ? 200 : 400;
  } else if (strcmp(verb, "INFLATE") == 0 && arg != nullptr) {
    unsigned long out_sz = 0;
    status = inflate_frame_block((const unsigned char *)arg, strlen(arg), &out_sz) == 0 ? 200 : 400;
  } else if (strcmp(verb, "FILTER") == 0 && arg != nullptr) {
    status = evaluate_json_filter(arg, session != nullptr ? session->name : "default") ? 200 : 404;
  } else if (strcmp(verb, "TILE") == 0 && arg != nullptr) {
    unsigned char *grid = decode_tile_block((const unsigned char *)arg, strlen(arg));
    status = grid != nullptr ? 200 : 400;
    free(grid);
  } else if (strcmp(verb, "METRICS") == 0 && arg != nullptr) {
    size_t written = 0;
    char *batch = serialize_metrics_batch(arg, &written);
    status = batch != nullptr ? 200 : 500;
    free(batch);
  } else if (strcmp(verb, "ENDPOINT") == 0 && arg != nullptr) {
    EndpointRecord rec;
    if (init_endpoint_record(&rec, "us-west")) {
      status = update_endpoint_uri(&rec, arg, strlen(arg)) ? 200 : 400;
      free_endpoint_record(&rec);
    }
  } else if (strcmp(verb, "RING") == 0 && arg != nullptr) {
    status = record_ring_sample(arg, strlen(arg)) > 0 ? 200 : 400;
  } else if (strcmp(verb, "POLICY") == 0 && arg != nullptr) {
    global_cache().update_policy(arg, 120);
    status = global_cache().copy_policy_prefix(reply, sizeof(reply)) > 0 ? 200 : 400;
  } else if (strcmp(verb, "CACHE") == 0 && arg != nullptr) {
    global_cache().put("tmp:hot", arg, strlen(arg));
    status = lookup_with_background_trim(&global_cache(), "tmp:hot", reply, sizeof(reply)) > 0 ? 200 : 404;
  } else if (strcmp(verb, "BUNDLE_GET") == 0 && arg != nullptr) {
    long n = open_bundle_entry(arg, reply, sizeof(reply));
    status = n >= 0 ? 200 : 404;
  } else if (strcmp(verb, "BUNDLE_IDX") == 0 && arg != nullptr) {
    long n = load_bundle_index(arg, reply, sizeof(reply));
    status = n >= 0 ? 200 : 404;
  } else if (strcmp(verb, "SIGCHECK") == 0 && arg != nullptr) {
    status = verify_bundle_signature(arg) == 0 ? 200 : 403;
  } else if (strcmp(verb, "SNAPSHOT") == 0 && arg != nullptr) {
    const char *colon = strchr(arg, ':');
    if (colon != nullptr) {
      std::string sname(arg, (size_t)(colon - arg));
      status = write_stage_snapshot(sname.c_str(), colon + 1, strlen(colon + 1)) == 0 ? 201 : 400;
    }
  } else if (strcmp(verb, "ADMIN") == 0 && arg != nullptr) {
    status = verify_admin_digest(arg, "reload") ? 200 : 403;
  } else if (strcmp(verb, "TICKET") == 0 && arg != nullptr) {
    if (strcmp(arg, "NEW") == 0) {
      char tok[24];
      if (mint_session_ticket(tok, sizeof(tok))) {
        send(sock, tok, strlen(tok), 0);
        status = 200;
      }
    } else {
      status = check_session_ticket(arg) ? 200 : 403;
    }
  } else if (strcmp(verb, "CHAN_AUTH") == 0 && arg != nullptr) {
    status = verify_channel_mac("primary", arg) ? 200 : 403;
  } else if (strcmp(verb, "TAG") == 0 && arg != nullptr) {
    status = session_set_tag(session, arg) ? 200 : 400;
  } else if (strcmp(verb, "AUDIT") == 0 && arg != nullptr) {
    int code = atoi(arg);
    int n = emit_session_audit(session, code, reply, sizeof(reply));
    status = n > 0 ? 200 : 500;
  } else if (strcmp(verb, "PROC_RSS") == 0 && arg != nullptr) {
    status = sample_pid_rss(arg, reply, sizeof(reply)) >= 0 ? 200 : 404;
  } else if (strcmp(verb, "REKEY") == 0 && arg != nullptr) {
    status = session_rekey(session, arg, strlen(arg)) ? 200 : 400;
  } else if (strcmp(verb, "KVHDR") == 0 && arg != nullptr) {
    const char *sep = strchr(arg, ':');
    if (sep != nullptr) {
      std::string key(arg, (size_t)(sep - arg));
      char *hdr = format_kv_header(key.c_str(), sep + 1);
      if (hdr != nullptr) {
        send(sock, hdr, strlen(hdr), 0);
        free(hdr);
        status = 200;
      }
    }
  }
  if (status >= 200 && status < 300) {
    ++g_requests;
  }
  int n = snprintf(reply, sizeof(reply), "%d X-Count: %u\n", status, g_requests);
  send(sock, reply, (size_t)n, 0);
  return status;
}

// Reads one request from the socket and handles it.
int serve_once(int sock) {
  static char line[1024];
  ssize_t n = recv(sock, line, sizeof(line) - 1, 0);
  if (n <= 0) {
    return -1;
  }
  line[n] = '\0';
  Session *session = session_open("default");
  int status = handle_request(line, (size_t)n, sock, session);
  session_close(session);
  return status;
}
