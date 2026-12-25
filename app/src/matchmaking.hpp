#pragma once

#include "game_services.hpp"
#include <cstdint>
#include <string>

namespace camera {

std::string mint_session_ticket(const std::string& owner,
                                const std::string& region,
                                const std::string& playlist,
                                int64_t expires_at,
                                const std::string& hmac_key);

bool verify_partner_webhook(const std::string& timestamp_header,
                            const std::string& raw_body,
                            const std::string& signature_header,
                            const std::string& secret,
                            int64_t now_epoch);

void register_matchmaking_routes(httplib::Server& server, SubjectResolver require_subject);

} // namespace camera
