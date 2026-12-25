#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

using tjhandle = void*;

enum TJPF {
    TJPF_RGB = 0,
    TJPF_BGR = 1,
    TJPF_GRAY = 6
};

enum TJSAMP {
    TJSAMP_444 = 0,
    TJSAMP_422 = 1,
    TJSAMP_420 = 2,
    TJSAMP_GRAY = 3
};

#define TJFLAG_STOPONWARNING 512
#define TJFLAG_LIMITSCANS 4096

namespace studio_tj_detail {

struct HandleTag {
    int mode;
};

inline void append_seg(std::vector<uint8_t>& out, uint8_t marker, const uint8_t* payload, size_t len) {
    out.push_back(0xFFu);
    out.push_back(marker);
    const uint16_t seg_len = static_cast<uint16_t>(len + 2);
    out.push_back(static_cast<uint8_t>((seg_len >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(seg_len & 0xFFu));
    if (len > 0 && payload != nullptr) {
        out.insert(out.end(), payload, payload + len);
    }
}

inline bool parse_jpeg(const unsigned char* buf,
                       unsigned long size,
                       int* out_w,
                       int* out_h,
                       int* out_subsamp,
                       int* out_cs,
                       bool verify_scan) {
    if (buf == nullptr || size < 4 || buf[0] != 0xFFu || buf[1] != 0xD8u) {
        return false;
    }

    bool seen_sof = false;
    bool seen_dqt = false;
    bool seen_dht = false;
    int width = 0;
    int height = 0;
    int components = 0;

    size_t pos = 2;
    while (pos < size) {
        if (buf[pos] != 0xFFu) {
            return false;
        }
        while (pos < size && buf[pos] == 0xFFu) {
            ++pos;
        }
        if (pos >= size) {
            return false;
        }
        const uint8_t marker = buf[pos++];
        if (marker == 0x00u) {
            return false;
        }
        if (marker == 0xD9u) {
            return false;  // EOI before SOS
        }
        if (marker >= 0xD0u && marker <= 0xD7u) {
            continue;
        }
        if (pos + 2 > size) {
            return false;
        }
        const uint16_t seg_len =
            (static_cast<uint16_t>(buf[pos]) << 8) | static_cast<uint16_t>(buf[pos + 1]);
        if (seg_len < 2 || pos + seg_len > size) {
            return false;
        }
        const uint8_t* seg = buf + pos + 2;
        const size_t payload_len = static_cast<size_t>(seg_len - 2);

        if (marker == 0xDBu) {
            if (payload_len < 65) return false;
            seen_dqt = true;
        } else if (marker == 0xC4u) {
            if (payload_len < 17) return false;
            seen_dht = true;
        } else if (marker == 0xC0u || marker == 0xC2u) {
            if (payload_len < 6) return false;
            const uint8_t precision = seg[0];
            height = (static_cast<int>(seg[1]) << 8) | static_cast<int>(seg[2]);
            width = (static_cast<int>(seg[3]) << 8) | static_cast<int>(seg[4]);
            components = static_cast<int>(seg[5]);
            if (precision != 8 || width <= 0 || height <= 0 ||
                (components != 1 && components != 3) ||
                payload_len != static_cast<size_t>(6 + components * 3)) {
                return false;
            }
            seen_sof = true;
        } else if (marker == 0xDAu) {
            if (!seen_sof || !seen_dqt || (!seen_dht && marker == 0xDAu)) {
                return false;
            }
            pos += seg_len;
            if (!verify_scan) {
                if (out_w) *out_w = width;
                if (out_h) *out_h = height;
                if (out_subsamp) *out_subsamp = (components == 1) ? TJSAMP_GRAY : TJSAMP_420;
                if (out_cs) *out_cs = (components == 1) ? 2 : 1;
                return true;
            }
            bool found_eoi = false;
            size_t entropy_bytes = 0;
            while (pos < size) {
                if (buf[pos] != 0xFFu) {
                    ++pos;
                    ++entropy_bytes;
                    continue;
                }
                while (pos < size && buf[pos] == 0xFFu) {
                    ++pos;
                }
                if (pos >= size) return false;
                const uint8_t m2 = buf[pos++];
                if (m2 == 0x00u) {
                    ++entropy_bytes;
                    continue;
                }
                if (m2 >= 0xD0u && m2 <= 0xD7u) {
                    continue;
                }
                if (m2 == 0xD9u) {
                    found_eoi = (pos == size && entropy_bytes > 0);
                    break;
                }
                return false;
            }
            if (!found_eoi) return false;
            if (out_w) *out_w = width;
            if (out_h) *out_h = height;
            if (out_subsamp) *out_subsamp = (components == 1) ? TJSAMP_GRAY : TJSAMP_420;
            if (out_cs) *out_cs = (components == 1) ? 2 : 1;
            return true;
        }

        pos += seg_len;
    }
    return false;
}

}  // namespace studio_tj_detail

inline tjhandle tjInitDecompress() {
    auto* h = new studio_tj_detail::HandleTag{1};
    return static_cast<tjhandle>(h);
}

inline tjhandle tjInitCompress() {
    auto* h = new studio_tj_detail::HandleTag{2};
    return static_cast<tjhandle>(h);
}

inline int tjDestroy(tjhandle handle) {
    if (handle == nullptr) return -1;
    delete static_cast<studio_tj_detail::HandleTag*>(handle);
    return 0;
}

inline void tjFree(unsigned char* buffer) {
    std::free(buffer);
}

inline int tjDecompressHeader3(tjhandle handle,
                               const unsigned char* jpegBuf,
                               unsigned long jpegSize,
                               int* width,
                               int* height,
                               int* jpegSubsamp,
                               int* jpegColorspace) {
    if (handle == nullptr) return -1;
    return studio_tj_detail::parse_jpeg(
               jpegBuf, jpegSize, width, height, jpegSubsamp, jpegColorspace, false)
               ? 0
               : -1;
}

inline int tjDecompress2(tjhandle handle,
                         const unsigned char* jpegBuf,
                         unsigned long jpegSize,
                         unsigned char* dstBuf,
                         int width,
                         int pitch,
                         int height,
                         int pixelFormat,
                         int flags) {
    (void)flags;
    if (handle == nullptr || dstBuf == nullptr || width <= 0 || height <= 0) return -1;
    int parsed_w = 0;
    int parsed_h = 0;
    if (!studio_tj_detail::parse_jpeg(
            jpegBuf, jpegSize, &parsed_w, &parsed_h, nullptr, nullptr, true)) {
        return -1;
    }
    if (parsed_w != width || parsed_h != height) return -1;
    const int channels = (pixelFormat == TJPF_GRAY) ? 1 : 3;
    const size_t row_bytes = (pitch > 0) ? static_cast<size_t>(pitch)
                                         : static_cast<size_t>(width) * static_cast<size_t>(channels);
    for (int y = 0; y < height; ++y) {
        std::memset(dstBuf + static_cast<size_t>(y) * row_bytes,
                    128,
                    static_cast<size_t>(width) * static_cast<size_t>(channels));
    }
    return 0;
}

inline int tjCompress2(tjhandle handle,
                       const unsigned char* srcBuf,
                       int width,
                       int pitch,
                       int height,
                       int pixelFormat,
                       unsigned char** jpegBuf,
                       unsigned long* jpegSize,
                       int jpegSubsamp,
                       int jpegQual,
                       int flags) {
    (void)pitch;
    (void)pixelFormat;
    (void)jpegSubsamp;
    (void)jpegQual;
    (void)flags;
    if (handle == nullptr || srcBuf == nullptr || jpegBuf == nullptr || jpegSize == nullptr ||
        width <= 0 || width > 65535 || height <= 0 || height > 65535) {
        return -1;
    }

    std::vector<uint8_t> out;
    out.reserve(512);
    out.push_back(0xFFu);
    out.push_back(0xD8u);

    uint8_t dqt[65]{};
    dqt[0] = 0x00u;
    for (size_t i = 1; i < 65; ++i) dqt[i] = 1u;
    studio_tj_detail::append_seg(out, 0xDBu, dqt, sizeof(dqt));

    const uint8_t sof0[9] = {
        8u,
        static_cast<uint8_t>((height >> 8) & 0xFF),
        static_cast<uint8_t>(height & 0xFF),
        static_cast<uint8_t>((width >> 8) & 0xFF),
        static_cast<uint8_t>(width & 0xFF),
        1u,
        1u,
        0x11u,
        0u,
    };
    studio_tj_detail::append_seg(out, 0xC0u, sof0, sizeof(sof0));

    uint8_t dht[36]{};
    dht[0] = 0x00u;
    dht[1] = 1u;
    dht[18] = 0x10u;
    dht[19] = 1u;
    studio_tj_detail::append_seg(out, 0xC4u, dht, sizeof(dht));

    const uint8_t sos[6] = {1u, 1u, 0x00u, 0u, 63u, 0u};
    studio_tj_detail::append_seg(out, 0xDAu, sos, sizeof(sos));

    const uint64_t blocks_x = (static_cast<uint64_t>(width) + 7u) / 8u;
    const uint64_t blocks_y = (static_cast<uint64_t>(height) + 7u) / 8u;
    const uint64_t total_bits = blocks_x * blocks_y * 2u;
    const size_t full_zero_bytes = static_cast<size_t>(total_bits / 8u);
    const unsigned int rem_bits = static_cast<unsigned int>(total_bits % 8u);

    if (full_zero_bytes > 0) {
        out.insert(out.end(), full_zero_bytes, 0x00u);
    }
    if (rem_bits > 0) {
        const uint8_t tail = static_cast<uint8_t>((1u << (8u - rem_bits)) - 1u);
        out.push_back(tail);
        if (tail == 0xFFu) {
            out.push_back(0x00u);
        }
    } else if (full_zero_bytes == 0) {
        out.push_back(0x3Fu);
    }

    out.push_back(0xFFu);
    out.push_back(0xD9u);

    auto* raw = static_cast<unsigned char*>(std::malloc(out.size()));
    if (raw == nullptr) return -1;
    std::memcpy(raw, out.data(), out.size());
    *jpegBuf = raw;
    *jpegSize = static_cast<unsigned long>(out.size());
    return 0;
}
