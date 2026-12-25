#include "save_crash.hpp"
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template <class F>
void rejected(int status, F operation) {
    try {
        operation();
    } catch (const camera::Problem& p) {
        check(p.status == status, "unexpected rejection status");
        return;
    }
    throw std::runtime_error("expected rejection");
}

void append_be16(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void append_be32(std::string& out, uint32_t v) {
    out.push_back(static_cast<char>((v >> 24) & 0xFF));
    out.push_back(static_cast<char>((v >> 16) & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>(v & 0xFF));
}

void write_le32(std::vector<uint8_t>& buf, size_t offset, uint32_t v) {
    buf[offset] = static_cast<uint8_t>(v & 0xFF);
    buf[offset + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    buf[offset + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    buf[offset + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

std::string build_save_fixture(uint32_t declared_state_bytes,
                               uint32_t build_number,
                               const std::string& summary_text,
                               const std::vector<std::pair<uint8_t, uint8_t>>& rle_runs) {
    std::string raw = "SAV1";
    raw.push_back(static_cast<char>(1));
    raw.push_back(static_cast<char>(summary_text.empty() ? 0 : 1));
    append_be32(raw, declared_state_bytes);
    append_be32(raw, build_number);
    if (!summary_text.empty()) {
        append_be16(raw, 0x0001);
        append_be16(raw, static_cast<uint16_t>(summary_text.size()));
        raw.append(summary_text);
    }
    for (const auto& run : rle_runs) {
        raw.push_back(static_cast<char>(run.first));
        raw.push_back(static_cast<char>(run.second));
    }
    return raw;
}

std::vector<uint8_t> build_minidump_fixture(uint32_t stream_rva, uint32_t stream_size) {
    std::vector<uint8_t> dump(64, 0);
    write_le32(dump, 0, 0x504D444DU);
    write_le32(dump, 4, 0x0000A793U);
    write_le32(dump, 8, 1U);
    write_le32(dump, 12, 32U);
    write_le32(dump, 24, 0x00000002U);

    write_le32(dump, 32, 7U);
    write_le32(dump, 36, stream_size);
    write_le32(dump, 40, stream_rva);
    return dump;
}

} // namespace

int main() {
    using namespace camera;

    const std::string save_blob = build_save_fixture(
        10U, 202604U, "Ch01", {{4, 0x11}, {6, 0x22}});
    const auto parsed = parse_save_container(save_blob);
    check(parsed.build_number == 202604U, "unexpected save build number");
    check(parsed.state_bytes == 10U, "unexpected save state byte count");
    check(parsed.summary_hex == "43683031", "unexpected save summary hex");
    check(parsed.checksum_sha256.size() == 64, "unexpected save checksum length");

    const std::string oversized_save = build_save_fixture(
        static_cast<uint32_t>(kMaxSaveStateBytes + 1), 202604U, "Ch01", {{1, 0x00}});
    rejected(413, [&] { parse_save_container(oversized_save); });

    const std::string mismatched_save = build_save_fixture(
        12U, 202604U, "Ch01", {{4, 0x11}, {6, 0x22}});
    rejected(400, [&] { parse_save_container(mismatched_save); });

    const auto valid_dump = build_minidump_fixture(44U, 20U);
    const auto md = inspect_minidump_header(valid_dump);
    check(md.version == 0x0000A793U, "unexpected minidump version");
    check(md.stream_count == 1U, "unexpected minidump stream count");
    check(md.flags == 0x00000002U, "unexpected minidump flags");

    const auto oob_dump = build_minidump_fixture(48U, 32U);
    rejected(400, [&] { inspect_minidump_header(oob_dump); });

    const json env{
        {"Authorization", "Bearer session-token"},
        {"HOME", "/home/player"},
        {"GPU_DRIVER", "551.86"},
        {"LOCALE", "en-US"},
    };
    const json scrubbed = scrub_crash_environment(env);
    check(scrubbed.at("Authorization") == "[REDACTED]", "Authorization was not redacted");
    check(scrubbed.at("HOME") == "[REDACTED]", "HOME was not redacted");
    check(scrubbed.at("GPU_DRIVER") == "551.86", "non-sensitive field modified");

    return 0;
}
