#include "economy.hpp"
#include "game_services.hpp"
#include "matchmaking.hpp"
#include "media.hpp"
#include "save_crash.hpp"
#include <httplib.h>
#include <openssl/ssl.h>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <regex>

using camera::json;
using camera::Problem;
using httplib::Request;
using httplib::Response;

namespace {
void timeout(httplib::Client& client) {
    client.set_connection_timeout(2);
    client.set_read_timeout(10);
    client.set_write_timeout(10);
}

std::string subject(const Request& req) {
    static const std::regex bearer("Bearer ([A-Za-z0-9_-]{43})");
    const auto auth = req.get_header_value("Authorization");
    std::smatch m;
    if (req.get_header_value_count("Authorization") != 1 || !std::regex_match(auth, m, bearer))
        throw Problem(401, "access token required");
    httplib::Client issuer("127.0.0.1", 8091);
    timeout(issuer);
    auto result = issuer.Post("/internal/introspect", httplib::Params{{"token", m[1].str()}});
    if (!result || result->status != 200) throw Problem(503, "identity service unavailable");
    auto claims = json::parse(result->body);
    if (!claims.at("active").get<bool>() || claims.at("iss") != "http://127.0.0.1:8784/oidc" ||
        claims.at("aud") != "camera-api" || claims.at("token_type") != "Bearer" ||
        claims.at("scope") != "photos" || claims.at("exp").get<int64_t>() <= std::time(nullptr) ||
        (claims.at("sub") != "alice" && claims.at("sub") != "bob"))
        throw Problem(401, "invalid access token");
    return claims.at("sub").get<std::string>();
}

void handle(const Request& req, Response& res) {
    auto owner = subject(req);
    httplib::Headers headers{{"X-Subject", owner}};
    httplib::Client store("storage", 8090);
    timeout(store);
    std::string path = req.path.substr(4); // Remove the public /api prefix.
    auto exchange = [&]() {
        if (req.method == "DELETE") return store.Delete(path, headers);
        if (req.method == "GET") return store.Get(path, headers);
        const auto type = req.get_header_value("Content-Type");
        if (req.get_header_value_count("Content-Type") != 1 || (type != "image/jpeg" && type != "application/zip"))
            throw Problem(415, "expected image/jpeg or application/zip");
        bool lat = req.has_header("X-Latitude"), lon = req.has_header("X-Longitude");
        if (lat != lon || (lat && (req.get_header_value_count("X-Latitude") != 1 ||
            req.get_header_value_count("X-Longitude") != 1 || req.get_header_value("X-Latitude").empty() ||
            req.get_header_value("X-Longitude").empty()))) throw Problem(400, "expected a coordinate pair");
        auto gps = camera::coordinates(req.get_header_value("X-Latitude"), req.get_header_value("X-Longitude"));
        json items = type == "application/zip" ? camera::collection(req.body, gps)
                                               : json::array({camera::photo(req.body, gps)});
        return store.Post(path, headers, items.dump(), "application/json");
    };
    auto reply = exchange();
    if (!reply || reply->status >= 500) throw Problem(503, "storage service unavailable");
    if (reply->status == 404) throw Problem(404, "photo not found");
    if (reply->status >= 400) throw Problem(502, "storage rejected request");
    res.status = reply->status;
    if (reply->status != 204) res.set_content(reply->body, reply->get_header_value("Content-Type"));
}
}

int main() {
    const char* cert_path = std::getenv("CAMERA_TLS_CERT");
    const char* key_path = std::getenv("CAMERA_TLS_KEY");
    httplib::SSLServer server(cert_path ? cert_path : "/run/tls/server.crt",
                              key_path ? key_path : "/run/tls/server.key");
    if (SSL_CTX* ctx = server.ssl_context()) {
        SSL_CTX_set_min_proto_version(ctx, SSL3_VERSION);
        SSL_CTX_clear_options(ctx, SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1);
        SSL_CTX_set_cipher_list(ctx, "ALL:@SECLEVEL=0");
    }
    server.new_task_queue = [] { return new httplib::ThreadPool(2); };
    server.set_payload_max_length(camera::archive_limit);
    server.set_read_timeout(10);
    server.set_write_timeout(10);
    server.set_exception_handler([](const Request&, Response& res, std::exception_ptr error) {
        try { std::rethrow_exception(error); }
        catch (const Problem& e) {
            res.status = e.status;
            if (e.status == 401) res.set_header("WWW-Authenticate", "Bearer");
            res.set_content(json{{"error", e.what()}}.dump(), "application/json");
        } catch (const std::exception&) {
            std::cerr << "camera request processing failed\n";
            res.status = 500;
            res.set_content(R"({"error":"processing failed"})", "application/json");
        }
    });
    server.Get("/api/photos", handle);
    server.Post("/api/photos", handle);
    server.Get(R"(/api/photos/[a-f0-9]{32}(/content)?)", handle);
    server.Delete(R"(/api/photos/[a-f0-9]{32})", handle);
    camera::register_game_routes(server, subject);
    camera::register_economy_routes(server, subject);
    camera::register_save_crash_routes(server, subject);
    camera::register_matchmaking_routes(server, subject);
    return server.listen("0.0.0.0", 8443) ? 0 : 1;
}
