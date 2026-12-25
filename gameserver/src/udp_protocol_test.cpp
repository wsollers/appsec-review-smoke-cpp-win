#ifdef NDEBUG
#undef NDEBUG
#endif
#include "udp_protocol.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

int main() {
    using nlohmann::json;
    using namespace studio_udp;

    const json join = {
        {"session_id", "sess-alice-dev01"},
        {"subject", "alice"},
        {"display_name", "AliceScout"},
        {"build", "0.14.2-dev"},
    };
    const auto packed = pack_datagram(kOpClientJoin, 42u, join);
    assert(packed.size() > kHeaderSize);
    assert(packed[0] == 'G' && packed[1] == 'S');

    DatagramFrame decoded;
    assert(unpack_datagram(packed.data(), packed.size(), decoded));
    assert(decoded.version == kProtocolVersion);
    assert(decoded.opcode == kOpClientJoin);
    assert(decoded.sequence == 42u);
    assert(decoded.payload["session_id"] == "sess-alice-dev01");
    assert(decoded.payload["subject"] == "alice");

    const std::vector<uint8_t> empty_diag = {'G', 'S', kProtocolVersion, kOpDiagConsole, 0, 0, 0, 7};
    DatagramFrame diag_frame;
    assert(unpack_datagram(empty_diag.data(), empty_diag.size(), diag_frame));
    assert(diag_frame.opcode == kOpDiagConsole);
    assert(diag_frame.sequence == 7u);
    assert(diag_frame.payload.is_object());

    const std::vector<uint8_t> bad_magic = {'X', 'Y', kProtocolVersion, kOpClientJoin, 0, 0, 0, 1};
    assert(!unpack_datagram(bad_magic.data(), bad_magic.size(), diag_frame));

    const auto abc_digest = sha256("abc");
    assert(hex_encode(abc_digest.data(), abc_digest.size()) ==
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    const auto rfc4231_tc2 = hmac_sha256("Jefe", "what do ya want for nothing?");
    assert(hex_encode(rfc4231_tc2.data(), rfc4231_tc2.size()) ==
           "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");

    const std::string long_key(131, static_cast<char>(0xaa));
    const auto rfc4231_tc6 =
        hmac_sha256(long_key, "Test Using Larger Than Block-Size Key - Hash Key First");
    assert(hex_encode(rfc4231_tc6.data(), rfc4231_tc6.size()) ==
           "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");

    const std::string ticket_key = "studio-udp-session-ticket-key-2026";
    const std::string canonical =
        "v=1|sub=alice|role=player|region=us-west|playlist=ranked_capture|exp=1893456000";
    const std::string payload_b64u = base64url_encode(canonical);
    const auto mac = hmac_sha256(ticket_key, payload_b64u);
    const std::string token = payload_b64u + "." + hex_encode(mac.data(), mac.size());

    SessionTicketClaims claims;
    assert(verify_session_ticket(token, ticket_key, 1796400000, claims));
    assert(claims.subject == "alice");
    assert(claims.role == "player");
    assert(claims.region == "us-west");
    assert(claims.playlist == "ranked_capture");
    assert(claims.expires_at == 1893456000);

    std::string tampered = token;
    tampered.back() = (tampered.back() == 'a') ? 'b' : 'a';
    SessionTicketClaims rejected_claims;
    assert(!verify_session_ticket(tampered, ticket_key, 1796400000, rejected_claims));
    assert(!verify_session_ticket(token, ticket_key, 1893456001, rejected_claims));

    const auto ticket_pkt = pack_datagram(kOpTicketJoin, 99u, {{"ticket_token", token}});
    DatagramFrame ticket_frame;
    assert(unpack_datagram(ticket_pkt.data(), ticket_pkt.size(), ticket_frame));
    assert(ticket_frame.opcode == kOpTicketJoin);
    assert(ticket_frame.sequence == 99u);
    assert(ticket_frame.payload["ticket_token"] == token);

    return 0;
}
