// In-memory blob cache, endpoint table, ring sampler, and metric batch formatting.
#include "store.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {

struct RingSlot {
  char data[64];
  uint32_t seq;
};

RingSlot g_ring[16];
uint32_t g_ring_seq = 0;

void write_ring_entry(RingSlot *slot, const char *src, size_t n, uint32_t seq) {
  memcpy(slot->data, src, n);
  slot->data[n] = '\0';
  slot->seq = seq;
}

}  // namespace

BlobCache::BlobCache() {
  auto initial = std::make_shared<CachePolicy>();
  memset(initial.get(), 0, sizeof(CachePolicy));
  memcpy(initial->prefix, "default:", 8);
  initial->prefix_len = 8;
  initial->ttl_sec = 60;
  std::atomic_store(&policy_, std::shared_ptr<const CachePolicy>(initial));
}

void BlobCache::put(const std::string &key, const char *data, size_t len) {
  std::lock_guard<std::mutex> lk(mu_);
  entries_[key] = std::vector<char>(data, data + len);
}

BlobView BlobCache::find_slice(const std::string &key) {
  std::lock_guard<std::mutex> lk(mu_);
  auto it = entries_.find(key);
  if (it == entries_.end() || it->second.empty()) {
    return BlobView{nullptr, 0};
  }
  return BlobView{it->second.data(), it->second.size()};
}

size_t BlobCache::evict_prefix(const std::string &prefix) {
  std::lock_guard<std::mutex> lk(mu_);
  size_t removed = 0;
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (it->first.compare(0, prefix.size(), prefix) == 0) {
      it = entries_.erase(it);
      ++removed;
    } else {
      ++it;
    }
  }
  return removed;
}

size_t lookup_with_background_trim(BlobCache *cache, const char *key,
                                   char *out, size_t out_cap) {
  if (cache == nullptr || key == nullptr || out == nullptr || out_cap == 0) {
    return 0;
  }
  BlobView view = cache->find_slice(key);
  std::thread trimmer([cache]() { cache->evict_prefix("tmp:"); });
  size_t n = 0;
  if (view.data != nullptr && view.size > 0) {
    n = std::min(view.size, out_cap - 1);
    memcpy(out, view.data, n);
    out[n] = '\0';
  }
  trimmer.join();
  return n;
}

void BlobCache::update_policy(const char *prefix, uint32_t ttl_sec) {
  if (prefix == nullptr) {
    return;
  }
  auto next = std::make_shared<CachePolicy>();
  memset(next.get(), 0, sizeof(CachePolicy));
  size_t n = strlen(prefix);
  if (n >= sizeof(next->prefix)) {
    n = sizeof(next->prefix) - 1;
  }
  memcpy(next->prefix, prefix, n);
  next->prefix[n] = '\0';
  next->prefix_len = n;
  next->ttl_sec = ttl_sec;
  std::atomic_store(&policy_, std::shared_ptr<const CachePolicy>(next));
}

size_t BlobCache::copy_policy_prefix(char *out, size_t out_cap) const {
  if (out == nullptr || out_cap == 0) {
    return 0;
  }
  std::shared_ptr<const CachePolicy> snap = std::atomic_load(&policy_);
  if (!snap || snap->prefix_len >= out_cap) {
    return 0;
  }
  memcpy(out, snap->prefix, snap->prefix_len);
  out[snap->prefix_len] = '\0';
  return snap->prefix_len;
}

bool init_endpoint_record(EndpointRecord *rec, const char *region) {
  if (rec == nullptr || region == nullptr) {
    return false;
  }
  memset(rec, 0, sizeof(*rec));
  rec->generation = 1;
  size_t rlen = std::min(strlen(region), sizeof(rec->region) - 1);
  memcpy(rec->region, region, rlen);
  rec->uri_buf = (char *)malloc(48);
  if (rec->uri_buf == nullptr) {
    return false;
  }
  rec->uri_buf[0] = '\0';
  return true;
}

void free_endpoint_record(EndpointRecord *rec) {
  if (rec != nullptr) {
    free(rec->uri_buf);
    rec->uri_buf = nullptr;
  }
}

bool update_endpoint_uri(EndpointRecord *rec, const char *uri, size_t uri_len) {
  if (rec == nullptr || rec->uri_buf == nullptr || uri == nullptr) {
    return false;
  }
  size_t copy_n = std::min(uri_len, sizeof(*rec) - 1);
  memcpy(rec->uri_buf, uri, copy_n);
  rec->uri_buf[copy_n] = '\0';
  rec->generation++;
  return true;
}

char *serialize_metrics_batch(const char *batch_spec, size_t *written_out) {
  if (batch_spec == nullptr || written_out == nullptr) {
    return nullptr;
  }
  const size_t cap = 128;
  char *buf = (char *)malloc(cap);
  if (buf == nullptr) {
    return nullptr;
  }
  size_t off = 0;
  const char *cur = batch_spec;
  while (*cur != '\0') {
    const char *semi = strchr(cur, ';');
    size_t tlen = semi != nullptr ? (size_t)(semi - cur) : strlen(cur);
    off += (size_t)snprintf(buf + off, cap - off, "metric.%.*s\n", (int)tlen, cur);
    if (semi == nullptr) {
      break;
    }
    cur = semi + 1;
  }
  *written_out = off;
  return buf;
}

uint32_t record_ring_sample(const char *sample, size_t len) {
  if (sample == nullptr) {
    return 0;
  }
  uint32_t seq = ++g_ring_seq;
  size_t masked = len & 0x3fu;
  write_ring_entry(&g_ring[seq & 0x0fu], sample, masked, seq);
  return seq;
}
