#pragma once

#include "game_services.hpp"
#include "media.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace camera {

constexpr size_t kMaxSaveWireBytes = 262144;
constexpr size_t kMaxSaveStateBytes = 65536;
constexpr int kMaxSaveMetaBytes = 512;

struct ParsedSaveSlot {
    uint32_t build_number;
    uint32_t state_bytes;
    std::string summary_hex;
    std::string checksum_sha256;
};

struct MinidumpSummary {
    uint32_t version;
    uint32_t stream_count;
    uint32_t flags;
};

ParsedSaveSlot parse_save_container(const std::string& raw);

MinidumpSummary inspect_minidump_header(const std::vector<uint8_t>& dump);

json scrub_crash_environment(const json& env);

void register_save_crash_routes(httplib::Server& server, SubjectResolver require_subject);

} // namespace camera
