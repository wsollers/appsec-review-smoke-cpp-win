#include "media.hpp"
#include <cmath>
#include <memory>
#include <openssl/evp.h>
#include <regex>
#include <turbojpeg.h>
#include <vector>

namespace camera {
namespace {
double coordinate(const std::string& s, double limit) {
    static const std::regex decimal(R"(^-?[0-9]{1,3}(\.[0-9]{1,8})?$)");
    if (!std::regex_match(s, decimal)) throw Problem(400, "invalid coordinate");
    const double n = std::stod(s);
    if (std::abs(n) > limit) throw Problem(400, "coordinate out of range");
    return n;
}

std::string base64(const unsigned char* bytes, size_t size) {
    std::string out(4 * ((size + 2) / 3) + 1, '\0');
    int length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), bytes, size);
    out.resize(length);
    return out;
}
}

json coordinates(const std::string& latitude, const std::string& longitude) {
    if (latitude.empty() && longitude.empty()) return nullptr;
    return {coordinate(latitude, 90), coordinate(longitude, 180)};
}

json photo(const std::string& bytes, const json& gps) {
    if (bytes.size() > photo_limit) throw Problem(413, "JPEG byte limit");
    auto input = reinterpret_cast<const unsigned char*>(bytes.data());
    std::unique_ptr<void, decltype(&tjDestroy)> decoder(tjInitDecompress(), tjDestroy);
    if (!decoder) throw std::runtime_error("decoder unavailable");
    int w, h, subsampling, colorspace;
    if (tjDecompressHeader3(decoder.get(), input, bytes.size(), &w, &h, &subsampling, &colorspace))
        throw Problem(422, "invalid JPEG header");
    if (w < 1 || h < 1 || w > side_limit || h > side_limit || w > pixel_limit / h)
        throw Problem(413, "JPEG dimension limit");
    std::vector<unsigned char> rgb(static_cast<size_t>(w) * h * 3);
    if (tjDecompress2(decoder.get(), input, bytes.size(), rgb.data(), w, 0, h, TJPF_RGB,
                      TJFLAG_STOPONWARNING | TJFLAG_LIMITSCANS))
        throw Problem(422, "undecodable JPEG");
    std::unique_ptr<void, decltype(&tjDestroy)> encoder(tjInitCompress(), tjDestroy);
    if (!encoder) throw std::runtime_error("encoder unavailable");
    unsigned char* data = nullptr;
    unsigned long size = 0;
    const int rc = tjCompress2(encoder.get(), rgb.data(), w, 0, h, TJPF_RGB, &data, &size,
                               TJSAMP_420, 80, 0);
    std::unique_ptr<unsigned char, decltype(&tjFree)> output(data, tjFree);
    if (rc) throw std::runtime_error("JPEG encode failed");
    if (size > 2 * MiB) throw Problem(413, "download byte limit");
    return {{"gps", gps}, {"original", base64(input, bytes.size())}, {"download", base64(data, size)}};
}
}
