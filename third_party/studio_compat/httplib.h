#pragma once

#include <openssl/ssl.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iomanip>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace httplib {

namespace detail {

struct ci_less {
    bool operator()(const std::string& a, const std::string& b) const {
        const size_t n = std::min(a.size(), b.size());
        for (size_t i = 0; i < n; ++i) {
            const unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a[i])));
            const unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b[i])));
            if (ca != cb) return ca < cb;
        }
        return a.size() < b.size();
    }
};

#ifdef _WIN32
using sock_t = SOCKET;
constexpr sock_t kInvalidSock = INVALID_SOCKET;
inline void close_sock(sock_t s) { closesocket(s); }
inline void ensure_net_init() {
    static const int kInit = []() {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa);
    }();
    (void)kInit;
}
#else
using sock_t = int;
constexpr sock_t kInvalidSock = -1;
inline void close_sock(sock_t s) { close(s); }
inline void ensure_net_init() {}
#endif

inline std::string trim(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

inline int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

inline std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size()) {
            const int hi = hex_val(s[i + 1]);
            const int lo = hex_val(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
            out.push_back(s[i]);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

inline std::string url_encode(const std::string& s) {
    std::ostringstream out;
    out << std::hex << std::uppercase;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

inline const char* status_message(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 415: return "Unsupported Media Type";
        case 422: return "Unprocessable Entity";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default: return "OK";
    }
}

inline bool send_all(sock_t s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        const int n = send(s, data + sent, static_cast<int>(len - sent), 0);
#else
        const ssize_t n = send(s, data + sent, len - sent, 0);
#endif
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

}  // namespace detail

using Headers = std::multimap<std::string, std::string, detail::ci_less>;
using Params = std::multimap<std::string, std::string>;

struct Request {
    std::string method;
    std::string path;
    Headers headers;
    std::string body;
    Params params;
    std::smatch matches;

    bool has_header(const std::string& key) const {
        return headers.find(key) != headers.end();
    }

    std::string get_header_value(const std::string& key, size_t id = 0) const {
        auto range = headers.equal_range(key);
        size_t idx = 0;
        for (auto it = range.first; it != range.second; ++it, ++idx) {
            if (idx == id) return it->second;
        }
        return {};
    }

    size_t get_header_value_count(const std::string& key) const {
        return headers.count(key);
    }
};

struct Response {
    int status = -1;
    Headers headers;
    std::string body;

    void set_header(const std::string& key, const std::string& val) {
        headers.erase(key);
        headers.emplace(key, val);
    }

    std::string get_header_value(const std::string& key, size_t id = 0) const {
        auto range = headers.equal_range(key);
        size_t idx = 0;
        for (auto it = range.first; it != range.second; ++it, ++idx) {
            if (idx == id) return it->second;
        }
        return {};
    }

    void set_content(const std::string& s, const std::string& content_type) {
        body = s;
        set_header("Content-Type", content_type);
    }
};

class Result {
public:
    Result() = default;
    explicit Result(std::unique_ptr<Response> res) : res_(std::move(res)) {}
    explicit operator bool() const { return res_ != nullptr; }
    Response* operator->() const { return res_.get(); }
    Response& operator*() const { return *res_; }
private:
    std::unique_ptr<Response> res_;
};

class TaskQueue {
public:
    virtual ~TaskQueue() = default;
    virtual void enqueue(std::function<void()> fn) = 0;
    virtual void shutdown() = 0;
};

class ThreadPool : public TaskQueue {
public:
    explicit ThreadPool(size_t n) : workers_(n) {}
    void enqueue(std::function<void()> fn) override {
        if (fn) fn();
    }
    void shutdown() override {}
    size_t worker_count() const { return workers_; }
private:
    size_t workers_ = 1;
};

class Server {
public:
    using Handler = std::function<void(const Request&, Response&)>;
    using ExceptionHandler = std::function<void(const Request&, Response&, std::exception_ptr)>;

    std::function<TaskQueue*(void)> new_task_queue;

    virtual ~Server() = default;

    Server& Get(const std::string& pattern, Handler handler) {
        routes_.push_back({"GET", std::regex("^" + pattern + "$"), std::move(handler)});
        return *this;
    }

    Server& Post(const std::string& pattern, Handler handler) {
        routes_.push_back({"POST", std::regex("^" + pattern + "$"), std::move(handler)});
        return *this;
    }

    Server& Delete(const std::string& pattern, Handler handler) {
        routes_.push_back({"DELETE", std::regex("^" + pattern + "$"), std::move(handler)});
        return *this;
    }

    Server& set_payload_max_length(size_t length) {
        payload_max_length_ = length;
        return *this;
    }

    Server& set_read_timeout(time_t sec, time_t usec = 0) {
        read_timeout_sec_ = sec;
        (void)usec;
        return *this;
    }

    Server& set_write_timeout(time_t sec, time_t usec = 0) {
        write_timeout_sec_ = sec;
        (void)usec;
        return *this;
    }

    Server& set_exception_handler(ExceptionHandler handler) {
        exception_handler_ = std::move(handler);
        return *this;
    }

    bool listen(const std::string& host, int port) {
        detail::ensure_net_init();
        std::unique_ptr<TaskQueue> queue(new_task_queue ? new_task_queue() : new ThreadPool(1));

        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_flags = AI_PASSIVE;

        addrinfo* res = nullptr;
        const std::string port_str = std::to_string(port);
        if (getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res) != 0 || res == nullptr) {
            return false;
        }

        const detail::sock_t srv = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (srv == detail::kInvalidSock) {
            freeaddrinfo(res);
            return false;
        }

        int reuse = 1;
        setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

        if (bind(srv, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0 ||
            ::listen(srv, 64) != 0) {
            freeaddrinfo(res);
            detail::close_sock(srv);
            return false;
        }
        freeaddrinfo(res);

        for (;;) {
            sockaddr_storage peer{};
#ifdef _WIN32
            int peer_len = sizeof(peer);
#else
            socklen_t peer_len = sizeof(peer);
#endif
            const detail::sock_t cli = accept(srv, reinterpret_cast<sockaddr*>(&peer), &peer_len);
            if (cli == detail::kInvalidSock) {
                break;
            }
            queue->enqueue([this, cli]() {
                handle_connection(cli);
                detail::close_sock(cli);
            });
        }

        queue->shutdown();
        detail::close_sock(srv);
        return true;
    }

protected:
    struct Route {
        std::string method;
        std::regex pattern;
        Handler handler;
    };

    void handle_connection(detail::sock_t cli) {
        std::string raw;
        char buf[4096];
        size_t header_end = std::string::npos;
        while (header_end == std::string::npos && raw.size() < 65536) {
#ifdef _WIN32
            const int n = recv(cli, buf, sizeof(buf), 0);
#else
            const ssize_t n = recv(cli, buf, sizeof(buf), 0);
#endif
            if (n <= 0) return;
            raw.append(buf, static_cast<size_t>(n));
            header_end = raw.find("\r\n\r\n");
        }
        if (header_end == std::string::npos) return;

        Request req;
        Response res;
        res.status = 200;

        std::istringstream hstream(raw.substr(0, header_end));
        std::string req_line;
        if (!std::getline(hstream, req_line)) return;
        req_line = detail::trim(req_line);

        std::istringstream rl(req_line);
        std::string target;
        rl >> req.method >> target;
        const size_t qpos = target.find('?');
        if (qpos == std::string::npos) {
            req.path = target;
        } else {
            req.path = target.substr(0, qpos);
            parse_query(target.substr(qpos + 1), req.params);
        }

        size_t content_len = 0;
        std::string hline;
        while (std::getline(hstream, hline)) {
            hline = detail::trim(hline);
            if (hline.empty()) continue;
            const size_t colon = hline.find(':');
            if (colon == std::string::npos) continue;
            const std::string k = detail::trim(hline.substr(0, colon));
            const std::string v = detail::trim(hline.substr(colon + 1));
            req.headers.emplace(k, v);
            if (detail::ci_less{}(k, "Content-Length") == false &&
                detail::ci_less{}("Content-Length", k) == false) {
                content_len = static_cast<size_t>(std::strtoull(v.c_str(), nullptr, 10));
            }
        }

        if (content_len > payload_max_length_) {
            res.status = 413;
            write_response(cli, res);
            return;
        }

        req.body = raw.substr(header_end + 4);
        while (req.body.size() < content_len) {
#ifdef _WIN32
            const int n = recv(cli, buf, sizeof(buf), 0);
#else
            const ssize_t n = recv(cli, buf, sizeof(buf), 0);
#endif
            if (n <= 0) break;
            req.body.append(buf, static_cast<size_t>(n));
        }
        if (req.body.size() > content_len) {
            req.body.resize(content_len);
        }

        bool matched = false;
        for (const auto& route : routes_) {
            if (route.method != req.method) continue;
            if (std::regex_match(req.path, req.matches, route.pattern)) {
                matched = true;
                try {
                    route.handler(req, res);
                } catch (...) {
                    if (exception_handler_) {
                        exception_handler_(req, res, std::current_exception());
                    } else {
                        res.status = 500;
                    }
                }
                break;
            }
        }
        if (!matched) {
            res.status = 404;
        }
        write_response(cli, res);
    }

    static void parse_query(const std::string& qs, Params& out) {
        size_t pos = 0;
        while (pos <= qs.size()) {
            const size_t amp = qs.find('&', pos);
            const std::string pair = (amp == std::string::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
            if (!pair.empty()) {
                const size_t eq = pair.find('=');
                if (eq == std::string::npos) {
                    out.emplace(detail::url_decode(pair), "");
                } else {
                    out.emplace(detail::url_decode(pair.substr(0, eq)),
                                detail::url_decode(pair.substr(eq + 1)));
                }
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }

    static void write_response(detail::sock_t cli, const Response& res) {
        const int code = (res.status > 0) ? res.status : 200;
        std::ostringstream oss;
        oss << "HTTP/1.1 " << code << " " << detail::status_message(code) << "\r\n";
        for (const auto& kv : res.headers) {
            oss << kv.first << ": " << kv.second << "\r\n";
        }
        oss << "Content-Length: " << res.body.size() << "\r\n";
        oss << "Connection: close\r\n\r\n";
        const std::string head = oss.str();
        detail::send_all(cli, head.data(), head.size());
        if (!res.body.empty() && code != 204) {
            detail::send_all(cli, res.body.data(), res.body.size());
        }
    }

    std::vector<Route> routes_;
    size_t payload_max_length_ = 16 * 1024 * 1024;
    time_t read_timeout_sec_ = 10;
    time_t write_timeout_sec_ = 10;
    ExceptionHandler exception_handler_;
};

class SSLServer : public Server {
public:
    SSLServer(const char* cert_path, const char* private_key_path) {
        ctx_.cert_path = cert_path ? cert_path : "";
        ctx_.key_path = private_key_path ? private_key_path : "";
    }

    SSL_CTX* ssl_context() { return &ctx_; }

private:
    SSL_CTX ctx_{};
};

class Client {
public:
    Client(std::string host, int port) : host_(std::move(host)), port_(port) {}

    void set_connection_timeout(time_t sec, time_t usec = 0) {
        conn_timeout_sec_ = sec;
        (void)usec;
    }

    void set_read_timeout(time_t sec, time_t usec = 0) {
        read_timeout_sec_ = sec;
        (void)usec;
    }

    void set_write_timeout(time_t sec, time_t usec = 0) {
        write_timeout_sec_ = sec;
        (void)usec;
    }

    Result Get(const std::string& path) {
        return send_request("GET", path, {}, "", "");
    }

    Result Get(const std::string& path, const Headers& headers) {
        return send_request("GET", path, headers, "", "");
    }

    Result Delete(const std::string& path, const Headers& headers) {
        return send_request("DELETE", path, headers, "", "");
    }

    Result Post(const std::string& path, const Params& params) {
        std::string encoded;
        bool first = true;
        for (const auto& kv : params) {
            if (!first) encoded += "&";
            first = false;
            encoded += detail::url_encode(kv.first) + "=" + detail::url_encode(kv.second);
        }
        return send_request("POST", path, {}, encoded, "application/x-www-form-urlencoded");
    }

    Result Post(const std::string& path,
                const Headers& headers,
                const std::string& body,
                const std::string& content_type) {
        return send_request("POST", path, headers, body, content_type);
    }

private:
    Result send_request(const std::string& method,
                        const std::string& path,
                        const Headers& headers,
                        const std::string& body,
                        const std::string& content_type) {
        detail::ensure_net_init();
        (void)conn_timeout_sec_;
        (void)read_timeout_sec_;
        (void)write_timeout_sec_;

        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        addrinfo* res_list = nullptr;
        const std::string port_str = std::to_string(port_);
        if (getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res_list) != 0 || res_list == nullptr) {
            return Result{};
        }

        detail::sock_t sock = detail::kInvalidSock;
        for (addrinfo* rp = res_list; rp != nullptr; rp = rp->ai_next) {
            sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (sock == detail::kInvalidSock) continue;
            if (connect(sock, rp->ai_addr, static_cast<int>(rp->ai_addrlen)) == 0) {
                break;
            }
            detail::close_sock(sock);
            sock = detail::kInvalidSock;
        }
        freeaddrinfo(res_list);
        if (sock == detail::kInvalidSock) {
            return Result{};
        }

        std::ostringstream req;
        req << method << " " << path << " HTTP/1.1\r\n";
        req << "Host: " << host_ << ":" << port_ << "\r\n";
        for (const auto& kv : headers) {
            req << kv.first << ": " << kv.second << "\r\n";
        }
        if (!content_type.empty()) {
            req << "Content-Type: " << content_type << "\r\n";
        }
        if (!body.empty() || method == "POST") {
            req << "Content-Length: " << body.size() << "\r\n";
        }
        req << "Connection: close\r\n\r\n";
        const std::string head = req.str();
        if (!detail::send_all(sock, head.data(), head.size()) ||
            (!body.empty() && !detail::send_all(sock, body.data(), body.size()))) {
            detail::close_sock(sock);
            return Result{};
        }

        std::string raw;
        char buf[4096];
        for (;;) {
#ifdef _WIN32
            const int n = recv(sock, buf, sizeof(buf), 0);
#else
            const ssize_t n = recv(sock, buf, sizeof(buf), 0);
#endif
            if (n <= 0) break;
            raw.append(buf, static_cast<size_t>(n));
        }
        detail::close_sock(sock);

        const size_t hend = raw.find("\r\n\r\n");
        if (hend == std::string::npos) return Result{};

        auto resp = std::make_unique<Response>();
        std::istringstream rs(raw.substr(0, hend));
        std::string status_line;
        if (!std::getline(rs, status_line)) return Result{};
        std::istringstream sl(status_line);
        std::string http_ver;
        sl >> http_ver >> resp->status;

        std::string hline;
        while (std::getline(rs, hline)) {
            hline = detail::trim(hline);
            const size_t colon = hline.find(':');
            if (colon == std::string::npos) continue;
            resp->headers.emplace(detail::trim(hline.substr(0, colon)),
                                  detail::trim(hline.substr(colon + 1)));
        }
        resp->body = raw.substr(hend + 4);
        return Result(std::move(resp));
    }

    std::string host_;
    int port_ = 80;
    time_t conn_timeout_sec_ = 2;
    time_t read_timeout_sec_ = 10;
    time_t write_timeout_sec_ = 10;
};

}  // namespace httplib
