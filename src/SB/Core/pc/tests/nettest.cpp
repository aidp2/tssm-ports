// tssm_nettest: the co-op network code on its own (docs/MULTIPLAYER.md, 4.7).
//
// No game code, no window, no GPU. What it checks:
//   1. crypto known-answer tests: SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 4231),
//      PBKDF2-HMAC-SHA256, HKDF (RFC 5869);
//   2. the wire format: the numeric-only address parser, the name rules, the
//      exact HELLO size and its zero padding, every PLAYER_STATE rule, every
//      SNAPSHOT and SNAP_ACK rule (M2) and their directions, the payload
//      framing, and the later-milestone message types refused;
//   3. the reliable layer kept for later milestones (in memory, with loss);
//   4. a host and a guest over real UDP on 127.0.0.1 with 10% loss each way:
//      the handshake, PLAYER_STATE both ways, newest wins, keepalives;
//   5. hostile cases: wrong password then blocked (and the right password
//      still works), a third player, wrong build / files / version, a forged
//      cookie, short HELLOs, replayed / tampered / wrong-address packets, HELLO
//      floods, amplification, a fake host, protocol violations from an
//      authenticated peer, kick, timeout;
//   6. a fixed-seed mutation fuzz loop over every parser and over a live host
//      and guest (tests/netfuzzcore.h);
//   7. local co-op: the control pipe's lines, the one-time password, Player
//      2's environment block and folder, and a host on 127.0.0.1 at a port the
//      system picks, with the wrong password and Bring back;
//   8. the home network: DISCOVER and OFFER, the responder's sources, rate
//      limits and silence, the finder's nonces, list and expiry, the interface
//      filter over recorded adapter lists, the last-host probe, and a
//      responder and a finder over 127.0.0.1.
//
// Sockets bind to 127.0.0.1 only, so nothing is reachable from the network and
// the firewall is not involved.
//
// Run: tssm_nettest [--fuzz N] [--seed S] [--seeds DIR]. --seeds writes the
// valid seed messages as a libFuzzer corpus for tssm_netfuzz and exits.
// tssm_nettest --wrong-proofs ADDR BUILD FILES N: a client with a wrong
// password against a local co-op host (tools/coop_test.py).

#include "iCoopLocalCore.h"
#include "iCoopTalkAnswers.h"
#include "iNetCrypto.h"
#include "iNetDisc.h"
#include "iNetProto.h"
#include "iNetSession.h"
#include "iNetSock.h"
#include "iNetWire.h"
#include "netfuzzcore.h"

#include "coop_id.h" // generated at build time by tools/coop_id.cmake

#include <chrono>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace iNet;
using iLocal::code_valid;
using iLocal::format_line;
using iLocal::kCodeLen;
using iLocal::kMaxLine;
using iLocal::Line;
using iLocal::LINE_HELLO;
using iLocal::LINE_QUIT;
using iLocal::LineReader;
using iLocal::new_code;
using iLocal::parse_line;
using iLocal::child_env;
using iLocal::env_block;
using iLocal::profile_dir;
using iLocal::scene_text_valid;

static int sFailures, sChecks;

#define EXPECT(c, ...)                                                                  \
    do                                                                                  \
    {                                                                                   \
        sChecks++;                                                                      \
        if (!(c))                                                                       \
        {                                                                               \
            sFailures++;                                                                \
            printf("  FAIL %s:%d: %s -- ", __FILE__, __LINE__, #c);                     \
            printf(__VA_ARGS__);                                                        \
            printf("\n");                                                               \
        }                                                                               \
    } while (0)

static double wall_ms()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

struct Rng
{
    uint64_t s;
    uint64_t next()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    uint32_t below(uint32_t n) { return (uint32_t)(next() % n); }
    double unit() { return (double)(next() >> 11) / 9007199254740992.0; }
};

static std::string hex(const uint8_t* d, size_t n)
{
    static const char* x = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++)
    {
        s += x[d[i] >> 4];
        s += x[d[i] & 15];
    }
    return s;
}

static const uint32_t kBB02 = 'B' | 'B' << 8 | '0' << 16 | '2' << 24;

// ---------------------------------------------------------------------------
// 1. Crypto

static void test_crypto()
{
    printf("[1] crypto known-answer tests\n");
    uint8_t o[64];
    sha256("", 0, o);
    EXPECT(hex(o, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256('')");
    sha256("abc", 3, o);
    EXPECT(hex(o, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256(abc)");
    const char* m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256(m448, strlen(m448), o);
    EXPECT(hex(o, 32) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256(448 bits)");
    {
        Sha256 s;
        sha256_init(&s);
        std::vector<uint8_t> a(1000, 'a');
        for (int i = 0; i < 1000; i++) sha256_update(&s, a.data(), a.size());
        sha256_final(&s, o);
        EXPECT(hex(o, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "sha256(1M a)");
    }
    uint8_t k[131];
    memset(k, 0x0b, 20);
    hmac_sha256(k, 20, "Hi There", 8, o);
    EXPECT(hex(o, 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "RFC 4231 #1");
    hmac_sha256((const uint8_t*)"Jefe", 4, "what do ya want for nothing?", 28, o);
    EXPECT(hex(o, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "RFC 4231 #2");
    memset(k, 0xaa, 131);
    const char* t6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    hmac_sha256(k, 131, t6, strlen(t6), o);
    EXPECT(hex(o, 32) == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", "RFC 4231 #6");
    pbkdf2_sha256((const uint8_t*)"password", 8, (const uint8_t*)"salt", 4, 1, o, 32);
    EXPECT(hex(o, 32) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b", "PBKDF2 c=1");
    pbkdf2_sha256((const uint8_t*)"password", 8, (const uint8_t*)"salt", 4, 2, o, 32);
    EXPECT(hex(o, 32) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43", "PBKDF2 c=2");
    pbkdf2_sha256((const uint8_t*)"password", 8, (const uint8_t*)"salt", 4, 4096, o, 32);
    EXPECT(hex(o, 32) == "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a", "PBKDF2 c=4096");
    uint8_t ikm[22], salt[13], info[10];
    memset(ikm, 0x0b, 22);
    for (int i = 0; i < 13; i++) salt[i] = (uint8_t)i;
    for (int i = 0; i < 10; i++) info[i] = (uint8_t)(0xf0 + i);
    hkdf_sha256(salt, 13, ikm, 22, info, 10, o, 42);
    EXPECT(hex(o, 42) == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865",
           "RFC 5869 #1");
    uint8_t a[4] = { 1, 2, 3, 4 }, b[4] = { 1, 2, 3, 5 };
    EXPECT(ct_equal(a, a, 4) && !ct_equal(a, b, 4), "ct_equal");
    uint8_t r1[16] = {}, r2[16] = {};
    EXPECT(os_random(r1, 16) && os_random(r2, 16) && memcmp(r1, r2, 16) != 0, "os_random");
    double t0 = wall_ms();
    pbkdf2_sha256((const uint8_t*)"correct horse", 13, salt, 13, kDefaultIters, o, 32);
    printf("  PBKDF2-HMAC-SHA256 x%u (once per host start / per join): %.0f ms\n", (unsigned)kDefaultIters,
           wall_ms() - t0);
}

// ---------------------------------------------------------------------------
// 2. Wire

static PlayerState good_state(uint8_t slot)
{
    PlayerState s;
    memset(&s, 0, sizeof s);
    s.slot = slot;
    s.frame = 1234;
    s.scene = kBB02;
    s.character = CHAR_PATRICK;
    s.flags = PS_VISIBLE;
    s.pos[0] = 12.5f;
    s.pos[1] = -3.25f;
    s.pos[2] = 99999.0f;
    s.yaw = 0x8000;
    s.vel[0] = -1200;
    s.vel[2] = 700;
    s.anim = 0xCAFEF00D;
    s.anim_time = 1.75f;
    s.health = 5;
    s.parts = 0x03FF;
    s.model = 11; // COSTUME_PAT_1
    s.rot[1] = 23170; // protocol 19: a quarter turn about y
    s.rot[3] = 23170;
    s.lean[0] = 64; // 1.0: the Patty Wagon upright
    s.lean[1] = 3;
    return s;
}

// Encodes `s` (bypassing the encoder's own checks for the fields a test
// corrupts afterwards), patches `len` bytes at `at`, and parses it back.
static bool parse_patched(const PlayerState& s, size_t at, const void* bytes, size_t len)
{
    uint8_t buf[64];
    size_t n = encode_player_state(s, buf, sizeof buf);
    if (n != kPlayerStateSize) return true; // a failure the caller sees as "accepted"
    memcpy(buf + at, bytes, len);
    PlayerState out;
    return parse_player_state(buf, n, &out);
}

static void test_wire()
{
    printf("[2] wire format\n");
    NetAddr a;
    EXPECT(addr_parse("203.0.113.5:2171", 1, &a) && a.port == 2171 && addr_is_v4(a), "v4:port");
    EXPECT(addr_parse("203.0.113.5", kDefaultPort, &a) && a.port == kDefaultPort, "v4 default port");
    EXPECT(addr_parse("[2001:db8::1]:7", 1, &a) && a.port == 7 && !addr_is_v4(a), "v6");
    EXPECT(addr_parse("2001:db8::1", 9, &a) && a.port == 9, "bare v6");
    EXPECT(!addr_parse("example.com:2171", 1, &a) && !addr_parse("localhost", 1, &a), "names refused");
    EXPECT(!addr_parse("1.2.3.256", 1, &a) && !addr_parse("1.2.3.4:0", 1, &a) && !addr_parse("1.2.3.4:65536", 1, &a),
           "ranges");
    EXPECT(!addr_parse("../../etc/passwd", 1, &a) && !addr_parse("%s%n", 1, &a) && !addr_parse("", 1, &a) &&
               !addr_parse("1.2.3.4 ", 1, &a) && !addr_parse("[::1", 1, &a),
           "junk");
    char back[64];
    addr_parse("10.0.0.7:5", 1, &a);
    addr_format(a, back, sizeof back);
    EXPECT(!strcmp(back, "10.0.0.7:5"), "format %s", back);
    EXPECT(name_valid("Brother", 7) && name_valid("A-b_c.d 9", 9) && !name_valid(" a", 2) && !name_valid("a ", 2) &&
               !name_valid("a/b", 3) && !name_valid("%n", 2) && !name_valid("", 0) &&
               !name_valid("abcdefghijklmnopq", 17) && !name_valid("caf\xc3\xa9", 5),
           "names");

    // HELLO: exactly 1200 bytes, zero padded.
    Hello h;
    h.version = kProtoVersion;
    memset(h.client_nonce, 1, sizeof h.client_nonce);
    memset(h.build_id, 2, sizeof h.build_id);
    memset(h.asset_hash, 3, sizeof h.asset_hash);
    uint8_t buf[kMaxDatagram + 8];
    size_t n = encode_hello(buf, sizeof buf, h);
    Hello h2;
    EXPECT(n == kHelloSize && parse_hello(buf, n, &h2) && !memcmp(&h, &h2, sizeof h), "hello round trip");
    EXPECT(!parse_hello(buf, n - 1, &h2), "short hello refused");
    buf[n] = 0;
    EXPECT(!parse_hello(buf, n + 1, &h2), "long hello refused");
    buf[n - 1] = 1;
    EXPECT(!parse_hello(buf, n, &h2), "non-zero padding refused");

    // Challenge: the iteration bounds a hostile host could abuse.
    Challenge c;
    memset(&c, 0, sizeof c);
    c.iters = kMaxIters + 1;
    n = encode_challenge(buf, sizeof buf, c);
    Challenge c2;
    EXPECT(!parse_challenge(buf, n, &c2), "challenge with too many iterations refused");
    c.iters = kMinIters - 1;
    n = encode_challenge(buf, sizeof buf, c);
    EXPECT(!parse_challenge(buf, n, &c2), "challenge with too few iterations refused");

    // Auth: the name rules apply on the wire.
    Auth au;
    memset(&au, 0, sizeof au);
    au.name_len = 3;
    memcpy(au.name, "a%n", 3);
    n = encode_auth(buf, sizeof buf, au);
    Auth au2;
    EXPECT(n && !parse_auth(buf, n, &au2), "auth with a bad name refused");

    // PLAYER_STATE: the 53-byte body and every rule of 4.4 (and M4's model,
    // protocol 19's rot and lean).
    PlayerState s = good_state(1), t;
    n = encode_player_state(s, buf, sizeof buf);
    EXPECT(n == kPlayerStateSize && parse_player_state(buf, n, &t) && !memcmp(&s, &t, sizeof s),
           "player state round trip (%zu bytes)", n);
    EXPECT(!parse_player_state(buf, n - 1, &t) && !parse_player_state(buf, n + 1, &t), "player state size");
    const uint32_t nan = 0x7FC00000, inf = 0x7F800000, big = 0x49742400 /* 1e6 */, neg = 0xBF800000 /* -1 */,
                   over = 0x44164000 /* 601 */;
    EXPECT(!parse_patched(s, 11, &nan, 4) && !parse_patched(s, 15, &inf, 4) && !parse_patched(s, 19, &big, 4),
           "position NaN / inf / out of range refused");
    EXPECT(!parse_patched(s, 35, &nan, 4) && !parse_patched(s, 35, &neg, 4) && !parse_patched(s, 35, &over, 4),
           "anim time NaN / negative / over 600 refused");
    // Protocol 20: bit 6 is PS_TALK (the host's; its side is checked in a
    // payload, test_talk_movie); bit 7 is reserved.
    const uint8_t two = 2, flags = 0x80, hp = 33, lower = 'b', zero = 0, dash = '-';
    EXPECT(!parse_patched(s, 0, &two, 1), "slot 2 refused");
    EXPECT(!parse_patched(s, 9, &two, 1), "unknown character refused");
    EXPECT(!parse_patched(s, 10, &flags, 1), "reserved flag bits refused");
    EXPECT(!parse_patched(s, 39, &hp, 1), "health over 32 refused");
    {
        const uint8_t m27 = 27, mFE = 0xFE, mFF = 0xFF, m26 = 26;
        EXPECT(!parse_patched(s, 42, &m27, 1) && !parse_patched(s, 42, &mFE, 1), "a model of 27 or 0xFE refused");
        EXPECT(parse_patched(s, 42, &mFF, 1) && parse_patched(s, 42, &m26, 1), "model 26 and unknown (0xFF) accepted");
        PlayerState bm = s;
        bm.model = kModelEnd;
        EXPECT(encode_player_state(bm, buf, sizeof buf) == 0, "the encoder never writes a model past the last");
    }
    EXPECT(!parse_patched(s, 5, &lower, 1) && !parse_patched(s, 7, &zero, 1) && !parse_patched(s, 8, &dash, 1),
           "bad scene bytes refused");
    {
        // Protocol 19 (docs/MULTIPLAYER.md 23): rot at 43 (four i16, no
        // -32768, all zero for none), lean at 51 (two bytes, any value).
        const uint8_t min16[2] = { 0x00, 0x80 }, zero8[8] = { 0 }, ff = 0xFF;
        bool refused = true;
        for (int k = 0; k < 4; k++) refused = refused && !parse_patched(s, 43 + 2 * k, min16, 2);
        EXPECT(refused, "a rot part of -32768 refused");
        EXPECT(parse_patched(s, 43, zero8, 8), "rot all zero (none) accepted");
        EXPECT(parse_patched(s, 51, &ff, 1) && parse_patched(s, 52, &ff, 1), "any lean accepted");
        PlayerState br = s;
        br.rot[2] = -32768;
        EXPECT(encode_player_state(br, buf, sizeof buf) == 0, "the encoder never writes a rot part of -32768");
        PlayerState none = s, back2;
        memset(none.rot, 0, sizeof none.rot);
        none.lean[0] = 0xFF;
        size_t m = encode_player_state(none, buf, sizeof buf);
        EXPECT(m == kPlayerStateSize && parse_player_state(buf, m, &back2) && !memcmp(&none, &back2, sizeof none),
               "a state with no rot and the largest lean round trip");
        n = encode_player_state(s, buf, sizeof buf); // as before for what follows
    }
    PlayerState bad = s;
    bad.pos[1] = NAN;
    EXPECT(encode_player_state(bad, buf, sizeof buf) == 0, "the encoder never writes a NaN");
    bad = s;
    bad.flags = 0x80;
    EXPECT(encode_player_state(bad, buf, sizeof buf) == 0, "the encoder never writes reserved bits");

    // Payload framing.
    static Payload p, q;
    payload_clear(&p);
    p.has = HAS_PSTATE | HAS_PING | HAS_PONG | HAS_DISCONNECT;
    p.pstate = s;
    p.ping = 77;
    p.pong = 66;
    p.disconnect_reason = DC_QUIT;
    n = encode_payload(p, Role::Client, buf, sizeof buf);
    EXPECT(n == 3 + 53 + 7 + 7 + 4 && parse_payload(buf, n, Role::Client, &q) && q.has == p.has && q.ping == 77 &&
               q.pong == 66 && q.disconnect_reason == DC_QUIT && !memcmp(&q.pstate, &s, sizeof s),
           "payload round trip");
    EXPECT(parse_payload(buf, n, Role::Host, &q), "both roles send the same M1 types");
    EXPECT(!parse_payload(buf, n - 1, Role::Client, &q), "truncated payload refused");
    buf[n] = 0;
    EXPECT(!parse_payload(buf, n + 1, Role::Client, &q), "trailing byte refused");
    // Every type that is not M1's or M2's, the reserved later-milestone ones
    // first. (A 4-byte SNAP_ACK body is valid, so it is left out here; its
    // direction is checked in test_snapshot.)
    bool all_refused = true;
    for (int type = 0; type < 256; type++)
    {
        if (type == MSG_PLAYER_STATE || type == MSG_PING || type == MSG_PONG || type == MSG_DISCONNECT ||
            type == MSG_SNAP_ACK || type == MSG_STALL)
            continue;
        uint8_t m[7] = { (uint8_t)type, 4, 0, 1, 2, 3, 4 };
        if (parse_payload(m, 7, Role::Client, &q) || parse_payload(m, 7, Role::Host, &q)) all_refused = false;
    }
    EXPECT(all_refused, "unknown and later-milestone message types refused");
    uint8_t twice[14] = { MSG_PING, 4, 0, 1, 0, 0, 0, MSG_PING, 4, 0, 2, 0, 0, 0 };
    EXPECT(!parse_payload(twice, 14, Role::Client, &q), "a message type twice refused");
    uint8_t order[14] = { MSG_PONG, 4, 0, 1, 0, 0, 0, MSG_PING, 4, 0, 2, 0, 0, 0 };
    EXPECT(!parse_payload(order, 14, Role::Client, &q), "descending types refused");
    uint8_t ping5[8] = { MSG_PING, 5, 0, 1, 0, 0, 0, 0 };
    EXPECT(!parse_payload(ping5, 8, Role::Client, &q), "a body with trailing bytes refused");
    uint8_t ping3[6] = { MSG_PING, 3, 0, 1, 0, 0 };
    EXPECT(!parse_payload(ping3, 6, Role::Client, &q), "a short body refused");
    uint8_t len_over[7] = { MSG_PING, 0xFF, 0xFF, 1, 0, 0, 0 };
    EXPECT(!parse_payload(len_over, 7, Role::Client, &q), "a length past the end refused");
    uint8_t dc0[4] = { MSG_DISCONNECT, 1, 0, 0 }, dc6[4] = { MSG_DISCONNECT, 1, 0, 6 };
    uint8_t dc5[4] = { MSG_DISCONNECT, 1, 0, DC_STALLED };
    EXPECT(!parse_payload(dc0, 4, Role::Client, &q) && !parse_payload(dc6, 4, Role::Client, &q) &&
               parse_payload(dc5, 4, Role::Client, &q) && q.disconnect_reason == DC_STALLED,
           "disconnect reasons outside 1-5 refused (5: the sender's game stalled too long)");
    // STALL (M2): either side, 2 bytes, not 0.
    payload_clear(&p);
    p.has = HAS_PING | HAS_STALL;
    p.ping = 5;
    p.stall_ms = 65535;
    n = encode_payload(p, Role::Host, buf, sizeof buf);
    EXPECT(n == 7 + 5 && parse_payload(buf, n, Role::Host, &q) && q.stall_ms == 65535 &&
               parse_payload(buf, n, Role::Client, &q) && q.has == p.has,
           "STALL round trip, from either side");
    p.stall_ms = 0;
    EXPECT(encode_payload(p, Role::Client, buf, sizeof buf) == 0, "the encoder writes no STALL of 0 ms");
    uint8_t st0[5] = { MSG_STALL, 2, 0, 0, 0 }, st3[6] = { MSG_STALL, 3, 0, 1, 0, 0 }, st1[4] = { MSG_STALL, 1, 0, 1 };
    EXPECT(!parse_payload(st0, 5, Role::Client, &q) && !parse_payload(st3, 6, Role::Host, &q) &&
               !parse_payload(st1, 4, Role::Client, &q),
           "a STALL of 0 ms, or of 1 or 3 bytes, refused");
    uint8_t st_order[10] = { MSG_STALL, 2, 0, 1, 0, MSG_DISCONNECT, 1, 0, 1, 0 };
    EXPECT(!parse_payload(st_order, 9, Role::Client, &q), "STALL before DISCONNECT refused (ascending types)");
    uint8_t ps41[3 + 41];
    ps41[0] = MSG_PLAYER_STATE;
    ps41[1] = 41;
    ps41[2] = 0;
    memset(ps41 + 3, 0, 41);
    EXPECT(!parse_payload(ps41, sizeof ps41, Role::Client, &q), "a 41-byte player state refused");
    {
        // Protocols 16 to 18's 43-byte body (no rot, no lean), otherwise good.
        PlayerState s16 = good_state(1);
        uint8_t body[64], ps43[3 + 43];
        size_t m = encode_player_state(s16, body, sizeof body);
        ps43[0] = MSG_PLAYER_STATE;
        ps43[1] = 43;
        ps43[2] = 0;
        memcpy(ps43 + 3, body, 43);
        EXPECT(m == kPlayerStateSize && !parse_payload(ps43, sizeof ps43, Role::Client, &q),
               "a protocol 16 to 18 (43-byte) player state refused");
    }
    payload_clear(&p);
    p.has = 1u << MSG_INPUT;
    EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0, "the encoder writes no later-milestone type");
    payload_clear(&p);
    p.has = HAS_EVENT;
    EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0, "the encoder writes no EVENT without events");

    // Newest wins, across the wrap.
    EXPECT(frame_newer(2, 1) && !frame_newer(1, 2) && !frame_newer(5, 5) && frame_newer(3, 0xFFFFFFF0u) &&
               !frame_newer(0xFFFFFFF0u, 3),
           "frame_newer");
    EXPECT(scene_valid(kBB02) && !scene_valid(0) && !scene_valid('b' | 'B' << 8 | '0' << 16 | '2' << 24), "scene_valid");

    // Data header bounds.
    DataHeader dh;
    uint8_t pkt[kMaxDatagram + 1];
    memset(pkt, 0, sizeof pkt);
    pkt[0] = PKT_DATA;
    pkt[1] = 1;
    EXPECT(parse_data_header(pkt, kDataHeader + kTagSize, &dh) && !parse_data_header(pkt, kDataHeader + kTagSize - 1, &dh) &&
               !parse_data_header(pkt, kMaxDatagram + 1, &dh),
           "data header sizes");
    pkt[1] = 0;
    EXPECT(!parse_data_header(pkt, kDataHeader + kTagSize, &dh), "session id 0 refused");

    // The bounded reader.
    uint8_t three[3] = { 1, 2, 3 };
    Reader r(three, 3);
    (void)r.u16();
    (void)r.u16();
    EXPECT(!r.ok && r.left() == 0 && r.u32() == 0, "reader stays failed");
    uint8_t out2[2];
    Writer w(out2, 2);
    w.u32(5);
    EXPECT(!w.ok && w.len == 0, "writer refuses an overflow");
}

// ---------------------------------------------------------------------------
// 2b. SNAPSHOT and SNAP_ACK (M2, docs/MULTIPLAYER.md 5.3)

static void good_snapshot(Snapshot* s, int entries)
{
    memset(s, 0, sizeof *s);
    s->scene = kBB02;
    s->table = 0x12345678;
    s->things = 200;
    s->seq = 1000;
    s->base = 990;
    s->host_ms = 777777;
    s->flags = SNAP_COMPLETE;
    s->count = (uint8_t)entries;
    for (int i = 0; i < entries; i++)
    {
        SnapEntry& e = s->e[i];
        e.id = (uint16_t)(i * 2 + 1);
        e.mask = SE_MASK;
        e.pos[0] = 1.5f * i;
        e.pos[1] = -40.0f;
        e.pos[2] = 99999.5f;
        e.rot[0] = 0;
        e.rot[1] = 23170;
        e.rot[2] = 0;
        e.rot[3] = -23170;
        e.anim = 0xB0B00000u + i;
        e.anim_time = 0.5f + i;
        e.flags = WF_SHOWN | WF_ENABLED;
        e.alpha = 255;
    }
}

// The one-entry snapshot of good_snapshot, `len` bytes patched at `at`
// (offsets: 0 scene, 4 table, 8 things, 10 seq, 14 base, 18 host time,
// 22 flags, 23 count; the entry: 24 id, 26 mask, 27 position, 39 rotation,
// 47 animation, 51 time, 55 flags, 56 fade).
static bool snap_patched(size_t at, const void* bytes, size_t len)
{
    static Snapshot s, out;
    good_snapshot(&s, 1);
    uint8_t buf[128];
    size_t n = encode_snapshot(s, buf, sizeof buf);
    if (n != 57) return true; // a failure the caller sees as "accepted"
    memcpy(buf + at, bytes, len);
    return parse_snapshot(buf, n, &out);
}

static void test_snapshot()
{
    printf("[2b] snapshots\n");
    static Snapshot s, t;
    uint8_t buf[4096];

    good_snapshot(&s, 1);
    size_t n = encode_snapshot(s, buf, sizeof buf);
    EXPECT(n == 57 && n == snapshot_size(s), "a one-entry snapshot is 57 bytes (%zu)", n);
    EXPECT(parse_snapshot(buf, n, &t) && !memcmp(&s, &t, offsetof(Snapshot, e) + sizeof(SnapEntry)),
           "snapshot round trip");
    EXPECT(!parse_snapshot(buf, n - 1, &t), "a truncated snapshot refused");
    buf[n] = 0;
    EXPECT(!parse_snapshot(buf, n + 1, &t), "a trailing byte refused");

    // Every combination of fields, one per entry.
    good_snapshot(&s, 31);
    for (int i = 0; i < 31; i++) s.e[i].mask = (uint8_t)(1 + i);
    n = encode_snapshot(s, buf, sizeof buf);
    bool same = n == snapshot_size(s) && parse_snapshot(buf, n, &t) && t.count == 31;
    for (int i = 0; same && i < 31; i++)
    {
        const SnapEntry& a = s.e[i];
        const SnapEntry& b = t.e[i];
        same = a.id == b.id && a.mask == b.mask;
        if (a.mask & SE_POS) same = same && !memcmp(a.pos, b.pos, sizeof a.pos);
        if (a.mask & SE_ROT) same = same && !memcmp(a.rot, b.rot, sizeof a.rot);
        if (a.mask & SE_ANIM) same = same && a.anim == b.anim && a.anim_time == b.anim_time;
        if (a.mask & SE_FLAGS) same = same && a.flags == b.flags;
        if (a.mask & SE_ALPHA) same = same && a.alpha == b.alpha;
    }
    EXPECT(same, "every mask combination round-trips (%zu bytes)", n);

    // The header.
    const uint8_t lower = 'b', zero8 = 0, bit1 = 2, count97 = 97, count2 = 2;
    const uint16_t things0 = 0, things1025 = 1025;
    const uint32_t zero32 = 0, base_same = 1000, base_far = 1000 - 65, base_64 = 1000 - 64, base_ahead = 1001;
    EXPECT(!snap_patched(0, &lower, 1) && !snap_patched(3, &zero8, 1), "bad scene bytes refused");
    EXPECT(!snap_patched(8, &things0, 2) && !snap_patched(8, &things1025, 2), "a table of 0 or over 1024 refused");
    EXPECT(!snap_patched(10, &zero32, 4), "seq 0 refused");
    EXPECT(!snap_patched(14, &base_same, 4) && !snap_patched(14, &base_far, 4) && !snap_patched(14, &base_ahead, 4),
           "a base equal to, after, or more than 64 before seq refused");
    EXPECT(snap_patched(14, &base_64, 4) && snap_patched(14, &zero32, 4), "a base 64 back, or none, accepted");
    EXPECT(!snap_patched(22, &bit1, 1), "reserved snapshot flags refused");
    EXPECT(!snap_patched(23, &count97, 1), "more than 96 entries refused");
    EXPECT(!snap_patched(23, &count2, 1), "a count past the end refused");
    // The entry.
    const uint16_t id200 = 200, id199 = 199;
    const uint8_t mask0 = 0, mask_bit5 = 0x20 | SE_POS, wf_bit7 = 0x80, wf_solid = WF_SOLID | WF_SHOWN;
    const uint32_t nan = 0x7FC00000, inf = 0xFF800000, big = 0x49742400 /* 1e6 */, neg = 0xBF800000 /* -1 */,
                   over = 0x44164000 /* 601 */;
    const int16_t minus32768 = -32768;
    const int16_t zero4[4] = { 0, 0, 0, 0 };
    EXPECT(!snap_patched(24, &id200, 2), "an ID past the table refused");
    EXPECT(snap_patched(24, &id199, 2), "the last ID accepted");
    EXPECT(!snap_patched(26, &mask0, 1) && !snap_patched(26, &mask_bit5, 1),
           "a mask of 0 or with reserved bits refused");
    EXPECT(!snap_patched(27, &nan, 4) && !snap_patched(31, &inf, 4) && !snap_patched(35, &big, 4),
           "position NaN / inf / out of range refused");
    EXPECT(!snap_patched(39, &minus32768, 2) && !snap_patched(39, zero4, 8), "rotation -32768 or all zero refused");
    EXPECT(!snap_patched(51, &nan, 4) && !snap_patched(51, &neg, 4) && !snap_patched(51, &over, 4),
           "anim time NaN / negative / over 600 refused");
    EXPECT(!snap_patched(55, &wf_bit7, 1), "reserved entry flags refused");
    EXPECT(snap_patched(55, &wf_solid, 1) && WF_SOLID == 0x40 && WF_MASK == 0x7F, "protocol 9: WF_SOLID accepted");
    // Order: ascending IDs, no repeats.
    good_snapshot(&s, 3);
    n = encode_snapshot(s, buf, sizeof buf);
    uint16_t one = 1, three = 3;
    memcpy(buf + 24 + 33, &one, 2); // the second ID equal to the first
    EXPECT(!parse_snapshot(buf, n, &t), "a repeated ID refused");
    memcpy(buf + 24 + 33, &three, 2);
    memcpy(buf + 24 + 66, &one, 2); // the third below the second
    EXPECT(!parse_snapshot(buf, n, &t), "IDs out of order refused");
    // The encoder writes nothing the parser would refuse.
    good_snapshot(&s, 2);
    s.e[1].id = s.e[0].id;
    EXPECT(encode_snapshot(s, buf, sizeof buf) == 0, "the encoder refuses repeated IDs");
    good_snapshot(&s, 1);
    s.e[0].pos[2] = NAN;
    EXPECT(encode_snapshot(s, buf, sizeof buf) == 0, "the encoder refuses a NaN");
    good_snapshot(&s, 1);
    s.e[0].rot[0] = -32768;
    EXPECT(encode_snapshot(s, buf, sizeof buf) == 0, "the encoder refuses -32768");
    good_snapshot(&s, 0);
    s.seq = 5;
    s.base = 0;
    n = encode_snapshot(s, buf, sizeof buf);
    EXPECT(n == kSnapHeaderSize && parse_snapshot(buf, n, &t) && t.count == 0, "an empty snapshot is valid");

    // In a payload: the host sends SNAPSHOT, the guest SNAP_ACK, never the
    // other way round.
    static Payload p, q;
    payload_clear(&p);
    p.has = HAS_PSTATE | HAS_SNAPSHOT | HAS_PING;
    p.pstate = good_state(0);
    good_snapshot(&p.snap, 28);
    p.ping = 9;
    n = encode_payload(p, Role::Host, buf, sizeof buf);
    EXPECT(n > 900 && n <= kMaxPayload && parse_payload(buf, n, Role::Host, &q) && q.has == p.has &&
               q.snap.count == 28 && q.snap.seq == p.snap.seq,
           "a 28-entry snapshot with a player state fits a datagram (%zu bytes)", n);
    EXPECT(!parse_payload(buf, n, Role::Client, &q), "a SNAPSHOT from the guest refused");
    EXPECT(encode_payload(p, Role::Client, buf, sizeof buf) == 0, "the guest's encoder writes no SNAPSHOT");
    good_snapshot(&p.snap, 40);
    EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0, "a snapshot that does not fit is not encoded");
    payload_clear(&p);
    p.has = HAS_PSTATE | HAS_SNAP_ACK;
    p.pstate = good_state(1);
    p.snap_ack = 1000;
    n = encode_payload(p, Role::Client, buf, sizeof buf);
    EXPECT(n == 56 + 7 && parse_payload(buf, n, Role::Client, &q) && q.snap_ack == 1000, "SNAP_ACK round trip");
    EXPECT(!parse_payload(buf, n, Role::Host, &q), "a SNAP_ACK from the host refused");
    EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0, "the host's encoder writes no SNAP_ACK");
    uint8_t ack0[7] = { MSG_SNAP_ACK, 4, 0, 0, 0, 0, 0 }, ack5[8] = { MSG_SNAP_ACK, 5, 0, 1, 0, 0, 0, 0 };
    EXPECT(!parse_payload(ack0, 7, Role::Client, &q), "SNAP_ACK 0 refused");
    EXPECT(!parse_payload(ack5, 8, Role::Client, &q), "a 5-byte SNAP_ACK refused");
    uint8_t snapshort[3 + 23];
    memset(snapshort, 0, sizeof snapshort);
    snapshort[0] = MSG_SNAPSHOT;
    snapshort[1] = 23;
    EXPECT(!parse_payload(snapshort, sizeof snapshort, Role::Host, &q), "a 23-byte SNAPSHOT refused");
    // The largest snapshot the builder makes (iCoopWorld.cpp's budget) with a
    // player state, a ping and a pong still fits.
    good_snapshot(&s, 0);
    size_t body = kSnapHeaderSize;
    int k = 0;
    while (body + snap_entry_size(SE_MASK) <= kSnapBodyMax && k < kMaxSnapEntries)
    {
        s.e[k] = SnapEntry();
        s.e[k].id = (uint16_t)k;
        s.e[k].mask = SE_MASK;
        s.e[k].rot[3] = 32767;
        body += snap_entry_size(SE_MASK);
        k++;
    }
    s.count = (uint8_t)k;
    payload_clear(&p);
    p.has = HAS_PSTATE | HAS_SNAPSHOT | HAS_PING | HAS_PONG;
    p.pstate = good_state(0);
    p.snap = s;
    p.ping = p.pong = 1;
    n = encode_payload(p, Role::Host, buf, sizeof buf);
    EXPECT(n > 0 && n <= kMaxPayload, "a full snapshot budget fits beside a state, a ping and a pong (%zu)", n);
}

// ---------------------------------------------------------------------------
// 2c. M3: EVENT, REL_ACK, PICKUPS (docs/MULTIPLAYER.md 6.3)

static GameEvent good_event(uint8_t type)
{
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.scene = kBB02;
    switch (type)
    {
    case EV_HIT:
        e.table = 0x12345678;
        e.id = 126;
        e.kind = ATK_SIDE;
        e.level = 1;
        e.dir[0] = 32767;
        e.dir[2] = -32767;
        e.pos[0] = 11.5f;
        e.pos[1] = 6.0f;
        e.pos[2] = -65.25f;
        break;
    case EV_DAMAGE:
        e.id = 126;
        e.kind = DK_FROM;
        e.level = 1;
        e.sub = 2;
        e.pos[0] = 1.0f;
        e.pos[1] = -2.0f;
        e.pos[2] = 3.0f;
        break;
    case EV_PICKUP:
        e.table = 0xAFD40CA7;
        e.id = 303;
        e.kind = PW_GIVEN;
        break;
    case EV_UPGRADE:
        e.kind = UPG_BOUGHT;
        e.sub = 9;
        break;
    case EV_UPGRADE_ACK:
        e.kind = UPG_TAUGHT;
        e.sub = 7;
        e.level = GR_NO;
        break;
    case EV_GRANT:
        e.table = 0xAFD40CA7;
        e.id = 303;
        e.kind = GR_YOURS;
        break;
    case EV_SHOW:
        e.table = 0x5EED0001;
        e.id = 7;
        e.kind = SHOW_CUTSCENE_START;
        e.level = SHOWF_PAUSE_MUSIC;
        break;
    case EV_LOOK:
        e.kind = CHAR_PATRICK;
        e.level = 1;
        e.sub = 4;
        break;
    }
    return e;
}

// A payload of one EVENT with these events, from `from`; 0 when refused.
static size_t encode_events(const GameEvent* ev, unsigned n, Role from, uint8_t* out, size_t cap, uint16_t first = 7)
{
    static Payload p;
    payload_clear(&p);
    p.has = HAS_EVENT;
    p.ev_first = first;
    p.ev_count = (uint8_t)n; // more than a message holds is the encoder's to refuse
    for (unsigned i = 0; i < n && i < kMaxEventsPerMsg; i++) p.ev[i] = ev[i];
    return encode_payload(p, from, out, cap);
}

// Encodes `e` alone from `from`, patches byte `at` of the event (0 = its
// type) with `v`, and parses it back.
static bool event_patched(const GameEvent& e, Role from, size_t at, uint8_t v)
{
    uint8_t buf[kMaxPayload];
    size_t n = encode_events(&e, 1, from, buf, sizeof buf);
    if (n == 0 || 3 + kEventHeaderSize + at >= n) return false;
    buf[3 + kEventHeaderSize + at] = v;
    static Payload q;
    return parse_payload(buf, n, from, &q);
}

static void test_events()
{
    printf("[2c] M3 events, acknowledgements, pickups\n");
    uint8_t buf[kMaxPayload];
    static Payload q;
    // Each type round-trips from its own side, and is refused from the other.
    const uint8_t types[6] = { EV_HIT, EV_DAMAGE, EV_PICKUP, EV_GRANT, EV_UPGRADE, EV_UPGRADE_ACK };
    const Role sides[6] = { Role::Client, Role::Host,   Role::Client,
                            Role::Host,   Role::Client, Role::Host };
    const size_t sizes[6] = { 31, 22, 12, 12, 7, 8 };
    for (int k = 0; k < 6; k++)
    {
        GameEvent e = good_event(types[k]);
        Role other = sides[k] == Role::Host ? Role::Client : Role::Host;
        size_t n = encode_events(&e, 1, sides[k], buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + sizes[k] && event_size(types[k]) == sizes[k] &&
                  parse_payload(buf, n, sides[k], &q) && q.ev_count == 1 && q.ev[0].rel_id == 7 &&
                  q.ev[0].type == types[k] && q.ev[0].id == e.id &&
                  encode_payload(q, sides[k], again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "event type %d round trip from its own side (%zu bytes)", (int)types[k], n);
        EXPECT(!parse_payload(buf, n, other, &q) && encode_events(&e, 1, other, buf, sizeof buf) == 0,
               "event type %d refused from the other side (parser and encoder)", (int)types[k]);
    }
    GameEvent e = good_event(EV_HIT);
    // Field rules, through the parser (offsets in the event: type 0, scene 1,
    // table 5, id 9, kind 11, level 12, dir 13, pos 19).
    EXPECT(!event_patched(e, Role::Client, 0, EV_END) && !event_patched(e, Role::Client, 0, 0) &&
               !event_patched(e, Role::Client, 0, 0xFF),
           "an unknown event type, or 0, refused");
    EXPECT(!event_patched(e, Role::Client, 1, 'b'), "a bad scene byte refused");
    EXPECT(!event_patched(e, Role::Client, 10, 0x04), "a net ID of 1024 or more refused");
    EXPECT(!event_patched(e, Role::Client, 11, 0) && !event_patched(e, Role::Client, 11, ATK_END),
           "an attack kind of 0 or past the last refused");
    // Protocol 7: the car (9) and the SpongeBowl's lightning (10) are
    // attacks; 11 is not.
    EXPECT(ATK_CAR == 9 && ATK_ZAP == 10 && ATK_END == 11 &&
               event_patched(e, Role::Client, 11, ATK_CAR) &&
               event_patched(e, Role::Client, 11, ATK_ZAP) &&
               !event_patched(e, Role::Client, 11, 11),
           "attack 9 and 10 accepted, 11 refused");
    EXPECT(!event_patched(e, Role::Client, 12, 0) && !event_patched(e, Role::Client, 12, kPowerupMax + 1),
           "a power-up level of 0 or past the last refused");
    {
        GameEvent d = e;
        d.dir[1] = -32768;
        EXPECT(encode_events(&d, 1, Role::Client, buf, sizeof buf) == 0, "a direction of -32768 refused (encoder)");
        uint8_t nan[4] = { 0, 0, 0xC0, 0x7F };
        size_t n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        memcpy(buf + 3 + kEventHeaderSize + 19, nan, 4);
        EXPECT(!parse_payload(buf, n, Role::Client, &q), "a NaN position refused");
        d = e;
        d.pos[1] = 200000.0f;
        EXPECT(encode_events(&d, 1, Role::Client, buf, sizeof buf) == 0, "a position past the world limit refused");
    }
    {
        GameEvent d = good_event(EV_DAMAGE);
        d.kind = DK_END;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0, "a damage kind past the last refused");
        d = good_event(EV_DAMAGE);
        d.level = 0;
        GameEvent d2 = good_event(EV_DAMAGE);
        d2.level = kPlayerHealthMax + 1;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0 &&
                   encode_events(&d2, 1, Role::Host, buf, sizeof buf) == 0,
               "damage of 0 or past the health limit refused");
        d = good_event(EV_DAMAGE);
        d.sub = kDamageSubEnd;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0, "a damage sub-kind past the last refused");
        d = good_event(EV_DAMAGE);
        d.kind = DK_PUSH;
        d.sub = 0;
        d.pos[0] = 250.0f;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0, "a knockback past its limit refused");
        d.pos[0] = -200.0f;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) > 0, "a knockback at its limit accepted");
        d = good_event(EV_DAMAGE);
        d.kind = DK_PLAIN;
        d.sub = 0;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0, "plain damage with a point refused");
        d.pos[0] = d.pos[1] = d.pos[2] = 0.0f;
        d.id = kNoThing;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) > 0, "plain damage from no enemy accepted");
        d.id = kMaxNetIds;
        EXPECT(encode_events(&d, 1, Role::Host, buf, sizeof buf) == 0, "damage from a net ID past the table refused");
        GameEvent g = good_event(EV_GRANT);
        g.kind = 0;
        GameEvent g2 = good_event(EV_GRANT);
        g2.kind = GR_END;
        GameEvent k = good_event(EV_PICKUP);
        k.id = kMaxPickups;
        EXPECT(encode_events(&g, 1, Role::Host, buf, sizeof buf) == 0 &&
                   encode_events(&g2, 1, Role::Host, buf, sizeof buf) == 0 &&
                   encode_events(&k, 1, Role::Client, buf, sizeof buf) == 0,
               "a grant of 0 or past the last, a pickup ID of 1024, refused");
        // Protocol 7: EV_PICKUP's way, 0..2 (offset 11).
        k = good_event(EV_PICKUP);
        EXPECT(event_patched(k, Role::Client, 11, PW_TOUCHED) &&
                   event_patched(k, Role::Client, 11, PW_REVEALED) &&
                   event_patched(k, Role::Client, 11, PW_GIVEN) &&
                   !event_patched(k, Role::Client, 11, PW_END) &&
                   !event_patched(k, Role::Client, 11, 0xFF),
               "a pickup's way of 0-2 accepted, 3 and 255 refused");
        // EV_UPGRADE (offsets: kind 5, sub 6) and its answer (level 7).
        GameEvent u = good_event(EV_UPGRADE);
        EXPECT(!event_patched(u, Role::Client, 5, 0) &&
                   !event_patched(u, Role::Client, 5, UPG_END) &&
                   event_patched(u, Role::Client, 6, 0) &&
                   !event_patched(u, Role::Client, 6, kPowerUps),
               "an upgrade's kind of 0 or past the last, a move of 10 or more, refused");
        u.kind = UPG_TAUGHT;
        u.sub = 0;
        EXPECT(event_patched(u, Role::Client, 6, kMoves - 1) &&
                   !event_patched(u, Role::Client, 6, kMoves),
               "a taught move of 8 or more (health is bought, never taught) refused");
        GameEvent a = good_event(EV_UPGRADE_ACK);
        EXPECT(event_patched(a, Role::Host, 7, GR_YOURS) && !event_patched(a, Role::Host, 7, 0) &&
                   !event_patched(a, Role::Host, 7, GR_END),
               "an upgrade's answer of yes or no only");
    }
    // The message: 1-8 events, ids from `first` on (across the wrap), no
    // trailing bytes, nothing cut short.
    {
        GameEvent many[kMaxEventsPerMsg + 1];
        for (unsigned i = 0; i <= kMaxEventsPerMsg; i++) many[i] = good_event(i % 2 ? EV_PICKUP : EV_HIT);
        size_t n = encode_events(many, kMaxEventsPerMsg, Role::Client, buf, sizeof buf, 0xFFFE);
        bool ok = n > 0 && parse_payload(buf, n, Role::Client, &q) && q.ev_count == kMaxEventsPerMsg &&
                  q.ev[0].rel_id == 0xFFFE && q.ev[1].rel_id == 0xFFFF && q.ev[2].rel_id == 0;
        EXPECT(ok, "8 events of mixed types, ids across the wrap");
        EXPECT(n == event_msg_size(many, kMaxEventsPerMsg), "event_msg_size matches the encoder (%zu)", n);
        EXPECT(encode_events(many, kMaxEventsPerMsg + 1, Role::Client, buf, sizeof buf) == 0 &&
                   encode_events(many, 0, Role::Client, buf, sizeof buf) == 0,
               "9 events, or none, refused (encoder)");
        n = encode_events(many, 2, Role::Client, buf, sizeof buf);
        uint8_t m[kMaxPayload];
        memcpy(m, buf, n);
        m[5] = 3; // says 3 events, carries 2
        EXPECT(!parse_payload(m, n, Role::Client, &q), "an event count past what is there refused");
        memcpy(m, buf, n);
        m[5] = 0;
        EXPECT(!parse_payload(m, n, Role::Client, &q), "an event count of 0 refused");
        memcpy(m, buf, n);
        m[5] = 9;
        EXPECT(!parse_payload(m, n, Role::Client, &q), "an event count of 9 refused");
        memcpy(m, buf, n);
        m[n] = 0;
        m[1] = (uint8_t)(m[1] + 1);
        EXPECT(!parse_payload(m, n + 1, Role::Client, &q), "a trailing byte after the events refused");
        EXPECT(!parse_payload(buf, n - 1, Role::Client, &q), "an event cut short refused");
    }
    // REL_ACK from either side; order among the messages.
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_EVENT | HAS_REL_ACK | HAS_SNAP_ACK | HAS_PING;
        p.pstate = good_state(1);
        p.ev_first = 3;
        p.ev_count = 1;
        p.ev[0] = good_event(EV_HIT);
        p.rel_ack = 0xFFFF;
        p.snap_ack = 4;
        p.ping = 5;
        size_t n = encode_payload(p, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && parse_payload(buf, n, Role::Client, &q) && q.rel_ack == 0xFFFF && q.ev_count == 1 &&
                   q.snap_ack == 4,
               "a guest's datagram with a state, an event, its acknowledgements and a ping");
        uint8_t ra[5] = { MSG_REL_ACK, 2, 0, 1, 0 }, ra3[6] = { MSG_REL_ACK, 3, 0, 1, 0, 0 };
        EXPECT(parse_payload(ra, 5, Role::Host, &q) && q.rel_ack == 1 && parse_payload(ra, 5, Role::Client, &q) &&
                   !parse_payload(ra3, 6, Role::Host, &q),
               "REL_ACK from either side; 3 bytes refused");
        uint8_t order[12] = { MSG_REL_ACK, 2, 0, 1, 0, MSG_PICKUPS, 0, 0, 0, 0, 0, 0 };
        uint8_t back[10] = { MSG_SNAP_ACK, 4, 0, 1, 0, 0, 0, MSG_REL_ACK, 2, 0 };
        EXPECT(!parse_payload(back, 10, Role::Client, &q), "REL_ACK after SNAP_ACK refused (ascending types)");
        (void)order;
    }
    // PICKUPS: host only, a count of 1-1024, its bits, nothing past the count.
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PICKUPS;
        p.pick.scene = kBB02;
        p.pick.table = 0xAFD40CA7;
        p.pick.count = 384;
        p.pick.bits[0] = 0x81;
        p.pick.bits[47] = 0x80;
        size_t n = encode_payload(p, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        p.pick.avail[0] = 0x7E;
        p.pick.avail[47] = 0x01;
        size_t n7 = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n7 == n && n == pickups_msg_size(384) && n == 3 + 10 + 2 * 48 &&
                   parse_payload(buf, n, Role::Host, &q) && q.pick.count == 384 &&
                   q.pick.bits[0] == 0x81 && q.pick.bits[47] == 0x80 && q.pick.avail[0] == 0x7E &&
                   q.pick.avail[47] == 0x01 &&
                   encode_payload(q, Role::Host, again, sizeof again) == n &&
                   !memcmp(again, buf, n),
               "PICKUPS round trip (384 pickups, 48 bytes of taken and 48 of there to be taken)");
        p.pick.avail[0] = 0xFF; // pickup 0: taken and there
        EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0,
               "a pickup both taken and there refused (encoder)");
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        p.pick.avail[0] = 0x7E;
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        {
            uint8_t m[kMaxPayload];
            memcpy(m, buf, n);
            m[3 + 10 + 48] |= 0x01; // avail bit 0 over taken bit 0
            EXPECT(!parse_payload(m, n, Role::Host, &q),
                   "a pickup both taken and there refused (parser)");
        }
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_payload(p, Role::Client, buf, sizeof buf) == 0,
               "PICKUPS from the guest refused (parser and encoder)");
        p.pick.count = 381; // bit 383 is past it
        EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0, "a bit past the count refused (encoder)");
        p.pick.bits[47] = 0x10; // bit 380: inside
        p.pick.avail[47] = 0x01;
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n == 3 + 10 + 2 * 48 && parse_payload(buf, n, Role::Host, &q),
               "a count that is not a multiple of 8");
        uint8_t m[kMaxPayload];
        memcpy(m, buf, n);
        m[n - 1] |= 0x20; // bit 381 of the second array, past the count
        EXPECT(!parse_payload(m, n, Role::Host, &q), "a bit past the count refused (parser)");
        memcpy(m, buf, n);
        m[3 + 10 + 47] |= 0x20; // bit 381 of the first
        EXPECT(!parse_payload(m, n, Role::Host, &q), "a taken bit past the count refused (parser)");
        memcpy(m, buf, n);
        m[11] = 0;
        m[12] = 0; // a count of 0
        EXPECT(!parse_payload(m, n, Role::Host, &q), "a count of 0 refused");
        memcpy(m, buf, n);
        m[11] = 0x01;
        m[12] = 0x04; // 1025
        EXPECT(!parse_payload(m, n, Role::Host, &q), "a count past 1024 refused");
        EXPECT(!parse_payload(buf, n - 1, Role::Host, &q), "PICKUPS cut short refused");
        p.pick.count = kMaxPickups;
        memset(p.pick.bits, 0xFF, sizeof p.pick.bits);
        memset(p.pick.avail, 0, sizeof p.pick.avail);
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n == pickups_msg_size(kMaxPickups) && parse_payload(buf, n, Role::Host, &q) &&
                   q.pick.bits[127] == 0xFF,
               "1024 pickups, all taken");
    }
    // PROGRESS (protocol 7): host only, 20 bytes, each field in its range.
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PROGRESS;
        p.prog.tokens = kMaxTokens;
        p.prog.shiny = kMaxShiny;
        p.prog.range = kMaxRangeIdx;
        p.prog.unused = 4;
        p.prog.spent = -(int8_t)kMaxRange;
        for (unsigned i = 0; i < kPowerUps; i++)
            p.prog.powerup[i] = i < kMoves ? 2 : 3;
        p.prog.chests = kMaxChests;
        size_t n = encode_payload(p, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        EXPECT(n == progress_msg_size() && n == 3 + kProgressSize &&
                   parse_payload(buf, n, Role::Host, &q) && q.prog.tokens == kMaxTokens &&
                   q.prog.shiny == kMaxShiny && q.prog.range == kMaxRangeIdx &&
                   q.prog.unused == 4 && q.prog.powerup[9] == 3 && q.prog.chests == kMaxChests &&
                   encode_payload(q, Role::Host, again, sizeof again) == n &&
                   !memcmp(again, buf, n),
               "PROGRESS round trip at every field's limit (%zu bytes)", n);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) &&
                   encode_payload(p, Role::Client, buf, sizeof buf) == 0,
               "PROGRESS from the guest refused (parser and encoder)");
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        // Each field one past its limit, through the parser (offsets in the
        // body: tokens 0, shiny 2, range 6, unused 7, spent 8, moves 9-18,
        // chests 19).
        struct Over
        {
            size_t at;
            uint8_t v;
            const char* what;
        };
        const Over over[] = { { 0, 0xE8, "tokens 1000" },
                              { 1, 0xFF, "tokens 65535" },
                              { 6, kMaxRangeIdx + 1, "upgrade points earned 15" },
                              { 7, kMaxRange + 1, "upgrade points left" },
                              { 8, kMaxRange + 1, "upgrade points spent" },
                              { 8, (uint8_t)(-(int)kMaxRange - 1),
                                "upgrade points spent below -15" },
                              { 9, 3, "a move's level 3" },
                              { 16, 3, "the last move's level 3" },
                              { 17, 4, "SpongeBob's health 4" },
                              { 18, 4, "Patrick's health 4" },
                              { 19, kMaxChests + 1, "chests" } };
        bool all = true;
        for (const Over& o : over)
        {
            uint8_t m[kMaxPayload];
            memcpy(m, buf, n);
            if (o.at == 0)
            {
                m[3] = 0xE8;
                m[4] = 0x03; // 1000
            }
            else
            {
                m[3 + o.at] = o.v;
            }
            if (parse_payload(m, n, Role::Host, &q))
            {
                all = false;
                printf("  accepted: %s\n", o.what);
            }
        }
        EXPECT(all, "PROGRESS: every field past its range refused");
        {
            // Any shiny count (kMaxShiny): gameplay.manliness_max lets the host's pass 99,999.
            uint8_t big[kMaxPayload];
            memcpy(big, buf, n);
            big[5] = 0xA0;
            big[6] = 0x86;
            big[7] = 0x01;
            big[8] = 0x00; // 100000
            bool ok = parse_payload(big, n, Role::Host, &q) && q.prog.shiny == 100000u;
            memset(big + 5, 0xFF, 4);
            ok = ok && parse_payload(big, n, Role::Host, &q) && q.prog.shiny == 0xFFFFFFFFu;
            EXPECT(ok, "PROGRESS shiny objects 100000 and 2^32-1 taken (manliness_max)");
        }
        uint8_t m[kMaxPayload];
        memcpy(m, buf, n);
        m[3 + 6] = 15;
        EXPECT(!parse_payload(m, n, Role::Host, &q),
               "PROGRESS upgrade points earned 15 refused (the game's table has 14)");
        memcpy(m, buf, n);
        m[1] = (uint8_t)(kProgressSize - 1);
        EXPECT(!parse_payload(m, n - 1, Role::Host, &q), "PROGRESS a byte short refused");
        memcpy(m, buf, n);
        m[1] = (uint8_t)(kProgressSize + 1);
        m[n] = 0;
        EXPECT(!parse_payload(m, n + 1, Role::Host, &q), "PROGRESS a byte long refused");
        p.prog.powerup[2] = 3;
        EXPECT(encode_payload(p, Role::Host, buf, sizeof buf) == 0,
               "PROGRESS past a range refused (encoder)");
    }
    // COUNTERS (protocol 7): host only; the table's counters (0-32) and text
    // boxes (0-8), not both none; entries ascending, each below the table's
    // counters, each value within +-9999; a text per box, 0-16.
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_COUNTERS;
        p.cnt.scene = kBB02;
        p.cnt.table = 0xC7A16113;
        p.cnt.counters = kMaxCounters;
        p.cnt.boxes = kMaxTextBoxes;
        p.cnt.count = kMaxCounters;
        for (unsigned i = 0; i < kMaxCounters; i++)
        {
            p.cnt.e[i].index = (uint8_t)i;
            p.cnt.e[i].value = (int16_t)(i % 2 ? kCounterLimit : -(int)kCounterLimit);
        }
        for (unsigned i = 0; i < kMaxTextBoxes; i++)
            p.cnt.text[i] = (uint8_t)(i % 2 ? kMaxBoxTexts : 0);
        size_t n = encode_payload(p, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        EXPECT(n == counters_msg_size(kMaxCounters, kMaxTextBoxes) && n == 3 + 11 + 3 * 32 + 8 &&
                   parse_payload(buf, n, Role::Host, &q) && q.cnt.count == kMaxCounters &&
                   q.cnt.e[31].index == 31 && q.cnt.e[31].value == (int16_t)kCounterLimit &&
                   q.cnt.e[0].value == -(int16_t)kCounterLimit && q.cnt.text[7] == kMaxBoxTexts &&
                   encode_payload(q, Role::Host, again, sizeof again) == n &&
                   !memcmp(again, buf, n),
               "COUNTERS round trip at every field's limit (%zu bytes)", n);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) &&
                   encode_payload(p, Role::Client, buf, sizeof buf) == 0,
               "COUNTERS from the guest refused (parser and encoder)");
        // A small one: AM01's table (6 counters, 2 boxes), one count that
        // changed, the boxes' texts. Body offsets: scene 0, table 4, counters
        // 8, boxes 9, count 10, entries from 11 (index, value lo, value hi),
        // the boxes' texts after them.
        payload_clear(&p);
        p.has = HAS_COUNTERS;
        p.cnt.scene = kBB02;
        p.cnt.table = 0xC7A16113;
        p.cnt.counters = 6;
        p.cnt.boxes = 2;
        p.cnt.count = 2;
        p.cnt.e[0].index = 1;
        p.cnt.e[0].value = 7;
        p.cnt.e[1].index = 4;
        p.cnt.e[1].value = 29;
        p.cnt.text[0] = 3;
        n = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n == counters_msg_size(2, 2) && parse_payload(buf, n, Role::Host, &q) &&
                   q.cnt.e[1].value == 29 && q.cnt.text[0] == 3 && q.cnt.text[1] == 0,
               "COUNTERS of two changed counts and two boxes (%zu bytes)", n);
        struct Bad
        {
            size_t at;
            uint8_t v;
            const char* what;
        };
        const Bad bad[] = { { 0, 'b', "a scene that is no level ID" },
                            { 8, kMaxCounters + 1, "counters 33" },
                            { 9, kMaxTextBoxes + 1, "text boxes 9" },
                            { 10, 7, "more entries than counters" },
                            { 11, 6, "an entry's index past the table" },
                            { 14, 1, "an index again (not ascending)" },
                            { 14, 0, "indices descending" },
                            { 12, 0x10, "a value 10000 (0x2710)" },
                            { 12, 0xF0, "a value -10000 (0xD8F0)" },
                            { 17, kMaxBoxTexts + 1, "a box's text 17" },
                            { 18, 0xFF, "the last box's text 255" } };
        bool all = true;
        for (const Bad& o : bad)
        {
            uint8_t m[kMaxPayload];
            memcpy(m, buf, n);
            m[3 + o.at] = o.v;
            if (o.at == 12 && o.v == 0x10)
                m[3 + 13] = 0x27; // 10000
            if (o.at == 12 && o.v == 0xF0)
                m[3 + 13] = 0xD8; // -10000
            if (parse_payload(m, n, Role::Host, &q))
            {
                all = false;
                printf("  accepted: %s\n", o.what);
            }
        }
        EXPECT(all, "COUNTERS: every field past its range refused");
        {
            uint8_t m[kMaxPayload];
            memcpy(m, buf, n);
            m[3 + 8] = 0;
            m[3 + 9] = 0;
            m[3 + 10] = 0;
            m[1] = (uint8_t)(kCountersHeaderSize); // no entries, no boxes
            EXPECT(!parse_payload(m, 3 + kCountersHeaderSize, Role::Host, &q),
                   "COUNTERS of no counters and no boxes refused");
            memcpy(m, buf, n);
            m[1] = (uint8_t)(n - 3 - 1);
            EXPECT(!parse_payload(m, n - 1, Role::Host, &q), "COUNTERS a byte short refused");
            memcpy(m, buf, n);
            m[1] = (uint8_t)(n - 3 + 1);
            m[n] = 0;
            EXPECT(!parse_payload(m, n + 1, Role::Host, &q), "COUNTERS a byte long refused");
        }
        static Payload w;
        w = p;
        w.cnt.e[1].value = (int16_t)(kCounterLimit + 1);
        EXPECT(encode_payload(w, Role::Host, buf, sizeof buf) == 0,
               "COUNTERS past a range refused (encoder)");
        w = p;
        w.cnt.text[2] = 1; // a third box in a table of two
        EXPECT(encode_payload(w, Role::Host, buf, sizeof buf) == 0,
               "COUNTERS with a text past its boxes refused (encoder)");
        // Merging what came before the game took it: the same table's
        // counts together, the newer's where both have one; another
        // table's replaces it.
        Counters a = p.cnt, b = p.cnt;
        b.count = 2;
        b.e[0].index = 0;
        b.e[0].value = 30;
        b.e[1].index = 4;
        b.e[1].value = 28;
        b.text[0] = 0;
        counters_merge(&a, b);
        EXPECT(a.count == 3 && a.e[0].index == 0 && a.e[0].value == 30 && a.e[1].index == 1 &&
                   a.e[1].value == 7 && a.e[2].index == 4 && a.e[2].value == 28 && a.text[0] == 0 &&
                   counters_valid(a),
               "COUNTERS merged: indices 0, 1, 4 with the newer's 28");
        b.table ^= 1;
        b.count = 1;
        counters_merge(&a, b);
        EXPECT(a.table == b.table && a.count == 1, "COUNTERS of another table replace the older");
    }
    // The largest datagram the host builds: a state, the snapshot budget less
    // what the events, PICKUPS, PROGRESS and COUNTERS take, 8 damage events,
    // its acknowledgement, PICKUPS of 1024, PROGRESS, the fullest COUNTERS, a
    // ping, a pong and a STALL.
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_SNAPSHOT | HAS_EVENT | HAS_REL_ACK | HAS_PING | HAS_PONG |
                HAS_STALL | HAS_PICKUPS | HAS_PROGRESS | HAS_COUNTERS;
        p.pstate = good_state(0);
        p.ev_first = 1;
        p.ev_count = kMaxEventsPerMsg;
        for (unsigned i = 0; i < kMaxEventsPerMsg; i++) p.ev[i] = good_event(EV_DAMAGE);
        p.rel_ack = 1;
        p.ping = p.pong = 1;
        p.stall_ms = 1;
        p.pick.scene = kBB02;
        p.pick.count = kMaxPickups;
        p.cnt.scene = kBB02;
        p.cnt.counters = kMaxCounters;
        p.cnt.boxes = kMaxTextBoxes;
        p.cnt.count = kMaxCounters;
        for (unsigned i = 0; i < kMaxCounters; i++)
            p.cnt.e[i].index = (uint8_t)i;
        size_t reserve = event_msg_size(p.ev, kMaxEventsPerMsg) + pickups_msg_size(kMaxPickups) +
                         progress_msg_size() + counters_msg_size(kMaxCounters, kMaxTextBoxes);
        good_snapshot(&p.snap, 1);
        // Fill the snapshot up to the budget less the reserve, as the builder does.
        size_t body = snapshot_size(p.snap);
        while (p.snap.count < kMaxSnapEntries && body + snap_entry_size(SE_POS | SE_ROT | SE_ANIM | SE_FLAGS) +
                                                     reserve <= kSnapBodyMax)
        {
            SnapEntry& se = p.snap.e[p.snap.count];
            se = p.snap.e[0];
            se.id = (uint16_t)(p.snap.e[p.snap.count - 1].id + 1);
            se.mask = SE_POS | SE_ROT | SE_ANIM | SE_FLAGS;
            p.snap.count++;
            body += snap_entry_size(se.mask);
        }
        p.snap.things = kMaxNetIds;
        size_t n = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && n <= kMaxPayload, "the fullest host datagram fits (%zu bytes, %u entries)", n,
               (unsigned)p.snap.count);
    }
    // EV_HIT's direction as the host uses it: a unit vector whatever length
    // the claim's has (a guest cannot knock an enemy further with a longer
    // one), none for all zero.
    {
        struct DirCase
        {
            int16_t d[3];
            float want[3];
        };
        const float r3 = 0.57735027f;
        const DirCase cases[] = {
            { { 32767, 0, 0 }, { 1.0f, 0.0f, 0.0f } },
            { { 0, -32767, 0 }, { 0.0f, -1.0f, 0.0f } },
            { { 32767, 32767, 32767 }, { r3, r3, r3 } },
            { { -32767, 32767, -32767 }, { -r3, r3, -r3 } },
            { { 1, 0, 0 }, { 1.0f, 0.0f, 0.0f } },
            { { 3, 4, 0 }, { 0.6f, 0.8f, 0.0f } },
            { { 0, 0, -1 }, { 0.0f, 0.0f, -1.0f } },
        };
        for (const DirCase& c : cases)
        {
            float u[3];
            bool have = hit_dir_unit(c.d, u);
            float len = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
            bool near = true;
            for (int k = 0; k < 3; k++)
                if (fabsf(u[k] - c.want[k]) > 1e-5f) near = false;
            EXPECT(have && near && fabsf(len - 1.0f) < 1e-5f, "hit direction %d %d %d is unit length (%.6f)",
                   (int)c.d[0], (int)c.d[1], (int)c.d[2], (double)len);
        }
        const int16_t zero[3] = { 0, 0, 0 };
        float u[3] = { 9.0f, 9.0f, 9.0f };
        EXPECT(!hit_dir_unit(zero, u) && u[0] == 0.0f && u[1] == 0.0f && u[2] == 0.0f,
               "an all-zero hit direction is none");
        // Every valid direction the parser lets through gives a finite unit vector.
        Rng dr = { 0xD1Cull };
        int bad = 0;
        for (int i = 0; i < 20000; i++)
        {
            int16_t d[3];
            for (int k = 0; k < 3; k++)
            {
                int v = (int)(dr.next() % 65535u) - 32767; // -32767..32767 (the parser refuses -32768)
                d[k] = (int16_t)(i % 7 == 0 ? (v % 3) : v);
            }
            bool any = d[0] != 0 || d[1] != 0 || d[2] != 0;
            float v3[3];
            bool have = hit_dir_unit(d, v3);
            float len = sqrtf(v3[0] * v3[0] + v3[1] * v3[1] + v3[2] * v3[2]);
            if (have != any || (have && !(fabsf(len - 1.0f) < 1e-5f)) || (!have && len != 0.0f)) bad++;
        }
        EXPECT(bad == 0, "20000 random hit directions: unit length or none (%d bad)", bad);
    }
}

// ---------------------------------------------------------------------------
// 3. The reliable layer (M3's events)

static std::vector<Event> sDelivered;
static void deliver(void*, const Event& e) { sDelivered.push_back(e); }

// M4 (docs/MULTIPLAYER.md 7): the level change, the start together, the
// shows, the players' looks.
static void test_m4_events()
{
    printf("[2d] M4 events: level, ready, go, show, look\n");
    uint8_t buf[kMaxPayload];
    static Payload q;
    const uint8_t types[5] = { EV_LEVEL, EV_READY, EV_GO, EV_SHOW, EV_LOOK };
    const Role sides[5] = { Role::Host, Role::Client, Role::Host, Role::Host, Role::Client };
    const size_t sizes[5] = { 5, 5, 5, 13, 8 };
    for (int k = 0; k < 5; k++)
    {
        GameEvent e = good_event(types[k]);
        Role other = sides[k] == Role::Host ? Role::Client : Role::Host;
        size_t n = encode_events(&e, 1, sides[k], buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + sizes[k] && event_size(types[k]) == sizes[k] &&
                  parse_payload(buf, n, sides[k], &q) && q.ev_count == 1 && q.ev[0].type == types[k] &&
                  q.ev[0].scene == e.scene && q.ev[0].id == e.id && q.ev[0].kind == e.kind &&
                  q.ev[0].level == e.level && q.ev[0].sub == e.sub && q.ev[0].table == e.table &&
                  encode_payload(q, sides[k], again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "M4 event type %d round trip from its side (%zu bytes)", (int)types[k], n);
        if (types[k] == EV_LOOK)
        {
            EXPECT(parse_payload(buf, n, other, &q) && encode_events(&e, 1, other, buf, sizeof buf) == n,
                   "EV_LOOK from either side");
        }
        else
        {
            EXPECT(!parse_payload(buf, n, other, &q) && encode_events(&e, 1, other, buf, sizeof buf) == 0,
                   "M4 event type %d refused from the other side (parser and encoder)", (int)types[k]);
        }
        // Every one of them names a level: scene 0 or bad bytes refused (LOOK
        // may say 0: not in a level).
        GameEvent z = e;
        z.scene = 0;
        size_t zn = encode_events(&z, 1, sides[k], buf, sizeof buf);
        EXPECT(types[k] == EV_LOOK ? zn > 0 && parse_payload(buf, zn, sides[k], &q) : zn == 0,
               "M4 event type %d with scene 0 (%s)", (int)types[k], types[k] == EV_LOOK ? "accepted" : "refused");
        EXPECT(!event_patched(e, sides[k], 1, 'b') && !event_patched(e, sides[k], 2, '-'),
               "M4 event type %d with a bad scene byte refused", (int)types[k]);
    }
    // EV_SHOW's fields (offsets: type 0, scene 1, table 5, id 9, kind 11, level 12).
    {
        GameEvent s = good_event(EV_SHOW);
        EXPECT(!event_patched(s, Role::Host, 10, 0x01), "a show id of 256 or more refused");
        EXPECT(event_patched(s, Role::Host, 9, 0xFF), "show id 255 accepted");
        EXPECT(!event_patched(s, Role::Host, 11, 0) && !event_patched(s, Role::Host, 11, SHOW_END),
               "a show kind of 0 or past the last refused");
        EXPECT(!event_patched(s, Role::Host, 12, 0x04) && !event_patched(s, Role::Host, 12, 0x80),
               "a cutscene start's unknown flag bits refused");
        EXPECT(event_patched(s, Role::Host, 12, SHOWF_MASK), "a cutscene start with both flags accepted");
        GameEvent end = s;
        end.kind = SHOW_CUTSCENE_END;
        EXPECT(encode_events(&end, 1, Role::Host, buf, sizeof buf) == 0, "flags on a show's end refused (encoder)");
        end.level = 0;
        EXPECT(encode_events(&end, 1, Role::Host, buf, sizeof buf) > 0, "a show's end without flags accepted");
        EXPECT(!event_patched(end, Role::Host, 12, 1), "flags on a show's end refused (parser)");
        GameEvent fly = end;
        fly.kind = SHOW_FLY_START;
        EXPECT(encode_events(&fly, 1, Role::Host, buf, sizeof buf) > 0 && !event_patched(fly, Role::Host, 12, 2),
               "a fly-through's start: no flags");
        GameEvent big = s;
        big.id = kMaxShows;
        EXPECT(encode_events(&big, 1, Role::Host, buf, sizeof buf) == 0, "a show id past the table refused (encoder)");
    }
    // EV_LOOK's fields (offsets: type 0, scene 1, character 5, SpongeBob's costume 6, Patrick's 7).
    {
        GameEvent l = good_event(EV_LOOK);
        EXPECT(!event_patched(l, Role::Client, 5, CHAR_END) && !event_patched(l, Role::Client, 5, 0xFF),
               "a look's unknown character refused");
        EXPECT(!event_patched(l, Role::Client, 6, kCostumeChoices) && !event_patched(l, Role::Client, 7, kCostumeChoices),
               "a costume past the last refused");
        EXPECT(event_patched(l, Role::Client, 6, kCostumeChoices - 1) && event_patched(l, Role::Client, 5, CHAR_SPONGEBOB),
               "the last costume, and SpongeBob, accepted");
        GameEvent bad = l;
        bad.sub = kCostumeChoices;
        EXPECT(encode_events(&bad, 1, Role::Host, buf, sizeof buf) == 0, "a costume past the last refused (encoder)");
        size_t n = encode_events(&l, 1, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "a look cut short refused");
    }
    // The receiver's look inbox: a backlog drained in one frame (a receiver
    // back from a stall) keeps the newest look, however many came; past the
    // rate they are counted, not dropped.
    {
        LookInbox in;
        look_inbox_reset(&in);
        const uint64_t t0 = 5000000000ull;
        unsigned overs = 0;
        bool changedAll = true;
        for (int i = 0; i < 20; i++)
        {
            GameEvent l = good_event(EV_LOOK);
            l.kind = (uint8_t)(i & 1);
            l.level = (uint8_t)(i % kCostumeChoices);
            l.sub = (uint8_t)((i / 2) % kCostumeChoices);
            bool over = false;
            changedAll = look_inbox_take(&in, l, t0, &over) && changedAll;
            overs += over ? 1 : 0;
        }
        EXPECT(in.known && in.character == 1 && in.costume[0] == 19 % kCostumeChoices &&
                   in.costume[1] == (19 / 2) % kCostumeChoices && changedAll,
               "20 looks drained at once: the newest is kept (character %d, costumes %d %d)", (int)in.character,
               (int)in.costume[0], (int)in.costume[1]);
        EXPECT(overs == 20 - kLooksPerSecond && in.over == overs, "looks past %d a second are counted (%u)",
               (int)kLooksPerSecond, overs);
        GameEvent same = good_event(EV_LOOK);
        same.kind = in.character;
        same.level = in.costume[0];
        same.sub = in.costume[1];
        same.scene = in.scene;
        bool over = true;
        EXPECT(!look_inbox_take(&in, same, t0 + 1000000000ull, &over) && !over,
               "a second later the same look again: no change, and in the rate");
        GameEvent bad = same;
        bad.sub = kCostumeChoices;
        EXPECT(!look_inbox_take(&in, bad, t0 + 1000000001ull, NULL) && in.costume[1] == same.sub,
               "a look with a costume past the last is not taken");
        look_inbox_reset(&in);
        EXPECT(!in.known && in.over == 0, "a new session forgets the partner's look");
    }
    // The receiver's level signals (review): EV_READY and EV_GO are kept apart
    // from the inbox; an EV_LEVEL to a level forgets an EV_GO for that level
    // from an earlier visit (else the guest's next arrival there would start
    // without waiting), but not one for another level (still loading it).
    {
        LevelSignals ls;
        level_signals_reset(&ls);
        GameEvent go = good_event(EV_GO), lv = good_event(EV_LEVEL), rd = good_event(EV_READY);
        go.scene = lv.scene = rd.scene = 'D' << 24 | 'E' << 16 | '0' << 8 | '1';
        GameEvent other = lv;
        other.scene = 'B' << 24 | 'B' << 16 | '0' << 8 | '1';
        EXPECT(level_signals_take(&ls, go) && ls.go_scene == go.scene && level_signals_take(&ls, rd) &&
                   ls.ready_scene == rd.scene,
               "EV_GO and EV_READY are kept apart from the inbox");
        EXPECT(!level_signals_take(&ls, other) && ls.go_scene == go.scene,
               "an EV_LEVEL to another level keeps the EV_GO (and goes on to the inbox)");
        EXPECT(!level_signals_take(&ls, lv) && ls.go_scene == 0 && ls.ready_scene == rd.scene,
               "an EV_LEVEL to the EV_GO's own level forgets that stale EV_GO");
        EXPECT(level_signals_take(&ls, go) && ls.go_scene == go.scene, "the trip's own EV_GO after it is kept");
        GameEvent look = good_event(EV_LOOK), show = good_event(EV_SHOW);
        EXPECT(!level_signals_take(&ls, look) && !level_signals_take(&ls, show) && ls.go_scene == go.scene,
               "other events go on to the inbox and change nothing");
        level_signals_reset(&ls);
        EXPECT(ls.go_scene == 0 && ls.ready_scene == 0, "a new session forgets the level signals");
    }
    // A full message of M4 events among M3's, from the host.
    {
        GameEvent many[kMaxEventsPerMsg];
        const uint8_t hostTypes[4] = { EV_LEVEL, EV_GO, EV_SHOW, EV_DAMAGE };
        for (unsigned i = 0; i < kMaxEventsPerMsg; i++) many[i] = good_event(hostTypes[i % 4]);
        many[3].type = EV_LOOK;
        many[3] = good_event(EV_LOOK);
        size_t n = encode_events(many, kMaxEventsPerMsg, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && n == event_msg_size(many, kMaxEventsPerMsg) && parse_payload(buf, n, Role::Host, &q) &&
                   q.ev_count == kMaxEventsPerMsg && q.ev[3].type == EV_LOOK && q.ev[2].type == EV_SHOW,
               "8 mixed M3 and M4 events from the host (%zu bytes)", n);
    }
}

// ---------------------------------------------------------------------------
// 2e. Protocol 8: one build ID on every platform, the version code, join codes

static void test_identity()
{
    printf("[2e] protocol 8 to 21: the build ID, the version code, join codes\n");
    EXPECT(kProtoVersion == 21, "protocol version %u", (unsigned)kProtoVersion);

    // Known answers: SHA-256 of "tssm-coop build/2 <id> proto 21[ test-salt]".
    uint8_t id[kBuildIdSize];
    build_id("unknown", false, id);
    EXPECT(hex(id, kBuildIdSize) == "11783767905c58d0b8821de539e1cf86",
           "the ID of an unknown build: %s", hex(id, kBuildIdSize).c_str());
    build_id("unknown", true, id);
    EXPECT(hex(id, kBuildIdSize) == "bdf272a52c8565e30b3382b4b96cf754", "the test salt's: %s",
           hex(id, kBuildIdSize).c_str());
    build_id("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", false, id);
    EXPECT(hex(id, kBuildIdSize) == "bdb71f1dc0859e4e7bf133ec870d3a0c", "a fingerprint's: %s",
           hex(id, kBuildIdSize).c_str());
    char code[9];
    version_code(id, code);
    EXPECT(strcmp(code, "bdb71f1d") == 0, "its version code: %s", code);

    // This build's: tools/coop_id.cmake's own SHA-256 of the same text gives
    // the code the Co-op tab shows.
    build_id(TSSM_COOP_ID, false, id);
    version_code(id, code);
    EXPECT(TSSM_COOP_PROTO == kProtoVersion && strcmp(code, TSSM_COOP_CODE) == 0,
           "this build's code %s, coop_id.cmake's %s (protocol %d)", code, TSSM_COOP_CODE,
           TSSM_COOP_PROTO);
    EXPECT(strlen(TSSM_COOP_ID) == 64 || strcmp(TSSM_COOP_ID, "unknown") == 0, "fingerprint %s",
           TSSM_COOP_ID);

    // Join codes: O, I and L are read as 0, 1 and 1.
    struct
    {
        const char* in;
        const char* out;
    } good[] = {
        { "K7QX-M2PD-9TRW", "K7QXM2PD9TRW" },
        { "k7qx m2pd\t9trw", "K7QXM2PD9TRW" },
        { "o1il-OIL0 lL", "0111011011" },
        { "BOIL", "B011" },
        { "uvwxyz", "UVWXYZ" },
        { "a_b.c!", "A_B.C!" }, // a typed password keeps its other characters
    };
    for (const auto& g : good)
    {
        char out[kMaxPassword + 1];
        bool ok = normalize_code(g.in, out, sizeof out);
        EXPECT(ok && strcmp(out, g.out) == 0, "\"%s\" -> \"%s\"", g.in, ok ? out : "(refused)");
    }
    char a[kMaxPassword + 1], b[kMaxPassword + 1];
    EXPECT(normalize_code("K7QX-M2PD-9TR0", a, sizeof a) &&
               normalize_code("k7qx m2pd 9tro", b, sizeof b) && strcmp(a, b) == 0,
           "an O typed for a 0 opens the game");
    char out[kMaxPassword + 1];
    EXPECT(!normalize_code("", out, sizeof out) && !normalize_code(" - -\t", out, sizeof out),
           "nothing but separators is refused");
    std::string longest(kMaxPassword, 'k');
    EXPECT(normalize_code(longest.c_str(), out, sizeof out) && strlen(out) == kMaxPassword,
           "63 characters");
    std::string over(kMaxPassword + 1, 'k');
    EXPECT(!normalize_code(over.c_str(), out, sizeof out), "64 characters are refused");
    char small[5];
    memset(small, 'x', sizeof small);
    bool zeroed = !normalize_code("ABCDEFG", small, sizeof small);
    for (size_t i = 0; i < sizeof small; i++)
        zeroed = zeroed && small[i] == 0;
    EXPECT(zeroed, "a code too long for the buffer is refused and nothing of it is left");
}

// ---------------------------------------------------------------------------
// 2f. Protocol 9: the level block (docs/MULTIPLAYER.md 15.2), its events, the
// block checker

static void good_block(LevelBlock* b)
{
    memset(b, 0, sizeof *b);
    b->scene = kBB02;
    b->req = 3;
    b->layout = 0xC0DE5EED;
    b->flags = LB_HAS;
    for (size_t i = 0; i < kBlockWords; i++)
        b->w[i] = (uint32_t)(0x9E3779B9u * (i + 1));
    b->w[0] |= 1; // there is one
}

static size_t encode_block(const LevelBlock& b, Role from, uint8_t* out, size_t cap)
{
    static Payload p;
    payload_clear(&p);
    p.has = HAS_LEVEL_BLOCK;
    p.blk = b;
    return encode_payload(p, from, out, cap);
}

// The game's own writes (xserializer.cpp), for building blocks to check: bit
// t is bit t % 32 of word t / 32; a bit field low bit first; a value of
// `bytes` bytes most significant byte first, each byte low bit first.
struct BlockWriter
{
    uint32_t w[kBlockWords];
    size_t t = 0;
    BlockWriter() { memset(w, 0, sizeof w); }
    void bit(uint32_t v)
    {
        if (t < kBlockBits && (v & 1))
            w[t >> 5] |= 1u << (t & 31);
        t++;
    }
    void field(uint32_t v, int n)
    {
        for (int i = 0; i < n; i++)
            bit(v >> i);
    }
    void value(uint32_t v, int bytes)
    {
        for (int k = 0; k < bytes; k++)
        {
            uint32_t byte = (v >> (8 * (bytes - 1 - k))) & 0xFF;
            for (int i = 0; i < 8; i++)
                bit(byte >> i);
        }
    }
    void f32(float f)
    {
        uint32_t u;
        memcpy(&u, &f, 4);
        value(u, 4);
    }
};

// One of each kind, as a level lists its persistent things.
static const PersistThing kThings[] = {
    { PK_DISPATCHER, 30, 0x14aca37f, 0.0f }, { PK_ENT, 7, 0x0b0ca25e, 0.0f },
    { PK_PICKUP, 8, 0x10000001, 0.0f },      { PK_TIMER, 17, 0x10000002, 5.0f },
    { PK_COUNTER, 19, 0x10000003, 0.0f },    { PK_BUTTON, 24, 0xdd7812d7, 0.0f },
    { PK_TASKBOX, 54, 0x10000004, 0.0f },    { PK_TELEBOX, 55, 0x10000005, 0.0f },
    { PK_RACETIMER, 70, 0x10000006, 0.0f },  { PK_BASE, 23, 0x10000007, 0.0f },
    { PK_NONE, 43, 0x10000008, 0.0f },       { PK_DISPATCHER, 30, 0x534089b6, 0.0f },
};
static const size_t kThingCount = sizeof(kThings) / sizeof(kThings[0]);

struct GoodValues
{
    uint32_t exists = 1;
    float offx = 0.0f, offy = -0.2f;
    uint32_t pickup = 0x81;
    uint32_t timer_state = 1;
    float timer_left = 4.5f;
    uint32_t counter_state = 0;
    int16_t count = -9999;
    uint32_t taskbox = 5;
    uint32_t telebox = 4;
    float best = 32768.0f;
};

static void write_block(BlockWriter& bw, const GoodValues& v)
{
    bw.bit(v.exists);
    bw.f32(v.offx);
    bw.f32(v.offy);
    bw.bit(1); // dispatcher 1: on
    bw.field(3, 2); // a trigger: enabled, shown
    bw.field(1, 2); // the pickup: enabled, hidden
    bw.field(v.pickup, 8);
    bw.bit(1);
    bw.bit(1); // the timer
    bw.value(v.timer_state, 1);
    bw.f32(v.timer_left);
    bw.bit(1); // the counter
    bw.value(v.counter_state, 1);
    bw.value((uint16_t)v.count, 2);
    bw.field(0xF, 4); // the button: enabled, shown, pressed, pushing
    bw.value(v.taskbox, 1);
    bw.field(7, 3); // the teleport box: enabled, shown, open
    bw.value(v.telebox, 4);
    bw.f32(v.best); // the race timer
    bw.bit(0); // a group, off
    // PK_NONE reads nothing
    bw.bit(0); // dispatcher 2: off
}

static uint8_t check_values(const GoodValues& v, uint8_t* on = nullptr, size_t* at = nullptr, size_t* bits = nullptr)
{
    BlockWriter bw;
    write_block(bw, v);
    return block_check(bw.w, kThings, kThingCount, on, at, bits);
}

static void test_level_block()
{
    printf("[2f] protocol 9: the level block, its events, the block checker\n");
    uint8_t buf[kMaxPayload];
    static Payload q;

    // The two events: from the guest only, each field's rule.
    const uint8_t types[2] = { EV_LEVEL_STATE_REQ, EV_LEVEL_STATE_ACK };
    const size_t sizes[2] = { 7, 8 };
    for (int k = 0; k < 2; k++)
    {
        GameEvent e;
        memset(&e, 0, sizeof e);
        e.type = types[k];
        e.scene = kBB02;
        e.id = 65535;
        e.kind = types[k] == EV_LEVEL_STATE_ACK ? LBA_REFUSED : 0;
        size_t n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + sizes[k] && event_size(types[k]) == sizes[k] &&
                  parse_payload(buf, n, Role::Client, &q) && q.ev_count == 1 && q.ev[0].type == types[k] &&
                  q.ev[0].scene == kBB02 && q.ev[0].id == 65535 && q.ev[0].kind == e.kind &&
                  encode_payload(q, Role::Client, again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "protocol 9 event %d round trip from the guest (%zu bytes)", (int)types[k], n);
        EXPECT(!parse_payload(buf, n, Role::Host, &q) && encode_events(&e, 1, Role::Host, buf, sizeof buf) == 0,
               "protocol 9 event %d refused from the host (parser and encoder)", (int)types[k]);
        GameEvent z = e;
        z.id = 0;
        EXPECT(encode_events(&z, 1, Role::Client, buf, sizeof buf) == 0 && !event_patched(z, Role::Client, 5, 0),
               "protocol 9 event %d with request number 0 refused", (int)types[k]);
        EXPECT(!event_patched(e, Role::Client, 1, 'b') && !event_patched(e, Role::Client, 4, 0),
               "protocol 9 event %d with a bad scene refused", (int)types[k]);
        n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "protocol 9 event %d cut short refused",
               (int)types[k]);
    }
    {
        GameEvent a;
        memset(&a, 0, sizeof a);
        a.type = EV_LEVEL_STATE_ACK;
        a.scene = kBB02;
        a.id = 9;
        a.kind = LBA_TAKEN;
        EXPECT(event_patched(a, Role::Client, 7, LBA_REFUSED) && !event_patched(a, Role::Client, 7, 0) &&
                   !event_patched(a, Role::Client, 7, LBA_END) && !event_patched(a, Role::Client, 7, 0xFF),
               "an acknowledgement's answer: taken or refused, nothing else");
    }
    // LEVEL_BLOCK: exactly 411 bytes, from the host only, canonical.
    {
        static LevelBlock b;
        good_block(&b);
        size_t n = encode_block(b, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        EXPECT(n == level_block_msg_size() && n == 414 && kLevelBlockSize == 411 && parse_payload(buf, n, Role::Host, &q) &&
                   q.has == HAS_LEVEL_BLOCK && !memcmp(&q.blk, &b, sizeof b) &&
                   encode_payload(q, Role::Host, again, sizeof again) == n && !memcmp(again, buf, n),
               "a level block round trip (%zu bytes)", n);
        // Each word goes little-endian: the second word at offset 3 + 11 + 4.
        EXPECT(buf[3 + 11 + 4] == (uint8_t)b.w[1] && buf[3 + 11 + 7] == (uint8_t)(b.w[1] >> 24),
               "the block's words little-endian on the wire");
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_block(b, Role::Client, buf, sizeof buf) == 0,
               "a level block from the guest refused (parser and encoder)");
        n = encode_block(b, Role::Host, buf, sizeof buf);
        EXPECT(!parse_payload(buf, n - 1, Role::Host, &q), "a level block cut short refused");
        // One byte too long, its length saying so.
        uint8_t longer[kMaxPayload];
        memcpy(longer, buf, n);
        longer[n] = 0;
        longer[1] = (uint8_t)(kLevelBlockSize + 1);
        longer[2] = (uint8_t)((kLevelBlockSize + 1) >> 8);
        EXPECT(!parse_payload(longer, n + 1, Role::Host, &q), "a level block one byte long refused");
        auto patched = [&](size_t at, uint8_t v) {
            size_t m = encode_block(b, Role::Host, buf, sizeof buf);
            buf[3 + at] = v;
            return parse_payload(buf, m, Role::Host, &q);
        };
        EXPECT(!patched(0, 'b') && !patched(3, 0x01), "a level block for no level refused");
        EXPECT(patched(4, 7) && patched(5, 0x80), "other request numbers accepted");
        {
            LevelBlock z = b;
            z.req = 0;
            EXPECT(encode_block(z, Role::Host, buf, sizeof buf) == 0, "request number 0 refused (encoder)");
            size_t m = encode_block(b, Role::Host, buf, sizeof buf);
            buf[3 + 4] = 0;
            buf[3 + 5] = 0;
            EXPECT(m > 0 && !parse_payload(buf, m, Role::Host, &q), "request number 0 refused (parser)");
        }
        EXPECT(!patched(10, 0x02) && !patched(10, 0x81), "unknown block flags refused");
        // With a block: its first bit (the block's own "there is one") set.
        EXPECT(!patched(11, (uint8_t)(b.w[0] & ~1u)), "a block whose first bit says there is none refused");
        // Without one: every word zero.
        static LevelBlock none;
        memset(&none, 0, sizeof none);
        none.scene = kBB02;
        none.req = 1;
        size_t m = encode_block(none, Role::Host, buf, sizeof buf);
        EXPECT(m == 414 && parse_payload(buf, m, Role::Host, &q) && q.blk.flags == 0, "\"none\" accepted");
        buf[3 + 11 + 399] = 0x80;
        EXPECT(!parse_payload(buf, m, Role::Host, &q), "\"none\" with a bit set refused");
        none.w[50] = 1;
        EXPECT(encode_block(none, Role::Host, buf, sizeof buf) == 0, "\"none\" with a bit set refused (encoder)");
        // In one payload with a state, events and a pickup table, as a host
        // could send it: it fits.
        static Payload big;
        payload_clear(&big);
        big.has = HAS_PSTATE | HAS_LEVEL_BLOCK | HAS_PICKUPS;
        big.pstate.slot = 0;
        big.pstate.scene = kBB02;
        big.pstate.health = 3;
        big.pick.scene = kBB02;
        big.pick.count = kMaxPickups;
        big.blk = b;
        size_t bn = encode_payload(big, Role::Host, buf, sizeof buf);
        EXPECT(bn > 0 && bn <= kMaxPayload && parse_payload(buf, bn, Role::Host, &q),
               "a level block beside a state and a full pickup table fits (%zu bytes)", bn);
        // On its own in a datagram, as the host's I/O thread sends it, it
        // reaches the guest's game: the session layer hands it on.
        static FuzzRig rig;
        bool up = rig.init();
        static Payload bp;
        payload_clear(&bp);
        bp.has = HAS_LEVEL_BLOCK;
        bp.blk = b;
        uint8_t pl[kMaxPayload];
        size_t pn = encode_payload(bp, Role::Host, pl, sizeof pl);
        uint8_t pkt[kMaxDatagram];
        size_t pm = session_seal(rig.host.session(), pl, pn, pkt, rig.now);
        uint64_t before = rig.blocks_delivered;
        rig.client.on_datagram(rig.host_addr, pkt, pm, rig.now);
        EXPECT(up && pn > 0 && pm > 0 && rig.blocks_delivered == before + 1 &&
                   rig.client.state() == ClientState::Connected,
               "a level block alone in a datagram reaches the guest's game");
    }

    // The checker: every kind as zSceneLoad reads it.
    {
        uint8_t on[kThingCount];
        size_t at = 99, bits = 0;
        GoodValues v;
        EXPECT(check_values(v, on, &at, &bits) == BF_OK && at == kThingCount && on[0] == 1 && on[11] == 0 &&
                   on[1] == 0 && bits == 1 + 64 + 1 + 2 + 11 + 41 + 25 + 4 + 8 + 35 + 32 + 1 + 0 + 1,
               "a good block: checked, dispatchers 1 and 0, %zu bits", bits);
        BlockWriter bw;
        write_block(bw, v);
        EXPECT(block_check(bw.w, kThings, kThingCount, nullptr, nullptr, nullptr) == BF_OK,
               "a good block without the reports");
        GoodValues outside = v;
        outside.telebox = 0;
        BlockWriter ow0;
        write_block(ow0, outside);
        EXPECT(!memcmp(bw.w, ow0.w, sizeof bw.w),
               "the teleport box's player state is set to 0 (outside), and nothing else changes");
        GoodValues g;
        g.exists = 0;
        EXPECT(check_values(g, nullptr, &at) == BF_EXISTS && at == kThingCount, "no block refused");
        g = v;
        g.offx = 0.25f;
        GoodValues g2 = v;
        g2.offy = std::numeric_limits<float>::quiet_NaN();
        GoodValues g3 = v;
        g3.offx = 0.2f;
        EXPECT(check_values(g) == BF_OFFSET && check_values(g2) == BF_OFFSET && check_values(g3) == BF_OK,
               "screen offsets: 0.25 and NaN refused, 0.2 accepted");
        g = v;
        g.pickup = 0x83;
        g2 = v;
        g2.pickup = 0x10;
        g3 = v;
        g3.pickup = 0x80;
        EXPECT(check_values(g, nullptr, &at) == BF_PICKUP && at == 2 && check_values(g2) == BF_OK &&
                   check_values(g3) == BF_OK,
               "a pickup in two states refused; in one, or none, accepted");
        g = v;
        g.timer_left = std::numeric_limits<float>::quiet_NaN();
        g2 = v;
        g2.timer_left = 6.5f; // the asset's 5 s and a second
        g3 = v;
        g3.timer_left = -10.5f;
        GoodValues g4 = v;
        g4.timer_state = 2;
        GoodValues g5 = v;
        g5.timer_left = -0.02f; // expired a frame ago
        GoodValues g6 = v;
        g6.timer_left = std::numeric_limits<float>::infinity();
        EXPECT(check_values(g, nullptr, &at) == BF_TIMER && at == 3 && check_values(g2) == BF_TIMER &&
                   check_values(g3) == BF_TIMER && check_values(g4) == BF_TIMER && check_values(g5) == BF_OK &&
                   check_values(g6) == BF_TIMER,
               "timers: NaN, infinity, past the asset's time, long expired and state 2 refused");
        g = v;
        g.count = 10000;
        g2 = v;
        g2.counter_state = 2;
        g3 = v;
        g3.count = 9999;
        EXPECT(check_values(g, nullptr, &at) == BF_COUNTER && at == 4 && check_values(g2) == BF_COUNTER &&
                   check_values(g3) == BF_OK,
               "counters: 10000 and state 2 refused, 9999 accepted");
        g = v;
        g.taskbox = 200;
        g2 = v;
        g2.taskbox = 6;
        g3 = v;
        g3.taskbox = 255;
        EXPECT(check_values(g, nullptr, &at) == BF_TASKBOX && at == 6 && check_values(g2) == BF_TASKBOX &&
                   check_values(g3) == BF_OK,
               "task boxes: 200 and 6 refused, 255 (none) accepted");
        g = v;
        g.telebox = 5;
        EXPECT(check_values(g, nullptr, &at) == BF_TELEBOX && at == 7, "a teleport box's player state 5 refused");
        g = v;
        g.best = std::numeric_limits<float>::infinity();
        g2 = v;
        g2.best = 100001.0f;
        EXPECT(check_values(g, nullptr, &at) == BF_RACETIMER && at == 8 && check_values(g2) == BF_RACETIMER,
               "a race timer's best time infinite or past 100000 refused");
        PersistThing odd[2] = { { PK_BASE, 1, 1, 0.0f }, { PK_END, 1, 2, 0.0f } };
        BlockWriter ow;
        ow.bit(1);
        EXPECT(block_check(ow.w, odd, 2, nullptr, &at, nullptr) == BF_KIND && at == 1, "a thing of no known kind");
        EXPECT(block_fault_text(BF_TIMER)[0] != 0 && block_fault_text(200)[0] != 0, "fault texts");
        // More than a block holds (DE01 reads past it): the game's reads
        // give 0 there, and so does the checker's, without reading past
        // the block.
        std::vector<PersistThing> many(400, PersistThing{ PK_PICKUP, 8, 0, 0.0f });
        BlockWriter mw;
        mw.bit(1);
        bits = 0;
        uint8_t got = block_check(mw.w, many.data(), many.size(), nullptr, &at, &bits);
        EXPECT(got == BF_OK && bits == 1 + 64 + 400 * 11,
               "400 pickups: read past the block as 0 (%d, %zu bits)", (int)got, bits);
        // The last pickup that fits: its state with two bits set past 3200 is not seen.
        std::vector<PersistThing> tail(300, PersistThing{ PK_PICKUP, 8, 0, 0.0f });
        BlockWriter tw;
        tw.bit(1);
        tw.f32(0.0f);
        tw.f32(0.0f);
        for (size_t i = 0; i < 300; i++)
        {
            tw.field(0, 2);
            tw.field(0x03, 8); // two states: refused wherever the game reads it
            tw.bit(0);
        }
        EXPECT(block_check(tw.w, tail.data(), tail.size(), nullptr, &at, nullptr) == BF_PICKUP && at == 0,
               "a pickup in two states, the first one");
        std::vector<PersistThing> many2(400, PersistThing{ PK_ENT, 7, 0, 0.0f });
        BlockWriter zw;
        zw.bit(1);
        EXPECT(block_check(zw.w, many2.data(), many2.size(), nullptr, &at, &bits) == BF_OK &&
                   bits == 1 + 64 + 800,
               "800 bits of things in a 3200-bit block: the bits the level reads counted (%zu)", bits);
    }

    // The layout hash: each thing's type and ID, in order.
    {
        uint32_t h = layout_hash(kThings, kThingCount);
        PersistThing t[kThingCount];
        memcpy(t, kThings, sizeof t);
        t[3].id ^= 1;
        uint32_t h1 = layout_hash(t, kThingCount);
        memcpy(t, kThings, sizeof t);
        t[5].type = 25;
        uint32_t h2 = layout_hash(t, kThingCount);
        memcpy(t, kThings, sizeof t);
        std::swap(t[0], t[1]);
        uint32_t h3 = layout_hash(t, kThingCount);
        memcpy(t, kThings, sizeof t);
        t[3].most = 99.0f;
        t[3].kind = PK_BASE;
        uint32_t h4 = layout_hash(t, kThingCount);
        EXPECT(h != h1 && h != h2 && h != h3 && h == h4 && layout_hash(t, 0) == 2166136261u,
               "the layout hash changes with an ID, a type and the order (not with how a thing is read)");
    }
}

// ---------------------------------------------------------------------------
// 2g. Protocol 9: the level's state table (docs/MULTIPLAYER.md 15.4)

static void good_state(LevelState* s, uint16_t things, uint8_t part, uint64_t pattern)
{
    memset(s, 0, sizeof *s);
    s->scene = kBB02;
    s->table = 0x5A7E7AB1;
    s->things = things;
    s->part = part;
    s->seq = 77;
    unsigned n = level_state_part_size(things, part);
    for (unsigned i = 0; i < n; i++)
        level_state_put(s, i, (uint8_t)((pattern >> ((i * 7) % 59)) & kStateFieldMask));
}

static size_t encode_state(const LevelState& s, Role from, uint8_t* out, size_t cap)
{
    static Payload p;
    payload_clear(&p);
    p.has = HAS_LEVEL_STATE;
    p.lst = s;
    return encode_payload(p, from, out, cap);
}

static void test_level_state()
{
    printf("[2g] protocol 9: the level's state table (LEVEL_STATE), the guest's rule\n");
    uint8_t buf[kMaxPayload];
    static Payload q;

    // Parts and sizes.
    EXPECT(level_state_parts(1) == 1 && level_state_parts(1024) == 1 && level_state_parts(1025) == 2 &&
               level_state_parts(2048) == 2 && kStateParts == 2,
           "a table of up to 1024 things in one part, up to 2048 in two");
    EXPECT(level_state_part_size(1025, 0) == 1024 && level_state_part_size(1025, 1) == 1 &&
               level_state_part_size(2048, 1) == 1024 && level_state_part_size(2048, 2) == 0 &&
               level_state_part_size(1024, 1) == 0 && level_state_part_size(2049, 0) == 0 &&
               level_state_part_size(13, 0) == 13,
           "each part's things; none past the last part or past 2048");
    EXPECT(level_state_msg_size(2048, 1) == 658 && level_state_msg_size(1025, 1) == 3 + 15 + 5 &&
               level_state_msg_size(13, 0) == 3 + 15 + 10,
           "a full part takes 658 bytes, one thing 23");

    // One thing's fields, in and out.
    {
        static LevelState s;
        memset(&s, 0, sizeof s);
        level_state_put(&s, 1023, 0xFF);
        level_state_put(&s, 9, SF_SOLID == 2 ? 0x04 : 0);
        EXPECT(level_state_get(s, 1023) == kStateFieldMask && level_state_get(s, 9) == 0x04 &&
                   level_state_get(s, 8) == 0 && s.bits[SF_SOLID][1] == 0x02 && s.bits[SF_ON][127] == 0x80,
               "a thing's fields: bit i %% 8 of byte i / 8 of each field's array; bits past the fields dropped");
        level_state_put(&s, 1023, 0);
        level_state_put(&s, 5000, 0x1F); // past a part: nothing
        EXPECT(level_state_get(s, 1023) == 0 && level_state_get(s, 5000) == 0, "cleared; past a part ignored");
    }

    // Round trips: a full second part of 2048, a part of 13 (padding bits).
    {
        static LevelState s;
        const uint16_t sizes[3][2] = { { 2048, 1 }, { 13, 0 }, { 1025, 1 } };
        for (int k = 0; k < 3; k++)
        {
            good_state(&s, sizes[k][0], (uint8_t)sizes[k][1], 0x6C8E9CF570932BD5ull + k);
            size_t n = encode_state(s, Role::Host, buf, sizeof buf);
            uint8_t again[kMaxPayload];
            bool ok = n == level_state_msg_size(s.things, s.part) && parse_payload(buf, n, Role::Host, &q) &&
                      q.has == HAS_LEVEL_STATE && !memcmp(&q.lst, &s, sizeof s) &&
                      encode_payload(q, Role::Host, again, sizeof again) == n && !memcmp(again, buf, n);
            EXPECT(ok, "a state part round trip: %d things, part %d (%zu bytes)", (int)s.things, (int)s.part, n);
        }
        good_state(&s, 13, 0, 0xFFFFFFFFFFFFFFFFull);
        size_t n = encode_state(s, Role::Host, buf, sizeof buf);
        // The header little-endian, then field 0's two bytes.
        EXPECT(n == 28 && buf[0] == MSG_LEVEL_STATE && buf[1] == 25 && buf[3 + 8] == 13 && buf[3 + 9] == 0 &&
                   buf[3 + 10] == 0 && buf[3 + 11] == 77 && buf[3 + 15] == 0xFF && buf[3 + 16] == 0x1F,
               "the wire layout: scene, table, things, part, seq, then each field's bytes");
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_state(s, Role::Client, buf, sizeof buf) == 0,
               "a state part from the guest refused (parser and encoder)");
        n = encode_state(s, Role::Host, buf, sizeof buf);
        EXPECT(!parse_payload(buf, n - 1, Role::Host, &q), "a state part cut short refused");
        uint8_t longer[kMaxPayload];
        memcpy(longer, buf, n);
        longer[n] = 0;
        longer[1] = (uint8_t)(n - 3 + 1);
        EXPECT(!parse_payload(longer, n + 1, Role::Host, &q), "a state part one byte long refused");
        // The length must be the header's part: 13 things with 1024 things' bits.
        static LevelState big;
        good_state(&big, 1024, 0, 0);
        size_t bn = encode_state(big, Role::Host, buf, sizeof buf);
        buf[3 + 8] = 13;
        buf[3 + 9] = 0;
        EXPECT(bn == 658 && !parse_payload(buf, bn, Role::Host, &q), "a part longer than its things say refused");
        auto patched = [&](size_t at, uint8_t v) {
            size_t m = encode_state(s, Role::Host, buf, sizeof buf);
            buf[3 + at] = v;
            return parse_payload(buf, m, Role::Host, &q);
        };
        EXPECT(!patched(0, 'b') && !patched(3, 0x01), "a state part for no level refused");
        EXPECT(patched(4, 0) && patched(7, 0xFF), "any table hash accepted by the parser (the game checks it)");
        EXPECT(!patched(8, 0) , "a table of 0 things refused");
        EXPECT(!patched(10, 1), "part 2 of 13 things refused");
        EXPECT(patched(11, 1) && patched(14, 0x80), "other sequence numbers accepted");
        {
            LevelState z = s;
            z.seq = 0;
            EXPECT(encode_state(z, Role::Host, buf, sizeof buf) == 0, "sequence 0 refused (encoder)");
            size_t m = encode_state(s, Role::Host, buf, sizeof buf);
            memset(buf + 3 + 11, 0, 4);
            EXPECT(m > 0 && !parse_payload(buf, m, Role::Host, &q), "sequence 0 refused (parser)");
        }
        // Things past 2048, and a part past the last, by the encoder.
        {
            LevelState z = s;
            z.things = 2049;
            z.part = 0;
            EXPECT(encode_state(z, Role::Host, buf, sizeof buf) == 0, "a table of 2049 things refused (encoder)");
            size_t m = encode_state(big, Role::Host, buf, sizeof buf);
            buf[3 + 8] = 0x01;
            buf[3 + 9] = 0x08; // 2049
            EXPECT(m > 0 && !parse_payload(buf, m, Role::Host, &q), "a table of 2049 things refused (parser)");
            z = big;
            z.part = 1;
            EXPECT(encode_state(z, Role::Host, buf, sizeof buf) == 0, "part 2 of a 1024-thing table refused");
        }
        // A bit past the part's last thing: refused in every field.
        for (unsigned f = 0; f < SF_COUNT; f++)
        {
            size_t m = encode_state(s, Role::Host, buf, sizeof buf);
            buf[3 + 15 + 2 * f + 1] |= 0x20; // thing 13 of 13 things
            bool parsed = parse_payload(buf, m, Role::Host, &q);
            LevelState z = s;
            z.bits[f][1] |= 0x20;
            EXPECT(!parsed && encode_state(z, Role::Host, buf, sizeof buf) == 0,
                   "field %u: a bit past the part's last thing refused (parser and encoder)", f);
        }
        // Beside a state and a full pickup table, as it is never sent, it
        // still fits; on its own in a datagram it reaches the guest's game.
        static Payload both;
        payload_clear(&both);
        both.has = HAS_PSTATE | HAS_LEVEL_STATE;
        both.pstate.slot = 0;
        both.pstate.scene = kBB02;
        both.pstate.health = 3;
        both.lst = big;
        size_t wn = encode_payload(both, Role::Host, buf, sizeof buf);
        EXPECT(wn > 0 && wn <= kMaxPayload && parse_payload(buf, wn, Role::Host, &q) &&
                   q.has == (HAS_PSTATE | HAS_LEVEL_STATE),
               "a full state part beside a player's state fits (%zu bytes)", wn);
        static FuzzRig rig;
        bool up = rig.init();
        static Payload sp;
        payload_clear(&sp);
        sp.has = HAS_LEVEL_STATE;
        sp.lst = big;
        uint8_t pl[kMaxPayload];
        size_t pn = encode_payload(sp, Role::Host, pl, sizeof pl);
        uint8_t pkt[kMaxDatagram];
        size_t pm = session_seal(rig.host.session(), pl, pn, pkt, rig.now);
        uint64_t before = rig.states_delivered;
        rig.client.on_datagram(rig.host_addr, pkt, pm, rig.now);
        EXPECT(up && pn == 658 && pm > 0 && rig.states_delivered == before + 1 &&
                   rig.client.state() == ClientState::Connected,
               "a state part alone in a datagram reaches the guest's game");
    }

    // The guest's rule (level_state_due).
    {
        static LevelState in;
        memset(&in, 0, sizeof in);
        in.scene = kBB02;
        in.table = 1;
        in.things = 6;
        in.part = 0;
        in.seq = 1;
        // Thing 0: a dispatcher (on only), the host on, this game off.
        // Thing 1: a button (on, shown, solid, active), the host pressed.
        // Thing 2: a platform, the host hidden and not solid, this game too.
        // Thing 3: a trigger the host has on and this game off (its own use).
        // Thing 4: a vent, the host's off; a field it does not use set.
        // Thing 5: a timer as the host has it, a field still due from before.
        const uint8_t use[6] = { 0x01, 0x0F, 0x07, 0x01, 0x11, 0x01 };
        const uint8_t host[6] = { 0x01, 0x0F, 0x01, 0x01, 0x11 | 0x04, 0x00 };
        const uint8_t cur[6] = { 0x00, 0x07, 0x01, 0x00, 0x01, 0x00 };
        for (unsigned i = 0; i < 6; i++)
            level_state_put(&in, i, host[i]);
        uint8_t seen[6] = { 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE };
        uint8_t due[6] = { 0, 0, 0, 0, 0, 0x01 };
        unsigned got = level_state_due(in, true, use, cur, seen, due);
        EXPECT(got == 4 && due[0] == 0x01 && due[1] == 0x08 && due[2] == 0 && due[3] == 0x01 && due[4] == 0x10 &&
                   due[5] == 0x01,
               "the first part in full: every used field that differs is due, an earlier one stays (%u)", got);
        EXPECT(seen[0] == 0x01 && seen[1] == 0x0F && seen[2] == 0x01 && seen[4] == 0x15 && seen[5] == 0,
               "the host's values kept as seen");
        // Next: this game changed thing 3 itself (off: it used the trigger);
        // the host changed thing 2 (shown) and nothing else.
        memset(due, 0, sizeof due);
        uint8_t cur2[6] = { 0x01, 0x0F, 0x01, 0x00, 0x11, 0x00 };
        level_state_put(&in, 2, 0x03);
        got = level_state_due(in, false, use, cur2, seen, due);
        EXPECT(got == 1 && due[2] == 0x02 && due[3] == 0 && seen[2] == 0x03,
               "then only what the host changed: this game's own change stays (%u)", got);
        // The host switches thing 3 off too: nothing to set (the field is due,
        // the guest finds it as the host has it when it sets it).
        level_state_put(&in, 3, 0x00);
        memset(due, 0, sizeof due);
        got = level_state_due(in, false, use, cur2, seen, due);
        EXPECT(got == 1 && due[3] == 0x01, "a host change is due even where this game has it already");
        // A field the kind does not use never comes due, however it flips.
        level_state_put(&in, 0, 0x1F);
        memset(due, 0, sizeof due);
        got = level_state_due(in, false, use, cur2, seen, due);
        EXPECT(got == 0 && due[0] == 0, "fields a kind does not use never come due");
    }
}

// Protocol 9 (docs/MULTIPLAYER.md 15.5): the guest's button presses, the
// host's answers, the host's rule.
static GameEvent good_press()
{
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = EV_PRESS;
    e.scene = kBB02;
    e.table = 0x54262255;
    e.id = 2047;
    e.bits = PB_THROW | PB_THROW_FRUIT;
    e.pos[0] = -5.0f;
    e.pos[1] = 8.25f;
    e.pos[2] = 37.5f;
    return e;
}

static PressFacts good_facts()
{
    PressFacts f;
    memset(&f, 0, sizeof f);
    f.level = f.in_table = f.button = true;
    f.takes = 0xD8; // SPIKEWALL_BUTTON_01's: the SpongeBowl, the cruise bubble, Patrick's throws
    f.character = CHAR_PATRICK;
    f.on = f.shown = f.solid = true;
    f.state = 0;
    f.placed = true;
    f.said = 1.0f;
    f.reach = 20.0f;
    f.rate = true;
    return f;
}

static void test_press()
{
    printf("[2h] protocol 9: the guest's button presses (EV_PRESS, EV_PRESS_ACK), the host's rule\n");
    uint8_t buf[kMaxPayload];
    static Payload q;

    // The two events, each from its own side only, round trips and layout.
    {
        GameEvent e = good_press();
        size_t n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + 27 && event_size(EV_PRESS) == 27 &&
                  parse_payload(buf, n, Role::Client, &q) && q.ev_count == 1 && q.ev[0].type == EV_PRESS &&
                  q.ev[0].scene == kBB02 && q.ev[0].table == e.table && q.ev[0].id == 2047 &&
                  q.ev[0].bits == e.bits && q.ev[0].pos[0] == -5.0f && q.ev[0].pos[1] == 8.25f &&
                  q.ev[0].pos[2] == 37.5f && encode_payload(q, Role::Client, again, sizeof again) == n &&
                  !memcmp(again, buf, n);
        EXPECT(ok, "a press round trip from the guest (%zu bytes)", n);
        const uint8_t* ev = buf + 3 + kEventHeaderSize;
        EXPECT(ev[0] == EV_PRESS && ev[1] == 'B' && ev[5] == 0x55 && ev[8] == 0x54 && ev[9] == 0xFF && ev[10] == 0x07 &&
                   ev[11] == 0xC0 && ev[12] == 0 && ev[14] == 0,
               "a press's wire layout: type, scene, table, place, attack bits (little-endian), place");
        EXPECT(!parse_payload(buf, n, Role::Host, &q) && encode_events(&e, 1, Role::Host, buf, sizeof buf) == 0,
               "a press refused from the host (parser and encoder)");
        n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "a press cut short refused");

        GameEvent a;
        memset(&a, 0, sizeof a);
        a.type = EV_PRESS_ACK;
        a.scene = kBB02;
        a.table = e.table;
        a.id = 2047;
        a.kind = PRA_PRESSED;
        n = encode_events(&a, 1, Role::Host, buf, sizeof buf);
        ok = n == 3 + kEventHeaderSize + 12 && event_size(EV_PRESS_ACK) == 12 && parse_payload(buf, n, Role::Host, &q) &&
             q.ev_count == 1 && q.ev[0].type == EV_PRESS_ACK && q.ev[0].table == a.table && q.ev[0].id == 2047 &&
             q.ev[0].kind == PRA_PRESSED && encode_payload(q, Role::Host, again, sizeof again) == n &&
             !memcmp(again, buf, n);
        EXPECT(ok, "an answer round trip from the host (%zu bytes)", n);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_events(&a, 1, Role::Client, buf, sizeof buf) == 0,
               "an answer refused from the guest (parser and encoder)");
        for (unsigned k = PRA_DONE; k < PRA_END; k++)
        {
            GameEvent b = a;
            b.kind = (uint8_t)k;
            EXPECT(encode_events(&b, 1, Role::Host, buf, sizeof buf) > 0 && press_answer_text((uint8_t)k) != NULL,
                   "answer %u accepted", k);
        }
        EXPECT(!event_patched(a, Role::Host, 11, 0) && !event_patched(a, Role::Host, 11, PRA_END) &&
                   !event_patched(a, Role::Host, 11, 0xFF) && event_patched(a, Role::Host, 11, PRA_DONE),
               "an answer: one of the rule's, nothing else");
        EXPECT(!event_patched(a, Role::Host, 10, 0x08) && event_patched(a, Role::Host, 10, 0x07),
               "an answer's place within the state table (2048 refused)");
        EXPECT(press_answer_text(0) != NULL && press_answer_text(PRA_END) != NULL && press_answer_text(0xFF) != NULL,
               "every answer has a text, also one of no known kind");
    }
    // A press's fields.
    {
        GameEvent e = good_press();
        EXPECT(!event_patched(e, Role::Client, 1, 'b') && !event_patched(e, Role::Client, 4, 0),
               "a press with a bad scene refused");
        EXPECT(!event_patched(e, Role::Client, 10, 0x08) && event_patched(e, Role::Client, 10, 0x00),
               "a press's place: below 2048");
        // The attack bits: not 0, nothing outside kPressBits.
        GameEvent z = e;
        z.bits = 0;
        EXPECT(encode_events(&z, 1, Role::Client, buf, sizeof buf) == 0, "a press with no attack bits refused (encoder)");
        GameEvent none = e;
        none.bits = PB_MELEE;
        EXPECT(!event_patched(none, Role::Client, 11, 0), "a press with no attack bits refused (parser)");
        const uint32_t bad[5] = { 0x200, 0x400, 0x10000, 0x40000, 0x80000000u };
        for (int k = 0; k < 5; k++)
        {
            GameEvent b = e;
            b.bits = bad[k];
            EXPECT(encode_events(&b, 1, Role::Client, buf, sizeof buf) == 0 && !event_valid(b, Role::Client),
                   "attack bits %05x refused", (unsigned)bad[k]);
        }
        EXPECT(!event_patched(e, Role::Client, 12, 0x04) && !event_patched(e, Role::Client, 14, 0x80) &&
                   !event_patched(e, Role::Client, 13, 0x01),
               "attack bits outside the presses' refused (parser: 0x400, 0x80000000, 0x10000)");
        const uint32_t each[11] = { PB_MELEE, PB_BOUNCE, PB_BASH,         PB_BOWL,  PB_CRUISE,   PB_BUNGEE,
                                    PB_THROW, PB_THROW_FRUIT, PB_SLAM, PB_BELLY, PB_CARTWHEEL };
        uint32_t all = 0;
        for (int k = 0; k < 11; k++)
        {
            GameEvent b = e;
            b.bits = each[k];
            all |= each[k];
            EXPECT(encode_events(&b, 1, Role::Client, buf, sizeof buf) > 0, "attack bit %05x accepted",
                   (unsigned)each[k]);
        }
        EXPECT(all == (uint32_t)kPressBits && (kPressBitsSpongeBob | kPressBitsPatrick) == (uint32_t)kPressBits,
               "the attack bits are the presses' all, each character's together");
        // The place: finite, within the world.
        const uint8_t nan[4] = { 0x00, 0x00, 0xC0, 0x7F }, inf[4] = { 0x00, 0x00, 0x80, 0x7F },
                      far[4] = { 0x00, 0x51, 0xC3, 0x47 }; // 100002
        for (int c = 0; c < 3; c++)
        {
            uint8_t m[kMaxPayload];
            size_t n = encode_events(&e, 1, Role::Client, m, sizeof m);
            size_t at = 3 + kEventHeaderSize + 15 + 4 * c;
            bool all3 = true;
            const uint8_t* vals[3] = { nan, inf, far };
            for (int v = 0; v < 3; v++)
            {
                uint8_t t[kMaxPayload];
                memcpy(t, m, n);
                memcpy(t + at, vals[v], 4);
                all3 = all3 && !parse_payload(t, n, Role::Client, &q);
            }
            EXPECT(n > 0 && all3, "a press's place %d: NaN, infinite and past the world refused", c);
        }
        // Eight presses in one EVENT, beside a state.
        GameEvent many[8];
        for (int k = 0; k < 8; k++)
        {
            many[k] = e;
            many[k].id = (uint16_t)(k * 100);
        }
        size_t n = encode_events(many, 8, Role::Client, buf, sizeof buf);
        EXPECT(n == event_msg_size(many, 8) && parse_payload(buf, n, Role::Client, &q) && q.ev_count == 8 &&
                   q.ev[7].id == 700,
               "eight presses in one message (%zu bytes)", n);
    }
    // The host's rule.
    {
        GameEvent e = good_press();
        PressFacts f = good_facts();
        EXPECT(press_answer(e, f) == PRA_DONE, "a good press is taken");
        EXPECT(press_bits_ok(PB_BOWL, CHAR_SPONGEBOB) && !press_bits_ok(PB_BOWL, CHAR_PATRICK) &&
                   press_bits_ok(PB_THROW | PB_THROW_FRUIT, CHAR_PATRICK) && !press_bits_ok(PB_THROW, CHAR_SPONGEBOB) &&
                   press_bits_ok(PB_MELEE, CHAR_PATRICK) && press_bits_ok(PB_BUNGEE, CHAR_SPONGEBOB) &&
                   !press_bits_ok(PB_SLAM, CHAR_SPONGEBOB) && !press_bits_ok(PB_BASH, CHAR_PATRICK) &&
                   !press_bits_ok(PB_MELEE, CHAR_END) && !press_bits_ok(0, CHAR_SPONGEBOB),
               "each character's attack bits");
        EXPECT(press_reach(PB_MELEE) == 7.0f && press_reach(PB_BUNGEE) == 15.0f && press_reach(PB_THROW) == 45.0f &&
                   press_reach(PB_BOWL) == 60.0f && press_reach(PB_CRUISE) == 150.0f &&
                   press_reach(PB_MELEE | PB_CRUISE) == 150.0f && press_reach(0) == 0.0f,
               "each attack's reach, the farthest of several");
        PressFacts g;
        g = f, g.level = false;
        EXPECT(press_answer(e, g) == PRA_LEVEL, "another level or table");
        g = f, g.in_table = false;
        EXPECT(press_answer(e, g) == PRA_NOT_BUTTON, "a place past the table");
        g = f, g.button = false;
        EXPECT(press_answer(e, g) == PRA_NOT_BUTTON, "not a button, or a pressure plate");
        g = f, g.character = CHAR_SPONGEBOB;
        EXPECT(press_answer(e, g) == PRA_ATTACK, "an attack of the other character");
        g = f, g.takes = PB_BOWL;
        EXPECT(press_answer(e, g) == PRA_ATTACK, "an attack the button does not take");
        g = f, g.on = false;
        EXPECT(press_answer(e, g) == PRA_OFF, "a button switched off");
        g = f, g.shown = false;
        EXPECT(press_answer(e, g) == PRA_OFF, "a button hidden");
        g = f, g.solid = false;
        EXPECT(press_answer(e, g) == PRA_OFF, "a button not solid");
        bool pressed = true;
        for (uint32_t st = 1; st <= 4; st++)
        {
            g = f, g.state = st;
            pressed = pressed && press_answer(e, g) == PRA_PRESSED;
        }
        EXPECT(pressed, "a button pressed, down, pushed or on its way up: pressed already");
        g = f, g.said = kPressSaidSlack + 0.01f;
        EXPECT(press_answer(e, g) == PRA_PLACE, "the press's place not one the guest was seen at");
        g = f, g.said = kPressSaidSlack;
        EXPECT(press_answer(e, g) == PRA_DONE, "the press's place at the slack");
        g = f, g.placed = false, g.said = 0.0f;
        EXPECT(press_answer(e, g) == PRA_PLACE, "no place of the guest's believed now (ignored, or old)");
        g = f, g.placed = false, g.reach = 1000.0f;
        EXPECT(press_answer(e, g) == PRA_PLACE, "the place before the reach");
        g = f, g.reach = 45.0f + kPressSlack;
        EXPECT(press_answer(e, g) == PRA_DONE, "a throw at its reach and the slack");
        g = f, g.reach = 45.0f + kPressSlack + 0.01f;
        EXPECT(press_answer(e, g) == PRA_REACH, "a throw past it");
        float bad[4] = { NAN, INFINITY, -1.0f, -INFINITY };
        bool refused = true;
        for (int k = 0; k < 4; k++)
        {
            g = f, g.reach = bad[k];
            refused = refused && press_answer(e, g) == PRA_REACH;
            g = f, g.said = bad[k];
            refused = refused && press_answer(e, g) == PRA_PLACE;
        }
        EXPECT(refused, "NaN, infinite and negative distances refused");
        g = f, g.rate = false;
        EXPECT(press_answer(e, g) == PRA_RATE, "too many a second");
        // The order: the first check that fails.
        g = f, g.level = false, g.button = false, g.state = 3, g.rate = false;
        EXPECT(press_answer(e, g) == PRA_LEVEL, "the level first");
        g = f, g.state = 3, g.reach = 1000.0f, g.rate = false;
        EXPECT(press_answer(e, g) == PRA_PRESSED, "pressed already before the reach and the rate");
        g = f, g.on = false, g.state = 3;
        EXPECT(press_answer(e, g) == PRA_OFF, "off before pressed");
        GameEvent m = e;
        m.bits = PB_MELEE;
        g = f, g.takes = 0x281DF, g.reach = 7.0f + kPressSlack + 0.5f;
        EXPECT(press_answer(m, g) == PRA_REACH, "a melee hit reaches 7 (and the slack)");
    }
}

// The guest's ring of the host's talk answers (iCoopTalkAnswers.h): steps the
// host folded into a later one read no answer, also across a jump of the whole
// ring or more (the review of 2026-12-08: a jump of 64 or more left the old
// step's slot as it was).
static void test_talk_answers()
{
    printf("[2h4] the guest's ring of the host's talk answers\n");
    uint8_t ring[kTalkAnswerRing];
    uint32_t steps = 0;
    memset(ring, 0, sizeof ring);
    TalkAnswersStep(ring, &steps, 1, TALKF_YES);
    TalkAnswersStep(ring, &steps, 3, 0);
    EXPECT(steps == 3 && TalkAnswerOf(ring, 1) == TALKF_YES && TalkAnswerOf(ring, 2) == 0,
           "a folded step reads no answer; the answered one keeps its yes");
    TalkAnswersStep(ring, &steps, 2, TALKF_QUIT);
    EXPECT(steps == 3 && TalkAnswerOf(ring, 2) == 0, "an older step changes nothing");

    memset(ring, 0, sizeof ring);
    steps = 0;
    TalkAnswersStep(ring, &steps, 1, TALKF_YES);
    TalkAnswersStep(ring, &steps, 66, 0);
    EXPECT(TalkAnswerOf(ring, 65) == 0, "a jump of 65: step 65 (step 1's slot) reads no answer, got %u",
           (unsigned)TalkAnswerOf(ring, 65));
    bool clear = true;
    for (uint32_t s = 2; s < 66; s++)
        clear = clear && TalkAnswerOf(ring, s) == 0;
    EXPECT(clear && steps == 66, "a jump of 65: every step jumped over reads no answer");

    memset(ring, 0, sizeof ring);
    steps = 0;
    TalkAnswersStep(ring, &steps, 1, TALKF_YES);
    TalkAnswersStep(ring, &steps, 65, TALKF_QUIT);
    EXPECT(TalkAnswerOf(ring, 65) == TALKF_QUIT && TalkAnswerOf(ring, 64) == 0,
           "a jump of 64: the new step's answer in step 1's slot");

    memset(ring, 0, sizeof ring);
    steps = 0;
    TalkAnswersStep(ring, &steps, 1, TALKF_YES);
    TalkAnswersStop(ring, &steps, 65);
    EXPECT(steps == 65 && TalkAnswerOf(ring, 65) == 0, "a stop 64 steps on: step 65 reads no answer, got %u",
           (unsigned)TalkAnswerOf(ring, 65));
    TalkAnswersStop(ring, &steps, 60);
    EXPECT(steps == 65, "an older stop changes nothing");
}

// Protocol 15 (docs/MULTIPLAYER.md 15.12): the guest's hits on the host's
// movers and on the state table's plain objects, and the host's rule.
static void test_talk_movie()
{
    printf("[2h3] protocol 16: the host's talks (EV_TALK) and story movies (EV_MOVIE)\n");
    uint8_t buf[kMaxPayload];
    static Payload q;
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = EV_TALK;
    e.scene = kBB02;
    e.table = 0x11223344;
    e.id = 255;
    e.kind = TALK_STEP;
    e.level = TALKF_YES;
    e.bits = 4096;
    {
        size_t n = encode_events(&e, 1, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + 17 && event_size(EV_TALK) == 17 &&
                  parse_payload(buf, n, Role::Host, &q) && q.ev_count == 1 && q.ev[0].type == EV_TALK &&
                  q.ev[0].scene == kBB02 && q.ev[0].table == e.table && q.ev[0].id == 255 &&
                  q.ev[0].kind == TALK_STEP && q.ev[0].level == TALKF_YES && q.ev[0].bits == 4096 &&
                  encode_payload(q, Role::Host, again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "a talk's step round trip from the host (%zu bytes)", n);
        const uint8_t* ev = buf + 3 + kEventHeaderSize;
        EXPECT(ev[0] == EV_TALK && ev[1] == 'B' && ev[5] == 0x44 && ev[9] == 0xFF && ev[10] == 0x00 &&
                   ev[11] == TALK_STEP && ev[12] == TALKF_YES && ev[13] == 0x00 && ev[14] == 0x10,
               "a talk's wire layout: type, scene, table, place, kind, answer, step");
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_events(&e, 1, Role::Client, buf, sizeof buf) == 0,
               "a talk refused from the guest (parser and encoder)");
        n = encode_events(&e, 1, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Host, &q), "a talk cut short refused");
        EXPECT(!event_patched(e, Role::Host, 10, 0x01) && event_patched(e, Role::Host, 10, 0x00),
               "a talk's place within the talk table (256 refused)");
        GameEvent k = e;
        k.level = 0;
        EXPECT(!event_patched(k, Role::Host, 11, 0) && !event_patched(k, Role::Host, 11, TALK_END) &&
                   event_patched(k, Role::Host, 11, TALK_STOP) && !event_patched(e, Role::Host, 11, TALK_STOP),
               "a talk's kind: start, step or stop (a stop carries no answer)");
        EXPECT(!event_patched(e, Role::Host, 12, 0x04) && event_patched(e, Role::Host, 12, TALKF_YES | TALKF_QUIT),
               "a step's answer: yes and quit, nothing else");
        EXPECT(!event_patched(e, Role::Host, 14, 0x11) && !event_patched(e, Role::Host, 16, 0x01),
               "a step's number at most 4096");
        GameEvent z = e;
        z.bits = 0;
        EXPECT(encode_events(&z, 1, Role::Host, buf, sizeof buf) == 0, "a step numbered 0 refused");
        // Protocol 20 (29): a start carries its text's asset ID in the
        // step's place, and no answer.
        GameEvent st = e;
        st.kind = TALK_START;
        st.level = 0;
        st.bits = 0x8A7B6C5D;
        {
            size_t m = encode_events(&st, 1, Role::Host, buf, sizeof buf);
            EXPECT(m > 0 && parse_payload(buf, m, Role::Host, &q) && q.ev[0].kind == TALK_START &&
                       q.ev[0].bits == 0x8A7B6C5D && event_patched(st, Role::Host, 13, 0x00) &&
                       event_patched(st, Role::Host, 16, 0xFF) && !event_patched(st, Role::Host, 12, 1),
                   "a talk's start carries its text (any asset ID, 0 too) and no answer");
        }
        GameEvent sp = e;
        sp.kind = TALK_STOP;
        sp.level = 0;
        sp.bits = 0;
        EXPECT(encode_events(&sp, 1, Role::Host, buf, sizeof buf) > 0 && !event_patched(sp, Role::Host, 12, 1),
               "a talk's stop carries no answer (its step count may be 0)");
        // Protocol 21 (35): the guest's TALK_ASK, its only talk event, with
        // its text (never 0) and no answer; never from the host.
        GameEvent ask = e;
        ask.kind = TALK_ASK;
        ask.level = 0;
        ask.bits = 0x0A7A160A;
        {
            uint8_t again[kMaxPayload];
            size_t m = encode_events(&ask, 1, Role::Client, buf, sizeof buf);
            EXPECT(m == 3 + kEventHeaderSize + 17 && parse_payload(buf, m, Role::Client, &q) && q.ev_count == 1 &&
                       q.ev[0].type == EV_TALK && q.ev[0].kind == TALK_ASK && q.ev[0].id == 255 &&
                       q.ev[0].table == e.table && q.ev[0].bits == 0x0A7A160A && q.ev[0].level == 0 &&
                       encode_payload(q, Role::Client, again, sizeof again) == m && !memcmp(again, buf, m),
                   "a guest's ask round trip (%zu bytes)", m);
            EXPECT(m > 0 && buf[3 + kEventHeaderSize + 11] == TALK_ASK && !parse_payload(buf, m, Role::Host, &q) &&
                       encode_events(&ask, 1, Role::Host, buf, sizeof buf) == 0,
                   "an ask refused from the host (parser and encoder)");
            EXPECT(!event_patched(ask, Role::Client, 12, 1) && !event_patched(ask, Role::Client, 11, TALK_START) &&
                       !event_patched(ask, Role::Client, 11, TALK_STEP) &&
                       !event_patched(ask, Role::Client, 11, TALK_STOP) &&
                       !event_patched(ask, Role::Client, 11, TALK_END) && event_patched(ask, Role::Client, 16, 0xFF),
                   "an ask carries no answer; the guest sends no start, step or stop");
            GameEvent none = ask;
            none.bits = 0;
            EXPECT(encode_events(&none, 1, Role::Client, buf, sizeof buf) == 0, "an ask without a text refused");
            GameEvent far = ask;
            far.id = kMaxTalks;
            EXPECT(encode_events(&far, 1, Role::Client, buf, sizeof buf) == 0,
                   "an ask's place within the talk table (256 refused)");
        }
    }
    // Protocol 20 (29): PS_TALK, the host's talk the guest sees runs: from
    // the host only (the parser and the encoder).
    {
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PSTATE;
        p.pstate = good_state(0);
        p.pstate.flags = PS_VISIBLE | PS_TALK;
        size_t n = encode_payload(p, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && parse_payload(buf, n, Role::Host, &q) && (q.pstate.flags & PS_TALK),
               "PS_TALK from the host round trip");
        EXPECT(n > 0 && !parse_payload(buf, n, Role::Client, &q) && encode_payload(p, Role::Client, buf, sizeof buf) == 0,
               "PS_TALK refused from the guest (parser and encoder)");
        p.pstate.flags = PS_VISIBLE;
        n = encode_payload(p, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && parse_payload(buf, n, Role::Client, &q), "the guest's state without PS_TALK still taken");
    }
    memset(&e, 0, sizeof e);
    e.type = EV_MOVIE;
    e.scene = kBB02;
    e.id = 0x64;
    e.kind = MOVIE_START;
    {
        size_t n = encode_events(&e, 1, Role::Host, buf, sizeof buf);
        bool ok = n == 3 + kEventHeaderSize + 8 && event_size(EV_MOVIE) == 8 &&
                  parse_payload(buf, n, Role::Host, &q) && q.ev_count == 1 && q.ev[0].type == EV_MOVIE &&
                  q.ev[0].scene == kBB02 && q.ev[0].id == 0x64 && q.ev[0].kind == MOVIE_START;
        EXPECT(ok, "a movie's start round trip from the host (%zu bytes)", n);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_events(&e, 1, Role::Client, buf, sizeof buf) == 0,
               "a movie refused from the guest (parser and encoder)");
        EXPECT(!event_patched(e, Role::Host, 5, 0x00) && !event_patched(e, Role::Host, 6, 0x01) &&
                   event_patched(e, Role::Host, 5, 0xFF),
               "a movie's number: 1 to 255");
        EXPECT(!event_patched(e, Role::Host, 7, 0) && !event_patched(e, Role::Host, 7, MOVIE_END) &&
                   event_patched(e, Role::Host, 7, MOVIE_STOP),
               "a movie's kind: start or stop");
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Host, &q), "a movie cut short refused");
    }
}

// --- BOWLS (protocol 18, docs/MULTIPLAYER.md 22) ------------------------------------------

// Three balls: an older plain one, one that popped (upgraded), the newest upgraded one with its
// lightning and two zaps.
static Bowls good_bowls()
{
    Bowls b;
    memset(&b, 0, sizeof b);
    b.scene = kBB02;
    b.count = 3;
    b.zaps = 2;
    b.b[0].serial = 7;
    b.b[0].flags = 0;
    b.b[0].pos[0] = 1.5f;
    b.b[0].pos[1] = -2.25f;
    b.b[0].pos[2] = 100000.0f;
    b.b[0].rot[3] = 32767;
    b.b[1].serial = 8;
    b.b[1].flags = BB_UPGRADED | BB_POPPED;
    b.b[1].pos[0] = -100000.0f;
    b.b[1].rot[0] = -32767;
    b.b[2].serial = 65535;
    b.b[2].flags = BB_UPGRADED | BB_LIGHTNING;
    b.b[2].pos[2] = 3.0f;
    b.b[2].rot[0] = 16384;
    b.b[2].rot[3] = 28377;
    b.zap[0][0] = 300;
    b.zap[0][1] = -32767;
    b.zap[1][2] = 32767;
    return b;
}

// `b` as a BOWLS alone from `from`, with byte `at` of its body (after the 3-byte message header)
// set to `v`, parsed back from the same side.
static bool bowls_patched(const Bowls& b, Role from, size_t at, uint8_t v)
{
    static Payload p, q;
    payload_clear(&p);
    p.has = HAS_BOWLS;
    p.bowls = b;
    uint8_t buf[kMaxPayload];
    size_t n = encode_payload(p, from, buf, sizeof buf);
    if (n == 0 || 3 + at >= n) return false;
    buf[3 + at] = v;
    return parse_payload(buf, n, from, &q);
}

static bool bowls_encodes(const Bowls& b)
{
    static Payload p;
    payload_clear(&p);
    p.has = HAS_BOWLS;
    p.bowls = b;
    uint8_t buf[kMaxPayload];
    return encode_payload(p, Role::Client, buf, sizeof buf) > 0 && encode_payload(p, Role::Host, buf, sizeof buf) > 0;
}

static void test_bowls()
{
    printf("[2h4] protocol 18: BOWLS (each player's SpongeBowl balls for the other's screen)\n");
    EXPECT(MSG_BOWLS == 18 && HAS_BOWLS == (1u << 18) && (HAS_ALL & HAS_BOWLS) && !(HAS_HOST_ONLY & HAS_BOWLS) &&
               !(HAS_GUEST_ONLY & HAS_BOWLS),
           "BOWLS is type 18, from either side");
    EXPECT(3 + kBowlsHeaderSize + kBowlBallSize * kMaxBowlBalls + kBowlZapSize * kMaxBowlZaps + 3 + kPlayerStateSize <=
               kMaxPayload,
           "the largest BOWLS fits a datagram with a PLAYER_STATE");
    uint8_t buf[kMaxPayload], again[kMaxPayload];
    static Payload p, q;
    const Bowls b = good_bowls();
    EXPECT(bowls_valid(b) && bowls_msg_size(b) == 3 + 6 + 3 * 23 + 2 * 6, "three balls and two zaps: valid, 90 bytes");
    for (int role = 0; role < 2; role++)
    {
        Role from = role ? Role::Client : Role::Host;
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_BOWLS;
        memset(&p.pstate, 0, sizeof p.pstate);
        p.pstate.slot = (uint8_t)role;
        p.pstate.frame = 1234;
        p.pstate.scene = kBB02;
        p.pstate.flags = PS_VISIBLE;
        p.pstate.model = kModelUnknown;
        p.bowls = b;
        size_t n = encode_payload(p, from, buf, sizeof buf);
        bool ok = n == 3 + kPlayerStateSize + bowls_msg_size(b) && parse_payload(buf, n, from, &q) &&
                  q.has == (HAS_PSTATE | HAS_BOWLS) && q.bowls.scene == kBB02 && q.bowls.count == 3 &&
                  q.bowls.zaps == 2 && q.bowls.b[2].serial == 65535 &&
                  q.bowls.b[2].flags == (BB_UPGRADED | BB_LIGHTNING) && q.bowls.b[0].pos[2] == 100000.0f &&
                  q.bowls.b[1].rot[0] == -32767 && q.bowls.zap[0][1] == -32767 && q.bowls.zap[1][2] == 32767 &&
                  encode_payload(q, from, again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "a PLAYER_STATE with BOWLS round trip from the %s (%zu bytes)", role ? "guest" : "host", n);
        const uint8_t* m = buf + 3 + kPlayerStateSize;
        EXPECT(m[0] == MSG_BOWLS && m[1] == 87 && m[2] == 0 && m[3] == 'B' && m[7] == 3 && m[8] == 2 && m[9] == 7 &&
                   m[10] == 0 && m[11] == 0,
               "BOWLS's wire layout: type, length, scene, count, zaps, the first ball's number and flags");
    }
    // The largest: 32 balls (the last the lightning ball) and 16 zaps.
    {
        Bowls big;
        memset(&big, 0, sizeof big);
        big.scene = kBB02;
        big.count = kMaxBowlBalls;
        big.zaps = kMaxBowlZaps;
        for (unsigned i = 0; i < kMaxBowlBalls; i++)
        {
            big.b[i].serial = (uint16_t)(100 + 3 * i);
            big.b[i].flags = i == kMaxBowlBalls - 1 ? (BB_UPGRADED | BB_LIGHTNING) : (i & 1 ? BB_POPPED : 0);
            big.b[i].pos[0] = (float)i;
            big.b[i].rot[3] = 32767;
        }
        for (unsigned i = 0; i < kMaxBowlZaps; i++) big.zap[i][0] = (int16_t)(i * 100);
        payload_clear(&p);
        p.has = HAS_BOWLS;
        p.bowls = big;
        size_t n = encode_payload(p, Role::Client, buf, sizeof buf);
        EXPECT(n == bowls_msg_size(big) && n == 3 + 6 + 32 * 23 + 16 * 6 && parse_payload(buf, n, Role::Host, &q) &&
                   parse_payload(buf, n, Role::Client, &q) && q.bowls.count == 32 && q.bowls.zaps == 16,
               "the largest BOWLS (32 balls, 16 zaps: %zu bytes) round trip", n);
        Bowls over = big;
        over.count = kMaxBowlBalls + 1;
        EXPECT(!bowls_valid(over) && !bowls_encodes(over), "33 balls refused");
        over = big;
        over.zaps = kMaxBowlZaps + 1;
        EXPECT(!bowls_valid(over) && !bowls_encodes(over), "17 zaps refused");
        // At most 16 popped balls (kMaxBowlPops: the sender keeps its newest 16 pops), so a
        // partner cannot bring the receiver more new pops a message than an honest one has.
        Bowls pops = big;
        for (unsigned i = 0; i + 1 < kMaxBowlBalls; i++) pops.b[i].flags = i < kMaxBowlPops ? BB_POPPED : 0;
        const size_t next = 6 + 23 * kMaxBowlPops + 2; // the flags of the first ball not popped
        EXPECT(bowls_valid(pops) && bowls_encodes(pops) && bowls_patched(pops, Role::Host, next, 0) &&
                   bowls_patched(pops, Role::Client, next, BB_UPGRADED),
               "16 popped balls (the most) valid");
        EXPECT(!bowls_patched(pops, Role::Host, next, BB_POPPED) && !bowls_patched(pops, Role::Client, next, BB_POPPED),
               "a 17th popped ball refused by the parser");
        pops.b[kMaxBowlPops].flags = BB_POPPED;
        EXPECT(!bowls_valid(pops) && !bowls_encodes(pops), "17 popped balls refused");
        EXPECT(!bowls_patched(big, Role::Host, 4, kMaxBowlBalls + 1) && !bowls_patched(big, Role::Host, 5, kMaxBowlZaps + 1),
               "a count past its limit refused by the parser");
        n = encode_payload(p, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "a BOWLS cut short refused");
    }
    // Each rule, by the encoder and by the parser (patched bytes of a good message).
    {
        Bowls k = b;
        k.count = 0;
        k.zaps = 0;
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 4, 0),
               "no balls refused (none is said by leaving BOWLS out)");
        k = b;
        k.scene = 0;
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 0, 'b'), "a bad level refused");
        EXPECT(!bowls_patched(b, Role::Client, 4, 2) && !bowls_patched(b, Role::Client, 4, 4) &&
                   !bowls_patched(b, Role::Client, 5, 3) && !bowls_patched(b, Role::Client, 5, 1),
               "counts that do not match the message's length refused");
        k = b;
        k.b[1].serial = 7;
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 23, 7),
               "a number twice refused");
        k = b;
        k.b[1].serial = 6;
        EXPECT(!bowls_valid(k) && !bowls_patched(b, Role::Client, 6 + 23, 6), "numbers out of order refused");
        k = b;
        k.b[0].flags = 0x08;
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 2, 0x08) &&
                   !bowls_patched(b, Role::Client, 6 + 2, 0x80),
               "reserved ball flags refused");
        k = b;
        k.b[2].flags = BB_LIGHTNING;
        EXPECT(!bowls_valid(k) && !bowls_patched(b, Role::Client, 6 + 46 + 2, BB_LIGHTNING),
               "lightning on a plain ball refused");
        k = b;
        k.b[2].flags = BB_UPGRADED | BB_LIGHTNING | BB_POPPED;
        EXPECT(!bowls_valid(k) && !bowls_patched(b, Role::Client, 6 + 46 + 2, BB_UPGRADED | BB_LIGHTNING | BB_POPPED),
               "lightning on a ball that popped refused");
        k = b;
        k.b[1].flags = BB_UPGRADED | BB_LIGHTNING;
        EXPECT(!bowls_valid(k) && !bowls_patched(b, Role::Client, 6 + 23 + 2, BB_UPGRADED | BB_LIGHTNING),
               "two lightning balls refused");
        k = b;
        k.b[2].flags = BB_UPGRADED;
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 46 + 2, BB_UPGRADED),
               "zaps without a lightning ball refused");
        k.zaps = 0;
        EXPECT(bowls_valid(k) && bowls_encodes(k), "an upgraded ball without lightning and no zaps");
        // Offsets in the body: the header 6 bytes, then 23 a ball (number 0, flags 2, place 3 to
        // 14, turn 15 to 22), then the zaps, 6 each.
        k = b;
        k.b[0].pos[1] = 100001.0f;
        // The first ball's y (-2.25f, 0xC0100000) with its top byte 0x48: 147456.
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 10, 0x48),
               "a place past the world's limit refused");
        k = b;
        k.b[0].pos[0] = std::numeric_limits<float>::quiet_NaN();
        // The first ball's x (1.5f, 0x3FC00000) with its top byte 0x7F: a NaN.
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Host, 6 + 6, 0x7F),
               "a place that is not a number refused");
        k = b;
        memset(k.b[0].rot, 0, sizeof k.b[0].rot);
        EXPECT(!bowls_valid(k) && !bowls_encodes(k), "a turn of all zeros refused");
        k = b;
        k.b[1].rot[0] = -32768;
        // The second ball's first turn value (-32767, 0x8001) with its low byte 0: -32768.
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 23 + 15, 0x00),
               "a turn of -32768 refused");
        k = b;
        k.zap[0][1] = -32768;
        // The first zap's y (-32767) with its low byte 0.
        EXPECT(!bowls_valid(k) && !bowls_encodes(k) && !bowls_patched(b, Role::Client, 6 + 69 + 2, 0x00),
               "a zap of -32768 refused");
        EXPECT(bowls_patched(b, Role::Client, 6 + 69 + 2, 0x02) && bowls_patched(b, Role::Host, 6 + 6, 0x40),
               "the same message with other values in range is taken (the patching itself is sound)");
    }
}

// Protocol 19 (docs/MULTIPLAYER.md 24): the host's answer to the guest's
// hit on a crate.
static void test_hit_answer()
{
    printf("[2h5] protocol 19: the host's answer to the guest's hit on a crate (EV_HIT_ANSWER)\n");
    uint8_t buf[kMaxPayload];
    static Payload q;
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = EV_HIT_ANSWER;
    e.scene = kBB02;
    e.table = 0x11223344;
    e.id = 1023;
    e.kind = HA_WHOLE;
    size_t n = encode_events(&e, 1, Role::Host, buf, sizeof buf);
    uint8_t again[kMaxPayload];
    bool ok = n == 3 + kEventHeaderSize + 12 && event_size(EV_HIT_ANSWER) == 12 &&
              parse_payload(buf, n, Role::Host, &q) && q.ev_count == 1 && q.ev[0].type == EV_HIT_ANSWER &&
              q.ev[0].scene == kBB02 && q.ev[0].table == e.table && q.ev[0].id == 1023 &&
              q.ev[0].kind == HA_WHOLE && encode_payload(q, Role::Host, again, sizeof again) == n &&
              !memcmp(again, buf, n);
    EXPECT(ok, "an answer round trip from the host (%zu bytes)", n);
    const uint8_t* ev = buf + 3 + kEventHeaderSize;
    EXPECT(ev[0] == EV_HIT_ANSWER && ev[1] == 'B' && ev[5] == 0x44 && ev[8] == 0x11 && ev[9] == 0xFF &&
               ev[10] == 0x03 && ev[11] == HA_WHOLE,
           "an answer's wire layout: type, scene, table, crate, answer");
    EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_events(&e, 1, Role::Client, buf, sizeof buf) == 0,
           "an answer refused from the guest (parser and encoder)");
    n = encode_events(&e, 1, Role::Host, buf, sizeof buf);
    EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Host, &q), "an answer cut short refused");
    EXPECT(!event_patched(e, Role::Host, 10, 0x04) && event_patched(e, Role::Host, 9, 0x00),
           "an answer's crate within the shared things (1,024 refused)");
    EXPECT(!event_patched(e, Role::Host, 11, 0) && !event_patched(e, Role::Host, 11, HA_END) &&
               event_patched(e, Role::Host, 11, HA_BROKEN),
           "an answer: broken or whole, nothing else");
}

static void test_thing_hit()
{
    printf("[2h2] protocol 15: the guest's hits on things (EV_THING_HIT), the host's rule\n");
    uint8_t buf[kMaxPayload];
    static Payload q;
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = EV_THING_HIT;
    e.scene = kBB02;
    e.table = 0x54262255;
    e.id = 1023;
    e.kind = HE_BASH;
    e.level = THT_WORLD;
    e.pos[0] = -5.0f;
    e.pos[1] = 8.25f;
    e.pos[2] = 37.5f;
    {
        size_t n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        bool ok = n == 3 + kEventHeaderSize + 25 && event_size(EV_THING_HIT) == 25 &&
                  parse_payload(buf, n, Role::Client, &q) && q.ev_count == 1 && q.ev[0].type == EV_THING_HIT &&
                  q.ev[0].scene == kBB02 && q.ev[0].table == e.table && q.ev[0].id == 1023 &&
                  q.ev[0].kind == HE_BASH && q.ev[0].level == THT_WORLD && q.ev[0].pos[0] == -5.0f &&
                  q.ev[0].pos[1] == 8.25f && q.ev[0].pos[2] == 37.5f &&
                  encode_payload(q, Role::Client, again, sizeof again) == n && !memcmp(again, buf, n);
        EXPECT(ok, "a thing's hit round trip from the guest (%zu bytes)", n);
        const uint8_t* ev = buf + 3 + kEventHeaderSize;
        EXPECT(ev[0] == EV_THING_HIT && ev[1] == 'B' && ev[5] == 0x55 && ev[8] == 0x54 && ev[9] == 0xFF &&
                   ev[10] == 0x03 && ev[11] == HE_BASH && ev[12] == THT_WORLD,
               "a thing's hit's wire layout: type, scene, table, place, hit event, table kind, place");
        EXPECT(!parse_payload(buf, n, Role::Host, &q) && encode_events(&e, 1, Role::Host, buf, sizeof buf) == 0,
               "a thing's hit refused from the host (parser and encoder)");
        n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "a thing's hit cut short refused");
        EXPECT(!event_patched(e, Role::Client, 11, 0) && !event_patched(e, Role::Client, 11, HE_END) &&
                   event_patched(e, Role::Client, 11, HE_HIT) && event_patched(e, Role::Client, 11, HE_CARTWHEEL),
               "a thing's hit event: one of the game's hits, nothing else");
        EXPECT(!event_patched(e, Role::Client, 12, THT_END) && event_patched(e, Role::Client, 12, THT_STATE),
               "a thing's table: the shared one or the state table");
        EXPECT(!event_patched(e, Role::Client, 10, 0x04) && event_patched(e, Role::Client, 10, 0x03),
               "a shared thing's place within the shared table (1024 refused)");
        GameEvent s = e;
        s.level = THT_STATE;
        s.id = 2047;
        EXPECT(encode_events(&s, 1, Role::Client, buf, sizeof buf) > 0 &&
                   !event_patched(s, Role::Client, 10, 0x08) && event_patched(s, Role::Client, 10, 0x07),
               "a state table thing's place within the state table (2048 refused)");
        GameEvent far = e;
        far.pos[0] = 1e9f;
        EXPECT(encode_events(&far, 1, Role::Client, buf, sizeof buf) == 0, "a place past the world's limit refused");
        for (unsigned k = PRA_DONE; k < PRA_END; k++)
        {
            EXPECT(thing_hit_answer_text((uint8_t)k) != NULL, "answer %u has a text", k);
        }
        EXPECT(thing_hit_answer_text(0) != NULL && thing_hit_answer_text(0xFF) != NULL, "any answer has a text");
    }
    // The host's rule.
    {
        ThingHitFacts f;
        memset(&f, 0, sizeof f);
        f.level = f.in_table = f.hittable = f.linked = true;
        f.on = f.shown = f.solid = true;
        f.placed = true;
        f.said = 1.0f;
        f.reach = 2.0f;
        f.rate = true;
        EXPECT(thing_hit_answer(e, f) == PRA_DONE, "a good hit is taken");
        EXPECT(thing_hit_reach(HE_BASH) == 7.0f && thing_hit_reach(HE_HIT) == 7.0f &&
                   thing_hit_reach(HE_THROW) == 45.0f && thing_hit_reach(HE_BOWL) == 60.0f &&
                   thing_hit_reach(HE_CRUISE) == 150.0f,
               "each hit's reach");
        ThingHitFacts g;
        g = f, g.level = false;
        EXPECT(thing_hit_answer(e, g) == PRA_LEVEL, "another level or table");
        g = f, g.in_table = false;
        EXPECT(thing_hit_answer(e, g) == PRA_NOT_BUTTON, "a place past the table");
        g = f, g.hittable = false;
        EXPECT(thing_hit_answer(e, g) == PRA_NOT_BUTTON, "an enemy, a button or a breakable: not this claim's");
        g = f, g.linked = false;
        EXPECT(thing_hit_answer(e, g) == PRA_ATTACK, "nothing starts on that hit");
        g = f, g.on = false;
        EXPECT(thing_hit_answer(e, g) == PRA_OFF, "switched off");
        g = f, g.shown = false;
        EXPECT(thing_hit_answer(e, g) == PRA_OFF, "hidden");
        g = f, g.solid = false;
        EXPECT(thing_hit_answer(e, g) == PRA_OFF, "not solid");
        g = f, g.placed = false;
        EXPECT(thing_hit_answer(e, g) == PRA_PLACE, "the guest's place not believed now");
        g = f, g.said = kPressSaidSlack + 0.5f;
        EXPECT(thing_hit_answer(e, g) == PRA_PLACE, "the hit's place not one the guest was seen at");
        g = f, g.said = kPressSaidSlack;
        EXPECT(thing_hit_answer(e, g) == PRA_DONE, "the hit's place at the slack");
        g = f, g.reach = 7.0f + kPressSlack + 0.5f;
        EXPECT(thing_hit_answer(e, g) == PRA_REACH, "a bash reaches 7 (and the slack)");
        g = f, g.reach = 7.0f + kPressSlack;
        EXPECT(thing_hit_answer(e, g) == PRA_DONE, "a bash at its reach and the slack");
        g = f, g.reach = NAN;
        EXPECT(thing_hit_answer(e, g) == PRA_REACH, "a reach that is not a number");
        g = f, g.rate = false;
        EXPECT(thing_hit_answer(e, g) == PRA_RATE, "too many a second");
        g = f, g.level = false, g.rate = false, g.on = false;
        EXPECT(thing_hit_answer(e, g) == PRA_LEVEL, "the level first");
        g = f, g.on = false, g.reach = 1000.0f;
        EXPECT(thing_hit_answer(e, g) == PRA_OFF, "off before the reach");
    }
}

// ---------------------------------------------------------------------------
// 2i. Protocol 9: Join level from the title (docs/MULTIPLAYER.md 15.6): the
// title's state, the request and its answer, the save parts and their checks

static void good_part(SavePart* p, uint8_t part)
{
    memset(p, 0, sizeof *p);
    p->req = 5;
    p->part = part;
    p->scene = kBB02;
    p->layout = part == SP_CNTR ? 0x7A5C0127u : 0;
    for (size_t i = 0; i < save_part_words(part); i++)
        p->w[i] = (uint32_t)(0x2545F491u * (i + 3));
    p->w[0] |= 1; // there is one
}

static size_t encode_part(const SavePart& sp, Role from, uint8_t* out, size_t cap)
{
    static Payload p;
    payload_clear(&p);
    p.has = HAS_SAVE_PART;
    p.part = sp;
    return encode_payload(p, from, out, cap);
}

// A progress part as zSceneSave writes it (zScene.cpp), with these values.
struct GoodPlyr
{
    uint32_t exists = 1;
    uint32_t shiny = 99999, tokens = 999, total = 1980, opened = 3;
    int16_t spent = -15;
    uint32_t chest[20] = {};
    uint32_t pickups[20] = {};
    uint8_t powerup[kPowerUps] = { 2, 2, 1, 0, 2, 1, 1, 0, 3, 3 };
};

static void write_plyr(BlockWriter& bw, const GoodPlyr& v)
{
    bw.bit(v.exists);
    bw.value(v.shiny, 4);
    bw.value(v.tokens, 4);
    bw.value(v.total, 4);
    bw.value(v.opened, 4);
    bw.value((uint16_t)v.spent, 2);
    for (int i = 0; i < 20; i++)
    {
        bw.value(v.chest[i], 4);
        bw.value(v.pickups[i], 4);
    }
    for (unsigned i = 0; i < kPowerUps; i++)
        bw.value(v.powerup[i], 1);
}

static uint8_t check_plyr(const GoodPlyr& v, PlyrValues* out = nullptr, size_t* at = nullptr, size_t* bits = nullptr)
{
    BlockWriter bw;
    write_plyr(bw, v);
    return plyr_check(bw.w, out, at, bits);
}

static void test_join()
{
    printf("[2i] protocol 9: Join level from the title: the title's state, the request, the save parts\n");
    uint8_t buf[kMaxPayload];
    static Payload q;

    // PS_TITLE: scene 0 and nothing else; any other state keeps its scene.
    {
        PlayerState t = good_state(1), back;
        t.flags = PS_TITLE;
        t.scene = 0;
        size_t n = encode_player_state(t, buf, sizeof buf);
        EXPECT(n == kPlayerStateSize && parse_player_state(buf, n, &back) && !memcmp(&t, &back, sizeof t),
               "a state at the title (scene 0) round trip");
        PlayerState b = t;
        b.scene = kBB02;
        EXPECT(encode_player_state(b, buf, sizeof buf) == 0 && !parse_patched(t, 5, "B", 1),
               "a state at the title with a level refused (encoder and parser)");
        b = t;
        b.flags = PS_TITLE | PS_VISIBLE;
        const uint8_t both = PS_TITLE | PS_DEAD, talk = PS_TITLE | PS_TALK, reserved = 0x80;
        EXPECT(encode_player_state(b, buf, sizeof buf) == 0 && !parse_patched(t, 10, &both, 1) &&
                   !parse_patched(t, 10, &talk, 1) && !parse_patched(good_state(1), 10, &reserved, 1),
               "the title with another flag refused; bit 7 reserved (protocol 20: bit 6 is PS_TALK)");
        b = good_state(1);
        b.scene = 0;
        EXPECT(encode_player_state(b, buf, sizeof buf) == 0, "scene 0 without the title refused");
    }

    // The two events, from the guest only, each field's rule.
    {
        const uint8_t types[2] = { EV_JOIN_REQ, EV_JOIN_ACK };
        const size_t sizes[2] = { 7, 8 };
        for (int k = 0; k < 2; k++)
        {
            GameEvent e;
            memset(&e, 0, sizeof e);
            e.type = types[k];
            e.scene = kBB02;
            e.id = 65535;
            e.kind = types[k] == EV_JOIN_ACK ? LBA_TAKEN : 0;
            size_t n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
            uint8_t again[kMaxPayload];
            bool ok = n == 3 + kEventHeaderSize + sizes[k] && event_size(types[k]) == sizes[k] &&
                      parse_payload(buf, n, Role::Client, &q) && q.ev_count == 1 && q.ev[0].type == types[k] &&
                      q.ev[0].scene == kBB02 && q.ev[0].id == 65535 && q.ev[0].kind == e.kind &&
                      encode_payload(q, Role::Client, again, sizeof again) == n && !memcmp(again, buf, n);
            EXPECT(ok, "Join level event %d round trip from the guest (%zu bytes)", (int)types[k], n);
            EXPECT(!parse_payload(buf, n, Role::Host, &q) && encode_events(&e, 1, Role::Host, buf, sizeof buf) == 0,
                   "Join level event %d refused from the host (parser and encoder)", (int)types[k]);
            GameEvent z = e;
            z.id = 0;
            EXPECT(encode_events(&z, 1, Role::Client, buf, sizeof buf) == 0 && !event_patched(z, Role::Client, 5, 0),
                   "Join level event %d with request number 0 refused", (int)types[k]);
            EXPECT(!event_patched(e, Role::Client, 1, 'b') && !event_patched(e, Role::Client, 4, 0),
                   "Join level event %d with a bad scene refused", (int)types[k]);
            n = encode_events(&e, 1, Role::Client, buf, sizeof buf);
            EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Client, &q), "Join level event %d cut short refused",
                   (int)types[k]);
        }
        GameEvent a;
        memset(&a, 0, sizeof a);
        a.type = EV_JOIN_ACK;
        a.scene = kBB02;
        a.id = 9;
        a.kind = LBA_TAKEN;
        EXPECT(event_patched(a, Role::Client, 7, LBA_REFUSED) && !event_patched(a, Role::Client, 7, 0) &&
                   !event_patched(a, Role::Client, 7, LBA_END) && !event_patched(a, Role::Client, 7, 0xFF),
               "the save parts' acknowledgement: taken or refused, nothing else");
        GameEvent u;
        memset(&u, 0, sizeof u);
        u.type = EV_JOIN_REQ;
        u.scene = kBB02;
        u.id = 1;
        EXPECT(!event_patched(u, Role::Client, 0, EV_END) && !event_patched(u, Role::Client, 0, 0) &&
                   event_size(EV_END) == 0,
               "an event past the last type refused");
    }

    // Protocol 10: the host's Xbox extras (EV_EXTRAS), from the host only, in
    // a level or at its title, three bits in each mask.
    {
        GameEvent x;
        memset(&x, 0, sizeof x);
        x.type = EV_EXTRAS;
        x.cheats[0] = kCheatsVersion;
        x.cheats[4] = 3;
        x.cheats[20] = 2;
        x.cheats[24] = 0x12;
        // Version 4 (protocol 14): the 0.9.9 port cheats' switches and values.
        x.cheats[28] = 0x21;
        x.cheats[30] = 0x0F;
        x.cheats[32] = 0x26;
        x.cheats[33] = 99;
        // Protocol 14: the player options, two upgrades off, the dash, Foggers at 150%.
        x.bits = 0x05u | 0x100u | (150u << 16);
        x.scene = kBB02;
        x.kind = XB_FRAME_LOCK | XB_CROWDS;
        x.level = XB_SPOTLIGHTS;
        size_t n = encode_events(&x, 1, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        EXPECT(n == 3 + kEventHeaderSize + 47 && event_size(EV_EXTRAS) == 47 && parse_payload(buf, n, Role::Host, &q) &&
                   !memcmp(x.cheats, q.ev[0].cheats, sizeof(x.cheats)) && q.ev[0].bits == x.bits &&
                   q.ev_count == 1 && q.ev[0].type == EV_EXTRAS && q.ev[0].scene == kBB02 && q.ev[0].kind == x.kind &&
                   q.ev[0].level == x.level && encode_payload(q, Role::Host, again, sizeof again) == n &&
                   !memcmp(again, buf, n),
               "the host's extras round trip (%zu bytes)", n);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_events(&x, 1, Role::Client, buf, sizeof buf) == 0,
               "extras from the guest refused (parser and encoder)");
        // Offsets in the event: type 0, scene 1, now 5, at load 6.
        EXPECT(event_patched(x, Role::Host, 5, 0) && event_patched(x, Role::Host, 5, XB_MASK) &&
                   !event_patched(x, Role::Host, 5, 8) && !event_patched(x, Role::Host, 5, 0x80) &&
                   !event_patched(x, Role::Host, 5, 0xFF),
               "extras: only the three bits in the settings");
        EXPECT(event_patched(x, Role::Host, 6, 0) && event_patched(x, Role::Host, 6, XB_MASK) &&
                   !event_patched(x, Role::Host, 6, 8) && !event_patched(x, Role::Host, 6, 0xFF),
               "extras: only the three bits in the level's");
        EXPECT(!event_patched(x, Role::Host, 1, 'b'), "extras with a bad scene refused");
        // The cheats record from offset 7: version 7, port 11 to 14, multiplier 27 (protocol 12:
        // the port word's Developer and Gameplay bits and the springboard's percent).
        EXPECT(!event_patched(x, Role::Host, 7, 1) && !event_patched(x, Role::Host, 7, 2) &&
                   !event_patched(x, Role::Host, 7, 3) && !event_patched(x, Role::Host, 7, 0),
               "extras: a cheats record of another version refused");
        EXPECT(event_patched(x, Role::Host, 11, 0x07) && !event_patched(x, Role::Host, 11, 0x08) &&
                   !event_patched(x, Role::Host, 12, 0x01) && !event_patched(x, Role::Host, 12, 0x80),
               "extras: the port's cheats only in their three bits");
        EXPECT(event_patched(x, Role::Host, 12, 0x20) && event_patched(x, Role::Host, 12, 0x40) &&
                   event_patched(x, Role::Host, 12, 0x60) && !event_patched(x, Role::Host, 12, 0x10) &&
                   !event_patched(x, Role::Host, 12, 0xE0),
               "extras: the SpongeBowl's instant bowling and multiple balls (bits 13, 14), nothing beside them");
        EXPECT(event_patched(x, Role::Host, 13, 0x03) && event_patched(x, Role::Host, 13, 0x3C) &&
                   event_patched(x, Role::Host, 13, 0x3F) && event_patched(x, Role::Host, 13, 0x7F) &&
                   event_patched(x, Role::Host, 13, 0xFF),
               "extras: the Developer and Gameplay bits 16 to 23 (22, 23: protocol 14's bash and smash cancel)");
        EXPECT(event_patched(x, Role::Host, 14, 0) && event_patched(x, Role::Host, 14, 5) &&
                   event_patched(x, Role::Host, 14, 35) && event_patched(x, Role::Host, 14, 50) &&
                   !event_patched(x, Role::Host, 14, 1) && !event_patched(x, Role::Host, 14, 4) &&
                   !event_patched(x, Role::Host, 14, 51) && !event_patched(x, Role::Host, 14, 63) &&
                   event_patched(x, Role::Host, 14, 0x40) && event_patched(x, Role::Host, 14, 0x40 | 50) &&
                   !event_patched(x, Role::Host, 14, 0x40 | 4) && !event_patched(x, Role::Host, 14, 0x80) &&
                   !event_patched(x, Role::Host, 14, 0xFF),
               "extras: the springboard percent 0 or 5 to 50, the air bash (bit 30), nothing above it");
        EXPECT(event_patched(x, Role::Host, 27, 1) && !event_patched(x, Role::Host, 27, 3) &&
                   !event_patched(x, Role::Host, 30, 1),
               "extras: a points multiplier above 2 refused");
        // Protocol 13: the challenges word from offset 31: rings 1 to 5 (0 to 4), four switches.
        EXPECT(event_patched(x, Role::Host, 31, 0) && event_patched(x, Role::Host, 31, 0x04) &&
                   event_patched(x, Role::Host, 31, 0x7C) && !event_patched(x, Role::Host, 31, 0x05) &&
                   !event_patched(x, Role::Host, 31, 0x07) && !event_patched(x, Role::Host, 31, 0x80) &&
                   !event_patched(x, Role::Host, 32, 0x01) && !event_patched(x, Role::Host, 34, 0x80),
               "extras: the challenges word: at most five rings, the four switches, nothing above");
        // Version 4: the switches word from offset 35 (20 bits), the values word from 39: three
        // choices (bits 0-5: No Hans and spin stall 0 to 2, player speed 0 or 1), the nitro
        // limit 0 to 99 (bits 8-14), nothing else.
        EXPECT(event_patched(x, Role::Host, 37, 0x07) && event_patched(x, Role::Host, 37, 0x08) &&
                   !event_patched(x, Role::Host, 37, 0x10) && !event_patched(x, Role::Host, 38, 0x01),
               "extras: the twenty switches include the SpongeBall swap in bit 19");
        EXPECT(event_patched(x, Role::Host, 39, 0) && event_patched(x, Role::Host, 39, 0x26) &&
                   !event_patched(x, Role::Host, 39, 0x2A) && !event_patched(x, Role::Host, 39, 0x08) &&
                   !event_patched(x, Role::Host, 39, 0x03) && !event_patched(x, Role::Host, 39, 0x0C) &&
                   !event_patched(x, Role::Host, 39, 0x30) && !event_patched(x, Role::Host, 39, 0x40) &&
                   event_patched(x, Role::Host, 40, 0) && event_patched(x, Role::Host, 40, 99) &&
                   !event_patched(x, Role::Host, 40, 100) && !event_patched(x, Role::Host, 40, 0x80) &&
                   !event_patched(x, Role::Host, 41, 0x01) && !event_patched(x, Role::Host, 42, 0x80),
               "extras: the 0.9.9 values: choices 0 to 2 (speed 0 or 1), a nitro limit of 0 to 99, nothing else");
        EXPECT(cheats_values_valid(kCheatsSwitchBits, (2u << 4) | (1u << 2) | 2u | (99u << 8)) &&
                   cheats_values_valid(1u << 19, 0) && !cheats_values_valid(0, 2u << 2) &&
                   !cheats_values_valid(1u << 20, 0) && !cheats_values_valid(0, 3u) &&
                   !cheats_values_valid(0, 100u << 8) && !cheats_values_valid(0, 1u << 6),
               "the cheats' version 4 words check");
        // Protocol 14: the player options word from offset 43: eight upgrade bits, the dash
        // (bit 8), the Fogger percent in bits 16 to 24 (0, or 25 to 400 but not 100).
        EXPECT(event_patched(x, Role::Host, 43, 0) && event_patched(x, Role::Host, 43, 0xFF) &&
                   event_patched(x, Role::Host, 44, 0) && !event_patched(x, Role::Host, 44, 0x02) &&
                   !event_patched(x, Role::Host, 44, 0x80),
               "extras: the player options' upgrades and dash bits only");
        EXPECT(event_patched(x, Role::Host, 45, 25) && event_patched(x, Role::Host, 45, 99) &&
                   event_patched(x, Role::Host, 45, 101) && !event_patched(x, Role::Host, 45, 24) &&
                   !event_patched(x, Role::Host, 45, 100) && !event_patched(x, Role::Host, 46, 0x02) &&
                   !event_patched(x, Role::Host, 46, 0x80),
               "extras: the Fogger size 25 to 400 percent, not 100, nothing above");
        EXPECT(player_opts_valid(0) && player_opts_valid(kPlayerOptsUpgradesOff | kPlayerOptsDash) &&
                   player_opts_valid(400u << kPlayerOptsFoggerShift) &&
                   player_opts_valid(25u << kPlayerOptsFoggerShift) &&
                   !player_opts_valid(401u << kPlayerOptsFoggerShift) &&
                   !player_opts_valid(100u << kPlayerOptsFoggerShift) &&
                   !player_opts_valid(24u << kPlayerOptsFoggerShift) && !player_opts_valid(1u << 9) &&
                   !player_opts_valid(1u << 25) && !player_opts_valid(1u << 31),
               "the player options word check");
        EXPECT(cheats_port_valid(kCheatsPortBits & ~kCheatsSpringMask) &&
                   cheats_port_valid((kCheatsPortBits & ~kCheatsSpringMask) | (50u << kCheatsSpringShift)) &&
                   !cheats_port_valid(kCheatsPortBits) && !cheats_port_valid(1u << 8) &&
                   cheats_port_valid(1u << 23) && cheats_port_valid(1u << 30) &&
                   !cheats_port_valid(1u << 31) &&
                   !cheats_port_valid(3u << kCheatsSpringShift),
               "the cheats' port word check");
        EXPECT(kCheatsPortBowl == ((1u << 13) | (1u << 14)) && cheats_port_valid(1u << 13) &&
                   cheats_port_valid(1u << 14) && cheats_port_valid(kCheatsPortBowl | (1u << 30)) &&
                   !cheats_port_valid(1u << 12) && !cheats_port_valid(1u << 15),
               "the cheats' port word: the SpongeBowl's two bits (13, 14)");
        n = encode_events(&x, 1, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && !parse_payload(buf, n - 1, Role::Host, &q), "extras cut short refused");
        GameEvent t = x;
        t.scene = 0;
        n = encode_events(&t, 1, Role::Host, buf, sizeof buf);
        EXPECT(n > 0 && parse_payload(buf, n, Role::Host, &q) && q.ev[0].scene == 0,
               "extras from a host at its title (scene 0) accepted");

        // The guest's inbox: the newest replaces, the same again changes
        // nothing, anything else is not taken.
        ExtrasInbox in;
        extras_inbox_reset(&in);
        EXPECT(!in.known && extras_inbox_take(&in, x) && in.known && in.now == x.kind && in.at_load == x.level &&
                   in.scene == kBB02,
               "the extras inbox takes the first");
        EXPECT(!extras_inbox_take(&in, x), "the same extras again change nothing");
        EXPECT(extras_inbox_take(&in, t) && in.scene == 0, "newer extras replace the ones before");
        GameEvent bad = x;
        bad.kind = 8;
        GameEvent look = good_event(EV_LOOK);
        GameEvent sc = x;
        sc.scene = 0x62626262;
        EXPECT(!extras_inbox_take(&in, bad) && !extras_inbox_take(&in, look) && !extras_inbox_take(&in, sc) &&
                   in.scene == 0 && in.now == t.kind,
               "the extras inbox takes no other event, no bit past the three and no bad scene");
        extras_inbox_reset(&in);
        EXPECT(!in.known && in.now == 0, "the extras inbox forgets at a new session");
    }

    // SAVE_PART: each part exactly its client's size, from the host only,
    // canonical.
    for (uint8_t part = 0; part < SP_END; part++)
    {
        static SavePart sp;
        good_part(&sp, part);
        size_t want = part == SP_PLYR ? 3 + 11 + 328 : 3 + 11 + 400;
        size_t n = encode_part(sp, Role::Host, buf, sizeof buf);
        uint8_t again[kMaxPayload];
        EXPECT(n == want && n == save_part_msg_size(part) && parse_payload(buf, n, Role::Host, &q) &&
                   q.has == HAS_SAVE_PART && !memcmp(&q.part, &sp, sizeof sp) &&
                   encode_payload(q, Role::Host, again, sizeof again) == n && !memcmp(again, buf, n),
               "save part %d round trip (%zu bytes)", (int)part, n);
        EXPECT(buf[3 + 11 + 4] == (uint8_t)sp.w[1] && buf[3 + 11 + 7] == (uint8_t)(sp.w[1] >> 24),
               "save part %d's words little-endian on the wire", (int)part);
        EXPECT(!parse_payload(buf, n, Role::Client, &q) && encode_part(sp, Role::Client, buf, sizeof buf) == 0,
               "save part %d from the guest refused (parser and encoder)", (int)part);
        n = encode_part(sp, Role::Host, buf, sizeof buf);
        EXPECT(!parse_payload(buf, n - 1, Role::Host, &q), "save part %d cut short refused", (int)part);
        uint8_t longer[kMaxPayload];
        memcpy(longer, buf, n);
        longer[n] = 0;
        size_t body = n - 3 + 1;
        longer[1] = (uint8_t)body;
        longer[2] = (uint8_t)(body >> 8);
        EXPECT(!parse_payload(longer, n + 1, Role::Host, &q), "save part %d one byte long refused", (int)part);
        auto patched = [&](size_t at, uint8_t v) {
            size_t m = encode_part(sp, Role::Host, buf, sizeof buf);
            buf[3 + at] = v;
            return parse_payload(buf, m, Role::Host, &q);
        };
        EXPECT(!patched(3, 'b') && !patched(6, 0x01), "save part %d for no level refused", (int)part);
        EXPECT(patched(0, 7) && patched(1, 0x80), "save part %d: other request numbers accepted", (int)part);
        {
            size_t m = encode_part(sp, Role::Host, buf, sizeof buf);
            buf[3] = 0;
            buf[4] = 0;
            SavePart z = sp;
            z.req = 0;
            EXPECT(m > 0 && !parse_payload(buf, m, Role::Host, &q) && encode_part(z, Role::Host, buf, sizeof buf) == 0,
                   "save part %d with request number 0 refused (parser and encoder)", (int)part);
        }
        EXPECT(!patched(11, (uint8_t)(sp.w[0] & ~1u)), "save part %d whose first bit says there is none refused",
               (int)part);
        // The other part's size under this part's number: refused before a word is read.
        EXPECT(!patched(2, (uint8_t)(1 - part)) && !patched(2, SP_END) && !patched(2, 0xFF),
               "save part %d under another part's number, or none, refused", (int)part);
        SavePart past = sp;
        if (part == SP_PLYR)
        {
            past.w[kPlyrWords] = 1;
            SavePart lay = sp;
            lay.layout = 1;
            EXPECT(encode_part(past, Role::Host, buf, sizeof buf) == 0 &&
                       encode_part(lay, Role::Host, buf, sizeof buf) == 0 && !patched(7, 1),
                   "the progress part: a word past its client, or a layout, refused");
        }
        else
        {
            EXPECT(patched(7, 1), "the counters part: any layout hash accepted (this game compares it)");
        }
        // On its own in a datagram, as the host's I/O thread sends it, it
        // reaches the guest's game.
        static FuzzRig rig;
        bool up = rig.init();
        static Payload bp;
        payload_clear(&bp);
        bp.has = HAS_SAVE_PART;
        bp.part = sp;
        uint8_t pl[kMaxPayload];
        size_t pn = encode_payload(bp, Role::Host, pl, sizeof pl);
        uint8_t pkt[kMaxDatagram];
        size_t pm = session_seal(rig.host.session(), pl, pn, pkt, rig.now);
        uint64_t before = rig.parts_delivered;
        rig.client.on_datagram(rig.host_addr, pkt, pm, rig.now);
        EXPECT(up && pn > 0 && pm > 0 && rig.parts_delivered == before + 1 &&
                   rig.client.state() == ClientState::Connected,
               "save part %d alone in a datagram reaches the guest's game", (int)part);
        // Beside a state and events: it fits one datagram.
        static Payload big;
        payload_clear(&big);
        big.has = HAS_PSTATE | HAS_SAVE_PART | HAS_PICKUPS;
        big.pstate = good_state(0);
        big.pick.scene = kBB02;
        big.pick.count = kMaxPickups;
        big.part = sp;
        size_t bn = encode_payload(big, Role::Host, buf, sizeof buf);
        EXPECT(bn > 0 && bn <= kMaxPayload, "save part %d beside a state and a full pickup table fits (%zu bytes)",
               (int)part, bn);
    }

    // The progress check: every value as zSceneLoad reads it.
    {
        GoodPlyr v;
        v.chest[19] = 99;
        v.pickups[0] = 9999;
        PlyrValues got;
        size_t at = 99, bits = 0;
        EXPECT(check_plyr(v, &got, &at, &bits) == PF_OK && bits == 1 + 4 * 32 + 16 + 20 * 64 + 10 * 8 &&
                   got.shiny == 99999 && got.tokens == 999 && got.spent == -15 && got.chest[19] == 99 &&
                   got.level_pickups[0] == 9999 && got.powerup[8] == 3 && got.powerup[1] == 2,
               "a good progress part: checked, %zu bits, its values read back", bits);
        // The bits past what the game reads are set to 0, and nothing else.
        BlockWriter bw;
        write_plyr(bw, v);
        uint32_t clean[kBlockWords];
        memcpy(clean, bw.w, sizeof clean);
        for (size_t i = 60; i < kPlyrWords; i++)
            bw.w[i] = 0xFFFFFFFFu;
        EXPECT(plyr_check(bw.w, nullptr, nullptr, nullptr) == PF_OK && !memcmp(bw.w, clean, 4 * kPlyrWords),
               "the progress part's bits past its values set to 0, the rest unchanged");
        GoodPlyr g = v;
        g.exists = 0;
        EXPECT(check_plyr(g) == PF_EXISTS, "no progress refused");
        uint32_t GoodPlyr::*fields[3] = { &GoodPlyr::tokens, &GoodPlyr::total, &GoodPlyr::opened };
        const uint32_t past[3] = { 1000, 1981, 1981 };
        bool all = true;
        for (int k = 0; k < 3; k++)
        {
            g = v;
            g.*fields[k] = past[k];
            all = all && check_plyr(g) == PF_PROGRESS;
            g.*fields[k] = 0xFFFFFFFFu;
            all = all && check_plyr(g) == PF_PROGRESS;
        }
        EXPECT(all, "tokens 1000, chests 1981 (and 2^32-1) refused");
        g = v;
        g.shiny = 100000;
        bool big = check_plyr(g) == PF_OK;
        g.shiny = 0xFFFFFFFFu;
        big = big && check_plyr(g) == PF_OK;
        EXPECT(big, "shiny objects 100000 and 2^32-1 taken (a manliness_max save)");
        g = v;
        g.spent = 16;
        GoodPlyr g2 = v;
        g2.spent = -16;
        GoodPlyr g3 = v;
        g3.spent = 15;
        EXPECT(check_plyr(g) == PF_PROGRESS && check_plyr(g2) == PF_PROGRESS && check_plyr(g3) == PF_OK,
               "upgrade points spent: 16 and -16 refused, 15 accepted");
        g = v;
        g.chest[7] = 100;
        EXPECT(check_plyr(g, nullptr, &at) == PF_PROGRESS && at == 7, "a level's 100 chests refused");
        g = v;
        g.pickups[12] = 10000;
        EXPECT(check_plyr(g, nullptr, &at) == PF_PICKUPS && at == 12, "a level's 10000 pickups refused");
        g = v;
        g.powerup[7] = 3;
        g2 = v;
        g2.powerup[9] = 4;
        g3 = v;
        g3.powerup[0] = 0xFF;
        EXPECT(check_plyr(g, nullptr, &at) == PF_POWERUP && at == 7 && check_plyr(g2, nullptr, &at) == PF_POWERUP &&
                   at == 9 && check_plyr(g3) == PF_POWERUP,
               "moves: a move at 3, health at 4 and 255 refused");
        EXPECT(part_fault_text(PF_POWERUP)[0] != 0 && part_fault_text(200)[0] != 0, "fault texts");
    }

    // The counters check: each task counter as xCounterLoad reads it, the
    // host's cheats set to 0.
    {
        const size_t kTasks = 114; // the game's own TASK COUNTER GROUP (mnuc.HIP)
        auto write = [&](BlockWriter& bw, size_t n, uint32_t badAt, uint32_t state, int16_t count, uint32_t cheats) {
            bw.bit(1);
            for (size_t i = 0; i < n; i++)
            {
                bw.bit(i & 1);
                bw.value(i == badAt ? state : 0, 1);
                bw.value((uint16_t)(i == badAt ? count : (int16_t)(i % 3)), 2);
            }
            bw.value(cheats, 4);
        };
        BlockWriter bw;
        write(bw, kTasks, 9999, 0, 0, 0x0000BEEFu);
        size_t at = 0, bits = 0;
        uint32_t keep[kBlockWords];
        memcpy(keep, bw.w, sizeof keep);
        EXPECT(cntr_check(bw.w, kTasks, &at, &bits) == PF_OK && at == kTasks && bits == 1 + 25 * kTasks + 32,
               "a good counters part: %zu task counters, %zu bits", kTasks, bits);
        BlockWriter none;
        write(none, kTasks, 9999, 0, 0, 0);
        EXPECT(!memcmp(bw.w, none.w, 4 * kCntrWords) && memcmp(bw.w, keep, 4 * kCntrWords) != 0,
               "the host's cheats set to 0, nothing else changed");
        BlockWriter b1, b2, b3, b4;
        write(b1, kTasks, 40, 2, 0, 0);
        write(b2, kTasks, 41, 0, 10000, 0);
        write(b3, kTasks, 42, 1, -9999, 0);
        write(b4, kTasks, 43, 0, -10000, 0);
        size_t at1 = 0, at2 = 0, at4 = 0;
        EXPECT(cntr_check(b1.w, kTasks, &at1, nullptr) == PF_COUNTER && at1 == 40 &&
                   cntr_check(b2.w, kTasks, &at2, nullptr) == PF_COUNTER && at2 == 41 &&
                   cntr_check(b3.w, kTasks, nullptr, nullptr) == PF_OK &&
                   cntr_check(b4.w, kTasks, &at4, nullptr) == PF_COUNTER && at4 == 43,
               "a task counter's state 2 and counts 10000, -10000 refused; state 1 and -9999 accepted");
        BlockWriter b5;
        b5.bit(0);
        EXPECT(cntr_check(b5.w, kTasks, nullptr, nullptr) == PF_EXISTS, "no counters refused");
        // More counters than the client holds: past its 3200 bits the reads
        // give 0, as the game's, and the checker reads nothing past it.
        BlockWriter b6;
        write(b6, 128, 9999, 0, 0, 0xFFFFFFFFu);
        EXPECT(cntr_check(b6.w, 200, &at, &bits) == PF_OK && bits == 1 + 25 * 200 + 32,
               "200 counters: read past the part as 0 (%zu bits)", bits);
        EXPECT(cntr_check(b6.w, 0, nullptr, &bits) == PF_OK && bits == 33, "no counters at all: only the cheats");
    }
}

// ---------------------------------------------------------------------------
// 2j. Protocol 9: the guest's mailboxes for the host's LEVEL_BLOCK, SAVE_PART
// and LEVEL_STATE (iCoop.cpp's I/O thread keeps them by these rules): only
// what the game thread waits on, each once, the newest state part

static void test_inboxes()
{
    printf("[2j] protocol 9: the guest's mailboxes: blocks and parts nobody asked for, copies, older state parts\n");
    const uint32_t kPT01 = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
    // LEVEL_BLOCK.
    {
        BlockInbox in;
        block_inbox_reset(&in);
        LevelBlock b, got;
        good_block(&b); // BB02, request 3
        EXPECT(block_inbox_offer(&in, b) == IN_UNASKED && !block_inbox_take(&in, &got),
               "a block while nothing is waited on: not taken");
        block_inbox_expect(&in, kBB02, 5);
        LevelBlock old = b, other = b, mine = b, copy = b;
        old.req = 4;
        other.scene = kPT01;
        other.req = 5;
        mine.req = 5;
        mine.w[7] = 0x11111111;
        copy.req = 5;
        copy.w[7] = 0x22222222;
        EXPECT(block_inbox_offer(&in, old) == IN_UNASKED && block_inbox_offer(&in, other) == IN_UNASKED &&
                   !block_inbox_take(&in, &got),
               "an older request's block, and another level's with the same number: not taken");
        EXPECT(block_inbox_offer(&in, mine) == IN_TAKEN && block_inbox_offer(&in, copy) == IN_AGAIN,
               "the block waited on taken; a later copy is a copy");
        EXPECT(block_inbox_take(&in, &got) && got.w[7] == 0x11111111 && got.scene == kBB02 && got.req == 5,
               "the game thread gets the first copy");
        EXPECT(!block_inbox_take(&in, &got) && block_inbox_offer(&in, copy) == IN_AGAIN &&
                   !block_inbox_take(&in, &got),
               "once: its later copies (sent until the host hears back) are dropped quietly");
        EXPECT(block_inbox_offer(&in, old) == IN_UNASKED, "an older one after it: not asked for");
        // A request given up on (the wait ran out): its block, when it
        // comes, is not asked for.
        block_inbox_expect(&in, kBB02, 6);
        block_inbox_expect(&in, 0, 0);
        LevelBlock late = b;
        late.req = 6;
        EXPECT(block_inbox_offer(&in, late) == IN_UNASKED && !block_inbox_take(&in, &got),
               "a request given up on: its block is not taken");
        // A newer request before the block of the one before was taken.
        block_inbox_expect(&in, kBB02, 7);
        LevelBlock b7 = b, b8 = b;
        b7.req = 7;
        b8.req = 8;
        EXPECT(block_inbox_offer(&in, b7) == IN_TAKEN, "request 7's block came");
        block_inbox_expect(&in, kBB02, 8);
        EXPECT(!block_inbox_take(&in, &got), "request 8 asked before 7's was taken: 7's is forgotten");
        EXPECT(block_inbox_offer(&in, b7) == IN_UNASKED && block_inbox_offer(&in, b8) == IN_TAKEN &&
                   block_inbox_take(&in, &got) && got.req == 8,
               "then only 8's is taken");
        // Blocks the parser would never pass are never taken.
        block_inbox_expect(&in, kBB02, 9);
        LevelBlock bad[4];
        for (int k = 0; k < 4; k++)
        {
            bad[k] = b;
            bad[k].req = 9;
        }
        bad[0].flags = 0x80;
        bad[1].w[0] &= ~1u; // "there is one", without its own first bit
        bad[2].scene = 0;
        bad[3].flags = 0;    // no block, but words in it
        bool none = true;
        for (int k = 0; k < 4; k++)
            none = none && block_inbox_offer(&in, bad[k]) == IN_UNASKED;
        EXPECT(none && !block_inbox_take(&in, &got), "blocks that are not valid: never taken");
    }
    // SAVE_PART.
    {
        PartInbox in;
        part_inbox_reset(&in);
        SavePart plyr, cntr, p2, c2;
        good_part(&plyr, SP_PLYR); // request 5
        good_part(&cntr, SP_CNTR);
        SavePart gp, gc;
        EXPECT(part_inbox_offer(&in, plyr) == IN_UNASKED && part_inbox_offer(&in, cntr) == IN_UNASKED &&
                   !part_inbox_take(&in, &gp, &gc),
               "parts while nothing is waited on: not taken");
        part_inbox_expect(&in, 5);
        p2 = plyr;
        p2.w[3] = 0x33333333;
        c2 = cntr;
        c2.req = 4;
        EXPECT(part_inbox_offer(&in, plyr) == IN_TAKEN && part_inbox_offer(&in, p2) == IN_AGAIN &&
                   !part_inbox_take(&in, &gp, &gc),
               "the progress part taken, its copy a copy; not done without the counters");
        EXPECT(part_inbox_offer(&in, c2) == IN_UNASKED && !part_inbox_take(&in, &gp, &gc),
               "an older request's counters: not taken");
        EXPECT(part_inbox_offer(&in, cntr) == IN_TAKEN && part_inbox_take(&in, &gp, &gc) &&
                   gp.part == SP_PLYR && gc.part == SP_CNTR && gp.req == 5 && gc.req == 5 &&
                   gp.w[3] == plyr.w[3],
               "both parts of the request, the first copy of each");
        EXPECT(!part_inbox_take(&in, &gp, &gc) && part_inbox_offer(&in, plyr) == IN_AGAIN &&
                   part_inbox_offer(&in, cntr) == IN_AGAIN && !part_inbox_take(&in, &gp, &gc),
               "once: later copies are dropped quietly");
        SavePart p6 = plyr;
        p6.req = 6;
        EXPECT(part_inbox_offer(&in, p6) == IN_UNASKED, "a request never made: not asked for");
        part_inbox_expect(&in, 7);
        SavePart bad[4];
        for (int k = 0; k < 4; k++)
        {
            bad[k] = plyr;
            bad[k].req = 7;
        }
        bad[0].part = SP_END;
        bad[1].w[kPlyrWords] = 1; // a word past the progress client
        bad[2].w[0] &= ~1u;
        bad[3].layout = 5; // the progress part has no layout
        bool none = true;
        for (int k = 0; k < 4; k++)
            none = none && part_inbox_offer(&in, bad[k]) == IN_UNASKED;
        EXPECT(none && !part_inbox_take(&in, &gp, &gc), "parts that are not valid: never taken");
        part_inbox_expect(&in, 0);
        SavePart p7 = plyr;
        p7.req = 7;
        EXPECT(part_inbox_offer(&in, p7) == IN_UNASKED, "a request given up on: its parts are not taken");
    }
    // LEVEL_STATE.
    {
        StateInbox in;
        state_inbox_reset(&in);
        LevelState s, got;
        good_state(&s, 1500, 0, 0x123456789ULL); // seq 77, two parts
        LevelState s76 = s, s78 = s, t1 = s;
        s76.seq = 76;
        s78.seq = 78;
        good_state(&t1, 1500, 1, 0xABCDEFULL);
        t1.seq = 0xFFFFFFF0u;
        EXPECT(state_inbox_offer(&in, s) == IN_TAKEN && state_inbox_offer(&in, s) == IN_AGAIN &&
                   state_inbox_offer(&in, s76) == IN_AGAIN,
               "a part taken; the same again and an older one that came late are not");
        EXPECT(state_inbox_offer(&in, s78) == IN_TAKEN && state_inbox_offer(&in, t1) == IN_TAKEN,
               "a newer one of the part replaces it; the other part is its own");
        EXPECT(state_inbox_take(&in, &got) && got.part == 0 && got.seq == 78 && state_inbox_take(&in, &got) &&
                   got.part == 1 && got.seq == 0xFFFFFFF0u && !state_inbox_take(&in, &got),
               "the newest of each part, once, the lower part first");
        LevelState wrap = t1;
        wrap.seq = 3;
        EXPECT(state_inbox_offer(&in, wrap) == IN_TAKEN && state_inbox_offer(&in, t1) == IN_AGAIN,
               "its numbers wrap: 3 is newer than 0xFFFFFFF0, which is then older");
        LevelState bad[3];
        for (int k = 0; k < 3; k++)
        {
            bad[k] = s;
            bad[k].seq = 1000;
        }
        bad[0].things = 0;
        bad[1].part = 1;
        bad[1].things = 1000; // a part past the table's
        bad[2].seq = 0;
        bool none = true;
        for (int k = 0; k < 3; k++)
            none = none && state_inbox_offer(&in, bad[k]) == IN_UNASKED;
        EXPECT(none, "parts that are not valid: never taken");
        state_inbox_reset(&in);
        EXPECT(state_inbox_offer(&in, s76) == IN_TAKEN, "a new session: any number is taken first");
    }
}

// ---------------------------------------------------------------------------
// 8. The home network: finding games (iNetDisc.h, docs/MULTIPLAYER.md 14.2)

static NetAddr A(const char* text)
{
    NetAddr a;
    memset(&a, 0, sizeof a);
    if (!addr_parse(text, 1, &a))
    {
        sFailures++;
        printf("  FAIL: the test's own address %s does not parse\n", text);
    }
    return a;
}

static Offer disc_offer(const char* name)
{
    Offer o;
    memset(&o, 0, sizeof o);
    o.disc_version = kDiscVersion;
    o.proto = kProtoVersion;
    for (int i = 0; i < 8; i++)
    {
        o.nonce[i] = (uint8_t)(0xA0 + i);
        o.build[i] = (uint8_t)(0x10 + i);
        o.files[i] = (uint8_t)(0x30 + i);
    }
    o.game_port = 2171;
    o.instance = 0xC0FFEE01;
    o.state = OFFER_WAITING;
    o.platform = PLAT_WINDOWS;
    o.scene = kBB02;
    snprintf(o.name, sizeof o.name, "%s", name);
    return o;
}

static size_t enc(const Offer& o, uint8_t* b)
{
    return encode_offer(b, 128, o);
}

static IfRecord rec(bool up, bool hw, bool loop, bool p2p, bool bc)
{
    IfRecord r;
    memset(&r, 0, sizeof r);
    r.up = up;
    r.hardware = hw;
    r.loopback = loop;
    r.point_to_point = p2p;
    r.broadcast = bc;
    return r;
}

static void rec_addr(IfRecord& r, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t prefix,
                     bool preferred = true)
{
    uint8_t ip[4] = { a, b, c, d };
    memcpy(r.addr[r.count].ip, ip, 4);
    r.addr[r.count].prefix = prefix;
    r.addr[r.count].preferred = preferred;
    r.count++;
}

static std::string if_text(const IfV4* l, size_t n)
{
    std::string s;
    for (size_t i = 0; i < n; i++)
    {
        char t[32];
        snprintf(t, sizeof t, "%s%u.%u.%u.%u/%u", i ? " " : "", l[i].ip[0], l[i].ip[1], l[i].ip[2],
                 l[i].ip[3], l[i].prefix);
        s += t;
    }
    return s;
}

static void test_discovery()
{
    printf(
        "[8] the home network: DISCOVER and OFFER, the responder, the finder, interfaces, the probe\n");
    uint8_t nonce[kDiscNonce] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint8_t q[256], b[256];
    Discover dq;

    // DISCOVER: exactly 128 bytes, strict for version 1, the prefix only for a newer one.
    size_t qn = encode_discover(q, sizeof q, nonce);
    EXPECT(qn == kDiscoverSize && !memcmp(q, "TSDQ", 4) && q[4] == 1 && q[5] == 0 &&
               !memcmp(q + 6, nonce, 8),
           "DISCOVER is %zu bytes", qn);
    EXPECT(parse_discover(q, qn, &dq) && dq.version == 1 && !memcmp(dq.nonce, nonce, 8),
           "DISCOVER parses");
    for (size_t n : { (size_t)0, (size_t)14, (size_t)127, (size_t)129, (size_t)200 })
        EXPECT(!parse_discover(q, n, &dq), "a %zu-byte question is refused", n);
    memcpy(b, q, qn);
    b[0] = 'X';
    EXPECT(!parse_discover(b, qn, &dq), "wrong magic");
    memcpy(b, q, qn);
    b[4] = 0;
    EXPECT(!parse_discover(b, qn, &dq), "version 0");
    memcpy(b, q, qn);
    b[5] = 1;
    EXPECT(!parse_discover(b, qn, &dq), "version 1 with flags");
    for (size_t at : { (size_t)14, (size_t)70, (size_t)127 })
    {
        memcpy(b, q, qn);
        b[at] = 0x40;
        EXPECT(!parse_discover(b, qn, &dq), "version 1 with padding byte %zu set", at);
    }
    memcpy(b, q, qn);
    b[4] = 2;
    b[5] = 0xFF;
    b[100] = 9;
    EXPECT(parse_discover(b, qn, &dq) && dq.version == 2 && !memcmp(dq.nonce, nonce, 8),
           "a newer version's question is read by its prefix (so it is answered)");

    // OFFER: 45 to 60 bytes, strict and canonical.
    Offer o = disc_offer("H"), back;
    size_t on = enc(o, b);
    EXPECT(on == kOfferMin, "the shortest OFFER is %zu bytes", on);
    EXPECT(parse_offer(b, on, &back) == OFFER_V1 && enc(back, q) == on && !memcmp(q, b, on),
           "it re-encodes");
    o = disc_offer("Sixteen chars ok");
    on = enc(o, b);
    EXPECT(on == kOfferMax && on < kDiscoverSize,
           "the longest is %zu bytes, smaller than the question", on);
    EXPECT(parse_offer(b, on, &back) == OFFER_V1 && !strcmp(back.name, "Sixteen chars ok") &&
               back.game_port == 2171 && back.instance == 0xC0FFEE01 && back.scene == kBB02 &&
               back.platform == PLAT_WINDOWS && !memcmp(back.nonce, o.nonce, 8) &&
               !memcmp(back.build, o.build, 8) && !memcmp(back.files, o.files, 8),
           "every field comes back");
    EXPECT(!memcmp(b, "TSDR", 4) && b[4] == 1 && b[5] == kProtoVersion && b[6] == 0 &&
               !memcmp(b + 7, o.nonce, 8),
           "the fixed prefix: magic, disc_version, proto_version, nonce at 0, 4, 5, 7");
    o = disc_offer("Host");
    on = enc(o, b);
    EXPECT(parse_offer(b, on - 1, &back) == OFFER_BAD, "a short one");
    b[on] = 0;
    EXPECT(parse_offer(b, on + 1, &back) == OFFER_BAD, "a trailing byte");
    for (size_t n = kOfferPrefix; n < kOfferMin; n++)
        EXPECT(parse_offer(b, n, &back) == OFFER_BAD, "a version 1 offer cut to %zu bytes", n);
    struct
    {
        size_t at;
        uint8_t v;
        const char* what;
    } bad[] = {
        { 0, 'X', "magic" },
        { 4, 0, "disc_version 0" },
        { 31, 0xFF, "game port 1023" }, // with [32] below
        { 37, 2, "state 2" },
        { 39, 'b', "a lower-case scene" },
        { 43, 0, "name length 0" },
        { 43, 5, "name length past the end" },
        { 44, ' ', "a leading space" },
        { 45, '!', "a name character outside the rule" },
        { 46, 0, "a NUL inside the name" },
    };
    for (const auto& x : bad)
    {
        uint8_t c[128];
        memcpy(c, b, on);
        c[x.at] = x.v;
        if (x.at == 31)
            c[32] = 0x03;
        EXPECT(parse_offer(c, on, &back) == OFFER_BAD, "OFFER with %s is refused", x.what);
    }
    o = disc_offer("Host");
    o.instance = 0;
    EXPECT(enc(o, b) == 0, "the encoder refuses instance 0");
    o = disc_offer("Host");
    o.game_port = 1023;
    EXPECT(enc(o, b) == 0, "and a port below 1024");
    o = disc_offer("");
    EXPECT(enc(o, b) == 0, "and an empty name");
    o = disc_offer("Host");
    o.game_port = 65535;
    o.state = OFFER_HAS_PLAYER;
    o.scene = 0;
    on = enc(o, b);
    EXPECT(on && parse_offer(b, on, &back) == OFFER_V1 && back.state == 1 && back.scene == 0 &&
               back.game_port == 65535,
           "a full game between levels on port 65535");
    for (uint8_t p : { (uint8_t)0, (uint8_t)6, (uint8_t)200 })
    {
        o = disc_offer("Host");
        o.platform = p;
        on = enc(o, b);
        EXPECT(on && parse_offer(b, on, &back) == OFFER_V1 && back.platform == p &&
                   !strcmp(disc_platform_name(p), "other device"),
               "an unknown platform %u is kept as \"other device\"", p);
    }
#if defined(_WIN32)
    const uint8_t kThis = PLAT_WINDOWS;
#elif defined(__ANDROID__)
    const uint8_t kThis = PLAT_ANDROID;
#elif defined(__SWITCH__)
    const uint8_t kThis = PLAT_SWITCH;
#elif defined(__APPLE__)
    const uint8_t kThis = PLAT_MACOS;
#elif defined(__linux__)
    const uint8_t kThis = PLAT_LINUX;
#else
    const uint8_t kThis = PLAT_OTHER;
#endif
    EXPECT(!strcmp(disc_platform_name(PLAT_WINDOWS), "Windows") &&
               !strcmp(disc_platform_name(PLAT_ANDROID), "Android") &&
               !strcmp(disc_platform_name(PLAT_SWITCH), "Switch") &&
               !strcmp(disc_platform_name(PLAT_LINUX), "Linux") && disc_this_platform() == kThis,
           "platform names, and this build says its own (%s)", disc_platform_name(disc_this_platform()));
    uint8_t newer[40] = { 'T', 'S', 'D', 'R', 2, 9, 0, 7, 7, 7, 7, 7, 7, 7, 7, 0xEE };
    EXPECT(parse_offer(newer, 16, &back) == OFFER_NEWER && back.disc_version == 2 &&
               back.proto == 9 && back.nonce[0] == 7,
           "a newer version's offer: its prefix only");
    EXPECT(parse_offer(newer, 14, &back) == OFFER_BAD, "shorter than the prefix");
    uint8_t big[128] = { 'T', 'S', 'D', 'R', 2 };
    EXPECT(parse_offer(big, 128, &back) == OFFER_BAD && parse_offer(big, 127, &back) == OFFER_NEWER,
           "never as large as a question, even a newer one");

    // Addresses.
    uint8_t ip[4];
    struct
    {
        const char* a;
        bool priv;
    } pr[] = { { "10.0.0.1", true },    { "172.16.5.4", true },    { "172.31.255.1", true },
               { "172.32.0.1", false }, { "192.168.0.116", true }, { "169.254.10.1", true },
               { "100.64.0.1", false }, { "203.0.113.7", false },  { "127.0.0.1", false },
               { "8.8.8.8", false },    { "192.169.0.1", false } };
    for (const auto& x : pr)
        EXPECT(v4_of(A(x.a), ip) && v4_private(ip) == x.priv, "%s private: %d", x.a, (int)x.priv);
    EXPECT(!v4_of(A("[2001:db8::1]:5"), ip), "IPv6 is not IPv4");
    IfV4 home = { { 192, 168, 0, 116 }, 24 };
    uint8_t bc[4];
    v4_broadcast(home, bc);
    EXPECT(bc[0] == 192 && bc[1] == 168 && bc[2] == 0 && bc[3] == 255, "the subnet broadcast");
    IfV4 wide = { { 10, 5, 0, 2 }, 16 };
    v4_broadcast(wide, bc);
    EXPECT(bc[2] == 255 && bc[3] == 255, "a /16's");
    // A question goes to both broadcasts on every network: a VPN app may take
    // the limited one into its tunnel.
    {
        NetAddr to[kAskTargets];
        size_t m = disc_ask_targets(home, kDiscPort, to);
        EXPECT(m == 2 && addr_equal(to[0], A("255.255.255.255:2172")) &&
                   addr_equal(to[1], A("192.168.0.255:2172")),
               "a question: the limited broadcast and the subnet's (%u targets)", (unsigned)m);
        m = disc_ask_targets(wide, 24850, to);
        EXPECT(m == 2 && addr_equal(to[0], A("255.255.255.255:24850")) &&
                   addr_equal(to[1], A("10.5.255.255:24850")),
               "a /16's question: both broadcasts, on the port asked");
    }
    v4_of(A("192.168.0.9"), ip);
    EXPECT(v4_in_subnet(ip, home) && !v4_in_subnet(ip, wide), "subnets");

    // The interface filter, over recorded adapter lists. This PC's (read
    // with Get-NetAdapter / Get-NetIPAddress): Wi-Fi in; the VPN adapter
    // (type 53, not hardware, disconnected, still holding 10.5.0.2/16) out;
    // the disconnected Ethernet port and the virtual adapters with only
    // 169.254 out; loopback out.
    {
        IfRecord pc[8];
        size_t n = 0;
        pc[n] = rec(false, false, false, true, false); // NordLynx
        rec_addr(pc[n], 10, 5, 0, 2, 16, false);
        rec_addr(pc[n++], 169, 254, 5, 254, 16, false);
        pc[n] = rec(true, true, false, false, true); // Wi-Fi
        rec_addr(pc[n++], 192, 168, 0, 116, 24);
        pc[n] = rec(false, true, false, false, true); // Ethernet, unplugged
        rec_addr(pc[n++], 169, 254, 223, 10, 16, false);
        pc[n] = rec(false, false, false, false, true); // Wi-Fi Direct virtual adapter
        rec_addr(pc[n++], 169, 254, 205, 25, 16, false);
        pc[n++] =
            rec(true, false, false, false, true); // WAN Miniport (IP): up, virtual, no address
        pc[n] = rec(true, false, true, false, false); // loopback
        rec_addr(pc[n++], 127, 0, 0, 1, 8);
        IfV4 out[kMaxIfs];
        size_t k = if_filter(pc, n, out, kMaxIfs);
        EXPECT(k == 1 && if_text(out, k) == "192.168.0.116/24", "this PC: Wi-Fi only: %s",
               if_text(out, k).c_str());
        // The VPN connected: up, its address in use, still not hardware.
        pc[0].up = true;
        pc[0].addr[0].preferred = true;
        k = if_filter(pc, n, out, kMaxIfs);
        EXPECT(k == 1 && if_text(out, k) == "192.168.0.116/24", "with the VPN connected: %s",
               if_text(out, k).c_str());
        // Even a VPN that claimed to be hardware is a point-to-point link.
        pc[0].hardware = true;
        k = if_filter(pc, n, out, kMaxIfs);
        EXPECT(k == 1, "a point-to-point adapter never counts: %s", if_text(out, k).c_str());
    }
    {
        IfRecord r[16];
        size_t n = 0;
        r[n] = rec(true, true, false, false, true); // a cable between two devices: 169.254 only
        rec_addr(r[n++], 169, 254, 9, 9, 16);
        r[n] = rec(true, true, false, false, true); // Ethernet with a router and a stale 169.254
        rec_addr(r[n], 169, 254, 1, 1, 16);
        rec_addr(r[n++], 192, 168, 1, 5, 24);
        r[n] = rec(true, true, false, true, false); // tun0 (Android or Linux VPN)
        rec_addr(r[n++], 10, 8, 0, 2, 24);
        r[n] = rec(true, true, false, false, false); // no IFF_BROADCAST
        rec_addr(r[n++], 10, 9, 0, 2, 24);
        r[n] = rec(true, true, false, false, true); // a public address, /31, /32 and /7
        rec_addr(r[n], 203, 0, 113, 7, 24);
        rec_addr(r[n], 10, 1, 0, 1, 31);
        rec_addr(r[n], 10, 2, 0, 1, 32);
        rec_addr(r[n++], 10, 3, 0, 1, 7);
        r[n] = rec(true, true, false, false,
                   true); // a tentative address, and the network's own and broadcast
        rec_addr(r[n], 192, 168, 7, 7, 24, false);
        rec_addr(r[n], 192, 168, 8, 0, 24);
        rec_addr(r[n++], 192, 168, 9, 255, 24);
        r[n] = rec(true, true, false, false, true); // the same address twice
        rec_addr(r[n++], 192, 168, 1, 5, 24);
        IfV4 out[kMaxIfs];
        size_t k = if_filter(r, n, out, kMaxIfs);
        EXPECT(if_text(out, k) == "169.254.9.9/16 192.168.1.5/24", "Android / Linux style list: %s",
               if_text(out, k).c_str());
        // At most 8, however many adapters.
        IfRecord many[12];
        for (int i = 0; i < 12; i++)
        {
            many[i] = rec(true, true, false, false, true);
            rec_addr(many[i], 10, (uint8_t)i, 0, 2, 24);
        }
        k = if_filter(many, 12, out, kMaxIfs);
        EXPECT(k == kMaxIfs, "capped at %zu: %zu", (size_t)kMaxIfs, k);
    }
    {
        // This PC's own list, as the game reads it: only private addresses
        // with a usable prefix (printed for the record).
        IfV4 live[kMaxIfs];
        size_t k = if_list(live, kMaxIfs);
        bool ok = k <= kMaxIfs;
        for (size_t i = 0; i < k; i++)
            ok = ok && v4_private(live[i].ip) && live[i].prefix >= 8 && live[i].prefix <= 30;
        printf("  this PC's networks: %s\n", k ? if_text(live, k).c_str() : "(none)");
        EXPECT(ok, "every interface the game uses is private: %s", if_text(live, k).c_str());
    }

    // The last-host probe: private IPv4 only (127.x in the test mode too).
    NetAddr pa;
    EXPECT(disc_probe_target("192.168.0.23:2171", kDiscPort, false, &pa) &&
               addr_equal(pa, A("192.168.0.23:2172")),
           "a private address is asked on 2172");
    EXPECT(disc_probe_target("10.1.2.3", 3000, false, &pa) && pa.port == 3000, "without a port");
    for (const char* t :
         { "203.0.113.7:2171", "8.8.8.8", "[2001:db8::1]:2171", "[::ffff:192.168.0.2]:5", "",
           "nonsense", "255.255.255.255", "127.0.0.1:2171", "100.64.1.1" })
        EXPECT(!disc_probe_target(t, kDiscPort, false, &pa) ||
                   (strstr(t, "::ffff:") && v4_of(pa, ip) && v4_private(ip)),
               "no probe to \"%s\"", t);
    EXPECT(!disc_probe_target(NULL, kDiscPort, false, &pa), "no address");
    EXPECT(disc_probe_target("127.0.0.1:2171", 4000, true, &pa) &&
               addr_equal(pa, A("127.0.0.1:4000")),
           "127.x only in the test mode");

    // Who answers at all.
    EXPECT(disc_host_visible(true, true, false, false, false), "a network host with Visible on");
    EXPECT(!disc_host_visible(true, false, false, false, false), "Visible off");
    EXPECT(!disc_host_visible(false, true, false, false, false), "not hosting");
    EXPECT(!disc_host_visible(true, true, true, false, false),
           "a loopback host, outside the test mode");
    EXPECT(disc_host_visible(true, true, true, false, true), "a loopback host in the test mode");
    EXPECT(!disc_host_visible(true, true, true, true, true) &&
               !disc_host_visible(true, true, false, true, false),
           "local co-op's host, never");

    // Buckets.
    {
        Bucket bk;
        memset(&bk, 0, sizeof bk);
        int got = 0;
        for (int i = 0; i < 10; i++)
            got += bucket_take(&bk, 0, 2, 4);
        EXPECT(got == 4, "a burst of 4 at time 0: %d", got);
        EXPECT(!bucket_take(&bk, 400 * kNsPerMs, 2, 4) && bucket_take(&bk, 500 * kNsPerMs, 2, 4),
               "then 2 a second");
        // Calls closer together than one token's time still add up.
        for (uint32_t rate : { 20u, 64u })
        {
            memset(&bk, 0, sizeof bk);
            got = 0;
            for (uint64_t t = 0; t < kNsPerSec; t += 10 * 1000)
                got += bucket_take(&bk, t, rate, rate);
            EXPECT(got >= (int)(2 * rate) - 1 && got <= (int)(2 * rate),
                   "calls 10 us apart for 1 s at %u a second: %d (burst + rate)", rate, got);
        }
    }

    // The responder: who gets an answer, how often, and how large.
    Responder r;
    memset(&r, 0, sizeof r);
    r.offer = disc_offer("Host");
    r.ifs[0] = home;
    r.ifs_count = 1;
    uint64_t now = 1000 * kNsPerSec;
    qn = encode_discover(q, sizeof q, nonce);
    size_t an = r.on_question(A("192.168.0.50:50000"), q, qn, now, b, sizeof b);
    EXPECT(an > 0 && an < qn && parse_offer(b, an, &back) == OFFER_V1 &&
               !memcmp(back.nonce, nonce, 8) && !strcmp(back.name, "Host"),
           "a neighbour's question is answered (%zu bytes) with its nonce", an);
    uint8_t dq2[kDiscoverSize];
    memcpy(dq2, q, qn);
    dq2[4] = 3;
    dq2[5] = 0x55;
    dq2[90] = 1;
    an = r.on_question(A("192.168.0.51:50000"), dq2, qn, now, b, sizeof b);
    EXPECT(an > 0 && parse_offer(b, an, &back) == OFFER_V1,
           "a newer joiner's question gets this version's answer");
    struct
    {
        const char* from;
        const char* what;
    } silent[] = { { "203.0.113.5:50000", "the internet" },
                   { "10.5.0.9:50000", "a private address on no network of this device (a VPN's)" },
                   { "192.168.1.9:50000", "another private subnet" },
                   { "192.168.0.50:1023", "a source port below 1024" },
                   { "192.168.0.255:50000", "the subnet's broadcast address" },
                   { "192.168.0.0:50000", "the subnet's network address" },
                   { "192.168.0.116:50000", "this device's own address" },
                   { "127.0.0.1:50000", "loopback, outside the test mode" },
                   { "[fe80::1]:50000", "IPv6" },
                   { "[::ffff:cb00:7105]:50000", "a mapped internet address" } };
    for (const auto& x : silent)
        EXPECT(r.on_question(A(x.from), q, qn, now, b, sizeof b) == 0, "silence for %s", x.what);
    // Malformed questions: silence, and no table entry for their source.
    {
        uint64_t used = 0;
        for (const auto& s : r.src)
            used += s.used;
        uint8_t m[kDiscoverSize + 8];
        size_t bad_n = 0;
        for (int k = 0; k < 7; k++)
        {
            memcpy(m, q, qn);
            size_t mn = qn;
            if (k == 0)
                mn = 127;
            if (k == 1)
                mn = 129;
            if (k == 2)
                m[1] = 'X';
            if (k == 3)
                m[4] = 0;
            if (k == 4)
                m[5] = 2;
            if (k == 5)
                m[127] = 1;
            if (k == 6)
                mn = 1;
            bad_n += r.on_question(A("192.168.0.77:50000"), m, mn, now, b, sizeof b) != 0;
        }
        uint64_t after = 0;
        for (const auto& s : r.src)
            after += s.used;
        EXPECT(bad_n == 0 && after == used,
               "malformed questions: silence (%zu answered), no rate-table work", bad_n);
    }
    // One address's flood: at most a burst of 4, then 2 a second.
    {
        Responder f = r;
        f.reset();
        f.ifs[0] = home;
        f.ifs_count = 1;
        int got = 0;
        for (int i = 0; i < 100; i++)
        {
            size_t n = f.on_question(A("192.168.0.60:50000"), q, qn,
                                     now + (uint64_t)i * 10 * kNsPerMs, b, sizeof b);
            EXPECT(n < qn, "never larger than the question");
            got += n > 0;
        }
        EXPECT(got >= 5 && got <= 6,
               "100 questions in a second from one address: %d answers (4 + 2 a second)", got);
        EXPECT(f.st.drop_rate == (uint64_t)(100 - got) && f.st.answered == (uint64_t)got,
               "counted: %llu dropped", (unsigned long long)f.st.drop_rate);
        // Another address is not held back by it.
        EXPECT(f.on_question(A("192.168.0.61:50000"), q, qn, now + kNsPerSec, b, sizeof b) > 0,
               "a second address still gets its answer");
    }
    // Everyone together: 20 a second.
    {
        Responder f = r;
        f.reset();
        f.ifs[0] = home;
        f.ifs_count = 1;
        int got = 0;
        for (int t = 0; t < 40; t++)
            for (int s = 0; s < 40; s++)
            {
                char a[32];
                snprintf(a, sizeof a, "192.168.0.%d:50000", 100 + s);
                got +=
                    f.on_question(A(a), q, qn, now + (uint64_t)t * 50 * kNsPerMs, b, sizeof b) > 0;
            }
        EXPECT(got >= 55 && got <= 60,
               "40 addresses for 2 s: %d answers (20 at once + 20 a second)", got);
        uint64_t used = 0;
        for (const auto& s : f.src)
            used += s.used;
        EXPECT(used == kResponderSources, "the table of %zu addresses, oldest replaced: %llu",
               (size_t)kResponderSources, (unsigned long long)used);
    }
    // The test mode: 127.x only.
    {
        Responder t = r;
        t.reset();
        t.loopback_test = true;
        EXPECT(t.on_question(A("127.0.0.1:50000"), q, qn, now, b, sizeof b) > 0 &&
                   t.on_question(A("192.168.0.50:50000"), q, qn, now, b, sizeof b) == 0,
               "the loopback test mode answers 127.x and nothing else");
    }

    // The finder.
    Finder fd;
    memset(&fd, 0, sizeof fd);
    memcpy(fd.build, o.build, 8);
    memcpy(fd.files, o.files, 8);
    fd.files_known = true;
    fd.disc_port = kDiscPort;
    fd.ifs[0] = home;
    fd.ifs_count = 1;
    uint8_t n1[8] = { 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7 }; // disc_offer's
    fd.asked(n1);
    o = disc_offer("Host");
    on = enc(o, b);
    NetAddr src = A("192.168.0.23:2172");
    EXPECT(fd.on_answer(src, b, on, now) && fd.count == 1 && fd.list[0].kind == FOUND_READY &&
               addr_equal(fd.list[0].addr, A("192.168.0.23:2171")) &&
               !strcmp(fd.list[0].name, "Host"),
           "a game is listed at its address and game port, Ready");
    EXPECT(!fd.on_answer(src, b, on, now + kNsPerMs) && fd.count == 1,
           "the same answer again (over a second interface) is the same game");
    EXPECT(!fd.on_answer(A("192.168.0.23:2173"), b, on, now) &&
               !fd.on_answer(A("203.0.113.7:2172"), b, on, now) &&
               !fd.on_answer(A("[fe80::1]:2172"), b, on, now) &&
               !fd.on_answer(A("127.0.0.1:2172"), b, on, now),
           "not from another port, the internet, IPv6 or loopback");
    {
        Offer w = o;
        w.nonce[0] ^= 1;
        uint8_t wb[128];
        size_t wn = enc(w, wb);
        EXPECT(!fd.on_answer(A("192.168.0.24:2172"), wb, wn, now) && fd.st.drop_nonce == 1,
               "an answer to no question of this finder (wrong nonce) is dropped");
    }
    // Nonces: the last four questions only.
    {
        Finder g = fd;
        g.reset();
        uint8_t nn[5][8];
        for (int i = 0; i < 5; i++)
        {
            memset(nn[i], 0x50 + i, 8);
            g.asked(nn[i]);
        }
        Offer w = o;
        memcpy(w.nonce, nn[0], 8);
        uint8_t wb[128];
        size_t wn = enc(w, wb);
        EXPECT(!g.on_answer(src, wb, wn, now), "the fifth question back is forgotten");
        memcpy(w.nonce, nn[1], 8);
        wn = enc(w, wb);
        EXPECT(g.on_answer(src, wb, wn, now), "the fourth is still answered");
    }
    // What the list says.
    {
        Finder g = fd;
        g.reset();
        g.asked(n1);
        Offer v = o;
        v.instance = 2;
        v.build[0] ^= 1;
        size_t vn = enc(v, b);
        EXPECT(g.on_answer(A("192.168.0.30:2172"), b, vn, now) && g.list[0].kind == FOUND_VERSION,
               "another version");
        v = o;
        v.instance = 3;
        v.proto = kProtoVersion + 1;
        vn = enc(v, b);
        EXPECT(g.on_answer(A("192.168.0.31:2172"), b, vn, now) && g.list[1].kind == FOUND_VERSION,
               "another protocol");
        v = o;
        v.instance = 4;
        v.files[7] ^= 1;
        vn = enc(v, b);
        EXPECT(g.on_answer(A("192.168.0.32:2172"), b, vn, now) && g.list[2].kind == FOUND_FILES,
               "other game files");
        v = o;
        v.instance = 5;
        v.platform = 42;
        v.state = OFFER_HAS_PLAYER;
        vn = enc(v, b);
        EXPECT(g.on_answer(A("192.168.0.33:2172"), b, vn, now) && g.list[3].platform == 42 &&
                   g.list[3].state == OFFER_HAS_PLAYER &&
                   !strcmp(disc_platform_name(g.list[3].platform), "other device"),
               "an unknown device with a player: listed as \"other device\", \"has a player\"");
        uint8_t nb[24] = { 'T', 'S', 'D', 'R', 2, 9, 0 };
        memcpy(nb + 7, n1, 8);
        EXPECT(g.on_answer(A("192.168.0.34:2172"), nb, sizeof nb, now) && g.list[4].newer &&
                   g.list[4].kind == FOUND_VERSION && g.list[4].addr.port == 0 &&
                   g.list[4].name[0] == 0,
               "a newer version's host: \"different version\", its address only");
        // The tab's codes for a row ("yours xxxxxxxx, theirs yyyyyyyy"): the
        // host's own prefixes, none for a newer version.
        {
            Offer ov = o;
            ov.build[0] ^= 1;
            const uint8_t zero[kIdPrefix] = {};
            uint8_t id[kBuildIdSize] = {};
            memcpy(id, g.list[0].build, kIdPrefix);
            char code[9], want[9];
            version_code(id, code);
            memset(id, 0, sizeof id);
            memcpy(id, ov.build, kIdPrefix);
            version_code(id, want);
            EXPECT(!memcmp(g.list[0].build, ov.build, kIdPrefix) && !strcmp(code, want),
                   "a row keeps the host's version prefix (its code is the host's version code)");
            Offer of = o;
            of.files[7] ^= 1;
            EXPECT(!memcmp(g.list[2].files, of.files, kIdPrefix) &&
                       !memcmp(g.list[2].build, o.build, kIdPrefix),
                   "a row keeps the host's game-files prefix");
            EXPECT(!memcmp(g.list[4].build, zero, kIdPrefix) &&
                       !memcmp(g.list[4].files, zero, kIdPrefix),
                   "a newer version's row has no prefixes");
        }
        v = o;
        v.instance = 6;
        vn = enc(v, b);
        EXPECT(g.on_answer(A("192.168.0.33:2172"), b, vn, now) && g.count == 6,
               "another hosting at a known address is another row");
        // Two more fill the list; a ninth is dropped.
        for (int i = 0; i < 3; i++)
        {
            v = o;
            v.instance = 10 + (uint32_t)i;
            vn = enc(v, b);
            char a[32];
            snprintf(a, sizeof a, "192.168.0.%d:2172", 40 + i);
            bool added = g.on_answer(A(a), b, vn, now);
            EXPECT(added == (i < 2), "game %d: %s", 7 + i, added ? "listed" : "dropped");
        }
        EXPECT(g.count == kMaxFound && g.st.drop_full == 1, "a ninth game is dropped: %u listed",
               g.count);
        {
            // One address changing its instance gets two rows; a real host
            // after it still gets in.
            Finder h = fd;
            h.reset();
            h.asked(n1);
            int rows = 0;
            for (uint32_t i = 0; i < 20; i++)
            {
                v = o;
                v.instance = 100 + i;
                vn = enc(v, b);
                rows += h.on_answer(A("192.168.0.90:2172"), b, vn, now);
            }
            v = o;
            v.instance = 7;
            vn = enc(v, b);
            EXPECT(rows == kFoundPerAddress && h.on_answer(A("192.168.0.91:2172"), b, vn, now) &&
                       h.count == kFoundPerAddress + 1,
                   "one address fills at most %d rows (%d), another still listed",
                   (int)kFoundPerAddress, rows);
        }
        // An answer refreshes its row; the others go 4 s after their last.
        v = o;
        v.instance = 4;
        v.files[7] ^= 1;
        vn = enc(v, b);
        EXPECT(!g.on_answer(A("192.168.0.32:2172"), b, vn, now + 3 * kNsPerSec),
               "a refresh changes nothing shown");
        EXPECT(!g.expire(now + 3900 * kNsPerMs) && g.count == kMaxFound, "kept under 4 s");
        EXPECT(g.expire(now + 4 * kNsPerSec) && g.count == 1 && g.list[0].instance == 4,
               "the others gone at 4 s, the refreshed one kept: %u left", g.count);
        EXPECT(g.expire(now + 7 * kNsPerSec) && g.count == 0, "and it 4 s after its last answer");
    }
    {
        Finder g = fd;
        g.reset();
        g.asked(n1);
        g.files_known = false;
        Offer v = o;
        v.files[0] ^= 1;
        size_t vn = enc(v, b);
        EXPECT(g.on_answer(src, b, vn, now) && g.list[0].kind == FOUND_READY,
               "this game's files unknown: not called different");
        // At most 64 answers handled a second.
        int handled = 0;
        for (int i = 0; i < 100; i++)
        {
            uint64_t before = g.st.drop_rate;
            g.on_answer(src, b, vn, now + 1000);
            handled += g.st.drop_rate == before;
        }
        EXPECT(handled == 63 && g.st.drop_rate == 37,
               "100 answers at once: %d handled (64 a second)", handled + 1);
        // Strangers do not use up the allowance.
        Finder s = fd;
        s.reset();
        s.asked(n1);
        for (int i = 0; i < 200; i++)
            s.on_answer(A("203.0.113.7:2172"), b, vn, now);
        EXPECT(s.st.drop_rate == 0 && s.on_answer(src, b, vn, now),
               "answers from the internet are dropped before the rate");
    }
    {
        Finder t = fd;
        t.reset();
        t.loopback_test = true;
        t.asked(n1);
        EXPECT(t.on_answer(A("127.0.0.1:2172"), b, enc(o, b), now) &&
                   !t.on_answer(A("192.168.0.23:2172"), b, on, now),
               "the loopback test mode lists 127.x and nothing else");
    }

    // The address kept after a join: the parsed numbers written out again.
    {
        char t[64];
        NetAddr x = A("192.168.0.23:2171"), y;
        addr_format(x, t, sizeof t);
        EXPECT(!strcmp(t, "192.168.0.23:2171") && addr_parse(t, 1, &y) && addr_equal(x, y),
               "saved as %s", t);
        x = A("[2001:db8::7]:2171");
        addr_format(x, t, sizeof t);
        EXPECT(addr_parse(t, 1, &y) && addr_equal(x, y), "and an IPv6 one as %s", t);
    }

    // Over real sockets on 127.0.0.1: a responder and a finder, the
    // exclusive port, and the wait over several sockets.
    {
        const uint8_t lo[4] = { 127, 0, 0, 1 };
        UdpSocket rs, rs2, fs;
        EXPECT(udp_open_v4(&rs, lo, 0, false, true), "the responder's socket");
        uint16_t rport = 0;
        udp_local_port(rs, &rport);
        EXPECT(!udp_open_v4(&rs2, lo, rport, false, true), "the discovery port is exclusive");
        EXPECT(udp_open_v4(&fs, lo, 0, true, false), "the finder's socket, with broadcast");
        Responder rr;
        memset(&rr, 0, sizeof rr);
        rr.offer = disc_offer("LoopHost");
        rr.loopback_test = true;
        Finder ff;
        memset(&ff, 0, sizeof ff);
        memcpy(ff.build, rr.offer.build, 8);
        memcpy(ff.files, rr.offer.files, 8);
        ff.files_known = true;
        ff.disc_port = rport;
        ff.loopback_test = true;
        uint8_t nn[8] = { 9, 8, 7, 6, 5, 4, 3, 2 };
        ff.asked(nn);
        size_t m = encode_discover(q, sizeof q, nn);
        EXPECT(udp_send(fs, v4_addr(lo, rport), q, m), "a question sent");
        const UdpSocket* w[3] = { &fs, &rs, NULL };
        double t0 = wall_ms();
        bool got = false;
        while (!got && wall_ms() - t0 < 2000)
        {
            udp_wait_any(w, 3, 50);
            NetAddr from;
            uint8_t in[256], out[128];
            int n = udp_recv(rs, in, sizeof in, &from);
            if (n > 0)
            {
                size_t len = rr.on_question(from, in, (size_t)n, 2000 * kNsPerSec, out, sizeof out);
                EXPECT(len > 0 && udp_send(rs, from, out, len), "answered over UDP");
            }
            n = udp_recv(fs, in, sizeof in, &from);
            if (n > 0)
                got = ff.on_answer(from, in, (size_t)n, 2000 * kNsPerSec);
        }
        EXPECT(got && ff.count == 1 && !strcmp(ff.list[0].name, "LoopHost") &&
                   ff.list[0].kind == FOUND_READY,
               "the finder lists the loopback host (%.0f ms)", wall_ms() - t0);
        UdpSocket none;
        const UdpSocket* only[1] = { &none };
        t0 = wall_ms();
        EXPECT(!udp_wait_any(only, 1, 30) && wall_ms() - t0 >= 20,
               "a wait with no open socket sleeps");
        udp_close(&rs);
        udp_close(&fs);
    }
}

// ---------------------------------------------------------------------------
// 3b. Protocol 14: GHOST, the time trial ghost's messages (docs/GHOST.md
// "Co-op", docs/MULTIPLAYER.md 19): the body check, the message's bytes, and
// the link (in order, once each) over a lossy, reordering loopback.

static void put32(uint8_t* p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static const uint32_t kBB01 = 'B' | 'B' << 8 | '0' << 16 | '1' << 24;

// iGhostNet's BEST: scene, task, flags, time, size, crc.
static size_t ghost_best(uint8_t* m, uint8_t task, uint8_t flags, float time, uint32_t size, uint32_t crc)
{
    m[0] = 1;
    put32(m + 1, kBB01);
    m[5] = task;
    m[6] = flags;
    uint32_t t;
    memcpy(&t, &time, 4);
    put32(m + 7, t);
    put32(m + 11, size);
    put32(m + 15, crc);
    return 19;
}

static size_t ghost_want(uint8_t* m, uint8_t task, uint32_t crc)
{
    m[0] = 2;
    put32(m + 1, kBB01);
    m[5] = task;
    put32(m + 6, crc);
    return 10;
}

static size_t ghost_part(uint8_t* m, uint32_t offset, uint16_t length, uint8_t fill)
{
    m[0] = 3;
    put32(m + 1, kBB01);
    m[5] = 2;
    put32(m + 6, 0x12345678u);
    put32(m + 10, offset);
    m[14] = (uint8_t)length;
    m[15] = (uint8_t)(length >> 8);
    memset(m + 16, fill, length);
    return 16 + (size_t)length;
}

// A GHOST payload with this body (n 0: an acknowledgement alone), parsed back
// from `from`'s side and encoded again.
static bool ghost_round_trip(const uint8_t* body, size_t n, uint16_t id, uint16_t ack, Role from)
{
    static Payload p, q;
    payload_clear(&p);
    p.has = HAS_GHOST;
    p.ghost.id = id;
    p.ghost.ack = ack;
    p.ghost.len = (uint16_t)n;
    if (n) memcpy(p.ghost.data, body, n);
    uint8_t buf[kMaxPayload], again[kMaxPayload];
    size_t len = encode_payload(p, from, buf, sizeof buf);
    if (len == 0 || len != ghost_msg_size(p.ghost)) return false;
    if (!parse_payload(buf, len, from, &q) || q.has != HAS_GHOST) return false;
    if (q.ghost.id != id || q.ghost.ack != ack || q.ghost.len != n || memcmp(q.ghost.data, body, n) != 0)
        return false;
    return encode_payload(q, from, again, sizeof again) == len && memcmp(again, buf, len) == 0;
}

// The raw GHOST message [17][len][id][ack][body], parsed from either side.
static bool ghost_raw_parses(const uint8_t* body, size_t n, uint16_t id)
{
    static uint8_t d[kMaxPayload + 64];
    size_t len = 4 + n;
    d[0] = MSG_GHOST;
    d[1] = (uint8_t)len;
    d[2] = (uint8_t)(len >> 8);
    d[3] = (uint8_t)id;
    d[4] = (uint8_t)(id >> 8);
    d[5] = 0;
    d[6] = 0;
    if (n) memcpy(d + 7, body, n);
    static Payload p;
    bool host = parse_payload(d, 7 + n, Role::Host, &p);
    bool guest = parse_payload(d, 7 + n, Role::Client, &p);
    return host && guest;
}

static void test_ghost(Rng& rng)
{
    printf("[3b] protocol 14: GHOST (the time trial ghost's messages)\n");
    EXPECT(MSG_GHOST == 17 && HAS_GHOST == (1u << 17) && (HAS_ALL & HAS_GHOST) && !(HAS_HOST_ONLY & HAS_GHOST) &&
               !(HAS_GUEST_ONLY & HAS_GHOST),
           "GHOST is type 17, from either side");
    EXPECT(kGhostMsgMax == 976 && 3 + kGhostHeader + kGhostMsgMax <= kMaxPayload,
           "the largest GHOST (a 960-byte part) fits a datagram");

    uint8_t m[1100];
    size_t n;
    // Good bodies, each side, round trip.
    n = ghost_best(m, 2, 0x1, 16.5f, 10122, 0xCAFEF00Du);
    EXPECT(ghost_body_valid(m, n) && ghost_round_trip(m, n, 0, 0, Role::Host) &&
               ghost_round_trip(m, n, 7, 65535, Role::Client),
           "a BEST with a ghost, either side");
    n = ghost_best(m, 5, 0xF, 300.0f, 250000, 1);
    EXPECT(ghost_body_valid(m, n), "a BEST with every flag");
    n = ghost_best(m, 1, 0x2, 0.0f, 0, 0);
    EXPECT(ghost_body_valid(m, n) && ghost_round_trip(m, n, 1, 2, Role::Host), "a BEST with no ghost");
    n = ghost_want(m, 3, 0x11223344u);
    EXPECT(ghost_body_valid(m, n) && ghost_round_trip(m, n, 65535, 0, Role::Client), "a WANT");
    n = ghost_part(m, 0, 960, 0xAB);
    EXPECT(ghost_body_valid(m, n) && n == kGhostMsgMax && ghost_round_trip(m, n, 3, 3, Role::Host),
           "a whole part, the largest message");
    n = ghost_part(m, 960 * 12, 17, 0x00);
    EXPECT(ghost_body_valid(m, n) && ghost_round_trip(m, n, 4, 3, Role::Client), "the last, short part");
    EXPECT(ghost_round_trip(m, 0, 0, 9, Role::Host) && ghost_round_trip(m, 0, 0, 0, Role::Client),
           "an acknowledgement alone");
    m[0] = 4;
    m[1] = 1;
    EXPECT(ghost_body_valid(m, 2) && ghost_round_trip(m, 2, 5, 1, Role::Host), "a MODE (My own)");
    m[1] = 0;
    EXPECT(ghost_body_valid(m, 2) && ghost_round_trip(m, 2, 6, 1, Role::Host), "a MODE (Fastest player)");

    // Malformed ghost messages: the body check refuses each, and so does the parser.
    struct Bad
    {
        const char* what;
        size_t n;
        uint8_t m[1100];
    };
    static Bad bad[40];
    int nb = 0;
    auto add = [&](const char* what, const uint8_t* b, size_t len) {
        bad[nb].what = what;
        bad[nb].n = len;
        memcpy(bad[nb].m, b, len);
        nb++;
    };
    uint8_t t[1100];
    n = ghost_best(t, 2, 0x1, 16.5f, 10122, 7);
    add("a BEST a byte short", t, n - 1);
    t[n] = 0;
    add("a BEST a byte long", t, n + 1);
    n = ghost_best(t, 0, 0x1, 16.5f, 10122, 7);
    add("a BEST for task 0", t, n);
    n = ghost_best(t, 6, 0x1, 16.5f, 10122, 7);
    add("a BEST for task 6", t, n);
    n = ghost_best(t, 2, 0x10, 16.5f, 10122, 7);
    add("a BEST with a reserved flag", t, n);
    n = ghost_best(t, 2, 0x1, NAN, 10122, 7);
    add("a BEST whose time is not a number", t, n);
    n = ghost_best(t, 2, 0x1, -1.0f, 10122, 7);
    add("a BEST with a negative time", t, n);
    n = ghost_best(t, 2, 0x1, 4000.0f, 10122, 7);
    add("a BEST past an hour", t, n);
    n = ghost_best(t, 2, 0x1, 16.5f, 47, 7);
    add("a BEST whose ghost is smaller than a header", t, n);
    n = ghost_best(t, 2, 0x1, 16.5f, 300 * 1024, 7);
    add("a BEST whose ghost is past the cap", t, n);
    n = ghost_best(t, 2, 0x0, 16.5f, 0, 0);
    add("a BEST with no ghost but a time", t, n);
    n = ghost_want(t, 7, 1);
    add("a WANT for task 7", t, n);
    add("a WANT a byte short", t, n - 1);
    n = ghost_part(t, 0, 0, 0);
    add("a PART of no bytes", t, n);
    n = ghost_part(t, 100, 40, 1);
    add("a PART off the 960-byte grid", t, n);
    n = ghost_part(t, 960 * 400, 40, 1);
    add("a PART past the cap", t, n);
    n = ghost_part(t, 0, 40, 1);
    add("a PART whose length says more than it has", t, n - 1);
    t[n] = 9;
    add("a PART with a byte after its data", t, n + 1);
    n = ghost_part(t, 0, 960, 1);
    t[14] = (uint8_t)961;
    t[15] = (uint8_t)(961 >> 8);
    t[n] = 1;
    add("a PART of 961 bytes", t, n + 1);
    uint8_t u[4] = { 0, 1, 2, 3 };
    add("an unknown type 0", u, 4);
    u[0] = 5;
    add("an unknown type 5", u, 4);
    u[0] = 4;
    add("a MODE of 4 bytes", u, 4);
    add("a MODE of one byte", u, 1);
    u[1] = 2;
    add("a MODE with a reserved bit", u, 2);
    u[1] = 0x81;
    add("a MODE with the top bit", u, 2);
    u[0] = 1;
    add("a BEST of one byte", u, 1);
    int refused = 0;
    for (int i = 0; i < nb; i++)
    {
        bool body = ghost_body_valid(bad[i].m, bad[i].n);
        bool parsed = ghost_raw_parses(bad[i].m, bad[i].n, 1);
        EXPECT(!body && !parsed, "malformed ghost message accepted: %s", bad[i].what);
        refused += !body && !parsed;
    }
    printf("  %d malformed ghost messages refused by the body check and the parser\n", refused);

    // The GHOST message itself.
    n = ghost_want(m, 3, 5);
    EXPECT(ghost_raw_parses(m, n, 1) && ghost_raw_parses(m, 0, 0) && !ghost_raw_parses(m, 0, 1),
           "an acknowledgement alone has no number");
    {
        static uint8_t d[16];
        static Payload p;
        uint8_t short3[6] = { MSG_GHOST, 3, 0, 0, 0, 0 };
        EXPECT(!parse_payload(short3, 6, Role::Host, &p), "a GHOST shorter than its header refused");
        memcpy(d, short3, 6);
        EXPECT(!parse_payload(d, 7, Role::Client, &p), "a GHOST whose length is not its bytes refused");
        static uint8_t big[kMaxPayload];
        size_t len = 4 + kGhostMsgMax + 1;
        big[0] = MSG_GHOST;
        big[1] = (uint8_t)len;
        big[2] = (uint8_t)(len >> 8);
        n = ghost_part(big + 7, 0, 960, 3);
        big[7 + n] = 0;
        EXPECT(!parse_payload(big, 3 + len, Role::Host, &p), "a GHOST past 976 bytes of body refused");
        // GHOST after SAVE_PART is in order; before PING it is not.
        static Payload pp;
        payload_clear(&pp);
        pp.has = HAS_PING | HAS_GHOST;
        pp.ping = 5;
        pp.ghost.len = 0;
        uint8_t buf[kMaxPayload];
        size_t pl = encode_payload(pp, Role::Client, buf, sizeof buf);
        EXPECT(pl == 7 + 7 && buf[0] == MSG_PING && buf[7] == MSG_GHOST && parse_payload(buf, pl, Role::Client, &p),
               "a GHOST beside a PING, after it");
        uint8_t swapped[14];
        memcpy(swapped, buf + 7, 7);
        memcpy(swapped + 7, buf, 7);
        EXPECT(!parse_payload(swapped, 14, Role::Client, &p), "a GHOST before a PING refused (order)");
        static Payload bp;
        payload_clear(&bp);
        bp.has = HAS_GHOST;
        bp.ghost.len = 5;
        memset(bp.ghost.data, 0xEE, 5);
        EXPECT(encode_payload(bp, Role::Host, buf, sizeof buf) == 0, "nothing invalid is encoded");
        bp.ghost.len = 0;
        bp.ghost.id = 3;
        EXPECT(encode_payload(bp, Role::Host, buf, sizeof buf) == 0, "an acknowledgement with a number is not sent");
    }

    // Random bytes as a body: taken only when canonical.
    uint64_t taken = 0;
    for (int i = 0; i < 100000; i++)
    {
        size_t len = 1 + rng.below(40);
        if (rng.below(8) == 0) len = 16 + rng.below(961);
        for (size_t k = 0; k < len; k++) t[k] = (uint8_t)rng.next();
        t[0] = (uint8_t)(1 + rng.below(5));
        if (t[0] == 1 && rng.below(2)) len = 19;
        if (t[0] == 2 && rng.below(2)) len = 10;
        if (t[0] == 4 && rng.below(2)) len = 2;
        if (!ghost_body_valid(t, len)) continue;
        taken++;
        EXPECT(ghost_round_trip(t, len, (uint16_t)i, (uint16_t)(i * 3), (i & 1) ? Role::Host : Role::Client),
               "a body taken is canonical (%u bytes, type %u)", (unsigned)len, (unsigned)t[0]);
    }
    printf("  100,000 random bodies: %llu taken, each canonical\n", (unsigned long long)taken);

    // The link: the window, the acknowledgement, the resend.
    {
        static GhostOut o;
        static GhostIn in;
        ghost_out_reset(&o);
        ghost_in_reset(&in);
        n = ghost_want(m, 2, 9);
        int pushed = 0;
        while (ghost_out_push(&o, m, n)) pushed++;
        EXPECT(pushed == (int)kGhostWindow && o.count == kGhostWindow, "the window holds %d", pushed);
        EXPECT(!ghost_out_push(&o, m, 0) && !ghost_out_push(&o, u, 4), "nothing invalid is queued");
        GhostMsg g;
        int first = 0;
        while (ghost_out_next(&o, 1000, 250, &g)) first++;
        EXPECT(first == (int)kGhostWindow && !ghost_out_next(&o, 1249, 250, &g),
               "each sent once, none again before the resend time");
        EXPECT(ghost_out_next(&o, 1250, 250, &g) && g.id == 0, "the oldest again at the resend time");
        EXPECT(!ghost_out_ack(&o, 17) && o.count == kGhostWindow && o.base == 0,
               "an acknowledgement past what was sent changes nothing");
        EXPECT(ghost_out_ack(&o, 5) && o.base == 5 && o.count == kGhostWindow - 5 && ghost_out_ack(&o, 5) &&
                   o.count == kGhostWindow - 5,
               "an acknowledgement clears what it covers, once");
        EXPECT(ghost_out_ack(&o, 4) && o.base == 5 && o.count == kGhostWindow - 5,
               "an older acknowledgement that came late changes nothing");
        EXPECT(ghost_out_push(&o, m, n) && o.count == kGhostWindow - 4, "room again");
        // The receiving end: the next only.
        GhostMsg x;
        memset(&x, 0, sizeof x);
        x.len = (uint16_t)n;
        memcpy(x.data, m, n);
        x.id = 1;
        EXPECT(!ghost_in_offer(&in, x) && in.expect == 0 && in.ack_due, "one past a gap is not taken");
        in.ack_due = false;
        x.id = 0;
        EXPECT(ghost_in_offer(&in, x) && in.expect == 1 && in.ack_due, "the next is taken");
        EXPECT(!ghost_in_offer(&in, x) && in.expect == 1, "a copy is not taken again");
        x.len = 0;
        in.ack_due = false;
        EXPECT(!ghost_in_offer(&in, x) && !in.ack_due, "an acknowledgement alone takes nothing");
        // N4: a message that is not acknowledged waits twice as long each time
        // from its second sending, at most kGhostBackoff doublings (a partner
        // whose inbox stays full is not sent the window 4 times a second).
        ghost_out_reset(&o);
        EXPECT(ghost_out_push(&o, m, n) && ghost_out_next(&o, 1000, 250, &g) && o.sends[0] == 1,
               "backoff: sent once");
        static const uint64_t kAt[] = { 1250, 1750, 2750, 4750, 6750, 8750 };
        uint64_t last = 1000;
        bool waits = true;
        for (size_t i = 0; i < sizeof(kAt) / sizeof(kAt[0]); i++)
        {
            waits = waits && !ghost_out_next(&o, kAt[i] - 1, 250, &g) && ghost_out_next(&o, kAt[i], 250, &g) &&
                    g.id == 0;
            last = kAt[i];
        }
        EXPECT(waits && last == 8750, "backoff: resent after 250, 500, 1000, then every 2000 ms");
        EXPECT(ghost_out_ack(&o, 1) && o.count == 0 && o.sends[0] == 0, "backoff: the acknowledgement clears it");
        // Two waiting: the first acknowledged, the second goes back to the first wait.
        ghost_out_reset(&o);
        ghost_out_push(&o, m, n);
        ghost_out_push(&o, m, n);
        for (uint64_t t2 = 100; t2 < 4000; t2 += 10)
            while (ghost_out_next(&o, t2, 250, &g)) {}
        EXPECT(o.sends[1] >= 4 && ghost_out_ack(&o, 1) && o.sends[1] == 1, "backoff: progress resets the wait");
        ghost_out_reset(&o);
        EXPECT(ghost_out_push(&o, m, n) && ghost_out_next(&o, 9000, 250, &g) && g.id == 0 &&
                   !ghost_out_next(&o, 9249, 250, &g) && ghost_out_next(&o, 9250, 250, &g),
               "backoff: a new message starts at the first wait again");
        {
            // A partner that takes nothing for 60 s (its inbox full): the window's
            // datagrams in that minute, against 16 every 250 ms before.
            ghost_out_reset(&o);
            while (ghost_out_push(&o, m, n)) {}
            uint64_t sends = 0;
            for (uint64_t t2 = 1; t2 <= 60000; t2 += 4)
                while (ghost_out_next(&o, t2, 250, &g)) sends++;
            EXPECT(sends <= 16 * (60000 / 2000 + 4) && sends < 16 * (60000 / 250) / 5,
                   "backoff: %llu datagrams in a minute of no acknowledgement (was %u)",
                   (unsigned long long)sends, (unsigned)(16 * (60000 / 250 + 1)));
            printf("  backoff: %llu datagrams in a minute unacknowledged (every 250 ms: %u)\n",
                   (unsigned long long)sends, (unsigned)(16 * (60000 / 250 + 1)));
        }
        // Numbers wrap.
        ghost_out_reset(&o);
        o.base = 65530;
        for (int i = 0; i < 10; i++) ghost_out_push(&o, m, n);
        EXPECT(ghost_out_ack(&o, 3) && o.base == 3 && o.count == 1, "the numbers wrap");
    }

    // Both ways over a loopback that loses 30%, delays and reorders: every
    // message comes once, in order, and both windows empty.
    {
        static GhostOut out[2];
        static GhostIn in[2];
        struct Wire
        {
            uint64_t at;
            GhostMsg g;
        };
        static std::vector<Wire> wire[2];
        std::vector<uint32_t> got[2];
        uint32_t next[2] = { 0, 0 };
        bool order = true;
        for (int s = 0; s < 2; s++)
        {
            ghost_out_reset(&out[s]);
            ghost_in_reset(&in[s]);
            wire[s].clear();
        }
        const uint32_t kEach = 600;
        uint64_t now = 1;
        uint64_t sent = 0;
        for (int step = 0; step < 200000 && (got[0].size() < kEach || got[1].size() < kEach || out[0].count ||
                                             out[1].count);
             step++, now += 4)
        {
            for (int s = 0; s < 2; s++)
            {
                // The game queues a part numbered by its order.
                while (next[s] < kEach)
                {
                    size_t len = ghost_part(m, 960 * (next[s] % 200), 40, (uint8_t)s);
                    put32(m + 16, next[s]);
                    if (!ghost_out_push(&out[s], m, len)) break;
                    next[s]++;
                }
                // The I/O pass: up to 4 due, each with the acknowledgement; or that alone.
                int k = 0;
                GhostMsg g;
                while (k < 4 && ghost_out_next(&out[s], now, 250, &g))
                {
                    g.ack = in[s].expect;
                    k++;
                    sent++;
                    if (rng.below(10) >= 3) wire[s].push_back({ now + 10 + rng.below(60), g });
                }
                if (k == 0 && in[s].ack_due)
                {
                    memset(&g, 0, sizeof g);
                    g.ack = in[s].expect;
                    if (rng.below(10) >= 3) wire[s].push_back({ now + 10 + rng.below(60), g });
                }
                if (k > 0 || in[s].ack_due) in[s].ack_due = false;
            }
            for (int s = 0; s < 2; s++)
            {
                int r = 1 - s;
                for (size_t i = 0; i < wire[s].size();)
                {
                    if (wire[s][i].at > now)
                    {
                        i++;
                        continue;
                    }
                    const GhostMsg& g = wire[s][i].g;
                    ghost_out_ack(&out[r], g.ack);
                    if (ghost_in_offer(&in[r], g))
                    {
                        uint32_t v = (uint32_t)g.data[16] | (uint32_t)g.data[17] << 8 | (uint32_t)g.data[18] << 16 |
                                     (uint32_t)g.data[19] << 24;
                        order = order && v == got[r].size() && g.data[5] == 2;
                        got[r].push_back(v);
                    }
                    wire[s].erase(wire[s].begin() + (ptrdiff_t)i);
                }
            }
        }
        EXPECT(order && got[0].size() == kEach && got[1].size() == kEach && out[0].count == 0 &&
                   out[1].count == 0,
               "both ways, 30%% lost: %u and %u of %u in order, windows %u %u", (unsigned)got[0].size(),
               (unsigned)got[1].size(), (unsigned)kEach, (unsigned)out[0].count, (unsigned)out[1].count);
        printf("  the link: %u messages each way in order over 30%% loss, %llu sent in all\n", (unsigned)kEach,
               (unsigned long long)sent);
    }
}

static void test_reliable(Rng& rng)
{
    printf("[3] reliable layer (M3's events): in memory, 30%% loss\n");
    ReliableOut out;
    ReliableIn in;
    sDelivered.clear();
    uint32_t pushed = 0;
    bool ok = true;
    for (int round = 0; round < 4000; round++)
    {
        for (int k = 0; k < 2; k++)
        {
            Event e;
            memset(&e, 0, sizeof e);
            e.type = EV_HIT;
            e.table = pushed; // the order they were pushed in
            if (pushed < 3000 && out.push(e)) pushed++;
        }
        // "send" every pending event, each lost with 30%, in a scrambled order
        int idx[8];
        int cnt = out.count < 8 ? out.count : 8;
        for (int i = 0; i < cnt; i++) idx[i] = i;
        for (int i = cnt - 1; i > 0; i--)
        {
            int j = (int)rng.below((uint32_t)i + 1);
            int t = idx[i];
            idx[i] = idx[j];
            idx[j] = t;
        }
        for (int i = 0; i < cnt; i++)
        {
            if (rng.unit() < 0.3) continue;
            ok &= in.offer(out.q[(out.base + idx[i]) & (kRelWindow - 1)], deliver, nullptr);
        }
        if (rng.unit() >= 0.3) ok &= out.ack(in.expect);
    }
    bool order = sDelivered.size() == pushed;
    for (size_t i = 0; order && i < sDelivered.size(); i++) order = sDelivered[i].table == i && sDelivered[i].rel_id == (uint16_t)i;
    EXPECT(ok, "no false violation");
    EXPECT(order, "every event once, in order (%zu of %u)", sDelivered.size(), pushed);
    ReliableOut o2;
    EXPECT(!o2.ack(1), "an ack for something never sent is a violation");
    ReliableIn i2;
    Event far;
    memset(&far, 0, sizeof far);
    far.rel_id = (uint16_t)kRelWindow;
    EXPECT(!i2.offer(far, deliver, nullptr), "an id beyond the window is a violation");
    // The most one EVENT message can complete (iCoop.cpp makes room for this
    // many before offering one): ids 1..63 waiting behind a gap, then a
    // message with the gap's id and the 7 after the window.
    {
        ReliableIn i3;
        Event ev;
        memset(&ev, 0, sizeof ev);
        bool all = true;
        for (unsigned id = 1; id < kRelWindow; id++)
        {
            ev.rel_id = (uint16_t)id;
            all = all && i3.offer(ev, deliver, nullptr);
        }
        sDelivered.clear();
        ev.rel_id = 0;
        all = all && i3.offer(ev, deliver, nullptr);
        for (unsigned k = 1; k < kMaxEventsPerMsg; k++)
        {
            ev.rel_id = (uint16_t)(kRelWindow - 1 + k);
            all = all && i3.offer(ev, deliver, nullptr);
        }
        bool inOrder = true;
        for (size_t k = 0; k < sDelivered.size(); k++)
            if (sDelivered[k].rel_id != (uint16_t)k) inOrder = false;
        EXPECT(all && inOrder && sDelivered.size() == kRelMaxDelivered && i3.expect == kRelMaxDelivered,
               "one hostile EVENT message completes at most kRelMaxDelivered (%zu, in order)", sDelivered.size());
        // And no more: the next id past those is beyond the window only when
        // nothing waits, so a further message's first event is the next one.
        ev.rel_id = (uint16_t)(i3.expect + kRelWindow);
        EXPECT(!i3.offer(ev, deliver, nullptr) && sDelivered.size() == kRelMaxDelivered,
               "past the window after it: a violation, nothing delivered");
    }
}

// ---------------------------------------------------------------------------
// Loopback endpoints

struct Receiver;

struct Endpoint
{
    UdpSocket sock;
    NetAddr addr;
    Receiver* recv = nullptr;               // where PLAYER_STATEs arriving here go
    std::vector<std::string>* logs = nullptr; // where the session's log lines go
    double loss = 0;
    Rng* rng = nullptr;
    uint64_t sent = 0, dropped = 0, bytes = 0;
    bool capture = false;
    std::vector<std::vector<uint8_t>> captured;

    bool open(uint8_t host = 1)
    {
        if (!udp_open(&sock, BindScope::Loopback, 0, host)) return false;
        uint16_t port = 0;
        udp_local_port(sock, &port);
        char ip[32];
        snprintf(ip, sizeof ip, "127.0.0.%u", host);
        return addr_parse(ip, port, &addr);
    }
    ~Endpoint() { udp_close(&sock); }
};

static void ep_send(void* ctx, const NetAddr& to, const uint8_t* d, size_t n)
{
    Endpoint* e = (Endpoint*)ctx;
    if (e->capture) e->captured.emplace_back(d, d + n);
    if (e->rng && e->rng->unit() < e->loss)
    {
        e->dropped++;
        return;
    }
    if (udp_send(e->sock, to, d, n))
    {
        e->sent++;
        e->bytes += n;
    }
}

template <class F> static int drain(Endpoint& e, F&& f, int wait_ms = 0)
{
    uint8_t buf[kRecvBuffer];
    int got = 0;
    if (wait_ms && !udp_wait(e.sock, wait_ms)) return 0;
    for (;;)
    {
        NetAddr from;
        int n = udp_recv(e.sock, buf, sizeof buf, &from);
        if (n == 0) break;
        if (n < 0) continue;
        f(from, buf, (size_t)n);
        got++;
    }
    return got;
}

static const uint8_t kBuildId[kBuildIdSize] = { 'p', 'o', 'r', 't', '/', 'c', 'o', 'o', 'p', ' ', 't', 'e', 's', 't' };

// What one side's game would do with PLAYER_STATEs: keep the newest.
struct Receiver
{
    uint32_t last_frame = 0;
    bool have = false;
    uint64_t accepted = 0, stale = 0;
    PlayerState latest;
    uint64_t snaps = 0, acks = 0, stalls = 0;
    uint32_t last_snap = 0, last_ack = 0;
    uint16_t last_stall = 0;
    uint8_t last_snap_count = 0;
    // M3: this side's reliable events, run as iCoop.cpp's I/O thread does.
    struct EvSide* ev = nullptr;
    uint64_t picks = 0;
    Pickups last_pick;
    uint64_t progs = 0; // protocol 7
    Progress last_prog;
    uint64_t cnts = 0;
    Counters last_cnt;
};

struct EvSide
{
    ReliableOut out;
    ReliableIn in;
    bool ack_due = false;
    uint32_t bad = 0;
    std::vector<GameEvent> got;
};

static void ev_deliver(void* ctx, const Event& e) { ((EvSide*)ctx)->got.push_back(e); }

static void ev_apply(EvSide& me, const Payload& p)
{
    if ((p.has & HAS_REL_ACK) && !me.out.ack(p.rel_ack)) me.bad++;
    if (p.has & HAS_EVENT)
    {
        me.ack_due = true;
        for (unsigned i = 0; i < p.ev_count; i++)
            if (!me.in.offer(p.ev[i], ev_deliver, &me)) me.bad++;
    }
}

// What the I/O thread adds to a datagram: how far the other side's events
// came, and this side's oldest unacknowledged ones (up to 8).
static void ev_add(EvSide& me, Payload& p)
{
    if (me.ack_due)
    {
        p.has |= HAS_REL_ACK;
        p.rel_ack = me.in.expect;
    }
    unsigned n = me.out.count < kMaxEventsPerMsg ? me.out.count : kMaxEventsPerMsg;
    if (n)
    {
        p.has |= HAS_EVENT;
        p.ev_first = me.out.base;
        p.ev_count = (uint8_t)n;
        for (unsigned i = 0; i < n; i++) p.ev[i] = me.out.q[(uint16_t)(me.out.base + i) & (kRelWindow - 1)];
    }
}

static void on_state(void* ctx, const Payload& p)
{
    Receiver* r = (Receiver*)ctx;
    if (r->ev) ev_apply(*r->ev, p);
    if (p.has & HAS_PICKUPS)
    {
        r->picks++;
        r->last_pick = p.pick;
    }
    if (p.has & HAS_PROGRESS)
    {
        r->progs++;
        r->last_prog = p.prog;
    }
    if (p.has & HAS_COUNTERS)
    {
        r->cnts++;
        r->last_cnt = p.cnt;
    }
    if (p.has & HAS_SNAPSHOT)
    {
        r->snaps++;
        if (frame_newer(p.snap.seq, r->last_snap)) r->last_snap = p.snap.seq;
        r->last_snap_count = p.snap.count;
    }
    if (p.has & HAS_SNAP_ACK)
    {
        r->acks++;
        if (frame_newer(p.snap_ack, r->last_ack)) r->last_ack = p.snap_ack;
    }
    if (p.has & HAS_STALL)
    {
        r->stalls++;
        r->last_stall = p.stall_ms;
    }
    if (!(p.has & HAS_PSTATE)) return;
    if (r->have && !frame_newer(p.pstate.frame, r->last_frame))
    {
        r->stale++;
        return;
    }
    r->have = true;
    r->last_frame = p.pstate.frame;
    r->latest = p.pstate;
    r->accepted++;
}

struct Rig
{
    Endpoint he, ce;
    Host host;
    Client client;
    Receiver hrecv, crecv;
    uint64_t now = 1000 * kNsPerSec;
    uint8_t assets[kHashSize];
    std::vector<std::string> logs;
};

static void ep_state(void* ctx, const Payload& p)
{
    Endpoint* e = (Endpoint*)ctx;
    if (e->recv) on_state(e->recv, p);
}

static void ep_log(void* ctx, const char* m)
{
    Endpoint* e = (Endpoint*)ctx;
    if (e->logs) e->logs->push_back(m);
}

static void step(Rig& r, Client& c, Endpoint& ce, int wait_ms)
{
    drain(r.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { r.host.on_datagram(f, d, n, r.now); }, wait_ms);
    drain(ce, [&](const NetAddr& f, const uint8_t* d, size_t n) { c.on_datagram(f, d, n, r.now); }, wait_ms);
    r.host.update(r.now);
    c.update(r.now);
}

static bool host_start(Rig& r, uint8_t ip, const char* password, uint32_t iters)
{
    if (!r.he.open(ip)) return false;
    HostConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    memcpy(cfg.build_id, kBuildId, sizeof kBuildId);
    memcpy(cfg.asset_hash, r.assets, kHashSize);
    strcpy(cfg.name, "Host");
    cfg.password = password;
    cfg.iters = iters;
    r.he.recv = &r.hrecv;
    r.he.logs = &r.logs;
    NetIO hio = { &r.he, ep_send, ep_state, ep_log };
    return r.host.init(cfg, hio, r.now);
}

static bool connect(Rig& r, Client& c, Endpoint& ce, Receiver* recv, const char* pw, const char* name,
                    const uint8_t* build, const uint8_t* assets, int max_frames = 400)
{
    ce.recv = recv;
    NetIO io = { &ce, ep_send, ep_state, nullptr };
    if (!c.connect(r.he.addr, pw, name, build, assets, io, r.now)) return false;
    for (int i = 0; i < max_frames; i++)
    {
        step(r, c, ce, 2);
        if (c.state() == ClientState::Connected || c.state() == ClientState::Failed) break;
        r.now += 16666667;
    }
    // one more round so the host sees the confirming ping
    drain(r.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { r.host.on_datagram(f, d, n, r.now); }, 2);
    return c.state() == ClientState::Connected;
}

// ---------------------------------------------------------------------------
// 4. Host and guest over loopback

static Rig* sRig;

static void test_session(Rng& rng)
{
    printf("[4] host + guest over UDP on 127.0.0.1, 10%% loss each way\n");
    static Rig r;
    sRig = &r;
    sha256("the same level files", 20, r.assets);
    double t0 = wall_ms();
    EXPECT(host_start(r, 1, "K7QX-M2PD-9TRW", kDefaultIters), "host start");
    double t1 = wall_ms();
    EXPECT(r.ce.open(3), "guest socket");
    r.ce.recv = &r.crecv;
    NetIO cio = { &r.ce, ep_send, ep_state, nullptr };
    EXPECT(r.client.connect(r.he.addr, "K7QX-M2PD-9TRW", "Brother", kBuildId, r.assets, cio, r.now), "connect starts");
    for (int i = 0; i < 400 && r.client.state() != ClientState::Connected && r.client.state() != ClientState::Failed; i++)
    {
        step(r, r.client, r.ce, 2);
        r.now += 16666667;
    }
    drain(r.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { r.host.on_datagram(f, d, n, r.now); }, 2);
    double t2 = wall_ms();
    EXPECT(r.client.state() == ClientState::Connected, "connected");
    EXPECT(r.host.session().active && r.host.session().confirmed, "the host has the session");
    EXPECT(!strcmp(r.host.session().peer_name, "Brother") && !strcmp(r.client.session().peer_name, "Host"), "names");
    printf("  host start (PBKDF2) %.0f ms, join handshake %.0f ms wall\n", t1 - t0, t2 - t1);

    r.he.rng = r.ce.rng = &rng;
    r.he.loss = r.ce.loss = 0.10;
    uint64_t he0 = r.he.bytes, ce0 = r.ce.bytes;
    const uint32_t kFrames = 1800; // 30 s at 60 fps
    uint32_t hsent = 0, csent = 0;
    for (uint32_t f = 1; f <= kFrames + 120; f++)
    {
        if (f == kFrames + 1) r.he.loss = r.ce.loss = 0; // a quiet tail
        if (f % 2 == 0 && f <= kFrames)
        {
            // The host's state with a snapshot of 24 things, the guest's
            // with the acknowledgement of the newest snapshot it has (M2).
            static Payload p;
            payload_clear(&p);
            p.has = HAS_PSTATE | HAS_SNAPSHOT;
            p.pstate = good_state(0);
            p.pstate.frame = f;
            p.pstate.character = CHAR_SPONGEBOB;
            p.pstate.pos[0] = 100 * sinf(f / 60.0f);
            good_snapshot(&p.snap, 24);
            p.snap.seq = f / 2;
            p.snap.base =
                r.hrecv.last_ack && p.snap.seq - r.hrecv.last_ack <= kSnapBaseWindow ? r.hrecv.last_ack : 0;
            if (r.host.send(p, r.now)) hsent++;
            payload_clear(&p);
            p.has = HAS_PSTATE;
            p.pstate = good_state(1);
            p.pstate.frame = f;
            p.pstate.pos[2] = 50 * cosf(f / 60.0f);
            if (r.crecv.last_snap)
            {
                p.has |= HAS_SNAP_ACK;
                p.snap_ack = r.crecv.last_snap;
            }
            if (r.client.send(p, r.now)) csent++;
        }
        r.now += 16666667;
        // No wait: loopback delivers at once, and what is late is read next frame.
        step(r, r.client, r.ce, f % 16 == 0 ? 1 : 0);
    }
    printf("  states sent: host %u, guest %u; applied: by the guest %llu, by the host %llu\n", hsent, csent,
           (unsigned long long)r.crecv.accepted, (unsigned long long)r.hrecv.accepted);
    printf("  host->guest %.1f KB/s, guest->host %.1f KB/s; rtt %.1f ms (virtual clock)\n",
           (r.he.bytes - he0 + 0.0) / 1024 / ((kFrames + 120) / 60.0),
           (r.ce.bytes - ce0 + 0.0) / 1024 / ((kFrames + 120) / 60.0), r.client.session().rtt_ms);
    EXPECT(hsent >= kFrames / 2 - 1 && csent >= kFrames / 2 - 1, "every state was sent");
    EXPECT(r.crecv.accepted > hsent * 8 / 10, "most host states arrived (%llu of %u)",
           (unsigned long long)r.crecv.accepted, hsent);
    EXPECT(r.crecv.latest.slot == 0 && r.crecv.latest.frame == kFrames, "the guest has the newest host state (%u)",
           r.crecv.latest.frame);
    EXPECT(r.hrecv.accepted > csent * 8 / 10, "most guest states arrived (%llu of %u)",
           (unsigned long long)r.hrecv.accepted, csent);
    EXPECT(r.hrecv.latest.slot == 1 && r.hrecv.latest.frame == kFrames, "the host has the newest guest state (%u)",
           r.hrecv.latest.frame);
    EXPECT(r.crecv.snaps > hsent * 8 / 10 && r.crecv.last_snap == kFrames / 2 && r.crecv.last_snap_count == 24,
           "the guest has the host's snapshots, the newest included (%llu, newest %u)",
           (unsigned long long)r.crecv.snaps, r.crecv.last_snap);
    EXPECT(r.hrecv.acks > csent * 7 / 10 && r.hrecv.last_ack + 2 >= kFrames / 2,
           "the host has the guest's acknowledgements (%llu, newest %u)", (unsigned long long)r.hrecv.acks,
           r.hrecv.last_ack);
    EXPECT(r.client.state() == ClientState::Connected && r.host.session().active, "still connected");
    EXPECT(r.host.session().drop_parse == 0 && r.client.session().drop_parse == 0, "no protocol errors");
    EXPECT(r.client.session().ping_ms >= 0 && r.host.session().ping_ms >= 0, "both sides measured a ping");
    // A PONG that does not echo our newest PING is ignored.
    {
        Session& hs = r.host.session();
        double before = r.client.session().ping_ms;
        r.client.session().ping_sent = 7777;
        uint8_t pong[7] = { MSG_PONG, 4, 0, 1, 2, 3, 4 };
        uint8_t pkt[kMaxDatagram];
        size_t m = session_seal(hs, pong, 7, pkt, r.now);
        udp_send(r.he.sock, r.ce.addr, pkt, m);
        step(r, r.client, r.ce, 5);
        EXPECT(r.client.session().ping_ms == before && r.client.session().ping_sent == 7777,
               "a PONG that is not our PING's echo is ignored");
        r.client.session().ping_sent = 0;
    }

    // Newest wins: an old state, sent again later, is not applied.
    uint64_t stale0 = r.crecv.stale;
    Payload p;
    payload_clear(&p);
    p.has = HAS_PSTATE;
    p.pstate = good_state(0);
    p.pstate.frame = 10;
    r.host.send(p, r.now);
    step(r, r.client, r.ce, 5);
    EXPECT(r.crecv.stale == stale0 + 1 && r.crecv.latest.frame == kFrames, "an older frame is dropped (newest wins)");

    // The directions are enforced on a live session too: a SNAP_ACK from the
    // host is a violation on the guest, and the guest's snapshots never apply.
    {
        uint32_t v0 = r.client.session().violations;
        uint64_t acks0 = r.crecv.acks;
        uint8_t ack[7] = { MSG_SNAP_ACK, 4, 0, 9, 0, 0, 0 };
        uint8_t pkt[kMaxDatagram];
        size_t m = session_seal(r.host.session(), ack, 7, pkt, r.now);
        udp_send(r.he.sock, r.ce.addr, pkt, m);
        step(r, r.client, r.ce, 5);
        EXPECT(r.client.session().violations == v0 + 1 && r.crecv.acks == acks0,
               "a SNAP_ACK from the host is a violation and is not applied");
    }

    // STALL from either side reaches the other's game (the I/O thread sends
    // it while its own game is stalled).
    {
        uint64_t c0 = r.crecv.stalls;
        payload_clear(&p);
        p.has = HAS_STALL;
        p.stall_ms = 4321;
        EXPECT(r.host.send(p, r.now), "the host sends a STALL");
        step(r, r.client, r.ce, 5);
        EXPECT(r.crecv.stalls == c0 + 1 && r.crecv.last_stall == 4321, "the guest hears the host's STALL");
        uint64_t h0 = r.hrecv.stalls;
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_STALL;
        p.pstate = good_state(1);
        p.pstate.frame = 100000;
        p.stall_ms = 300;
        EXPECT(r.client.send(p, r.now), "the guest sends a STALL with a state");
        step(r, r.client, r.ce, 5);
        EXPECT(r.hrecv.stalls == h0 + 1 && r.hrecv.last_stall == 300, "the host hears the guest's STALL");
    }

    // M3: reliable events both ways over the live sessions with 10% loss:
    // the guest's hits and pickups, the host's damage and grants, each
    // delivered once and in order, the acknowledgements clearing the queues.
    {
        static EvSide hev, gev;
        uint64_t hdrop0 = r.host.session().drop_parse, cdrop0 = r.client.session().drop_parse;
        r.hrecv.ev = &hev;
        r.crecv.ev = &gev;
        r.he.loss = r.ce.loss = 0.10;
        uint32_t gpushed = 0, hpushed = 0;
        uint32_t frame = 200000;
        for (int f = 0; f < 1200; f++)
        {
            if (f == 1000) r.he.loss = r.ce.loss = 0; // a quiet tail
            if (f < 900 && f % 3 == 0)
            {
                GameEvent g = good_event(gpushed % 2 ? EV_PICKUP : EV_HIT);
                g.table = gpushed; // its order
                if (gev.out.push(g)) gpushed++;
                GameEvent h = good_event(hpushed % 2 ? EV_GRANT : EV_DAMAGE);
                h.scene = kBB02;
                h.id = (uint16_t)(hpushed % 1000); // its order (both types carry an id)
                if (hev.out.push(h)) hpushed++;
            }
            if (f % 2 == 0)
            {
                static Payload p;
                payload_clear(&p);
                p.has = HAS_PSTATE;
                p.pstate = good_state(0);
                p.pstate.frame = ++frame;
                ev_add(hev, p);
                r.host.send(p, r.now);
                payload_clear(&p);
                p.has = HAS_PSTATE;
                p.pstate = good_state(1);
                p.pstate.frame = frame;
                ev_add(gev, p);
                r.client.send(p, r.now);
            }
            r.now += 16666667;
            step(r, r.client, r.ce, f % 16 == 0 ? 1 : 0);
        }
        bool horder = hev.got.size() == gpushed, gorder = gev.got.size() == hpushed;
        for (size_t i = 0; horder && i < hev.got.size(); i++)
            horder = hev.got[i].table == i && hev.got[i].type == (i % 2 ? EV_PICKUP : EV_HIT);
        for (size_t i = 0; gorder && i < gev.got.size(); i++)
            gorder = gev.got[i].id == i % 1000 && gev.got[i].type == (i % 2 ? EV_GRANT : EV_DAMAGE);
        EXPECT(horder, "the host got every guest event once, in order (%zu of %u)", hev.got.size(), gpushed);
        EXPECT(gorder, "the guest got every host event once, in order (%zu of %u)", gev.got.size(), hpushed);
        EXPECT(hev.out.count == 0 && gev.out.count == 0 && !hev.bad && !gev.bad,
               "both queues emptied by the acknowledgements, no bad ones (%u, %u waiting)", (unsigned)hev.out.count,
               (unsigned)gev.out.count);
        EXPECT(r.host.session().drop_parse == hdrop0 && r.client.session().drop_parse == cdrop0 &&
                   r.client.state() == ClientState::Connected && r.host.session().active,
               "no protocol errors, still connected");
        // PICKUPS from the host reach the guest; from the guest they are a violation.
        static Payload p;
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_PICKUPS;
        p.pstate = good_state(0);
        p.pstate.frame = ++frame;
        p.pick.scene = kBB02;
        p.pick.table = 99;
        p.pick.count = 10;
        p.pick.bits[1] = 0x02;
        uint64_t k0 = r.crecv.picks;
        EXPECT(r.host.send(p, r.now), "the host sends PICKUPS");
        step(r, r.client, r.ce, 5);
        EXPECT(r.crecv.picks == k0 + 1 && r.crecv.last_pick.count == 10 && r.crecv.last_pick.bits[1] == 0x02,
               "the guest gets the host's PICKUPS");
        uint32_t v0 = r.host.session().violations;
        uint8_t pk[3 + 12] = { MSG_PICKUPS, 12, 0, 'B', 'B', '0', '2', 0, 0, 0, 0, 1, 0, 1, 0 };
        uint8_t pkt[kMaxDatagram];
        size_t m = session_seal(r.client.session(), pk, sizeof pk, pkt, r.now);
        udp_send(r.ce.sock, r.he.addr, pkt, m);
        step(r, r.client, r.ce, 5);
        EXPECT(r.host.session().violations == v0 + 1, "PICKUPS from the guest are a violation on the host");
        // Protocol 7: PROGRESS the same way.
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_PROGRESS;
        p.pstate = good_state(0);
        p.pstate.frame = ++frame;
        p.prog.tokens = 5;
        p.prog.powerup[1] = 1;
        uint64_t g0 = r.crecv.progs;
        EXPECT(r.host.send(p, r.now), "the host sends PROGRESS");
        step(r, r.client, r.ce, 5);
        EXPECT(r.crecv.progs == g0 + 1 && r.crecv.last_prog.tokens == 5 &&
                   r.crecv.last_prog.powerup[1] == 1,
               "the guest gets the host's PROGRESS");
        v0 = r.host.session().violations;
        uint8_t pg[3 + kProgressSize] = { MSG_PROGRESS, kProgressSize, 0, 5 };
        m = session_seal(r.client.session(), pg, sizeof pg, pkt, r.now);
        udp_send(r.ce.sock, r.he.addr, pkt, m);
        step(r, r.client, r.ce, 5);
        EXPECT(r.host.session().violations == v0 + 1,
               "PROGRESS from the guest is a violation on the host");
        // COUNTERS the same way.
        payload_clear(&p);
        p.has = HAS_PSTATE | HAS_COUNTERS;
        p.pstate = good_state(0);
        p.pstate.frame = ++frame;
        p.cnt.scene = kBB02;
        p.cnt.table = 0xC7A16113;
        p.cnt.counters = 6;
        p.cnt.boxes = 2;
        p.cnt.count = 1;
        p.cnt.e[0].index = 4;
        p.cnt.e[0].value = 12;
        p.cnt.text[1] = 2;
        uint64_t c0 = r.crecv.cnts;
        EXPECT(r.host.send(p, r.now), "the host sends COUNTERS");
        step(r, r.client, r.ce, 5);
        EXPECT(r.crecv.cnts == c0 + 1 && r.crecv.last_cnt.count == 1 &&
                   r.crecv.last_cnt.e[0].value == 12 && r.crecv.last_cnt.text[1] == 2,
               "the guest gets the host's COUNTERS");
        v0 = r.host.session().violations;
        uint8_t ct[3 + 11 + 3 + 2] = { MSG_COUNTERS, 16, 0, 'B', 'B', '0', '2', 0x13, 0x61, 0xA1,
                                       0xC7,         6,  2, 1,   4,   12,  0,   0,    2 };
        m = session_seal(r.client.session(), ct, sizeof ct, pkt, r.now);
        udp_send(r.ce.sock, r.he.addr, pkt, m);
        step(r, r.client, r.ce, 5);
        EXPECT(r.host.session().violations == v0 + 1,
               "COUNTERS from the guest are a violation on the host");
        r.hrecv.ev = r.crecv.ev = nullptr;
    }
}

// ---------------------------------------------------------------------------
// 5. Hostile scenarios

static void test_hostile(Rng& rng)
{
    printf("[5] hostile scenarios\n");
    Rig& r = *sRig; // the host from [4], with the guest still connected
    r.he.loss = r.ce.loss = 0;
    uint8_t buf[kMaxDatagram + 64];

    // Ban-list and lockout tests need an empty slot: a second host.
    static Rig r2;
    memcpy(r2.assets, r.assets, kHashSize);
    EXPECT(host_start(r2, 8, "right-password", kMinIters), "host2 start");

    Endpoint stranger;
    EXPECT(stranger.open(2), "stranger socket");
    static Client sc;
    uint8_t reasons[7];
    for (int i = 0; i < 7; i++)
    {
        connect(r2, sc, stranger, nullptr, "guess-123", "Stranger", kBuildId, r2.assets);
        reasons[i] = sc.state() == ClientState::Failed ? sc.fail_reason() : 0;
    }
    EXPECT(reasons[0] == REJ_PASSWORD && reasons[3] == REJ_PASSWORD, "wrong password refused (%u)", reasons[0]);
    EXPECT(reasons[4] == REJ_BLOCKED && reasons[6] == REJ_BLOCKED, "the 5th failure blocks the address (%u %u)",
           reasons[4], reasons[6]);
    EXPECT(sc.fail() == FAIL_REJECTED, "the guest knows it was refused");
    EXPECT(!r2.host.session().active, "no session for the stranger");
    EXPECT(r2.host.stats().bad_password == 5, "wrong passwords counted (%llu)",
           (unsigned long long)r2.host.stats().bad_password);
    bool logged = false;
    for (auto& l : r2.logs) logged |= l.find("wrong password") != std::string::npos;
    EXPECT(logged, "the host logs a wrong password (constant text)");
    printf("  wrong password: refused x4, then blocked (reasons %u %u %u %u %u %u %u)\n", reasons[0], reasons[1],
           reasons[2], reasons[3], reasons[4], reasons[5], reasons[6]);

    // The real guest still gets in while the stranger is blocked.
    Endpoint bro;
    EXPECT(bro.open(3), "bro socket");
    static Client bc;
    EXPECT(connect(r2, bc, bro, nullptr, "right-password", "Brother", kBuildId, r2.assets),
           "the guest joins despite the attack");

    // Game full.
    Endpoint third;
    EXPECT(third.open(4), "third socket");
    static Client tc;
    connect(r2, tc, third, nullptr, "right-password", "Third", kBuildId, r2.assets);
    EXPECT(tc.state() == ClientState::Failed && tc.fail_reason() == REJ_FULL, "full (%u)", tc.fail_reason());

    // Different build, different files.
    Endpoint other;
    EXPECT(other.open(5), "other socket");
    static Client oc;
    uint8_t wrong_build[kBuildIdSize] = { 'o', 'l', 'd' };
    connect(r2, oc, other, nullptr, "right-password", "Other", wrong_build, r2.assets);
    EXPECT(oc.state() == ClientState::Failed && oc.fail_reason() == REJ_BUILD, "build (%u)", oc.fail_reason());
    uint8_t wrong_assets[kHashSize] = { 9 };
    connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, wrong_assets);
    EXPECT(oc.state() == ClientState::Failed && oc.fail_reason() == REJ_ASSETS, "assets (%u)", oc.fail_reason());

    // HELLOs of the two versions before this one (7, the bug-fix co-op zip's;
    // 6, the 0.9 zip's), each from its own address: REJECT(VERSION) echoing
    // the nonce.
    r2.now += 3 * kNsPerSec; // refill this address's pre-session allowance
    Endpoint older6;
    EXPECT(older6.open(10), "version 6 socket");
    Hello h;
    size_t n = 0;
    for (int back = 1; back <= 2; back++)
    {
        Endpoint& from = back == 1 ? other : older6;
        h.version = (uint16_t)(kProtoVersion - back);
        for (int i = 0; i < 16; i++)
            h.client_nonce[i] = (uint8_t)(0x80 + 32 * back + i);
        memcpy(h.build_id, kBuildId, kBuildIdSize);
        memcpy(h.asset_hash, r2.assets, kHashSize);
        n = encode_hello(buf, sizeof buf, h);
        udp_send(from.sock, r2.he.addr, buf, n);
        drain(
            r2.he,
            [&](const NetAddr& f, const uint8_t* d, size_t m) {
                r2.host.on_datagram(f, d, m, r2.now);
            },
            5);
        Reject rj;
        bool got = false;
        drain(
            from,
            [&](const NetAddr&, const uint8_t* d, size_t m) { got = parse_reject(d, m, &rj); }, 5);
        EXPECT(got && rj.reason == REJ_VERSION && rj.version == kProtoVersion &&
                   rj.client_nonce[0] == h.client_nonce[0],
               "a version %u HELLO is refused by version (%d)", (unsigned)h.version,
               got ? rj.reason : -1);
    }

    // The other way: this game joins a host of each of those versions. That
    // host answers the HELLO with a REJECT(VERSION) of its own version, and
    // the guest reads it: refused at once, with the reason.
    Endpoint old_host;
    EXPECT(old_host.open(9), "older host socket");
    static Client vc[2];
    for (int back = 1; back <= 2; back++)
    {
        Endpoint& self = back == 1 ? other : older6;
        Client& c = vc[back - 1];
        NetIO vio = { &self, ep_send, ep_state, nullptr };
        EXPECT(c.connect(old_host.addr, "right-password", "Other", kBuildId, r2.assets, vio,
                         r2.now),
               "joining an older host");
        bool older_answered = false;
        drain(
            old_host,
            [&](const NetAddr& f, const uint8_t* d, size_t m) {
                Reject older;
                older.version = (uint16_t)(kProtoVersion - back);
                older.reason = REJ_VERSION;
                if (!peek_hello_nonce(d, m, older.client_nonce))
                    return;
                size_t k = encode_reject(buf, sizeof buf, older);
                older_answered = k != 0 && udp_send(old_host.sock, f, buf, k);
            },
            50);
        drain(
            self,
            [&](const NetAddr& f, const uint8_t* d, size_t m) { c.on_datagram(f, d, m, r2.now); },
            50);
        EXPECT(older_answered && c.state() == ClientState::Failed && c.fail() == FAIL_REJECTED &&
                   c.fail_reason() == REJ_VERSION,
               "a version %u host's version refusal is read (%u)", (unsigned)(kProtoVersion - back),
               c.fail_reason());
        EXPECT(strstr(reject_text(c.fail_reason()), "different version") != nullptr,
               "the guest is told the host's game is a different version");
    }

    // A HELLO shorter than 1200 bytes, an oversized one, and a forged AUTH:
    // no reply at all.
    r2.now += 3 * kNsPerSec;
    uint64_t out0 = r2.host.stats().bytes_out_pre;
    h.version = kProtoVersion;
    n = encode_hello(buf, sizeof buf, h);
    udp_send(other.sock, r2.he.addr, buf, 200);
    uint8_t huge[1400];
    memset(huge, 0, sizeof huge);
    memcpy(huge, buf, n);
    udp_send(other.sock, r2.he.addr, huge, sizeof huge);
    Auth fa;
    memset(&fa, 0, sizeof fa);
    memcpy(fa.build_id, kBuildId, kBuildIdSize);
    memcpy(fa.asset_hash, r2.assets, kHashSize);
    fa.cookie_time = (uint32_t)(r2.now / (10 * kNsPerSec));
    for (int i = 0; i < 32; i++) fa.cookie[i] = (uint8_t)rng.next();
    fa.name_len = 1;
    fa.name[0] = 'x';
    n = encode_auth(buf, sizeof buf, fa);
    udp_send(other.sock, r2.he.addr, buf, n);
    drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t m) { r2.host.on_datagram(f, d, m, r2.now); }, 5);
    int replies = drain(other, [&](const NetAddr&, const uint8_t*, size_t) {}, 5);
    EXPECT(replies == 0 && r2.host.stats().bytes_out_pre == out0, "short / oversized HELLO, forged cookie: silence");
    EXPECT(r2.host.stats().bad_cookie >= 1, "forged cookie counted");

    // Replay, tamper and a wrong source on the live session from [4].
    r.ce.capture = true;
    Payload p;
    payload_clear(&p);
    p.has = HAS_PING;
    p.ping = 99;
    r.client.send(p, r.now);
    step(r, r.client, r.ce, 5);
    uint64_t in0 = r.host.session().pkts_in, rep0 = r.host.session().drop_replay, tag0 = r.host.session().drop_tag;
    std::vector<uint8_t> old = r.ce.captured.back();
    udp_send(r.ce.sock, r.he.addr, old.data(), old.size());
    udp_send(r.ce.sock, r.he.addr, old.data(), old.size());
    step(r, r.client, r.ce, 5);
    EXPECT(r.host.session().pkts_in == in0 && r.host.session().drop_replay == rep0 + 2, "replay dropped");
    uint8_t pl[7] = { MSG_PING, 4, 0, 1, 0, 0, 0 };
    uint8_t pkt[kMaxDatagram];
    size_t m = session_seal(r.client.session(), pl, 7, pkt, r.now);
    pkt[kDataHeader + 3] ^= 0x01;
    udp_send(r.ce.sock, r.he.addr, pkt, m);
    step(r, r.client, r.ce, 5);
    EXPECT(r.host.session().pkts_in == in0 && r.host.session().drop_tag == tag0 + 1, "tampered packet dropped");
    uint64_t np0 = r.host.stats().nonpeer_data;
    m = session_seal(r.client.session(), pl, 7, pkt, r.now);
    udp_send(stranger.sock, r.he.addr, pkt, m);
    step(r, r.client, r.ce, 5);
    EXPECT(r.host.stats().nonpeer_data == np0 + 1 && r.host.session().pkts_in == in0, "spoofed source dropped");
    printf("  replay, tamper, wrong source: dropped (replay %llu, bad tag %llu, non-peer %llu)\n",
           (unsigned long long)r.host.session().drop_replay, (unsigned long long)r.host.session().drop_tag,
           (unsigned long long)r.host.stats().nonpeer_data);

    // HELLO flood: 3000 in one virtual second from one address.
    uint64_t ch0 = r2.host.stats().challenges, rj0 = r2.host.stats().rejects, rd0 = r2.host.stats().pre_rate_dropped;
    n = encode_hello(buf, sizeof buf, h);
    for (int i = 0; i < 3000; i++) r2.host.on_datagram(other.addr, buf, n, r2.now + (uint64_t)i * 333333);
    uint64_t answered = (r2.host.stats().challenges - ch0) + (r2.host.stats().rejects - rj0);
    printf("  HELLO flood: 3000 in 1 s from one address -> %llu answered, %llu rate-dropped\n",
           (unsigned long long)answered, (unsigned long long)(r2.host.stats().pre_rate_dropped - rd0));
    EXPECT(answered <= 13, "flood answered at most burst + rate (%llu)", (unsigned long long)answered);
    // The packets that one address's own limit refused did not spend the
    // global allowance: five other joiners, right after, are all answered.
    {
        uint64_t c0 = r2.host.stats().challenges + r2.host.stats().rejects; // REJECT(FULL): a guest is in
        for (int i = 0; i < 5; i++)
        {
            NetAddr a;
            char s[40];
            snprintf(s, sizeof s, "198.19.0.%d:4000", i + 1);
            addr_parse(s, 0, &a);
            r2.host.on_datagram(a, buf, n, r2.now + kNsPerSec);
        }
        uint64_t got5 = r2.host.stats().challenges + r2.host.stats().rejects - c0;
        EXPECT(got5 == 5, "a flood from one address does not starve other joiners (%llu of 5 answered)",
               (unsigned long long)got5);
    }
    // Spoofed sources all over the internet: the global bucket.
    ch0 = r2.host.stats().challenges + r2.host.stats().rejects;
    for (int i = 0; i < 3000; i++)
    {
        NetAddr a;
        char s[40];
        snprintf(s, sizeof s, "198.18.%d.%d:%d", (i >> 8) & 255, i & 255, 1000 + i);
        addr_parse(s, 0, &a);
        r2.host.on_datagram(a, buf, n, r2.now + 2 * kNsPerSec + (uint64_t)i * 333333);
    }
    answered = r2.host.stats().challenges + r2.host.stats().rejects - ch0;
    printf("  spoofed-source flood: 3000 in 1 s from 3000 addresses -> %llu answered (cap 100/s + 200 burst)\n",
           (unsigned long long)answered);
    EXPECT(answered <= 310, "global cap (%llu)", (unsigned long long)answered);
    // N5: the global allowance used up by forged sources: the last guest let
    // in (Brother) still gets an answer to rejoin; an address never let in
    // does not.
    {
        const uint64_t at = r2.now + 2 * kNsPerSec + 3000ull * 333333;
        uint64_t c0 = r2.host.stats().challenges + r2.host.stats().rejects;
        NetAddr fresh;
        addr_parse("198.19.9.9:4000", 0, &fresh);
        r2.host.on_datagram(fresh, buf, n, at);
        uint64_t cFresh = r2.host.stats().challenges + r2.host.stats().rejects - c0;
        r2.host.on_datagram(bro.addr, buf, n, at);
        uint64_t cBro = r2.host.stats().challenges + r2.host.stats().rejects - c0 - cFresh;
        EXPECT(cFresh == 0 && cBro == 1,
               "past the global cap the last guest's address is still answered (%llu), a new one not (%llu)",
               (unsigned long long)cBro, (unsigned long long)cFresh);
        printf("  past the global cap: the last guest's HELLO answered %llu, a new address's %llu\n",
               (unsigned long long)cBro, (unsigned long long)cFresh);
    }
    EXPECT(r2.host.stats().max_reply_ratio_x100 <= 100 && r.host.stats().max_reply_ratio_x100 <= 100,
           "no pre-session reply larger than its request (max %llu%%)",
           (unsigned long long)r2.host.stats().max_reply_ratio_x100);
    printf("  amplification: largest pre-session reply = %llu%% of its request\n",
           (unsigned long long)r2.host.stats().max_reply_ratio_x100);

    // A hostile "host": asks for 50 million PBKDF2 rounds, then sends a fake
    // WELCOME.
    {
        static Client vc;
        Endpoint fake, victim;
        EXPECT(fake.open(6) && victim.open(7), "fake sockets");
        NetIO io = { &victim, ep_send, nullptr, nullptr };
        EXPECT(vc.connect(fake.addr, "pw", "Victim", kBuildId, r2.assets, io, r2.now), "victim connect");
        Hello vh;
        bool have = false;
        drain(fake, [&](const NetAddr&, const uint8_t* d, size_t k) { have = parse_hello(d, k, &vh); }, 5);
        EXPECT(have, "the fake host got a HELLO");
        Challenge c;
        memset(&c, 0, sizeof c);
        memcpy(c.client_nonce, vh.client_nonce, kNonceSize);
        c.iters = 50000000;
        size_t k = encode_challenge(buf, sizeof buf, c);
        double t = wall_ms();
        vc.on_datagram(fake.addr, buf, k, r2.now);
        EXPECT(vc.state() == ClientState::HelloSent && wall_ms() - t < 100, "an absurd iteration count is ignored");
        c.iters = kMinIters;
        k = encode_challenge(buf, sizeof buf, c);
        vc.on_datagram(fake.addr, buf, k, r2.now);
        EXPECT(vc.state() == ClientState::AuthSent, "a sane challenge is answered");
        int auths = drain(fake, [&](const NetAddr&, const uint8_t*, size_t) {}, 5);
        EXPECT(auths == 1, "one AUTH for the challenge (%d)", auths);
        // Then a stream of CHALLENGEs with new salts at the most rounds the
        // parser allows: none may cost another PBKDF2 in this join attempt.
        Challenge c2 = c;
        c2.iters = kMaxIters;
        t = wall_ms();
        for (int i = 0; i < 5; i++)
        {
            c2.salt[0] = (uint8_t)(i + 1);
            k = encode_challenge(buf, sizeof buf, c2);
            vc.on_datagram(fake.addr, buf, k, r2.now);
        }
        double spent = wall_ms() - t;
        auths = drain(fake, [&](const NetAddr&, const uint8_t*, size_t) {}, 5);
        EXPECT(vc.state() == ClientState::AuthSent && auths == 0 && spent < 100,
               "a CHALLENGE needing a second key in one join is ignored (%d replies, %.0f ms)", auths, spent);
        // The same challenge again (an answer to a resent HELLO) is still answered.
        k = encode_challenge(buf, sizeof buf, c);
        vc.on_datagram(fake.addr, buf, k, r2.now);
        auths = drain(fake, [&](const NetAddr&, const uint8_t*, size_t) {}, 5);
        EXPECT(auths == 1, "a repeated CHALLENGE gets the AUTH again (%d)", auths);
        Welcome w;
        memset(&w, 0, sizeof w);
        w.session_id = 1234;
        w.slot = 1;
        w.name_len = 4;
        memcpy(w.name, "Fake", 4);
        k = encode_welcome(buf, sizeof buf, w);
        vc.on_datagram(fake.addr, buf, k, r2.now);
        EXPECT(vc.state() == ClientState::AuthSent, "a WELCOME without the password proof is ignored");
        // A REJECT that does not echo our nonce (an off-path spoofer).
        Reject fr;
        memset(&fr, 0, sizeof fr);
        fr.version = kProtoVersion;
        fr.reason = REJ_FULL;
        k = encode_reject(buf, sizeof buf, fr);
        vc.on_datagram(fake.addr, buf, k, r2.now);
        EXPECT(vc.state() == ClientState::AuthSent, "a REJECT without our nonce is ignored");
        // Ten seconds of nothing: no answer.
        vc.update(r2.now + kHandshakeTimeout + kNsPerSec);
        EXPECT(vc.state() == ClientState::Failed && vc.fail() == FAIL_NO_ANSWER, "no answer within 10 s");
    }

    // Protocol violations from an authenticated guest: a wrong slot, and
    // SNAPSHOTs (only the host sends those). More than 16 drop the session,
    // with a goodbye.
    {
        Session& gs = bc.session();
        uint32_t v0 = r2.host.session().violations;
        Payload wp;
        payload_clear(&wp);
        wp.has = HAS_PSTATE;
        wp.pstate = good_state(0); // the guest claiming to be the host
        uint8_t body[kMaxPayload];
        size_t bl = encode_payload(wp, Role::Client, body, sizeof body);
        m = session_seal(gs, body, bl, pkt, r2.now);
        udp_send(bro.sock, r2.he.addr, pkt, m);
        drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 5);
        EXPECT(r2.host.session().violations == v0 + 1, "a state with the host's slot from the guest is a violation");
        uint8_t snap[7] = { MSG_SNAPSHOT, 4, 0, 1, 0, 0, 0 };
        for (int i = 0; i < 20; i++)
        {
            m = session_seal(gs, snap, 7, pkt, r2.now);
            udp_send(bro.sock, r2.he.addr, pkt, m);
        }
        drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 5);
        EXPECT(!r2.host.session().active && r2.host.last_end() == END_PROTOCOL,
               "more than 16 violations end the session");
        drain(bro, [&](const NetAddr& f, const uint8_t* d, size_t k) { bc.on_datagram(f, d, k, r2.now); }, 5);
        EXPECT(bc.state() == ClientState::Failed && bc.end_reason() == END_PROTOCOL,
               "the guest is told why (%u)", bc.end_reason());
    }

    // Kick: the guest is told, and its address stays blocked while hosting.
    r2.now += 30 * kNsPerSec;
    EXPECT(connect(r2, bc, bro, nullptr, "right-password", "Brother", kBuildId, r2.assets), "the guest rejoins");
    r2.host.kick(r2.now);
    drain(bro, [&](const NetAddr& f, const uint8_t* d, size_t k) { bc.on_datagram(f, d, k, r2.now); }, 5);
    EXPECT(bc.state() == ClientState::Failed && bc.end_reason() == END_KICKED, "kicked (%u)", bc.end_reason());
    r2.now += 120 * kNsPerSec;
    connect(r2, bc, bro, nullptr, "right-password", "Brother", kBuildId, r2.assets);
    EXPECT(bc.state() == ClientState::Failed && bc.fail_reason() == REJ_BLOCKED,
           "a kicked address stays blocked (%u)", bc.fail_reason());

    // Timeout: a guest goes silent for 11 s and the slot frees up.
    r2.now += 30 * kNsPerSec;
    EXPECT(connect(r2, tc, third, nullptr, "right-password", "Third", kBuildId, r2.assets), "another guest joins");
    for (int i = 0; i < 12; i++)
    {
        r2.now += kNsPerSec;
        drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 1);
        r2.host.update(r2.now);
    }
    EXPECT(!r2.host.session().active && r2.host.last_end() == END_TIMEOUT, "a silent guest times out");
    EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets),
           "the slot can be used again after a timeout");

    // A clean goodbye from the guest.
    oc.leave(r2.now);
    drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 5);
    EXPECT(!r2.host.session().active && r2.host.last_end() == END_PEER_LEFT, "the guest left (%u)",
           r2.host.last_end());

    // A game stalled past the limit says so: each side learns why.
    EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets), "the guest joins again");
    oc.leave(r2.now, DC_STALLED);
    drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 5);
    EXPECT(!r2.host.session().active && r2.host.last_end() == END_STALLED, "the guest's game stalled (%u)",
           r2.host.last_end());
    EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets), "and joins once more");
    r2.host.close(r2.now, DC_STALLED);
    drain(other, [&](const NetAddr& f, const uint8_t* d, size_t k) { oc.on_datagram(f, d, k, r2.now); }, 5);
    EXPECT(oc.state() == ClientState::Failed && oc.end_reason() == END_STALLED, "the host's game stalled (%u)",
           oc.end_reason());

    // A peer that says STALL forever (and never runs, nor ends the session
    // itself after a minute as an honest one does) is given up on after
    // kPeerStallLimit; a state of its own in between starts the count again.
    {
        static Payload sp;
        auto tick = [&](bool guest_stalls, bool host_stalls, bool guest_state) {
            r2.now += kNsPerSec;
            payload_clear(&sp);
            sp.has = HAS_STALL;
            sp.stall_ms = 65535;
            if (guest_state)
            {
                payload_clear(&sp);
                sp.has = HAS_PSTATE;
                sp.pstate = good_state(1);
            }
            if (guest_stalls || guest_state) oc.send(sp, r2.now);
            if (host_stalls)
            {
                payload_clear(&sp);
                sp.has = HAS_STALL;
                sp.stall_ms = 65535;
                r2.host.send(sp, r2.now);
            }
            drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 5);
            r2.host.update(r2.now);
            drain(other, [&](const NetAddr& f, const uint8_t* d, size_t k) { oc.on_datagram(f, d, k, r2.now); }, 5);
            oc.update(r2.now);
            drain(r2.he, [&](const NetAddr& f, const uint8_t* d, size_t k) { r2.host.on_datagram(f, d, k, r2.now); }, 1);
        };
        EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets), "a guest joins to stall");
        for (int i = 0; i < 70; i++) tick(true, false, false);
        EXPECT(r2.host.session().active && r2.host.session().peer_stall_since != 0,
               "70 s of a guest's STALL reports: still waiting");
        tick(false, false, true);
        EXPECT(r2.host.session().active && r2.host.session().peer_stall_since == 0,
               "a state of the guest's own ends its stall");
        for (int i = 0; i < 70; i++) tick(true, false, false);
        EXPECT(r2.host.session().active, "the count starts again after a state");
        for (int i = 0; i < 10 && r2.host.session().active; i++) tick(true, false, false);
        EXPECT(!r2.host.session().active && r2.host.last_end() == END_STALLED,
               "a guest that reports a stall past the limit is given up on (%u)", r2.host.last_end());
        EXPECT(oc.state() == ClientState::Failed && oc.end_reason() == END_TIMEOUT,
               "and hears that the host stopped waiting (%u)", oc.end_reason());

        EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets),
               "a guest joins a stalling host");
        for (int i = 0; i < 70; i++) tick(false, true, true);
        EXPECT(oc.state() == ClientState::Connected, "70 s of the host's STALL reports: the guest still waits");
        for (int i = 0; i < 10 && oc.state() == ClientState::Connected; i++) tick(false, true, true);
        EXPECT(oc.state() == ClientState::Failed && oc.end_reason() == END_STALLED,
               "a host that reports a stall past the limit is given up on (%u)", oc.end_reason());
        EXPECT(!r2.host.session().active && r2.host.last_end() == END_TIMEOUT,
               "and the host hears that the guest stopped waiting (%u)", r2.host.last_end());

        // A short stall on each side, then games that run again but send no
        // state for longer than the limit (the ending's story movie: the game
        // thread runs, no play frame does). Once the STALL reports stop, the
        // stall is over and the session stays up.
        EXPECT(connect(r2, oc, other, nullptr, "right-password", "Other", kBuildId, r2.assets),
               "a guest joins, then both watch a long movie");
        tick(true, true, false);
        EXPECT(r2.host.session().peer_stall_since != 0 && oc.session().peer_stall_since != 0,
               "a short stall on each side is heard");
        for (int i = 0; i < 90; i++) tick(false, false, false);
        EXPECT(r2.host.session().active && oc.state() == ClientState::Connected &&
                   r2.host.session().peer_stall_since == 0 && oc.session().peer_stall_since == 0,
               "90 s without a state after it: the stall is over and the session stays up");
    }
}

// ---------------------------------------------------------------------------
// 5b. M5: joining again after a lost connection, the quality figures, the
//     refusals in words (docs/MULTIPLAYER.md 8)

static void test_m5()
{
    printf("[5b] M5: joining again, a silent session replaced, loss figures, refusal texts\n");
    static Rig r;
    sha256("the same level files", 20, r.assets);
    EXPECT(host_start(r, 10, "M5-CODE-1234", kMinIters), "host start");

    Endpoint g1, g2;
    EXPECT(g1.open(11) && g2.open(12), "guest sockets");
    static Client c1, c2;
    EXPECT(connect(r, c1, g1, nullptr, "M5-CODE-1234", "Brother", kBuildId, r.assets), "the guest joins");
    uint32_t id1 = r.host.session().id;
    EXPECT(r.host.session().active && addr_equal(r.host.session().peer, g1.addr), "the host's session is the guest's");

    // A second join with the password while the guest is heard from: full.
    connect(r, c2, g2, nullptr, "M5-CODE-1234", "Brother", kBuildId, r.assets);
    EXPECT(c2.state() == ClientState::Failed && c2.fail_reason() == REJ_FULL, "full while the guest is heard (%u)",
           c2.fail_reason());
    EXPECT(r.host.session().id == id1 && r.host.stats().replaced == 0, "the guest's session is kept");

    // The guest goes silent (its game closed, its address changed) for
    // longer than kReplaceSilence, less than the session timeout.
    r.now += kReplaceSilence + kNsPerSec / 2;
    r.host.update(r.now);
    EXPECT(r.host.session().active && r.host.session().id == id1, "a silent guest is not yet timed out");

    // A wrong password cannot take the silent guest's place.
    r.now += 3 * kNsPerSec / 10;
    connect(r, c2, g2, nullptr, "M5-CODE-9999", "Brother", kBuildId, r.assets);
    EXPECT(c2.state() == ClientState::Failed && c2.fail_reason() == REJ_PASSWORD, "a wrong password is refused (%u)",
           c2.fail_reason());
    EXPECT(r.host.session().active && r.host.session().id == id1 && r.host.stats().replaced == 0,
           "the silent guest's session is kept after a wrong password");

    // The right password from the new address replaces it.
    r.now += 3 * kNsPerSec / 10;
    EXPECT(connect(r, c2, g2, nullptr, "M5-CODE-1234", "Brother", kBuildId, r.assets),
           "a new join replaces a silent session");
    EXPECT(r.host.session().active && r.host.session().id != id1 && addr_equal(r.host.session().peer, g2.addr),
           "the new session is the new address's");
    EXPECT(r.host.stats().replaced == 1, "one session replaced (%llu)", (unsigned long long)r.host.stats().replaced);
    bool logged = false;
    for (auto& l : r.logs) logged |= l.find("replaced") != std::string::npos;
    EXPECT(logged, "the host logs the replacement");

    // The old address's packets (its game still thinks it is joined) are not
    // the partner's any more.
    uint64_t np0 = r.host.stats().nonpeer_data, in0 = r.host.session().pkts_in;
    Payload pp;
    payload_clear(&pp);
    pp.has = HAS_PING;
    pp.ping = 5;
    EXPECT(c1.send(pp, r.now), "the old guest still sends");
    drain(r.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { r.host.on_datagram(f, d, n, r.now); }, 5);
    EXPECT(r.host.stats().nonpeer_data == np0 + 1 && r.host.session().pkts_in == in0,
           "the replaced session's packets are dropped");

    // Both sides time out (a pulled cable for over 10 s); the guest joins
    // again from the same address and port, and is let in.
    r.now += kSessionTimeout + kNsPerSec;
    r.host.update(r.now);
    c2.update(r.now);
    EXPECT(!r.host.session().active && r.host.last_end() == END_TIMEOUT, "the host timed out (%u)",
           (unsigned)r.host.last_end());
    EXPECT(c2.state() == ClientState::Failed && c2.fail() == FAIL_ENDED && c2.end_reason() == END_TIMEOUT,
           "the guest timed out");
    EXPECT(connect(r, c2, g2, nullptr, "M5-CODE-1234", "Brother", kBuildId, r.assets),
           "the guest joins again after a timeout");
    EXPECT(r.host.stats().replaced == 1, "nothing replaced for a join after a timeout");

    // A kicked guest is blocked from joining again.
    r.host.kick(r.now);
    for (int i = 0; i < 4; i++) step(r, c2, g2, 2);
    EXPECT(c2.state() == ClientState::Failed && c2.end_reason() == END_KICKED, "the guest hears the kick (%u)",
           (unsigned)c2.end_reason());
    r.now += kNsPerSec;
    connect(r, c2, g2, nullptr, "M5-CODE-1234", "Brother", kBuildId, r.assets);
    EXPECT(c2.state() == ClientState::Failed && c2.fail_reason() == REJ_BLOCKED, "a kicked guest is blocked (%u)",
           c2.fail_reason());

    // A copy of an accepted AUTH (a late duplicate, or a replay by someone on
    // the path: it passes the cookie and the proof for up to 20 s) is not a new
    // join: it neither replaces a silent session nor starts one.
    {
        static Rig rc;
        sha256("the same level files", 20, rc.assets);
        EXPECT(host_start(rc, 13, "M5-CODE-1234", kMinIters), "host start (copies)");
        Endpoint ga;
        EXPECT(ga.open(14), "guest socket (copies)");
        ga.capture = true;
        static Client ca;
        EXPECT(connect(rc, ca, ga, nullptr, "M5-CODE-1234", "Brother", kBuildId, rc.assets), "the guest joins (copies)");
        std::vector<uint8_t> auth;
        for (auto& d : ga.captured)
        {
            uint16_t ver;
            uint8_t type;
            if (peek_pre(d.data(), d.size(), &ver, &type) && type == PKT_AUTH) auth = d;
        }
        EXPECT(!auth.empty(), "the guest's AUTH was seen");
        uint32_t idc = rc.host.session().id;

        // While the guest is heard from: nothing, not even a refusal.
        uint64_t rej0 = rc.host.stats().rejects;
        rc.host.on_datagram(ga.addr, auth.data(), auth.size(), rc.now);
        EXPECT(rc.host.session().id == idc && rc.host.stats().auth_copies == 1 && rc.host.stats().rejects == rej0,
               "a copy of the AUTH is dropped while the guest is heard");

        // The guest silent past kReplaceSilence, the cookie still good.
        rc.now += kReplaceSilence + kNsPerSec / 2;
        rc.host.update(rc.now);
        rc.host.on_datagram(ga.addr, auth.data(), auth.size(), rc.now);
        EXPECT(rc.host.session().active && rc.host.session().id == idc && rc.host.stats().replaced == 0 &&
                   rc.host.stats().auth_copies == 2,
               "a copy of the AUTH does not replace the silent guest's session");

        // The session over: a copy starts no session.
        ca.leave(rc.now);
        drain(rc.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rc.host.on_datagram(f, d, n, rc.now); }, 5);
        EXPECT(!rc.host.session().active, "the guest left");
        rc.host.on_datagram(ga.addr, auth.data(), auth.size(), rc.now);
        EXPECT(!rc.host.session().active && rc.host.stats().auth_copies == 3 && rc.host.stats().accepted == 1,
               "a copy of the AUTH starts no session");

        // The same player joining again has a new nonce: let in.
        ga.capture = false;
        EXPECT(connect(rc, ca, ga, nullptr, "M5-CODE-1234", "Brother", kBuildId, rc.assets),
               "a new join from the same address is let in");
        EXPECT(rc.host.stats().accepted == 2 && rc.host.stats().auth_copies == 3, "and is not taken for a copy");

        // A resend of the AUTH before the session is confirmed still gets the
        // WELCOME again (the first was lost).
        rc.host.close(rc.now);
        Endpoint gb;
        EXPECT(gb.open(15), "guest socket (resend)");
        static Client cb;
        NetIO iob = { &gb, ep_send, ep_state, nullptr };
        EXPECT(cb.connect(rc.he.addr, "M5-CODE-1234", "Brother", kBuildId, rc.assets, iob, rc.now), "a join starts");
        for (int i = 0; i < 4 && cb.state() != ClientState::AuthSent; i++)
        {
            drain(rc.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rc.host.on_datagram(f, d, n, rc.now); }, 5);
            drain(gb, [&](const NetAddr& f, const uint8_t* d, size_t n) { cb.on_datagram(f, d, n, rc.now); }, 5);
        }
        drain(rc.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rc.host.on_datagram(f, d, n, rc.now); }, 5);
        EXPECT(rc.host.session().active && addr_equal(rc.host.session().peer, gb.addr), "the host let it in");
        drain(gb, [](const NetAddr&, const uint8_t*, size_t) {}, 5); // the WELCOME is lost
        EXPECT(cb.state() == ClientState::AuthSent, "the guest did not hear the WELCOME");
        rc.now += kResend;
        cb.update(rc.now); // resends the AUTH
        drain(rc.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rc.host.on_datagram(f, d, n, rc.now); }, 5);
        drain(gb, [&](const NetAddr& f, const uint8_t* d, size_t n) { cb.on_datagram(f, d, n, rc.now); }, 5);
        EXPECT(cb.state() == ClientState::Connected && rc.host.stats().accepted == 3 && rc.host.stats().auth_copies == 3,
               "the resent AUTH gets the same WELCOME (state %d)", (int)cb.state());
    }

    // A welcome and a goodbye that come in one batch: the join ends without
    // ever looking connected to the game (iCoop.cpp's status says it ended).
    {
        static Rig rw;
        sha256("the same level files", 20, rw.assets);
        EXPECT(host_start(rw, 16, "M5-CODE-1234", kMinIters), "host start (one batch)");
        Endpoint gw;
        EXPECT(gw.open(17), "guest socket (one batch)");
        static Client cw;
        NetIO iow = { &gw, ep_send, ep_state, nullptr };
        EXPECT(cw.connect(rw.he.addr, "M5-CODE-1234", "Brother", kBuildId, rw.assets, iow, rw.now), "a join starts");
        for (int i = 0; i < 4 && cw.state() != ClientState::AuthSent; i++)
        {
            drain(rw.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rw.host.on_datagram(f, d, n, rw.now); }, 5);
            drain(gw, [&](const NetAddr& f, const uint8_t* d, size_t n) { cw.on_datagram(f, d, n, rw.now); }, 5);
        }
        drain(rw.he, [&](const NetAddr& f, const uint8_t* d, size_t n) { rw.host.on_datagram(f, d, n, rw.now); }, 5);
        rw.host.kick(rw.now); // the goodbye right after the welcome
        drain(gw, [&](const NetAddr& f, const uint8_t* d, size_t n) { cw.on_datagram(f, d, n, rw.now); }, 5);
        EXPECT(cw.state() == ClientState::Failed && cw.fail() == FAIL_ENDED && cw.end_reason() == END_KICKED,
               "ended without being seen connected (state %d, fail %d, end %d)", (int)cw.state(), (int)cw.fail(),
               (int)cw.end_reason());
    }

    // Loss figures.
    Session s;
    EXPECT(session_loss_in(s) == -1 && session_loss_out(s) == -1, "no figures without a session");
    s.active = true;
    s.recv_max = 50;
    s.recv_bits = ~0ull;
    EXPECT(session_loss_in(s) == -1, "no figure before 64 packets");
    s.recv_max = 1000;
    EXPECT(session_loss_in(s) == 0, "nothing lost (%d)", session_loss_in(s));
    s.recv_bits = ~0ull & ~(0x3FFFull << 8); // 14 of the 56 counted packets missing
    EXPECT(session_loss_in(s) == 25, "a quarter lost (%d)", session_loss_in(s));
    s.recv_bits = 0xFF; // only the newest 8: not counted
    EXPECT(session_loss_in(s) == 100, "all counted lost (%d)", session_loss_in(s));
    s.peer_ack = 30;
    s.peer_ack_bits = ~0u;
    EXPECT(session_loss_out(s) == -1, "no figure out before 40 packets");
    s.peer_ack = 500;
    EXPECT(session_loss_out(s) == 0, "nothing lost out (%d)", session_loss_out(s));
    s.peer_ack_bits = 0xFFFF0000u;
    EXPECT(session_loss_out(s) == 50, "half lost out (%d)", session_loss_out(s));

    // Refusals in words: one for each reason, constant text, no format.
    const char* seen[REJ_END] = {};
    for (uint8_t why = 1; why < REJ_END; why++)
    {
        const char* t = reject_text(why);
        seen[why] = t;
        EXPECT(t != nullptr && strlen(t) > 20 && strchr(t, '%') == nullptr, "refusal %u in words", why);
    }
    EXPECT(seen[REJ_PASSWORD] != seen[REJ_FULL] && seen[REJ_ASSETS] != seen[REJ_BUILD], "the refusals differ");
    EXPECT(strstr(seen[REJ_BUILD], "version") != nullptr && strstr(seen[REJ_ASSETS], "game files") != nullptr &&
               strstr(seen[REJ_PASSWORD], "password") != nullptr && strstr(seen[REJ_FULL], "already") != nullptr,
           "each refusal names its cause");
    printf("  silent session replaced by a new join with the password (not by a wrong one, not while heard,\n"
           "  not by a copy of an AUTH);\n"
           "  joined again after a timeout; a kicked guest blocked; loss figures; refusals in words\n");
}

// ---------------------------------------------------------------------------
// 7. Local co-op (docs/MULTIPLAYER.md 12): the control pipe's lines, the
// one-time password, Player 2's environment and folder, and the session on a
// port the system picks.

static bool line_of(const char* text, Line* out)
{
    return parse_line(text, strlen(text), out);
}

struct Collected
{
    std::vector<std::pair<bool, Line>> got;
};

static void collect(void* ctx, bool ok, const Line& l)
{
    ((Collected*)ctx)->got.emplace_back(ok, l);
}

static bool has_var(const std::vector<std::string>& env, const char* entry)
{
    for (auto& v : env)
        if (v == entry) return true;
    return false;
}

static bool has_name(const std::vector<std::string>& env, const char* name)
{
    size_t n = strlen(name);
    for (auto& v : env)
        if (v.size() > n && v[n] == '=' && strncmp(v.c_str(), name, n) == 0) return true;
    return false;
}

static void test_local()
{
    printf("[7] local co-op: the pipe's lines, the password, the child's environment, a port-0 host\n");
    const char* code = "K7QXM2PD9TRW0123456789AB";
    char text[160];
    snprintf(text, sizeof text, "hello 1 port=50123 code=%s", code);
    Line l;
    EXPECT(line_of(text, &l) && l.kind == LINE_HELLO && l.port == 50123 && !strcmp(l.code, code), "hello parsed");
    char back[160];
    size_t n = format_line(l, back, sizeof back);
    EXPECT(n == strlen(text) + 1 && !memcmp(back, text, n - 1) && back[n - 1] == '\n', "hello formatted back");
    EXPECT(line_of("quit", &l) && l.kind == LINE_QUIT, "quit parsed");
    n = format_line(l, back, sizeof back);
    EXPECT(n == 5 && !memcmp(back, "quit\n", 5), "quit formatted");
    EXPECT(line_of("hello 1 port=1024 code=K7QXM2PD9TRW0123456789AB", &l) && l.port == 1024, "lowest port");
    EXPECT(line_of("hello 1 port=65535 code=K7QXM2PD9TRW0123456789AB", &l) && l.port == 65535, "highest port");

    const char* bad[] = {
        "", "quit ", " quit", "QUIT", "quit\r", "quitx", "hello", "hello 1",
        "hello 2 port=50123 code=K7QXM2PD9TRW0123456789AB",  // another version
        "hello 1 port=1023 code=K7QXM2PD9TRW0123456789AB",   // under 1024
        "hello 1 port=65536 code=K7QXM2PD9TRW0123456789AB",  // over the range
        "hello 1 port=0 code=K7QXM2PD9TRW0123456789AB",
        "hello 1 port=05012 code=K7QXM2PD9TRW0123456789AB",  // a leading zero
        "hello 1 port=123456 code=K7QXM2PD9TRW0123456789AB", // six digits
        "hello 1 port=-5012 code=K7QXM2PD9TRW0123456789AB",
        "hello 1 port=50123  code=K7QXM2PD9TRW0123456789AB", // two spaces
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789A",   // 23 symbols
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789ABC", // 25
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AI",  // I is not in the alphabet
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AL",
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AO",
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AU",
        "hello 1 port=50123 code=k7qxm2pd9trw0123456789ab",  // lower case
        "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AB ", // a trailing space
        "hello 1 code=K7QXM2PD9TRW0123456789AB port=50123",  // the keys swapped
        "hello 1 port=50123 pass=K7QXM2PD9TRW0123456789AB",
        "pad keyboard",                                      // not in this version
    };
    int refused = 0;
    for (const char* b : bad) refused += !line_of(b, &l);
    EXPECT(refused == (int)(sizeof bad / sizeof bad[0]), "malformed lines refused (%d of %d)", refused,
           (int)(sizeof bad / sizeof bad[0]));
    char nul[64] = "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AB";
    nul[20] = '\0';
    EXPECT(!parse_line(nul, strlen("hello 1 port=50123 code=K7QXM2PD9TRW0123456789AB"), &l), "a NUL refused");
    char hi[] = "quit";
    hi[1] = (char)0xD5;
    EXPECT(!parse_line(hi, 4, &l), "a byte above ASCII refused");
    std::string longline(200, 'q');
    EXPECT(!parse_line(longline.c_str(), longline.size(), &l), "an oversize line refused");
    std::string ok127 = std::string("hello 1 port=50123 code=") + code;
    EXPECT(ok127.size() < kMaxLine, "the longest valid line fits (%u)", (unsigned)ok127.size());

    // The reader: lines across reads, an oversize line dropped to its newline.
    {
        Collected c;
        LineReader r;
        std::string all = std::string(text) + "\nqu";
        r.feed((const uint8_t*)all.data(), all.size(), collect, &c);
        r.feed((const uint8_t*)"it\n", 3, collect, &c);
        std::string big(300, 'x');
        big += "\nquit\n\n";
        r.feed((const uint8_t*)big.data(), big.size(), collect, &c);
        EXPECT(c.got.size() == 5, "five lines (%u)", (unsigned)c.got.size());
        EXPECT(c.got.size() == 5 && c.got[0].first && c.got[0].second.kind == LINE_HELLO && c.got[1].first &&
                   c.got[1].second.kind == LINE_QUIT && !c.got[2].first && c.got[3].first &&
                   c.got[3].second.kind == LINE_QUIT && !c.got[4].first,
               "hello, quit across reads, the long line refused, the next good, an empty line refused");
        Collected d;
        LineReader r2;
        std::string with_nul = std::string("qu") + '\0' + "it\nquit\n";
        r2.feed((const uint8_t*)with_nul.data(), with_nul.size(), collect, &d);
        EXPECT(d.got.size() == 2 && !d.got[0].first && d.got[1].first, "a line with a NUL refused, the next taken");
        Collected e;
        LineReader r3;
        std::string hello_line = std::string(text) + "\n";
        r3.feed((const uint8_t*)hello_line.data(), hello_line.size(), collect, &e);
        bool zero = true;
        for (size_t i = 0; i < sizeof r3.buf; i++)
            zero = zero && r3.buf[i] == 0;
        EXPECT(e.got.size() == 1 && e.got[0].first && zero,
               "the reader keeps no copy of a line once it is taken");
    }

    // The password: 24 symbols of the alphabet, never the same twice.
    {
        char a[kCodeLen + 1], b[kCodeLen + 1];
        bool valid = true, differ = true;
        for (int i = 0; i < 100; i++)
        {
            valid = valid && new_code(a) && code_valid(a) && new_code(b) && code_valid(b);
            differ = differ && strcmp(a, b) != 0;
        }
        EXPECT(valid && differ, "fresh passwords: 24 symbols, all different");
        EXPECT(!code_valid("K7QXM2PD9TRW0123456789A") && !code_valid("K7QXM2PD9TRW0123456789AI") && !code_valid(""),
               "code_valid refuses short and foreign symbols");
        Line h;
        memset(&h, 0, sizeof h);
        h.kind = LINE_HELLO;
        h.port = 1023;
        memcpy(h.code, a, sizeof h.code);
        EXPECT(format_line(h, back, sizeof back) == 0, "no hello is written for a port under 1024");
        h.port = 40000;
        EXPECT(format_line(h, back, 20) == 0, "nor into a buffer too small");
    }

    // Player 2's environment.
    {
        std::vector<std::string> parent = {
            "PATH=C:\\Windows",
            "=C:=C:\\games",
            "TSSM_ASSETS=E:\\assets",
            "TSSM_COOP=host",
            "tssm_coop_password=secret",
            "TSSM_TEST_KILL=2050:30",
            "TSSM_SAVE_DIR=E:\\run\\save",
            "TSSM_LOG=E:\\run\\tssm.log",
            "TSSM_CONFIG=E:\\run\\config.ini",
            "TSSM_INPUT=10:a",
            "TSSM_PERF_CSV=E:\\run\\perf.csv",
            "TSSM_DUMPSHADOW=1",
            "TSSM_LOCAL_COOP=1",
            "TSSM_AUDIO=1",
            "TSSM_CHILD_TSSM_INPUT=20:b",
            "TSSM_CHILD_TSSM_AUDIO=0",
            "TSSM_CHILD_TSSM_SAVE_DIR=E:\\elsewhere",
            "TSSM_CHILD_TSSM_CHILD_X=1",
            "TSSM_CHILD_=1",
            "NOEQUALS",
        };
        std::vector<std::string> set = { "TSSM_LOCAL_COOP=2", "TSSM_SAVE_DIR=E:\\run\\local2\\saves",
                                         "TSSM_LOG=E:\\run\\local2\\last_run.log" };
        std::vector<std::string> env = child_env(parent, set);
        EXPECT(has_var(env, "PATH=C:\\Windows") && has_var(env, "=C:=C:\\games") && has_var(env, "TSSM_ASSETS=E:\\assets"),
               "ordinary names kept, the drive folder too");
        EXPECT(!has_name(env, "TSSM_COOP") && !has_name(env, "tssm_coop_password") &&
                   !has_name(env, "TSSM_TEST_KILL") && !has_name(env, "TSSM_CONFIG") &&
                   !has_name(env, "TSSM_PERF_CSV") && !has_name(env, "TSSM_DUMPSHADOW"),
               "Player 1's co-op, test, config and file names dropped (any case)");
        EXPECT(has_var(env, "TSSM_INPUT=20:b") && has_var(env, "TSSM_AUDIO=0"),
               "TSSM_CHILD_ names passed on, over Player 1's own");
        EXPECT(has_var(env, "TSSM_SAVE_DIR=E:\\run\\local2\\saves") && has_var(env, "TSSM_LOG=E:\\run\\local2\\last_run.log") &&
                   has_var(env, "TSSM_LOCAL_COOP=2") && !has_var(env, "TSSM_SAVE_DIR=E:\\elsewhere"),
               "the set names win over everything");
        bool clean = true;
        for (auto& v : env) clean = clean && v.compare(0, 11, "TSSM_CHILD_") != 0 && v.find('=', 1) != std::string::npos;
        EXPECT(clean && !has_name(env, "NOEQUALS"), "no TSSM_CHILD_ name and no entry without '=' reaches Player 2");

        std::vector<char> block;
        EXPECT(env_block({ "b=2", "A=1", "_x=3", "=C:=C:\\" }, &block), "block made");
        const char want[] = "=C:=C:\\\0A=1\0b=2\0_x=3\0";
        EXPECT(block.size() == sizeof want && !memcmp(block.data(), want, sizeof want),
               "sorted by name ignoring case, a NUL after each, one more at the end (%u bytes)",
               (unsigned)block.size());
        EXPECT(!env_block({ "A=1", "a=2" }, &block), "two of one name refused");
        EXPECT(!env_block({ "A=1", "B" }, &block), "an entry without '=' refused");
        EXPECT(!env_block({ std::string("A=1\0x", 5) }, &block), "an entry with a NUL refused");
        EXPECT(env_block({}, &block) && block.size() == 2 && block[0] == 0 && block[1] == 0, "an empty block is two NULs");
        EXPECT(env_block(env, &block) && block.size() > 2 && block[block.size() - 1] == 0 && block[block.size() - 2] == 0,
               "Player 2's block made");
    }

    // Player 2's folder.
    {
        char out[256];
        EXPECT(profile_dir("C:/Users/A/AppData/Roaming/tssm/saves", out, sizeof out) &&
                   !strcmp(out, "C:/Users/A/AppData/Roaming/tssm/local2"),
               "the default save folder: %s", out);
        EXPECT(profile_dir("E:\\run\\host\\save\\", out, sizeof out) && !strcmp(out, "E:/run/host/local2"),
               "a test's folder, backslashes and a trailing one: %s", out);
        EXPECT(profile_dir("E:/save", out, sizeof out) && !strcmp(out, "E:/local2"), "a drive's top: %s", out);
        EXPECT(profile_dir("saves", out, sizeof out) && !strcmp(out, "./local2"), "a relative folder: %s", out);
        EXPECT(!profile_dir("", out, sizeof out) && !profile_dir("E:/a/save", out, 6), "empty or too long refused");
        EXPECT(scene_text_valid("DE01") && scene_text_valid("BB02") && !scene_text_valid("de01") &&
                   !scene_text_valid("soak") && !scene_text_valid("DE0") && !scene_text_valid("DE012") &&
                   !scene_text_valid("DE 1"),
               "boot scenes: four capitals or digits");
    }

    // Hosting on 127.0.0.1 at port 0 (the system picks), as Player 1 does; a
    // join with the one-time password; a wrong one refused; five wrong ones
    // block the address, and hosting again (Bring Player 2 back: a new port
    // and password) lets Player 2 in from that same address.
    {
        static Rig r;
        sha256("local co-op files", 17, r.assets);
        char code1[kCodeLen + 1], code2[kCodeLen + 1];
        EXPECT(new_code(code1) && new_code(code2), "two passwords");
        EXPECT(host_start(r, 1, code1, kMinIters), "host on 127.0.0.1, port 0");
        uint16_t port1 = r.he.addr.port;
        char where[64];
        addr_format(r.he.addr, where, sizeof where);
        EXPECT(port1 >= 1024 && port1 != kDefaultPort, "the system's port read back: %s", where);
        NetAddr lo;
        addr_parse("127.0.0.1", port1, &lo);
        EXPECT(addr_equal(lo, r.he.addr), "the host's address is 127.0.0.1 (%s)", where);

        Endpoint p2;
        EXPECT(p2.open(1), "Player 2's socket on 127.0.0.1");
        static Client c;
        uint8_t reasons[6] = {};
        for (int i = 0; i < 6; i++)
        {
            char wrong[kCodeLen + 1];
            new_code(wrong);
            connect(r, c, p2, nullptr, wrong, "Prober", kBuildId, r.assets);
            reasons[i] = c.state() == ClientState::Failed ? c.fail_reason() : 0;
        }
        EXPECT(reasons[0] == REJ_PASSWORD && reasons[3] == REJ_PASSWORD && reasons[4] == REJ_BLOCKED,
               "wrong passwords refused, the 5th blocks 127.0.0.1 (%u %u %u %u %u)", reasons[0], reasons[1],
               reasons[2], reasons[3], reasons[4]);
        connect(r, c, p2, nullptr, code1, "Player 2", kBuildId, r.assets);
        EXPECT(c.state() == ClientState::Failed && c.fail_reason() == REJ_BLOCKED,
               "then even the right password from 127.0.0.1 is blocked (%u)", c.fail_reason());

        // Bring back: the same Host hosts again, on a fresh port-0 socket.
        udp_close(&r.he.sock);
        EXPECT(host_start(r, 1, code2, kMinIters), "hosting again");
        EXPECT(r.he.addr.port >= 1024 && r.he.addr.port != kDefaultPort, "a new port read back (%u, was %u)",
               (unsigned)r.he.addr.port, (unsigned)port1);
        connect(r, c, p2, nullptr, code1, "Player 2", kBuildId, r.assets);
        EXPECT(c.state() == ClientState::Failed && c.fail_reason() == REJ_PASSWORD,
               "the old password is refused by the new session (%u)", c.fail_reason());
        EXPECT(connect(r, c, p2, nullptr, code2, "Player 2", kBuildId, r.assets) && r.host.session().active,
               "Player 2 joins the new session from 127.0.0.1");
        printf("  port-0 host on %s, then port %u; wrong passwords %u %u %u %u %u; Player 2 back in\n", where,
               (unsigned)r.he.addr.port, reasons[0], reasons[1], reasons[2], reasons[3], reasons[4]);
    }
}

// tssm_nettest --wrong-proofs 127.0.0.1:PORT BUILDHEX FILESHEX N: a client
// with a wrong password, N times, against a game hosting for local co-op
// (tools/coop_test.py's local-bringback). Loopback only.
static int wrong_proofs(const char* address, const char* buildHex, const char* filesHex, int count)
{
    auto unhex = [](const char* h, uint8_t* out, size_t n) {
        if (strlen(h) != 2 * n) return false;
        for (size_t i = 0; i < n; i++)
        {
            unsigned v;
            if (sscanf(h + 2 * i, "%2x", &v) != 1) return false;
            out[i] = (uint8_t)v;
        }
        return true;
    };
    uint8_t build[kBuildIdSize], files[kHashSize];
    NetAddr to;
    if (!addr_parse(address, 0, &to) || !addr_is_v4(to) || to.ip[12] != 127 || !unhex(buildHex, build, sizeof build) ||
        !unhex(filesHex, files, sizeof files) || count < 1 || count > 20)
    {
        printf("--wrong-proofs: 127.x.x.x:PORT, the build id and the game files in hex, a count 1-20\n");
        return 2;
    }
    if (!net_init()) return 2;
    Endpoint e;
    if (!e.open(1)) return 2;
    int refused = 0;
    for (int i = 0; i < count; i++)
    {
        static Client c;
        char wrong[kCodeLen + 1];
        new_code(wrong);
        NetIO io = { &e, ep_send, ep_state, nullptr };
        auto ns = [] { return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now().time_since_epoch()).count(); };
        if (!c.connect(to, wrong, "Prober", build, files, io, ns())) return 2;
        double t0 = wall_ms();
        while (c.state() != ClientState::Failed && c.state() != ClientState::Connected && wall_ms() - t0 < 12000)
        {
            drain(e, [&](const NetAddr& f, const uint8_t* d, size_t n) { c.on_datagram(f, d, n, ns()); }, 5);
            c.update(ns());
        }
        bool no = c.state() == ClientState::Failed && c.fail() == FAIL_REJECTED;
        refused += no;
        printf("wrong proof %d: %s\n", i + 1,
               no ? reject_text(c.fail_reason()) : c.state() == ClientState::Connected ? "LET IN" : "no answer");
    }
    net_shutdown();
    return refused == count ? 0 : 1;
}

// ---------------------------------------------------------------------------
// 6. Fuzz loop

static void mutate(std::vector<uint8_t>& d, Rng& rng, const std::vector<std::vector<uint8_t>>& seeds)
{
    static const uint8_t interesting8[] = { 0, 1, 2, 0x7F, 0x80, 0xFF, 0x10, 0x40, 0x60, 0x1F, 0x20, 0x5F, 41, 42, 43, 33 };
    static const uint16_t interesting16[] = { 0, 1, 0xFFFF, 0x8000, 0x7FFF, 41, 42, 43, 1023, 1024, 1200, 1201, 1167, 4096 };
    static const uint32_t floats[] = { 0x7FC00000, 0x7F800000, 0xFF800000, 0x7F7FFFFF, 0x47C35000, 0x47C35001,
                                       0x80000000, 0xBF800000, 0x44160000, 0x44164000 };
    int rounds = 1 + (int)rng.below(4);
    for (int k = 0; k < rounds; k++)
    {
        size_t n = d.size();
        switch (rng.below(9))
        {
        case 0:
            if (n)
                for (int i = 0, m = 1 + (int)rng.below(8); i < m; i++) d[rng.below((uint32_t)n)] ^= (uint8_t)(1u << rng.below(8));
            break;
        case 1:
            if (n) d[rng.below((uint32_t)n)] = interesting8[rng.below(sizeof interesting8)];
            break;
        case 2:
            if (n) d.resize(rng.below((uint32_t)n + 1));
            break;
        case 3:
        {
            size_t add = rng.below(64);
            while (add-- && d.size() < kMaxDatagram + 40) d.push_back((uint8_t)rng.next());
            break;
        }
        case 4:
            if (n >= 2)
            {
                size_t at = rng.below((uint32_t)n - 1);
                uint16_t v = interesting16[rng.below(sizeof interesting16 / 2)];
                d[at] = (uint8_t)v;
                d[at + 1] = (uint8_t)(v >> 8);
            }
            break;
        case 5:
            if (d.size() < kMaxDatagram + 40)
            {
                size_t at = n ? rng.below((uint32_t)n + 1) : 0;
                d.insert(d.begin() + at, (uint8_t)rng.next());
            }
            break;
        case 6:
        {
            const auto& o = seeds[rng.below((uint32_t)seeds.size())];
            if (!o.empty() && n)
            {
                size_t at = rng.below((uint32_t)n);
                size_t from = rng.below((uint32_t)o.size());
                size_t len = rng.below(32);
                for (size_t i = 0; i < len && at + i < n && from + i < o.size(); i++) d[at + i] = o[from + i];
            }
            break;
        }
        case 7:
            if (rng.below(16) == 0)
            {
                d.resize(rng.below(kMaxDatagram + 40));
                for (auto& x : d) x = (uint8_t)rng.next();
            }
            break;
        case 8:
            if (n >= 4)
            {
                size_t at = rng.below((uint32_t)n - 3);
                uint32_t v = floats[rng.below(sizeof floats / 4)];
                memcpy(&d[at], &v, 4);
            }
            break;
        }
    }
}

static void test_fuzz(uint64_t iters, Rng& rng)
{
    printf("[6] fuzz: %llu mutated inputs\n", (unsigned long long)iters);
    static FuzzRig rig;
    if (!rig.init())
    {
        EXPECT(false, "fuzz rig");
        return;
    }
    auto seeds = fuzz_seeds(rig);
    size_t empty = 0;
    for (const auto& seed : seeds)
        empty += seed.empty() ? 1 : 0;
    EXPECT(empty == 0, "every fuzz seed was encoded (%zu of %zu empty)", empty, seeds.size());
    double t0 = wall_ms();
    std::vector<uint8_t> d;
    for (uint64_t i = 0; i < iters; i++)
    {
        uint8_t target = (uint8_t)rng.below(FT_COUNT);
        d = seeds[rng.below((uint32_t)seeds.size())];
        if (rng.below(32)) mutate(d, rng, seeds); // 1 in 32 unmutated, so the deep paths are reached
        rig.run(target, d.data(), d.size());
    }
    double ms = wall_ms() - t0;
    static const char* names[] = { "handshake parsers",     "payload parser",
                                   "host, raw datagram",    "guest, raw datagram",
                                   "host, sealed hostile",  "guest, sealed hostile",
                                   "address parser",        "local pipe lines",
                                   "local environment",     "join codes",
                                   "home network messages", "home network host",
                                   "home network joiner",   "level block checker",
                                   "state table rule",      "press rule",
                                   "save part checks",      "guest's mailboxes" };
    for (int t = 0; t < FT_COUNT; t++)
        printf("  %-24s tried %8llu  accepted %8llu\n", names[t], (unsigned long long)rig.tried[t],
               (unsigned long long)rig.accepted[t]);
    printf("  %.1f s; the session was set up again %llu times after hostile input ended it\n", ms / 1000,
           (unsigned long long)rig.rehandshakes);
    printf("  snapshots: %llu parsed, %llu delivered to a guest; %llu acknowledgements delivered to a host\n",
           (unsigned long long)rig.snapshots_parsed, (unsigned long long)rig.snapshots_delivered,
           (unsigned long long)rig.acks_delivered);
    EXPECT(rig.snapshots_parsed > 0 && rig.snapshots_delivered > 0 && rig.acks_delivered > 0,
           "the fuzzer reached the snapshot and acknowledgement paths");
    printf("  M3: %llu payloads with events, acknowledgements or pickups reached a session; %llu events "
           "delivered\n",
           (unsigned long long)rig.events_seen, (unsigned long long)rig.events_delivered);
    printf("  M4: %llu looks taken by the receiver's inbox (%u past the rate)\n", (unsigned long long)rig.looks_taken,
           (unsigned)rig.looks.over);
    EXPECT(rig.events_seen > 0 && rig.events_delivered > 0, "the fuzzer reached the event and pickup paths");
    printf("  the home network: %llu answers to questions, %llu rows listed over the inputs\n",
           (unsigned long long)rig.disc_answered, (unsigned long long)rig.disc_listed);
    printf("  protocol 7: %llu COUNTERS merged with an older one of the same table\n",
           (unsigned long long)rig.cnt_merged);
    EXPECT(rig.cnt_merged > 0, "the fuzzer reached the COUNTERS merge");
    printf("  protocol 9: %llu level blocks parsed, %llu delivered to a guest; %llu passed the block checker\n",
           (unsigned long long)rig.blocks_parsed, (unsigned long long)rig.blocks_delivered,
           (unsigned long long)rig.accepted[FT_BLOCK_CHECK]);
    EXPECT(rig.blocks_parsed > 0 && rig.blocks_delivered > 0 && rig.accepted[FT_BLOCK_CHECK] > 0 &&
               rig.tried[FT_BLOCK_CHECK] > rig.accepted[FT_BLOCK_CHECK],
           "the fuzzer reached the level block's paths, accepting and refusing");
    printf("  protocol 9: %llu state table parts parsed, %llu delivered to a guest; %llu with a field due\n",
           (unsigned long long)rig.states_parsed, (unsigned long long)rig.states_delivered,
           (unsigned long long)rig.accepted[FT_STATE_DUE]);
    EXPECT(rig.states_parsed > 0 && rig.states_delivered > 0 && rig.accepted[FT_STATE_DUE] > 0 &&
               rig.tried[FT_STATE_DUE] > 0,
           "the fuzzer reached the state table's paths");
    printf("  protocol 9: %llu presses reached a host (%llu delivered), %llu answers a guest (%llu delivered); %llu "
           "passed the press rule\n",
           (unsigned long long)rig.presses_seen, (unsigned long long)rig.presses_delivered,
           (unsigned long long)rig.press_acks_seen, (unsigned long long)rig.press_acks_delivered,
           (unsigned long long)rig.accepted[FT_PRESS]);
    EXPECT(rig.presses_seen > 0 && rig.press_acks_seen > 0 && rig.accepted[FT_PRESS] > 0 &&
               rig.tried[FT_PRESS] > rig.accepted[FT_PRESS],
           "the fuzzer reached the press paths, taking and refusing");
    printf("  protocol 9: %llu save parts parsed, %llu delivered to a guest; %llu join requests reached a host, "
           "%llu acknowledgements; %llu parts passed the checks\n",
           (unsigned long long)rig.parts_parsed, (unsigned long long)rig.parts_delivered,
           (unsigned long long)rig.join_reqs_seen, (unsigned long long)rig.join_acks_seen,
           (unsigned long long)rig.accepted[FT_PART_CHECK]);
    EXPECT(rig.parts_parsed > 0 && rig.parts_delivered > 0 && rig.join_reqs_seen > 0 && rig.join_acks_seen > 0 &&
               rig.accepted[FT_PART_CHECK] > 0 && rig.tried[FT_PART_CHECK] > rig.accepted[FT_PART_CHECK],
           "the fuzzer reached Join level's paths, accepting and refusing");
    printf("  protocol 9: %llu blocks, save parts and state parts taken from the guest's mailboxes after the "
           "network; %llu mailbox sequences took something\n",
           (unsigned long long)rig.inbox_taken, (unsigned long long)rig.accepted[FT_INBOX]);
    EXPECT(rig.inbox_taken > 0 && rig.accepted[FT_INBOX] > 0 && rig.tried[FT_INBOX] > rig.accepted[FT_INBOX],
           "the fuzzer reached the guest's mailboxes, taking and not");
    printf("  protocol 14: %llu GHOST messages parsed, %llu reached a session, %llu taken in order by a link\n",
           (unsigned long long)rig.ghosts_parsed, (unsigned long long)rig.ghosts_delivered,
           (unsigned long long)rig.ghosts_taken);
    EXPECT(rig.ghosts_parsed > 0 && rig.ghosts_delivered > 0 && rig.ghosts_taken > 0,
           "the fuzzer reached the GHOST paths");
    EXPECT(rig.accepted[FT_PARSE_PAYLOAD] > 0 && rig.accepted[FT_PARSE_PRE] > 0 &&
               rig.accepted[FT_HOST_SEALED] > 0 && rig.accepted[FT_CLIENT_SEALED] > 0 &&
               rig.accepted[FT_ADDR] > 0 && rig.accepted[FT_LOCAL_LINE] > 0 &&
               rig.accepted[FT_LOCAL_ENV] > 0 && rig.accepted[FT_CODE] > 0 &&
               rig.accepted[FT_DISC_PARSE] > 0 && rig.accepted[FT_DISC_RESPONDER] > 0 &&
               rig.accepted[FT_DISC_FINDER] > 0,
           "the fuzzer reached the accepting paths");
}

int main(int argc, char** argv)
{
    if (argc == 6 && !strcmp(argv[1], "--wrong-proofs"))
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        return wrong_proofs(argv[2], argv[3], argv[4], atoi(argv[5]));
    }
    uint64_t fuzz = 200000, seed = 0x5EED;
    const char* seeds_dir = nullptr;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (!strcmp(argv[i], "--fuzz")) fuzz = strtoull(argv[i + 1], nullptr, 10);
        else if (!strcmp(argv[i], "--seed")) seed = strtoull(argv[i + 1], nullptr, 0);
        else if (!strcmp(argv[i], "--seeds")) seeds_dir = argv[i + 1];
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (seeds_dir)
    {
        // The valid seed messages as a libFuzzer corpus, one file per (target,
        // seed): the target byte first, as tssm_netfuzz expects.
        static FuzzRig rig;
        if (!rig.init()) return 2;
        auto seeds = fuzz_seeds(rig);
        int k = 0;
        for (int t = 0; t < FT_COUNT; t++)
            for (auto& sd : seeds)
            {
                char path[512];
                snprintf(path, sizeof path, "%s/seed_%02d_%03d", seeds_dir, t, k++);
                FILE* f = fopen(path, "wb");
                if (!f) return 2;
                uint8_t tb = (uint8_t)t;
                fwrite(&tb, 1, 1, f);
                fwrite(sd.data(), 1, sd.size(), f);
                fclose(f);
            }
        printf("wrote %d seeds\n", k);
        return 0;
    }
    if (!net_init())
    {
        printf("tssm_nettest: the socket library did not start\n");
        return 2;
    }
    Rng rng{ seed };
    double t0 = wall_ms();
    test_crypto();
    test_wire();
    test_snapshot();
    test_events();
    test_m4_events();
    test_identity();
    test_level_block();
    test_level_state();
    test_press();
    test_thing_hit();
    test_talk_movie();
    test_talk_answers();
    test_bowls();
    test_hit_answer();
    test_join();
    test_inboxes();
    test_discovery();
    test_reliable(rng);
    test_ghost(rng);
    test_session(rng);
    test_hostile(rng);
    test_m5();
    test_fuzz(fuzz, rng);
    test_local();
    net_shutdown();
    printf("tssm_nettest: %d of %d checks passed (%.1f s)\n", sChecks - sFailures, sChecks, (wall_ms() - t0) / 1000);
    return sFailures ? 1 : 0;
}
