#include "media.hpp"
#include <iostream>
#include <openssl/evp.h>
#include <turbojpeg.h>
#include <vector>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejected(int status, F operation) {
    try { operation(); }
    catch (const camera::Problem& p) {
        check(p.status == status, "unexpected rejection status");
        return;
    }
    throw std::runtime_error("expected rejection");
}
std::string jpeg(int w, int h) {
    std::vector<unsigned char> pixels(w * h, 120);
    auto encoder = tjInitCompress();
    unsigned char* output = nullptr;
    unsigned long length = 0;
    check(!tjCompress2(encoder, pixels.data(), w, 0, h, TJPF_GRAY, &output, &length,
                       TJSAMP_GRAY, 80, 0), "fixture compression failed");
    std::string bytes(reinterpret_cast<char*>(output), length);
    tjFree(output);
    tjDestroy(encoder);
    return bytes;
}
}

int main() {
    using namespace camera;
    check(coordinates("", "").is_null(), "unexpected catalog location");
    check(coordinates("0", "-180") == json::array({0, -180}), "lost boundary coordinate");
    rejected(400, [] { coordinates("91", "1"); });
    rejected(400, [] { coordinates("1", ""); });
    rejected(422, [] { photo("not an image", nullptr); });
    rejected(413, [] { photo(std::string(photo_limit + 1, ' '), nullptr); });
    rejected(413, [] { photo(jpeg(4097, 1), nullptr); });
    rejected(413, [] { photo(jpeg(2001, 2000), nullptr); });
    std::string bytes = jpeg(32, 24);
    bytes.insert(2, "\xff\xfe\x00\x0e" "CameraMarker", 16);
    const auto item = photo(bytes, coordinates("0", "7"));
    check(item.at("gps") == json::array({0, 7}), "wrong metadata");
    auto encoded = item.at("download").get<std::string>();
    std::string decoded(encoded.size(), '\0');
    int n = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(decoded.data()),
                            reinterpret_cast<const unsigned char*>(encoded.data()), encoded.size());
    check(n > 0 && decoded.find("CameraMarker") == std::string::npos, "camera comment survived");
    check(photo(bytes, nullptr).at("gps").is_null(), "invented location");
}
