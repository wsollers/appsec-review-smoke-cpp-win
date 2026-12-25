#pragma once

#include <zlib.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef S_IFMT
#ifdef _S_IFMT
#define S_IFMT _S_IFMT
#else
#define S_IFMT 0170000
#endif
#endif

#ifndef S_IFREG
#ifdef _S_IFREG
#define S_IFREG _S_IFREG
#else
#define S_IFREG 0100000
#endif
#endif

using zip_int64_t = int64_t;
using zip_uint64_t = uint64_t;
using zip_uint32_t = uint32_t;
using zip_uint16_t = uint16_t;
using zip_uint8_t = uint8_t;

#define ZIP_RDONLY 16
#define ZIP_CHECKCONS 4

#define ZIP_STAT_NAME 0x0001u
#define ZIP_STAT_SIZE 0x0004u
#define ZIP_STAT_COMP_METHOD 0x0040u
#define ZIP_STAT_ENCRYPTION_METHOD 0x0080u

#define ZIP_CM_STORE 0
#define ZIP_CM_DEFLATE 8
#define ZIP_EM_NONE 0
#define ZIP_OPSYS_UNIX 3u

struct zip_error_t {
    int code = 0;
};

struct zip_stat_t {
    zip_uint64_t valid = 0;
    const char* name = nullptr;
    zip_uint64_t index = 0;
    zip_uint64_t size = 0;
    zip_uint64_t comp_size = 0;
    zip_uint16_t comp_method = 0;
    zip_uint16_t encryption_method = 0;
};

struct zip_source_t {
    const uint8_t* data = nullptr;
    size_t len = 0;
};

namespace studio_zip_detail {

struct EntryMeta {
    std::string name;
    uint16_t flags = 0;
    uint16_t comp_method = 0;
    uint16_t encryption_method = ZIP_EM_NONE;
    uint32_t crc = 0;
    uint64_t comp_size = 0;
    uint64_t uncomp_size = 0;
    uint8_t opsys = 0;
    uint32_t external_attr = 0;
    size_t data_offset = 0;
};

inline uint16_t rd16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace studio_zip_detail

struct zip_t {
    std::vector<uint8_t> raw;
    std::vector<studio_zip_detail::EntryMeta> entries;
};

struct zip_file_t {
    std::vector<uint8_t> expanded;
    size_t pos = 0;
    bool ok = false;
};

inline zip_source_t* zip_source_buffer_create(const void* data,
                                              zip_uint64_t len,
                                              int freep,
                                              zip_error_t* error) {
    (void)freep;
    (void)error;
    auto* src = new zip_source_t{};
    src->data = static_cast<const uint8_t*>(data);
    src->len = static_cast<size_t>(len);
    return src;
}

inline void zip_source_free(zip_source_t* src) {
    delete src;
}

inline zip_t* zip_open_from_source(zip_source_t* src, int flags, zip_error_t* error) {
    (void)flags;
    (void)error;
    if (src == nullptr || src->len < 22 || src->data == nullptr) {
        return nullptr;
    }

    const uint8_t* buf = src->data;
    const size_t len = src->len;

    size_t eocd_pos = len;
    const size_t min_pos = (len > 65557) ? (len - 65557) : 0;
    for (size_t p = len - 22;; --p) {
        if (buf[p] == 0x50u && buf[p + 1] == 0x4Bu && buf[p + 2] == 0x05u && buf[p + 3] == 0x06u) {
            const uint16_t comment_len = studio_zip_detail::rd16(buf + p + 20);
            if (p + 22 + comment_len == len) {
                eocd_pos = p;
                break;
            }
        }
        if (p == min_pos) break;
    }
    if (eocd_pos == len) {
        return nullptr;
    }

    const uint16_t total_entries = studio_zip_detail::rd16(buf + eocd_pos + 10);
    const uint32_t cd_size = studio_zip_detail::rd32(buf + eocd_pos + 12);
    const uint32_t cd_offset = studio_zip_detail::rd32(buf + eocd_pos + 16);
    if (static_cast<uint64_t>(cd_offset) + static_cast<uint64_t>(cd_size) > eocd_pos) {
        return nullptr;
    }

    auto* z = new zip_t{};
    z->raw.assign(buf, buf + len);
    z->entries.reserve(total_entries);

    size_t pos = cd_offset;
    const size_t cd_end = cd_offset + cd_size;
    for (uint16_t i = 0; i < total_entries; ++i) {
        if (pos + 46 > cd_end) {
            delete z;
            return nullptr;
        }
        if (buf[pos] != 0x50u || buf[pos + 1] != 0x4Bu ||
            buf[pos + 2] != 0x01u || buf[pos + 3] != 0x02u) {
            delete z;
            return nullptr;
        }
        const uint16_t ver_made = studio_zip_detail::rd16(buf + pos + 4);
        const uint16_t gp_flags = studio_zip_detail::rd16(buf + pos + 8);
        const uint16_t comp_method = studio_zip_detail::rd16(buf + pos + 10);
        const uint32_t crc = studio_zip_detail::rd32(buf + pos + 16);
        const uint32_t comp_sz = studio_zip_detail::rd32(buf + pos + 20);
        const uint32_t uncomp_sz = studio_zip_detail::rd32(buf + pos + 24);
        const uint16_t name_len = studio_zip_detail::rd16(buf + pos + 28);
        const uint16_t extra_len = studio_zip_detail::rd16(buf + pos + 30);
        const uint16_t comment_len = studio_zip_detail::rd16(buf + pos + 32);
        const uint32_t ext_attr = studio_zip_detail::rd32(buf + pos + 38);
        const uint32_t local_off = studio_zip_detail::rd32(buf + pos + 42);

        if (pos + 46 + name_len + extra_len + comment_len > cd_end) {
            delete z;
            return nullptr;
        }
        if (local_off + 30 > cd_offset) {
            delete z;
            return nullptr;
        }
        if (buf[local_off] != 0x50u || buf[local_off + 1] != 0x4Bu ||
            buf[local_off + 2] != 0x03u || buf[local_off + 3] != 0x04u) {
            delete z;
            return nullptr;
        }
        const uint16_t l_name_len = studio_zip_detail::rd16(buf + local_off + 26);
        const uint16_t l_extra_len = studio_zip_detail::rd16(buf + local_off + 28);
        const size_t data_off = static_cast<size_t>(local_off) + 30u + l_name_len + l_extra_len;
        if (data_off + comp_sz > cd_offset) {
            delete z;
            return nullptr;
        }

        studio_zip_detail::EntryMeta meta;
        meta.name.assign(reinterpret_cast<const char*>(buf + pos + 46), name_len);
        meta.flags = gp_flags;
        meta.comp_method = comp_method;
        meta.encryption_method = (gp_flags & 0x0001u) ? 1u : ZIP_EM_NONE;
        meta.crc = crc;
        meta.comp_size = comp_sz;
        meta.uncomp_size = uncomp_sz;
        meta.opsys = static_cast<uint8_t>((ver_made >> 8) & 0xFFu);
        meta.external_attr = ext_attr;
        meta.data_offset = data_off;
        z->entries.push_back(std::move(meta));

        pos += 46u + name_len + extra_len + comment_len;
    }

    if (pos != cd_end) {
        delete z;
        return nullptr;
    }

    delete src;  // ownership consumed on success, matching libzip zip_open_from_source
    return z;
}

inline void zip_discard(zip_t* archive) {
    delete archive;
}

inline zip_int64_t zip_get_num_entries(zip_t* archive, int flags) {
    (void)flags;
    if (archive == nullptr) return -1;
    return static_cast<zip_int64_t>(archive->entries.size());
}

inline int zip_stat_index(zip_t* archive, zip_uint64_t index, int flags, zip_stat_t* sb) {
    (void)flags;
    if (archive == nullptr || sb == nullptr || index >= archive->entries.size()) return -1;
    const auto& e = archive->entries[static_cast<size_t>(index)];
    sb->valid = ZIP_STAT_NAME | ZIP_STAT_SIZE | ZIP_STAT_COMP_METHOD | ZIP_STAT_ENCRYPTION_METHOD;
    sb->name = e.name.c_str();
    sb->index = index;
    sb->size = e.uncomp_size;
    sb->comp_size = e.comp_size;
    sb->comp_method = e.comp_method;
    sb->encryption_method = e.encryption_method;
    return 0;
}

inline int zip_file_get_external_attributes(zip_t* archive,
                                            zip_uint64_t index,
                                            int flags,
                                            zip_uint8_t* opsys,
                                            zip_uint32_t* attributes) {
    (void)flags;
    if (archive == nullptr || index >= archive->entries.size()) return -1;
    const auto& e = archive->entries[static_cast<size_t>(index)];
    if (opsys) *opsys = e.opsys;
    if (attributes) *attributes = e.external_attr;
    return 0;
}

inline zip_file_t* zip_fopen_index(zip_t* archive, zip_uint64_t index, int flags) {
    (void)flags;
    if (archive == nullptr || index >= archive->entries.size()) return nullptr;
    const auto& e = archive->entries[static_cast<size_t>(index)];
    const uint8_t* comp_ptr = archive->raw.data() + e.data_offset;

    auto* zf = new zip_file_t{};
    if (e.comp_method == ZIP_CM_STORE) {
        if (e.comp_size != e.uncomp_size) {
            delete zf;
            return nullptr;
        }
        zf->expanded.assign(comp_ptr, comp_ptr + static_cast<size_t>(e.comp_size));
    } else if (e.comp_method == ZIP_CM_DEFLATE) {
        zf->expanded.resize(static_cast<size_t>(e.uncomp_size));
        z_stream zs{};
        zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(comp_ptr));
        zs.avail_in = static_cast<uInt>(e.comp_size);
        zs.next_out = reinterpret_cast<Bytef*>(zf->expanded.data());
        zs.avail_out = static_cast<uInt>(zf->expanded.size());
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            delete zf;
            return nullptr;
        }
        const int rc = inflate(&zs, Z_FINISH);
        const size_t produced = static_cast<size_t>(zs.total_out);
        inflateEnd(&zs);
        if (rc != Z_STREAM_END || produced != zf->expanded.size()) {
            delete zf;
            return nullptr;
        }
    } else {
        delete zf;
        return nullptr;
    }

    const uLong calc_crc = crc32(
        0L,
        reinterpret_cast<const Bytef*>(zf->expanded.data()),
        static_cast<uInt>(zf->expanded.size()));
    if (static_cast<uint32_t>(calc_crc) != e.crc) {
        delete zf;
        return nullptr;
    }

    zf->ok = true;
    return zf;
}

inline zip_int64_t zip_fread(zip_file_t* file, void* buf, zip_uint64_t nbytes) {
    if (file == nullptr || !file->ok || buf == nullptr) return -1;
    if (file->pos >= file->expanded.size()) return 0;
    const size_t avail = file->expanded.size() - file->pos;
    const size_t to_copy = std::min<size_t>(avail, static_cast<size_t>(nbytes));
    std::memcpy(buf, file->expanded.data() + file->pos, to_copy);
    file->pos += to_copy;
    return static_cast<zip_int64_t>(to_copy);
}

inline int zip_fclose(zip_file_t* file) {
    if (file == nullptr) return -1;
    const bool ok = file->ok;
    delete file;
    return ok ? 0 : -1;
}
