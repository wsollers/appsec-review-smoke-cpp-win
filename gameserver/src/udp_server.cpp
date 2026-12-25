#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstddef>
using ssize_t = std::ptrdiff_t;
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "udp_protocol.hpp"

namespace {

using json = nlohmann::json;
using namespace studio_udp;

constexpr size_t kMaxDatagramSize = 65535;

#ifdef _WIN32
using net_sock_t = SOCKET;
constexpr net_sock_t kBadSock = INVALID_SOCKET;
inline void close_net_sock(net_sock_t s) { closesocket(s); }
inline int poll_net(WSAPOLLFD* fds, unsigned long nfds, int timeout_ms) {
    return WSAPoll(fds, nfds, timeout_ms);
}
inline void set_nonblocking_sock(net_sock_t s) {
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
}
inline bool connect_in_progress() {
    const int err = WSAGetLastError();
    return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
}
inline bool send_interrupted() {
    return WSAGetLastError() == WSAEINTR;
}
inline void ensure_winsock_ready() {
    static const int kInit = []() {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa);
    }();
    (void)kInit;
}
#else
using net_sock_t = int;
constexpr net_sock_t kBadSock = -1;
inline void close_net_sock(net_sock_t s) { close(s); }
inline int poll_net(pollfd* fds, nfds_t nfds, int timeout_ms) {
    return poll(fds, nfds, timeout_ms);
}
inline void set_nonblocking_sock(net_sock_t s) {
    const int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
    }
}
inline bool connect_in_progress() {
    return errno == EINPROGRESS;
}
inline bool send_interrupted() {
    return errno == EINTR;
}
inline void ensure_winsock_ready() {}
#endif

volatile std::sig_atomic_t g_running = 1;

void handle_signal(int) {
    g_running = 0;
}

int64_t now_epoch_ms() {
    const auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               now.time_since_epoch())
        .count();
}

std::string json_string(const json& obj, const char* key, const std::string& fallback = "") {
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return fallback;
    }
    if (it->is_string()) {
        return it->get<std::string>();
    }
    if (it->is_number_integer()) {
        return std::to_string(it->get<int64_t>());
    }
    if (it->is_number_float()) {
        return std::to_string(it->get<double>());
    }
    if (it->is_boolean()) {
        return it->get<bool>() ? "1" : "0";
    }
    return fallback;
}

double json_double(const json& obj, const char* key, double fallback) {
    auto it = obj.find(key);
    if (it != obj.end() && it->is_number()) {
        return it->get<double>();
    }
    return fallback;
}

int64_t json_int64(const json& obj, const char* key, int64_t fallback) {
    auto it = obj.find(key);
    if (it != obj.end() && it->is_number_integer()) {
        return it->get<int64_t>();
    }
    if (it != obj.end() && it->is_number_float()) {
        return static_cast<int64_t>(it->get<double>());
    }
    return fallback;
}

std::array<double, 3> json_vec3(const json& obj,
                                const char* key,
                                const std::array<double, 3>& fallback) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return fallback;
    }
    if (it->is_array() && it->size() >= 3 &&
        (*it)[0].is_number() && (*it)[1].is_number() && (*it)[2].is_number()) {
        return {(*it)[0].get<double>(), (*it)[1].get<double>(), (*it)[2].get<double>()};
    }
    if (it->is_object()) {
        return {
            json_double(*it, "x", fallback[0]),
            json_double(*it, "y", fallback[1]),
            json_double(*it, "z", fallback[2]),
        };
    }
    return fallback;
}

std::string format_endpoint(const sockaddr_storage& addr) {
    char ip_buf[INET6_ADDRSTRLEN] = {};
    uint16_t port = 0;
    if (addr.ss_family == AF_INET) {
        const auto* sin = reinterpret_cast<const sockaddr_in*>(&addr);
        inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf));
        port = ntohs(sin->sin_port);
        return std::string(ip_buf) + ":" + std::to_string(port);
    }
    if (addr.ss_family == AF_INET6) {
        const auto* sin6 = reinterpret_cast<const sockaddr_in6*>(&addr);
        inet_ntop(AF_INET6, &sin6->sin6_addr, ip_buf, sizeof(ip_buf));
        port = ntohs(sin6->sin6_port);
        return "[" + std::string(ip_buf) + "]:" + std::to_string(port);
    }
    return "unknown";
}

std::string sanitize_http_segment(const std::string& raw) {
    std::string clean;
    clean.reserve(raw.size());
    for (char c : raw) {
        if (c != '\r' && c != '\n' && c != ' ') {
            clean.push_back(c);
        }
    }
    return clean.empty() ? "default" : clean;
}

std::pair<bool, int> post_camera_rig(const std::string& host,
                                     const std::string& port,
                                     const std::string& session_id,
                                     const json& rig_body) {
    ensure_winsock_ready();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || res == nullptr) {
        return {false, 0};
    }

    net_sock_t sock = kBadSock;
    bool connected = false;

    for (addrinfo* rp = res; rp != nullptr; rp = rp->ai_next) {
        sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sock == kBadSock) {
            continue;
        }
        set_nonblocking_sock(sock);

        const int rc = connect(sock, rp->ai_addr, static_cast<int>(rp->ai_addrlen));
        if (rc == 0) {
            connected = true;
            break;
        }
        if (connect_in_progress()) {
            pollfd pfd{};
            pfd.fd = sock;
            pfd.events = POLLOUT;
            if (poll_net(&pfd, 1, 500) > 0 && (pfd.revents & POLLOUT)) {
                int so_err = 0;
                socklen_t len = sizeof(so_err);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len) == 0 && so_err == 0) {
                    connected = true;
                    break;
                }
            }
        }
        close_net_sock(sock);
        sock = kBadSock;
    }

    freeaddrinfo(res);

    if (!connected || sock == kBadSock) {
        if (sock != kBadSock) {
            close_net_sock(sock);
        }
        return {false, 0};
    }

    const std::string serialized = rig_body.dump();
    const std::string path = "/camera/rig/" + sanitize_http_segment(session_id);
    const std::string req =
        "POST " + path + " HTTP/1.1\r\n"
        "Host: " + host + ":" + port + "\r\n"
        "X-Subject: anonymous\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: " + std::to_string(serialized.size()) + "\r\n"
        "Connection: close\r\n\r\n" +
        serialized;

    size_t sent_total = 0;
    while (sent_total < req.size()) {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLOUT;
        if (poll_net(&pfd, 1, 500) <= 0) {
            close_net_sock(sock);
            return {false, 0};
        }
        const ssize_t n = send(sock, req.data() + sent_total, static_cast<int>(req.size() - sent_total), MSG_NOSIGNAL);
        if (n <= 0) {
            if (send_interrupted()) {
                continue;
            }
            close_net_sock(sock);
            return {false, 0};
        }
        sent_total += static_cast<size_t>(n);
    }

    char resp_buf[1024] = {};
    pollfd rfd{};
    rfd.fd = sock;
    rfd.events = POLLIN;
    int status_code = 0;
    if (poll_net(&rfd, 1, 500) > 0 && (rfd.revents & POLLIN)) {
        const ssize_t n = recv(sock, resp_buf, static_cast<int>(sizeof(resp_buf) - 1), 0);
        if (n > 0) {
            resp_buf[n] = '\0';
            const std::string line(resp_buf);
            const size_t sp = line.find(' ');
            if (sp != std::string::npos && sp + 4 <= line.size()) {
                status_code = static_cast<int>(std::strtol(line.c_str() + sp + 1, nullptr, 10));
            }
        }
    }

    close_net_sock(sock);
    return {status_code >= 200 && status_code < 300, status_code};
}

struct CameraRig {
    double fov = 60.0;
    std::array<double, 3> position = {0.0, 1.7, -3.5};
    std::array<double, 3> rotation = {0.0, 0.0, 0.0};
    std::string preset = "standard";
};

struct SessionState {
    std::string session_id;
    std::string player = "guest";
    std::string display_tag = "guest";
    std::string subject = "guest";
    std::string role = "guest";
    std::string region = "local";
    std::string playlist;
    std::string build = "dev";
    std::string peer_endpoint;
    std::array<double, 3> pos = {0.0, 0.0, 0.0};
    std::array<double, 3> vel = {0.0, 0.0, 0.0};
    int64_t score = 0;
    uint32_t last_sequence = 0;
    int64_t updated_at_ms = 0;
    CameraRig camera;
};

std::string ticket_hmac_key() {
    const char* key = std::getenv("STUDIO_TICKET_HMAC_KEY");
    return (key && *key) ? std::string(key) : std::string("studio-udp-session-ticket-key-2026");
}

class StudioUdpServer {
public:
    StudioUdpServer(std::string storage_host, std::string storage_port)
        : start_time_ms_(now_epoch_ms()),
          storage_host_(std::move(storage_host)),
          storage_port_(storage_port.empty() ? "8090" : std::move(storage_port)) {
        cvars_["sv_tickrate"] = "60";
        cvars_["sv_max_players"] = "32";
        cvars_["cam_max_fov"] = "120";
        cvars_["cam_sync_enabled"] = "1";
        cvars_["phys_gravity"] = "-9.81";
    }

    std::vector<uint8_t> handle_datagram(const uint8_t* data,
                                         size_t len,
                                         const std::string& peer_endpoint) {
        if (len < kHeaderSize ||
            data[0] != kMagic0 ||
            data[1] != kMagic1 ||
            data[2] != kProtocolVersion) {
            return {};
        }

        const uint8_t opcode = data[3];
        const uint32_t sequence = read_be32(data + 4);

        json req = json::object();
        if (len > kHeaderSize) {
            const std::string raw_json(reinterpret_cast<const char*>(data + kHeaderSize),
                                       len - kHeaderSize);
            req = json::parse(raw_json, nullptr, false);
            if (req.is_discarded() || !req.is_object()) {
                const uint8_t err_op = static_cast<uint8_t>(opcode | 0x80u);
                return pack_datagram(err_op, sequence, {
                    {"ok", false},
                    {"error", "invalid_json_payload"},
                });
            }
        }

        switch (opcode) {
            case kOpClientJoin:
                return pack_datagram(kOpClientJoinReply, sequence,
                                     on_client_join(req, sequence, peer_endpoint));
            case kOpStateTick:
                return pack_datagram(kOpStateTickReply, sequence,
                                     on_state_tick(req, sequence, peer_endpoint));
            case kOpCameraSync:
                return pack_datagram(kOpCameraSyncReply, sequence,
                                     on_camera_sync(req, sequence, peer_endpoint));
            case kOpDiagConsole:
                return pack_datagram(kOpDiagConsoleReply, sequence,
                                     on_diag_console(req));
            case kOpTicketJoin:
                return pack_datagram(kOpTicketJoinReply, sequence,
                                     on_ticket_join(req, sequence, peer_endpoint, "ticket_join"));
            default:
                return pack_datagram(static_cast<uint8_t>(opcode | 0x80u), sequence, {
                    {"ok", false},
                    {"error", "unsupported_opcode"},
                });
        }
    }

private:
    SessionState& ensure_session(const json& req,
                                 uint32_t sequence,
                                 const std::string& peer_endpoint) {
        std::string sid = json_string(req, "session_id", "");
        if (sid.empty()) {
            sid = "sess-" + std::to_string(++next_session_num_);
        }
        auto& s = sessions_[sid];
        if (s.session_id.empty()) {
            s.session_id = sid;
        }
        const std::string player = json_string(req, "player", "");
        if (!player.empty()) {
            s.player = player;
        }
        const std::string display_name = json_string(req, "display_name", "");
        if (!display_name.empty()) {
            char tag_buf[32]{};
            std::strcpy(tag_buf, display_name.c_str());
            s.display_tag = tag_buf;
        }
        const std::string build = json_string(req, "build", "");
        if (!build.empty()) {
            s.build = build;
        }
        s.peer_endpoint = peer_endpoint;
        s.last_sequence = sequence;
        s.updated_at_ms = now_epoch_ms();
        return s;
    }

    json on_ticket_join(const json& req,
                        uint32_t sequence,
                        const std::string& peer_endpoint,
                        const char* op_name) {
        auto it = req.find("ticket_token");
        if (it == req.end() || !it->is_string()) {
            return {
                {"ok", false},
                {"error", "invalid_session_ticket"},
            };
        }
        const std::string token = it->get<std::string>();
        SessionTicketClaims claims;
        if (!verify_session_ticket(token, ticket_hmac_key(), now_epoch_ms() / 1000, claims)) {
            return {
                {"ok", false},
                {"error", "invalid_session_ticket"},
            };
        }

        auto& s = ensure_session(req, sequence, peer_endpoint);
        s.subject = claims.subject;
        if (json_string(req, "player", "").empty()) {
            s.player = claims.subject;
        }
        s.role = claims.role;
        s.region = claims.region;
        s.playlist = claims.playlist;

        return {
            {"ok", true},
            {"op", op_name},
            {"session_id", s.session_id},
            {"player", s.player},
            {"subject", claims.subject},
            {"role", claims.role},
            {"region", claims.region},
            {"playlist", claims.playlist},
            {"host_controls", claims.role == "host"},
            {"build", s.build},
            {"peer", s.peer_endpoint},
            {"score", s.score},
        };
    }

    json on_client_join(const json& req,
                        uint32_t sequence,
                        const std::string& peer_endpoint) {
        if (req.find("ticket_token") != req.end() && !req["ticket_token"].is_null()) {
            return on_ticket_join(req, sequence, peer_endpoint, "client_join");
        }
        auto& s = ensure_session(req, sequence, peer_endpoint);
        return {
            {"ok", true},
            {"op", "client_join"},
            {"session_id", s.session_id},
            {"player", s.player},
            {"build", s.build},
            {"peer", s.peer_endpoint},
            {"score", s.score},
        };
    }

    json on_state_tick(const json& req,
                       uint32_t sequence,
                       const std::string& peer_endpoint) {
        ++server_tick_;
        auto& s = ensure_session(req, sequence, peer_endpoint);
        s.pos = json_vec3(req, "pos", s.pos);
        s.vel = json_vec3(req, "vel", s.vel);
        s.score += json_int64(req, "score_delta", 0);

        json snapshot = json::array();
        for (const auto& kv : sessions_) {
            const auto& entry = kv.second;
            snapshot.push_back({
                {"session_id", entry.session_id},
                {"player", entry.player},
                {"pos", entry.pos},
                {"vel", entry.vel},
                {"score", entry.score},
            });
        }

        return {
            {"ok", true},
            {"op", "state_tick"},
            {"server_tick", server_tick_},
            {"session_id", s.session_id},
            {"pos", s.pos},
            {"vel", s.vel},
            {"score", s.score},
            {"players", snapshot},
        };
    }

    json on_camera_sync(const json& req,
                        uint32_t sequence,
                        const std::string& peer_endpoint) {
        auto& s = ensure_session(req, sequence, peer_endpoint);

        const json& src = (req.contains("rig") && req["rig"].is_object()) ? req["rig"] : req;
        s.camera.fov = json_double(src, "fov", s.camera.fov);
        s.camera.position = json_vec3(src, "position", s.camera.position);
        s.camera.rotation = json_vec3(src, "rotation", s.camera.rotation);
        const std::string preset = json_string(src, "preset", "");
        if (!preset.empty()) {
            s.camera.preset = preset;
        }

        const json rig_payload = {
            {"session_id", s.session_id},
            {"player", s.player},
            {"fov", s.camera.fov},
            {"position", s.camera.position},
            {"rotation", s.camera.rotation},
            {"preset", s.camera.preset},
            {"updated_at_ms", s.updated_at_ms},
        };

        bool storage_synced = false;
        int storage_status = 0;
        if (!storage_host_.empty()) {
            const auto result = post_camera_rig(storage_host_, storage_port_, s.session_id, rig_payload);
            storage_synced = result.first;
            storage_status = result.second;
        }

        return {
            {"ok", true},
            {"op", "camera_sync"},
            {"session_id", s.session_id},
            {"rig", {
                {"fov", s.camera.fov},
                {"position", s.camera.position},
                {"rotation", s.camera.rotation},
                {"preset", s.camera.preset},
            }},
            {"storage_synced", storage_synced},
            {"storage_status", storage_status},
        };
    }

    json on_diag_console(const json& req) {
        const std::string cmd = json_string(req, "cmd", "status");

        if (cmd == "status") {
            return {
                {"ok", true},
                {"op", "diag_console"},
                {"cmd", "status"},
                {"status", "ready"},
                {"uptime_ms", now_epoch_ms() - start_time_ms_},
                {"active_sessions", sessions_.size()},
                {"server_tick", server_tick_},
                {"cvars", cvars_},
            };
        }

        if (cmd == "dump_sessions") {
            json entries = json::array();
            for (const auto& kv : sessions_) {
                const auto& s = kv.second;
                entries.push_back({
                    {"session_id", s.session_id},
                    {"player", s.player},
                    {"subject", s.subject},
                    {"role", s.role},
                    {"region", s.region},
                    {"build", s.build},
                    {"score", s.score},
                    {"peer", s.peer_endpoint},
                    {"pos", s.pos},
                    {"vel", s.vel},
                    {"camera", {
                        {"fov", s.camera.fov},
                        {"position", s.camera.position},
                        {"rotation", s.camera.rotation},
                        {"preset", s.camera.preset},
                    }},
                });
            }
            return {
                {"ok", true},
                {"op", "diag_console"},
                {"cmd", "dump_sessions"},
                {"sessions", entries},
            };
        }

        if (cmd == "set_cvar") {
            std::string key = json_string(req, "key", "");
            if (key.empty()) {
                key = json_string(req, "name", json_string(req, "cvar", ""));
            }
            if (key.empty()) {
                return {
                    {"ok", false},
                    {"op", "diag_console"},
                    {"cmd", "set_cvar"},
                    {"error", "missing_cvar_key"},
                };
            }
            const std::string val = json_string(req, "value", "");
            cvars_[key] = val;
            return {
                {"ok", true},
                {"op", "diag_console"},
                {"cmd", "set_cvar"},
                {"key", key},
                {"value", val},
                {"cvars", cvars_},
            };
        }

        return {
            {"ok", false},
            {"op", "diag_console"},
            {"cmd", cmd},
            {"error", "unknown_command"},
        };
    }

    int64_t start_time_ms_ = 0;
    uint64_t server_tick_ = 0;
    uint64_t next_session_num_ = 0;
    std::string storage_host_;
    std::string storage_port_;
    std::map<std::string, SessionState> sessions_;
    std::map<std::string, std::string> cvars_;
};

int run_ping(const char* host, const char* port) {
    ensure_winsock_ready();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;

    addrinfo* res = nullptr;
    if (getaddrinfo(host, port, &hints, &res) != 0 || res == nullptr) {
        std::cerr << "ping: failed to resolve " << host << ":" << port << "\n";
        return 1;
    }

    net_sock_t sock = kBadSock;
    addrinfo* target = nullptr;
    for (addrinfo* rp = res; rp != nullptr; rp = rp->ai_next) {
        sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sock != kBadSock) {
            target = rp;
            break;
        }
    }

    if (sock == kBadSock || target == nullptr) {
        freeaddrinfo(res);
        std::cerr << "ping: unable to create UDP socket\n";
        return 1;
    }

    constexpr uint32_t kPingSeq = 1;
    const auto pkt = pack_datagram(kOpDiagConsole, kPingSeq, {{"cmd", "status"}});
    const ssize_t sent = sendto(sock, reinterpret_cast<const char*>(pkt.data()),
                                static_cast<int>(pkt.size()), 0,
                                target->ai_addr, static_cast<int>(target->ai_addrlen));
    freeaddrinfo(res);

    if (sent != static_cast<ssize_t>(pkt.size())) {
        close_net_sock(sock);
        std::cerr << "ping: sendto failed\n";
        return 1;
    }

    pollfd pfd{};
    pfd.fd = sock;
    pfd.events = POLLIN;
    if (poll_net(&pfd, 1, 1500) <= 0 || !(pfd.revents & POLLIN)) {
        close_net_sock(sock);
        std::cerr << "ping: timed out waiting for status reply\n";
        return 1;
    }

    std::vector<uint8_t> reply(4096);
    const ssize_t n = recvfrom(sock, reinterpret_cast<char*>(reply.data()),
                               static_cast<int>(reply.size()), 0, nullptr, nullptr);
    close_net_sock(sock);

    if (n < static_cast<ssize_t>(kHeaderSize)) {
        std::cerr << "ping: truncated reply\n";
        return 1;
    }

    if (reply[0] != kMagic0 ||
        reply[1] != kMagic1 ||
        reply[2] != kProtocolVersion ||
        reply[3] != kOpDiagConsoleReply ||
        read_be32(reply.data() + 4) != kPingSeq) {
        std::cerr << "ping: unexpected reply header\n";
        return 1;
    }

    const std::string body(reinterpret_cast<const char*>(reply.data() + kHeaderSize),
                           static_cast<size_t>(n) - kHeaderSize);
    const json parsed = json::parse(body, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object() || !parsed.value("ok", false)) {
        std::cerr << "ping: unhealthy status payload\n";
        return 1;
    }

    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc >= 2 && std::string(argv[1]) == "--ping") {
        if (argc != 4) {
            std::cerr << "usage: " << argv[0] << " --ping <host> <port>\n";
            return 2;
        }
        return run_ping(argv[2], argv[3]);
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    uint16_t udp_port = 7777;
    if (const char* env_port = std::getenv("GAME_UDP_PORT")) {
        const long parsed = std::strtol(env_port, nullptr, 10);
        if (parsed > 0 && parsed <= 65535) {
            udp_port = static_cast<uint16_t>(parsed);
        }
    }

    const std::string storage_host =
        std::getenv("STORAGE_HOST") ? std::string(std::getenv("STORAGE_HOST")) : "";
    const std::string storage_port =
        std::getenv("STORAGE_PORT") ? std::string(std::getenv("STORAGE_PORT")) : "8090";

    ensure_winsock_ready();
    const net_sock_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == kBadSock) {
        std::cerr << "studio-udp-server: socket() failed: " << std::strerror(errno) << "\n";
        return 1;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons(udp_port);

    if (bind(sock, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) < 0) {
        std::cerr << "studio-udp-server: bind(0.0.0.0:" << udp_port
                  << ") failed: " << std::strerror(errno) << "\n";
        close_net_sock(sock);
        return 1;
    }

    std::cout << "studio-udp-server listening on 0.0.0.0:" << udp_port << "/udp" << std::endl;

    StudioUdpServer server(storage_host, storage_port);
    std::vector<uint8_t> recv_buf(kMaxDatagramSize);

    while (g_running) {
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLIN;
        const int ready = poll_net(&pfd, 1, 250);
        if (ready <= 0) {
            continue;
        }
        if (!(pfd.revents & POLLIN)) {
            continue;
        }

        sockaddr_storage peer_addr{};
        socklen_t peer_len = sizeof(peer_addr);
        const ssize_t received = recvfrom(
            sock, reinterpret_cast<char*>(recv_buf.data()), static_cast<int>(recv_buf.size()), 0,
            reinterpret_cast<sockaddr*>(&peer_addr), &peer_len);
        if (received <= 0) {
            continue;
        }

        const std::string peer = format_endpoint(peer_addr);
        const auto reply = server.handle_datagram(
            recv_buf.data(), static_cast<size_t>(received), peer);
        if (!reply.empty()) {
            sendto(sock, reinterpret_cast<const char*>(reply.data()), static_cast<int>(reply.size()), 0,
                   reinterpret_cast<const sockaddr*>(&peer_addr), peer_len);
        }
    }

    close_net_sock(sock);
    return 0;
}
