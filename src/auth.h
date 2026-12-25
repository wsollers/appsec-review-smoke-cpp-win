// Admin token verification, bearer session tickets, and channel MAC checks.
#pragma once

#include <cstddef>

bool verify_admin_digest(const char *supplied_hex, const char *action);
bool mint_session_ticket(char *ticket_out, size_t out_cap);
bool check_session_ticket(const char *ticket);
bool verify_channel_mac(const char *channel_id, const char *supplied_hex);
