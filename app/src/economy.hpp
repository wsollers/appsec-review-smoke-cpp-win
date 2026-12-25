#pragma once

#include "game_services.hpp"
#include "media.hpp"
#include <cstdint>
#include <string>

namespace camera {

struct CheckoutOrder {
    std::string sku_id;
    int64_t quantity;
    int32_t unit_price;
    uint32_t total_cost;
};

struct VerifiedStoreReceipt {
    std::string receipt_id;
    std::string subject;
    std::string sku_id;
    int32_t quantity;
    int64_t expires_at;
};

CheckoutOrder compute_checkout_order(const std::string& sku_id, int64_t quantity);

std::string compute_hmac_sha256_hex(const std::string& key, const std::string& message);

VerifiedStoreReceipt verify_store_receipt(const std::string& receipt_b64,
                                          const std::string& signature_hex,
                                          const std::string& expected_owner,
                                          const std::string& hmac_key,
                                          int64_t now_epoch);

void register_economy_routes(httplib::Server& server, SubjectResolver require_subject);

} // namespace camera
