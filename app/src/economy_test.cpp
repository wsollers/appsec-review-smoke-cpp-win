#include "economy.hpp"
#include <openssl/evp.h>
#include <stdexcept>
#include <string>

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template <class F>
void rejected(int status, F operation) {
    try {
        operation();
    } catch (const camera::Problem& p) {
        check(p.status == status, "unexpected rejection status");
        return;
    }
    throw std::runtime_error("expected rejection");
}

std::string b64_encode(const std::string& raw) {
    std::string out(4 * ((raw.size() + 2) / 3) + 1, '\0');
    int len = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                              reinterpret_cast<const unsigned char*>(raw.data()),
                              static_cast<int>(raw.size()));
    out.resize(static_cast<size_t>(len));
    return out;
}

} // namespace

int main() {
    using namespace camera;

    const auto starter = compute_checkout_order("starter_pack", 3);
    check(starter.sku_id == "starter_pack", "unexpected sku");
    check(starter.quantity == 3, "unexpected quantity");
    check(starter.unit_price == 500, "unexpected unit price");
    check(starter.total_cost == 1500U, "unexpected total cost");

    const auto glacial = compute_checkout_order("glacial_rig", 2);
    check(glacial.unit_price == 1200 && glacial.total_cost == 2400U, "unexpected rig order total");

    rejected(404, [] { compute_checkout_order("missing_sku", 1); });
    rejected(400, [] { compute_checkout_order("starter_pack", 0); });
    rejected(400, [] { compute_checkout_order("starter_pack", -2); });
    rejected(400, [] { compute_checkout_order("starter_pack", 5000001); });

    const std::string key = "unit-test-store-hmac-secret";
    const json receipt_json{
        {"receipt_id", "rcpt_2026_1001"},
        {"sub", "alice"},
        {"sku_id", "founder_pack"},
        {"quantity", 1},
        {"exp", 1900000000},
    };
    const std::string receipt_b64 = b64_encode(receipt_json.dump());
    const std::string valid_sig = compute_hmac_sha256_hex(key, receipt_b64);
    check(valid_sig.size() == 64, "unexpected hmac hex length");

    const auto verified = verify_store_receipt(receipt_b64, valid_sig, "alice", key, 1800000000);
    check(verified.receipt_id == "rcpt_2026_1001", "wrong receipt id");
    check(verified.subject == "alice", "wrong receipt owner");
    check(verified.sku_id == "founder_pack", "wrong receipt sku");
    check(verified.quantity == 1, "wrong receipt quantity");
    check(verified.expires_at == 1900000000, "wrong receipt expiration");

    std::string altered_sig = valid_sig;
    altered_sig[0] = (altered_sig[0] == 'a') ? 'b' : 'a';
    rejected(403, [&] { verify_store_receipt(receipt_b64, altered_sig, "alice", key, 1800000000); });
    rejected(400, [&] { verify_store_receipt(receipt_b64, "xyz", "alice", key, 1800000000); });
    rejected(403, [&] { verify_store_receipt(receipt_b64, valid_sig, "bob", key, 1800000000); });
    rejected(400, [&] { verify_store_receipt(receipt_b64, valid_sig, "alice", key, 1900000000); });

    return 0;
}
