#pragma once
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

namespace camera {
using json = nlohmann::json;
constexpr size_t MiB = 1024 * 1024;
constexpr size_t photo_limit = MiB;
constexpr size_t archive_limit = 3 * MiB;
constexpr int side_limit = 4096;
constexpr int pixel_limit = 4000000;

struct Problem : std::runtime_error {
    int status;
    Problem(int s, const char* message) : std::runtime_error(message), status(s) {}
};
json coordinates(const std::string& latitude, const std::string& longitude);
json photo(const std::string& bytes, const json& gps);
json collection(const std::string& bytes, const json& gps);
}
