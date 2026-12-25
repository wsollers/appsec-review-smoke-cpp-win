#include "media.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <regex>
#include <set>
#include <sys/stat.h>
#include <zip.h>

namespace camera {
json collection(const std::string& bytes, const json& gps) {
    if (bytes.size() > archive_limit) throw Problem(413, "ZIP byte limit");
    zip_source_t* source = zip_source_buffer_create(bytes.data(), bytes.size(), 0, nullptr);
    if (!source) throw std::runtime_error("archive source unavailable");
    std::unique_ptr<zip_t, decltype(&zip_discard)> archive(
        zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, nullptr), zip_discard);
    if (!archive) {
        zip_source_free(source);
        throw Problem(422, "invalid ZIP");
    }
    const auto count = zip_get_num_entries(archive.get(), 0);
    if (count < 1) throw Problem(422, "empty or invalid ZIP");
    if (count > 4) throw Problem(413, "ZIP entry limit");
    json items = json::array();
    size_t remaining = 2 * MiB;
    std::set<std::string> seen;
    static const std::regex filename(R"([A-Za-z0-9][A-Za-z0-9_-]{0,59}\.jpe?g)");
    for (zip_int64_t i = 0; i < count; ++i) {
        zip_stat_t stat{};
        zip_uint8_t os;
        zip_uint32_t attr;
        constexpr auto fields = ZIP_STAT_NAME | ZIP_STAT_SIZE | ZIP_STAT_ENCRYPTION_METHOD | ZIP_STAT_COMP_METHOD;
        if (zip_stat_index(archive.get(), i, 0, &stat) || (stat.valid & fields) != fields ||
            zip_file_get_external_attributes(archive.get(), i, 0, &os, &attr))
            throw Problem(422, "missing ZIP entry metadata");
        const auto mode = (attr >> 16) & S_IFMT;
        if (stat.encryption_method != ZIP_EM_NONE ||
            (stat.comp_method != ZIP_CM_STORE && stat.comp_method != ZIP_CM_DEFLATE) ||
            (os == ZIP_OPSYS_UNIX && mode && mode != S_IFREG) || (attr & 0x10) ||
            std::char_traits<char>::length(stat.name) > 65 || !std::regex_match(stat.name, filename) ||
            !seen.insert(stat.name).second)
            throw Problem(422, "unsupported ZIP entry");
        const size_t limit = std::min(remaining, photo_limit);
        if (stat.size > limit) throw Problem(413, "expanded ZIP byte limit");
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> input(zip_fopen_index(archive.get(), i, 0), zip_fclose);
        if (!input) throw Problem(422, "unreadable ZIP member");
        std::string member;
        member.reserve(stat.size);
        std::array<char, 16384> block;
        for (;;) {
            const auto n = zip_fread(input.get(), block.data(), block.size());
            if (n < 0) throw Problem(422, "invalid ZIP member");
            if (!n) break;
            if (static_cast<size_t>(n) > limit - member.size()) throw Problem(413, "expanded ZIP byte limit");
            member.append(block.data(), n);
        }
        if (zip_fclose(input.release()) || member.size() != stat.size) throw Problem(422, "incomplete ZIP member");
        remaining -= member.size();
        items.push_back(photo(member, gps)); // Only bytes travel on; the name is not a storage path.
    }
    return items;
}
}
