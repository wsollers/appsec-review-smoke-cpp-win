#pragma once

#include <httplib.h>
#include <functional>
#include <string>

namespace camera {

using SubjectResolver = std::function<std::string(const httplib::Request&)>;

void register_game_routes(httplib::Server& server, SubjectResolver require_subject);

} // namespace camera
