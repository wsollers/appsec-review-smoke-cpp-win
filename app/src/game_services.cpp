#include "game_services.hpp"
#include "media.hpp"
#include <cctype>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <string>

using camera::json;
using camera::Problem;
using httplib::Request;
using httplib::Response;

namespace {

void apply_timeouts(httplib::Client& client) {
    client.set_connection_timeout(2);
    client.set_read_timeout(10);
    client.set_write_timeout(10);
}

std::string storage_host() {
    const char* host = std::getenv("CAMERA_STORAGE_HOST");
    return (host && *host) ? std::string(host) : std::string("storage");
}

int storage_port() {
    const char* port = std::getenv("CAMERA_STORAGE_PORT");
    return (port && *port) ? std::atoi(port) : 8090;
}

std::string optional_subject(const Request& req, const camera::SubjectResolver& require_subject) {
    if (!req.has_header("Authorization")) return "anonymous";
    return require_subject(req);
}

std::string url_encode(const std::string& value) {
    std::ostringstream out;
    out << std::hex << std::uppercase;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

std::string with_query(const std::string& base_path, const httplib::Params& params) {
    if (params.empty()) return base_path;
    std::string out = base_path + "?";
    bool first = true;
    for (const auto& kv : params) {
        if (!first) out += "&";
        first = false;
        out += url_encode(kv.first) + "=" + url_encode(kv.second);
    }
    return out;
}

json parse_json_body(const Request& req) {
    if (req.get_header_value_count("Content-Type") != 1)
        throw Problem(415, "expected application/json");
    const auto ct = req.get_header_value("Content-Type");
    if (ct != "application/json" && ct.rfind("application/json;", 0) != 0)
        throw Problem(415, "expected application/json");
    try {
        return json::parse(req.body);
    } catch (const json::parse_error&) {
        throw Problem(400, "invalid json payload");
    }
}

void relay_reply(const httplib::Result& reply, Response& res, const char* missing_msg) {
    if (!reply || reply->status >= 500) throw Problem(503, "storage service unavailable");
    if (reply->status == 404) throw Problem(404, missing_msg);
    if (reply->status == 400 || reply->status == 422) {
        std::string msg = "invalid request payload";
        try {
            auto err = json::parse(reply->body);
            if (err.is_object() && err.contains("error") && err["error"].is_string()) {
                msg = err["error"].get<std::string>();
            }
        } catch (const std::exception&) {}
        throw Problem(reply->status, msg.c_str());
    }
    if (reply->status >= 400) throw Problem(502, "storage rejected request");
    res.status = reply->status;
    if (reply->status != 204) {
        const auto ct = reply->get_header_value("Content-Type");
        res.set_content(reply->body, ct.empty() ? "application/json" : ct.c_str());
    }
}

void forward_get(const std::string& subject, const std::string& backend_path,
                 Response& res, const char* missing_msg) {
    httplib::Headers headers{{"X-Subject", subject}};
    httplib::Client store(storage_host(), storage_port());
    apply_timeouts(store);
    relay_reply(store.Get(backend_path, headers), res, missing_msg);
}

void forward_json_post(const std::string& subject, const std::string& backend_path,
                       const Request& req, Response& res, const char* missing_msg) {
    json payload = parse_json_body(req);
    httplib::Headers headers{{"X-Subject", subject}};
    httplib::Client store(storage_host(), storage_port());
    apply_timeouts(store);
    relay_reply(store.Post(backend_path, headers, payload.dump(), "application/json"),
                res, missing_msg);
}

} // namespace

namespace camera {

void register_game_routes(httplib::Server& server, SubjectResolver require_subject) {
    server.Post("/api/telemetry", [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_json_post(subj, "/telemetry", req, res, "telemetry endpoint not found");
    });

    server.Get("/api/telemetry", [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, with_query("/telemetry", req.params), res, "telemetry endpoint not found");
    });

    server.Get("/api/achievements", [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/achievements", res, "achievements not found");
    });

    server.Post("/api/achievements", [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        forward_json_post(owner, "/achievements", req, res, "achievement not found");
    });

    server.Get("/api/motd", [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/motd", res, "motd not found");
    });

    server.Post("/api/motd", [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        forward_json_post(owner, "/motd", req, res, "motd not found");
    });

    server.Get(R"(/api/title-storage/([A-Za-z0-9][A-Za-z0-9._-]{0,63}))",
               [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/title-storage/" + req.matches[1].str(),
                    res, "title storage revision not found");
    });

    server.Get(R"(/api/title-storage/([A-Za-z0-9][A-Za-z0-9._-]{0,63})/([A-Za-z0-9][A-Za-z0-9._-]{0,127}))",
               [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/title-storage/" + req.matches[1].str() + "/" + req.matches[2].str(),
                    res, "title storage entry not found");
    });

    server.Post(R"(/api/title-storage/([A-Za-z0-9][A-Za-z0-9._-]{0,63})/([A-Za-z0-9][A-Za-z0-9._-]{0,127}))",
                [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        forward_json_post(owner, "/title-storage/" + req.matches[1].str() + "/" + req.matches[2].str(),
                          req, res, "title storage entry not found");
    });

    server.Get(R"(/api/camera/rig/([A-Za-z0-9][A-Za-z0-9._-]{0,63}))",
               [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/camera/rig/" + req.matches[1].str(),
                    res, "camera rig not found");
    });

    server.Post(R"(/api/camera/rig/([A-Za-z0-9][A-Za-z0-9._-]{0,63}))",
                [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_json_post(subj, "/camera/rig/" + req.matches[1].str(),
                          req, res, "camera rig not found");
    });

    server.Post(R"(/api/camera/rig/([A-Za-z0-9][A-Za-z0-9._-]{0,63})/capture)",
                [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        const std::string session_id = req.matches[1].str();
        const auto type = req.get_header_value("Content-Type");
        if (req.get_header_value_count("Content-Type") != 1 || type != "image/jpeg")
            throw Problem(415, "expected image/jpeg");
        bool lat = req.has_header("X-Latitude"), lon = req.has_header("X-Longitude");
        if (lat != lon || (lat && (req.get_header_value_count("X-Latitude") != 1 ||
            req.get_header_value_count("X-Longitude") != 1 || req.get_header_value("X-Latitude").empty() ||
            req.get_header_value("X-Longitude").empty())))
            throw Problem(400, "expected a coordinate pair");
        auto gps = camera::coordinates(req.get_header_value("X-Latitude"), req.get_header_value("X-Longitude"));
        std::string image_bytes = req.body;
        if (image_bytes.empty() && req.has_header("X-Preview-Url")) {
            const std::string preview_url = req.get_header_value("X-Preview-Url");
            std::smatch url_match;
            static const std::regex kHttpUrlRe(R"(^http://([A-Za-z0-9._-]+)(?::([0-9]{1,5}))?(/.*)?$)");
            if (!std::regex_match(preview_url, url_match, kHttpUrlRe))
                throw Problem(400, "invalid preview url");
            const std::string fetch_host = url_match[1].str();
            const int fetch_port = url_match[2].matched ? std::stoi(url_match[2].str()) : 80;
            const std::string fetch_path = url_match[3].matched ? url_match[3].str() : "/";
            httplib::Client upstream(fetch_host, fetch_port);
            apply_timeouts(upstream);
            auto fetched = upstream.Get(fetch_path);
            if (!fetched || fetched->status != 200)
                throw Problem(502, "preview fetch failed");
            image_bytes = fetched->body;
        }
        json items = json::array({camera::photo(image_bytes, gps)});

        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);

        auto save_reply = store.Post("/photos", headers, items.dump(), "application/json");
        if (!save_reply || save_reply->status >= 500) throw Problem(503, "storage service unavailable");
        if (save_reply->status >= 400) throw Problem(502, "storage rejected request");

        auto saved_items = json::parse(save_reply->body);
        if (!saved_items.is_array() || saved_items.empty())
            throw Problem(502, "storage returned invalid photo response");
        json saved_photo = saved_items.at(0);

        json rig_patch{{"capture_photo_id", saved_photo.at("id")}};
        auto rig_reply = store.Post("/camera/rig/" + session_id, headers, rig_patch.dump(), "application/json");
        if (!rig_reply || rig_reply->status >= 500) throw Problem(503, "storage service unavailable");
        if (rig_reply->status >= 400) throw Problem(502, "storage rejected request");

        res.status = 201;
        res.set_content(json{{"session_id", session_id}, {"photo", saved_photo}}.dump(), "application/json");
    });

    server.Get("/api/mods", [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/mods", res, "mods not found");
    });

    server.Post("/api/mods", [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        forward_json_post(owner, "/mods", req, res, "mod not found");
    });

    server.Get(R"(/api/mods/([A-Za-z0-9][A-Za-z0-9._-]{0,63})/package)",
               [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, "/mods/" + req.matches[1].str() + "/package",
                    res, "mod not found");
    });
}

} // namespace camera
