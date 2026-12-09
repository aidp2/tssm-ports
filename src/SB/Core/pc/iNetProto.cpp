// PC-only, co-op: the wire protocol (iNetProto.h, docs/MULTIPLAYER.md 4.4).
#include "iNetProto.h"

#include "iNetCrypto.h"
#include "iNetWire.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace iNet {

const uint8_t kMagic[4] = { 'T', 'S', 'C', 'P' };

const char* reject_text(uint8_t r)
{
    switch (r)
    {
    case REJ_VERSION:
    case REJ_BUILD:
        return "the host's game is a different version of the port. Both players need the same release: the "
               "\"co-op version\" at the bottom of both Co-op tabs must be the same";
    case REJ_ASSETS:
        return "your game files differ from the host's. Both players need the same release and region of the "
               "game, and the same mods turned on (or none)";
    case REJ_FULL: return "the host's game already has a player (co-op is for two)";
    case REJ_PASSWORD:
        return "wrong join code or password. Check it with the host: their Co-op tab shows the join code "
               "(it changes when they make a new one)";
    case REJ_BLOCKED:
        return "this address was blocked by the host (too many wrong passwords, or the host removed you). Wait a "
               "minute and try again, or ask the host";
    case REJ_BUSY: return "the host is refusing joins for a minute (too many wrong passwords). Try again in a minute";
    default: return "refused";
    }
}

void build_id(const char* coop_id, bool test_salt, uint8_t out[kBuildIdSize])
{
    char text[160];
    snprintf(text, sizeof(text), "tssm-coop build/2 %s proto %u%s", coop_id,
             (unsigned)kProtoVersion, test_salt ? " test-salt" : "");
    uint8_t full[32];
    sha256(text, strlen(text), full);
    memcpy(out, full, kBuildIdSize);
}

void version_code(const uint8_t id[kBuildIdSize], char out[9])
{
    static const char kHex[] = "0123456789abcdef";
    for (int i = 0; i < 4; i++)
    {
        out[2 * i] = kHex[id[i] >> 4];
        out[2 * i + 1] = kHex[id[i] & 15];
    }
    out[8] = '\0';
}

bool normalize_code(const char* in, char* out, size_t out_size)
{
    if (out_size == 0)
        return false;
    size_t n = 0;
    for (const char* c = in; *c != '\0'; c++)
    {
        char ch = *c;
        if (ch == ' ' || ch == '-' || ch == '\t')
            continue;
        if (ch >= 'a' && ch <= 'z')
            ch = (char)(ch - 'a' + 'A');
        if (ch == 'O')
            ch = '0';
        else if (ch == 'I' || ch == 'L')
            ch = '1';
        if (n + 1 >= out_size)
        {
            memset(out, 0, out_size); // no part of a password left behind
            return false;
        }
        out[n++] = ch;
    }
    out[n] = '\0';
    return n >= 1 && n <= kMaxPassword;
}

bool name_valid(const char* s, size_t n)
{
    if (n < 1 || n > kMaxName) return false;
    if (s[0] == ' ' || s[n - 1] == ' ') return false;
    for (size_t i = 0; i < n; i++)
    {
        char c = s[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == ' ' || c == '_' || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Handshake

static void put_pre(Writer& w, uint8_t type, uint16_t version = kProtoVersion)
{
    w.bytes(kMagic, 4);
    w.u16(version);
    w.u8(type);
}

// Reads the header and requires this version and this type.
static bool get_pre(Reader& r, uint8_t type)
{
    const uint8_t* m = r.take(4);
    if (!m || memcmp(m, kMagic, 4) != 0) return false;
    if (r.u16() != kProtoVersion) return false;
    if (r.u8() != type) return false;
    return r.ok;
}

bool peek_pre(const uint8_t* d, size_t n, uint16_t* version, uint8_t* type)
{
    if (n < kPreHeader || memcmp(d, kMagic, 4) != 0) return false;
    *version = (uint16_t)(d[4] | d[5] << 8);
    *type = d[6];
    return true;
}

bool peek_hello_nonce(const uint8_t* d, size_t n, uint8_t nonce[kNonceSize])
{
    if (n != kHelloSize || memcmp(d, kMagic, 4) != 0 || d[6] != PKT_HELLO) return false;
    memcpy(nonce, d + kPreHeader, kNonceSize);
    return true;
}

static void put_name(Writer& w, uint8_t len, const char* name)
{
    w.u8(len);
    w.bytes(name, len);
}

static bool get_name(Reader& r, uint8_t* len, char* name)
{
    uint8_t n = r.u8();
    if (!r.ok || n < 1 || n > kMaxName) return false;
    r.bytes(name, n);
    name[n] = 0;
    if (!r.ok || !name_valid(name, n)) return false;
    *len = n;
    return true;
}

size_t encode_hello(uint8_t* out, size_t cap, const Hello& m)
{
    Writer w(out, cap);
    put_pre(w, PKT_HELLO, m.version);
    w.bytes(m.client_nonce, kNonceSize);
    w.bytes(m.build_id, kBuildIdSize);
    w.bytes(m.asset_hash, kHashSize);
    if (w.ok && w.len < kHelloSize) w.zeros(kHelloSize - w.len);
    return w.ok ? w.len : 0;
}

bool parse_hello(const uint8_t* d, size_t n, Hello* m)
{
    if (n != kHelloSize) return false; // anti-amplification: only full-size HELLOs get an answer
    Reader r(d, n);
    if (!get_pre(r, PKT_HELLO)) return false;
    m->version = kProtoVersion;
    r.bytes(m->client_nonce, kNonceSize);
    r.bytes(m->build_id, kBuildIdSize);
    r.bytes(m->asset_hash, kHashSize);
    r.zeros(r.left());
    return r.done();
}

size_t encode_challenge(uint8_t* out, size_t cap, const Challenge& m)
{
    Writer w(out, cap);
    put_pre(w, PKT_CHALLENGE);
    w.bytes(m.client_nonce, kNonceSize);
    w.bytes(m.cookie, kCookieSize);
    w.u32(m.cookie_time);
    w.bytes(m.salt, kSaltSize);
    w.u32(m.iters);
    w.bytes(m.host_nonce, kNonceSize);
    return w.ok ? w.len : 0;
}

bool parse_challenge(const uint8_t* d, size_t n, Challenge* m)
{
    Reader r(d, n);
    if (!get_pre(r, PKT_CHALLENGE)) return false;
    r.bytes(m->client_nonce, kNonceSize);
    r.bytes(m->cookie, kCookieSize);
    m->cookie_time = r.u32();
    r.bytes(m->salt, kSaltSize);
    m->iters = r.u32();
    // A hostile "host" must not be able to make the client spin for minutes.
    if (m->iters < kMinIters || m->iters > kMaxIters) r.fail();
    r.bytes(m->host_nonce, kNonceSize);
    return r.done();
}

size_t encode_auth(uint8_t* out, size_t cap, const Auth& m)
{
    Writer w(out, cap);
    put_pre(w, PKT_AUTH);
    w.bytes(m.client_nonce, kNonceSize);
    w.bytes(m.host_nonce, kNonceSize);
    w.bytes(m.cookie, kCookieSize);
    w.u32(m.cookie_time);
    w.bytes(m.build_id, kBuildIdSize);
    w.bytes(m.asset_hash, kHashSize);
    put_name(w, m.name_len, m.name);
    w.bytes(m.proof, kProofSize);
    return w.ok ? w.len : 0;
}

bool parse_auth(const uint8_t* d, size_t n, Auth* m)
{
    Reader r(d, n);
    memset(m, 0, sizeof *m);
    if (!get_pre(r, PKT_AUTH)) return false;
    r.bytes(m->client_nonce, kNonceSize);
    r.bytes(m->host_nonce, kNonceSize);
    r.bytes(m->cookie, kCookieSize);
    m->cookie_time = r.u32();
    r.bytes(m->build_id, kBuildIdSize);
    r.bytes(m->asset_hash, kHashSize);
    if (!get_name(r, &m->name_len, m->name)) return false;
    r.bytes(m->proof, kProofSize);
    return r.done();
}

size_t encode_welcome(uint8_t* out, size_t cap, const Welcome& m)
{
    Writer w(out, cap);
    put_pre(w, PKT_WELCOME);
    w.u32(m.session_id);
    w.u8(m.slot);
    put_name(w, m.name_len, m.name);
    w.bytes(m.proof, kProofSize);
    return w.ok ? w.len : 0;
}

bool parse_welcome(const uint8_t* d, size_t n, Welcome* m)
{
    Reader r(d, n);
    memset(m, 0, sizeof *m);
    if (!get_pre(r, PKT_WELCOME)) return false;
    m->session_id = r.u32();
    if (m->session_id == 0) r.fail();
    m->slot = r.u8();
    if (m->slot < 1 || m->slot >= kMaxPlayers) r.fail(); // slot 0 is the host
    if (!get_name(r, &m->name_len, m->name)) return false;
    r.bytes(m->proof, kProofSize);
    return r.done();
}

size_t encode_reject(uint8_t* out, size_t cap, const Reject& m)
{
    Writer w(out, cap);
    put_pre(w, PKT_REJECT, m.version);
    w.bytes(m.client_nonce, kNonceSize);
    w.u8(m.reason);
    return w.ok ? w.len : 0;
}

bool parse_reject(const uint8_t* d, size_t n, Reject* m)
{
    // Accepted from any version, so a client can say "update the game".
    Reader r(d, n);
    const uint8_t* mg = r.take(4);
    if (!mg || memcmp(mg, kMagic, 4) != 0) return false;
    m->version = r.u16();
    if (r.u8() != PKT_REJECT) return false;
    r.bytes(m->client_nonce, kNonceSize);
    m->reason = r.u8();
    if (m->reason < 1 || m->reason >= REJ_END) r.fail();
    return r.done();
}

// ---------------------------------------------------------------------------
// Payload

// Everything but the snapshot's entries, which are only ever read up to its
// count (3.5 KB that a payload without a SNAPSHOT never touches).
void payload_clear(Payload* p)
{
    memset(p, 0, offsetof(Payload, snap) + offsetof(Snapshot, e));
    memset((uint8_t*)p + offsetof(Payload, snap_ack), 0, sizeof(Payload) - offsetof(Payload, snap_ack));
}

bool scene_valid(uint32_t t)
{
    for (int i = 0; i < 4; i++)
    {
        uint8_t c = (uint8_t)(t >> (8 * i));
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

// Protocol 19: PLAYER_STATE's rot is all zero (none) or a quaternion whose
// parts are never -32768 (so +-32767 is the only full scale, as SE_ROT's).
static bool pstate_rot_valid(const int16_t r[4])
{
    for (int i = 0; i < 4; i++)
        if (r[i] == -32768) return false;
    return true;
}

static bool pstate_fields_valid(const PlayerState& s)
{
    if (s.slot >= kMaxPlayers || s.character >= CHAR_END) return false;
    if (s.flags & ~PS_FLAG_MASK) return false;
    // Protocol 9: at the title, in no level (scene 0) and nothing else; in a
    // level, its scene.
    if (s.flags & PS_TITLE)
    {
        if (s.flags != PS_TITLE || s.scene != 0) return false;
    }
    else if (!scene_valid(s.scene))
        return false;
    if (s.model >= kModelEnd && s.model != kModelUnknown) return false;
    for (int i = 0; i < 3; i++)
        if (!(s.pos[i] >= -kWorldLimit && s.pos[i] <= kWorldLimit)) return false; // NaN fails too
    if (!(s.anim_time >= 0.0f && s.anim_time <= kAnimTimeLimit)) return false;
    if (!pstate_rot_valid(s.rot)) return false;
    return s.health <= kPlayerHealthMax;
}

static void put_pstate(Writer& w, const PlayerState& s)
{
    w.u8(s.slot);
    w.u32(s.frame);
    w.u32(s.scene);
    w.u8(s.character);
    w.u8(s.flags);
    for (int i = 0; i < 3; i++) w.f32(s.pos[i]);
    w.u16(s.yaw);
    for (int i = 0; i < 3; i++) w.i16(s.vel[i]);
    w.u32(s.anim);
    w.f32(s.anim_time);
    w.u8(s.health);
    w.u16(s.parts);
    w.u8(s.model);
    for (int i = 0; i < 4; i++) w.i16(s.rot[i]);
    w.u8(s.lean[0]);
    w.u8(s.lean[1]);
}

static void get_pstate(Reader& r, PlayerState* s)
{
    memset(s, 0, sizeof *s);
    s->slot = r.u8_below(kMaxPlayers);
    s->frame = r.u32();
    s->scene = r.u32();
    s->character = r.u8_below(CHAR_END);
    s->flags = r.u8();
    if (s->flags & ~PS_FLAG_MASK) r.fail();
    // Protocol 9: at the title, in no level (scene 0) and nothing else.
    if ((s->flags & PS_TITLE) ? (s->flags != PS_TITLE || s->scene != 0) : !scene_valid(s->scene)) r.fail();
    for (int i = 0; i < 3; i++) s->pos[i] = r.f32(kWorldLimit);
    s->yaw = r.u16();
    for (int i = 0; i < 3; i++) s->vel[i] = r.i16();
    s->anim = r.u32();
    s->anim_time = r.f32(kAnimTimeLimit);
    if (s->anim_time < 0.0f) r.fail();
    s->health = r.u8();
    if (s->health > kPlayerHealthMax) r.fail();
    s->parts = r.u16();
    s->model = r.u8();
    if (s->model >= kModelEnd && s->model != kModelUnknown) r.fail();
    for (int i = 0; i < 4; i++) s->rot[i] = r.i16();
    if (!pstate_rot_valid(s->rot)) r.fail();
    s->lean[0] = r.u8();
    s->lean[1] = r.u8();
}

size_t encode_player_state(const PlayerState& s, uint8_t* out, size_t cap)
{
    if (!pstate_fields_valid(s)) return 0;
    Writer w(out, cap);
    put_pstate(w, s);
    return w.ok ? w.len : 0;
}

bool parse_player_state(const uint8_t* d, size_t n, PlayerState* s)
{
    if (n != kPlayerStateSize) return false;
    Reader r(d, n);
    get_pstate(r, s);
    return r.done();
}

// --- SNAPSHOT ----------------------------------------------------------------------

size_t snap_entry_size(uint8_t mask)
{
    size_t n = 3;
    if (mask & SE_POS) n += 12;
    if (mask & SE_ROT) n += 8;
    if (mask & SE_ANIM) n += 8;
    if (mask & SE_FLAGS) n += 1;
    if (mask & SE_ALPHA) n += 1;
    return n;
}

size_t snapshot_size(const Snapshot& s)
{
    size_t n = kSnapHeaderSize;
    for (unsigned i = 0; i < s.count && i < kMaxSnapEntries; i++) n += snap_entry_size(s.e[i].mask);
    return n;
}

static bool rot_valid(const int16_t r[4])
{
    bool any = false;
    for (int i = 0; i < 4; i++)
    {
        if (r[i] == -32768) return false; // so +-32767 is the only full scale (canonical)
        if (r[i] != 0) any = true;
    }
    return any;
}

// The base: none, or a snapshot 1..kSnapBaseWindow before this one.
static bool snap_base_valid(uint32_t seq, uint32_t base)
{
    if (base == 0) return true;
    uint32_t back = seq - base;
    return back >= 1 && back <= kSnapBaseWindow;
}

static bool snap_entry_valid(const SnapEntry& e, uint16_t things)
{
    if (e.id >= things || e.mask == 0 || (e.mask & ~SE_MASK)) return false;
    if (e.mask & SE_POS)
        for (int i = 0; i < 3; i++)
            if (!(e.pos[i] >= -kWorldLimit && e.pos[i] <= kWorldLimit)) return false;
    if ((e.mask & SE_ROT) && !rot_valid(e.rot)) return false;
    if ((e.mask & SE_ANIM) && !(e.anim_time >= 0.0f && e.anim_time <= kAnimTimeLimit)) return false;
    if ((e.mask & SE_FLAGS) && (e.flags & ~WF_MASK)) return false;
    return true;
}

static bool snapshot_valid(const Snapshot& s)
{
    if (!scene_valid(s.scene) || s.things < 1 || s.things > kMaxNetIds || s.seq == 0) return false;
    if (!snap_base_valid(s.seq, s.base) || (s.flags & ~SNAP_FLAG_MASK) || s.count > kMaxSnapEntries) return false;
    for (unsigned i = 0; i < s.count; i++)
    {
        if (!snap_entry_valid(s.e[i], s.things)) return false;
        if (i > 0 && s.e[i].id <= s.e[i - 1].id) return false; // ascending, no repeats
    }
    return true;
}

static void put_snapshot(Writer& w, const Snapshot& s)
{
    w.u32(s.scene);
    w.u32(s.table);
    w.u16(s.things);
    w.u32(s.seq);
    w.u32(s.base);
    w.u32(s.host_ms);
    w.u8(s.flags);
    w.u8(s.count);
    for (unsigned i = 0; i < s.count; i++)
    {
        const SnapEntry& e = s.e[i];
        w.u16(e.id);
        w.u8(e.mask);
        if (e.mask & SE_POS)
            for (int k = 0; k < 3; k++) w.f32(e.pos[k]);
        if (e.mask & SE_ROT)
            for (int k = 0; k < 4; k++) w.i16(e.rot[k]);
        if (e.mask & SE_ANIM)
        {
            w.u32(e.anim);
            w.f32(e.anim_time);
        }
        if (e.mask & SE_FLAGS) w.u8(e.flags);
        if (e.mask & SE_ALPHA) w.u8(e.alpha);
    }
}

// Reads a whole SNAPSHOT body; every rule is checked as it is read, the count
// against kMaxSnapEntries before the loop and each entry against the bytes left.
static void get_snapshot(Reader& r, Snapshot* s)
{
    s->scene = r.u32();
    if (!scene_valid(s->scene)) r.fail();
    s->table = r.u32();
    s->things = r.u16();
    if (s->things < 1 || s->things > kMaxNetIds) r.fail();
    s->seq = r.u32();
    if (s->seq == 0) r.fail();
    s->base = r.u32();
    if (!snap_base_valid(s->seq, s->base)) r.fail();
    s->host_ms = r.u32();
    s->flags = r.u8();
    if (s->flags & ~SNAP_FLAG_MASK) r.fail();
    s->count = r.u8();
    if (s->count > kMaxSnapEntries) r.fail();
    if (!r.ok)
    {
        s->count = 0;
        return;
    }
    for (unsigned i = 0; i < s->count && r.ok; i++)
    {
        SnapEntry& e = s->e[i];
        memset(&e, 0, sizeof e);
        e.id = r.u16();
        if (e.id >= s->things || (i > 0 && e.id <= s->e[i - 1].id)) r.fail();
        e.mask = r.u8();
        if (e.mask == 0 || (e.mask & ~SE_MASK)) r.fail();
        if (r.left() < snap_entry_size(e.mask) - 3) r.fail();
        if (!r.ok) break;
        if (e.mask & SE_POS)
            for (int k = 0; k < 3; k++) e.pos[k] = r.f32(kWorldLimit);
        if (e.mask & SE_ROT)
        {
            for (int k = 0; k < 4; k++) e.rot[k] = r.i16();
            if (!rot_valid(e.rot)) r.fail();
        }
        if (e.mask & SE_ANIM)
        {
            e.anim = r.u32();
            e.anim_time = r.f32(kAnimTimeLimit);
            if (e.anim_time < 0.0f) r.fail();
        }
        if (e.mask & SE_FLAGS)
        {
            e.flags = r.u8();
            if (e.flags & ~WF_MASK) r.fail();
        }
        if (e.mask & SE_ALPHA) e.alpha = r.u8();
    }
    if (!r.ok) s->count = 0;
}

size_t encode_snapshot(const Snapshot& s, uint8_t* out, size_t cap)
{
    if (!snapshot_valid(s)) return 0;
    Writer w(out, cap);
    put_snapshot(w, s);
    return w.ok ? w.len : 0;
}

bool parse_snapshot(const uint8_t* d, size_t n, Snapshot* s)
{
    memset(s, 0, offsetof(Snapshot, e));
    Reader r(d, n);
    get_snapshot(r, s);
    return r.done();
}

// --- EVENT, REL_ACK, PICKUPS (M3) ---------------------------------------------------

size_t event_size(uint8_t type)
{
    switch (type)
    {
    case EV_HIT: return 1 + 4 + 4 + 2 + 1 + 1 + 6 + 12;
    case EV_DAMAGE: return 1 + 4 + 2 + 1 + 1 + 1 + 12;
    case EV_PICKUP:
        return 1 + 4 + 4 + 2 + 1;
    case EV_GRANT: return 1 + 4 + 4 + 2 + 1;
    case EV_LEVEL:
    case EV_READY:
    case EV_GO: return 1 + 4;
    case EV_SHOW: return 1 + 4 + 4 + 2 + 1 + 1;
    case EV_LOOK: return 1 + 4 + 1 + 1 + 1;
    case EV_UPGRADE:
        return 1 + 4 + 1 + 1;
    case EV_UPGRADE_ACK:
        return 1 + 4 + 1 + 1 + 1;
    case EV_LEVEL_STATE_REQ: return 1 + 4 + 2;
    case EV_LEVEL_STATE_ACK: return 1 + 4 + 2 + 1;
    case EV_PRESS: return 1 + 4 + 4 + 2 + 4 + 12;
    case EV_PRESS_ACK: return 1 + 4 + 4 + 2 + 1;
    case EV_THING_HIT: return 1 + 4 + 4 + 2 + 1 + 1 + 12;
    case EV_JOIN_REQ: return 1 + 4 + 2;
    case EV_JOIN_ACK: return 1 + 4 + 2 + 1;
    case EV_EXTRAS: return 1 + 4 + 1 + 1 + sizeof(GameEvent::cheats) + 4;
    case EV_TALK: return 1 + 4 + 4 + 2 + 1 + 1 + 4;
    case EV_MOVIE: return 1 + 4 + 2 + 1;
    case EV_HIT_ANSWER: return 1 + 4 + 4 + 2 + 1;
    default: return 0;
    }
}

size_t event_msg_size(const GameEvent* ev, unsigned count)
{
    size_t n = 3 + kEventHeaderSize;
    for (unsigned i = 0; i < count; i++) n += event_size(ev[i].type);
    return n;
}

size_t pickups_msg_size(uint16_t count)
{
    return 3 + kPickupsHeaderSize + 2 * ((count + 7u) / 8u);
}

static bool dir_valid(const int16_t d[3])
{
    for (int i = 0; i < 3; i++)
        if (d[i] == -32768) return false; // +-32767 is the only full scale (canonical)
    return true;
}

static bool in_limit(const float v[3], float limit)
{
    for (int i = 0; i < 3; i++)
        if (!(v[i] >= -limit && v[i] <= limit)) return false;
    return true;
}

// Who may send which: the guest claims hits, pickups and moves, the host
// answers with damage, grants and its answers to those (M3, protocol 7); the
// host leads level changes and cutscenes, the guest says when it has loaded,
// and either tells the other how it looks (M4); the guest asks for a level's
// block and says it came, claims its button presses, which the host answers,
// and asks for the host's save parts to join it from its title and says they
// came (protocol 9); the host says which Xbox extras its game runs with
// (protocol 10); the host answers the guest's hits on crates (protocol 19).
// The host tells its talks, and the guest asks it to lead a task's reminder
// talk of its own (EV_TALK: TALK_ASK only from the guest, protocol 21).
static bool event_from_ok(uint8_t type, Role from)
{
    switch (type)
    {
    case EV_HIT:
    case EV_PICKUP:
    case EV_UPGRADE:
    case EV_LEVEL_STATE_REQ:
    case EV_LEVEL_STATE_ACK:
    case EV_PRESS:
    case EV_THING_HIT:
    case EV_JOIN_REQ:
    case EV_JOIN_ACK:
    case EV_READY: return from == Role::Client;
    case EV_DAMAGE:
    case EV_GRANT:
    case EV_UPGRADE_ACK:
    case EV_PRESS_ACK:
    case EV_LEVEL:
    case EV_GO:
    case EV_EXTRAS:
    case EV_MOVIE:
    case EV_HIT_ANSWER:
    case EV_SHOW: return from == Role::Host;
    case EV_LOOK:
    case EV_TALK: return true; // EV_TALK: the guest's TALK_ASK, the host's others (event_valid)
    default: return false;
    }
}

bool event_valid(const GameEvent& e, Role from)
{
    if (!event_from_ok(e.type, from)) return false;
    if (!scene_valid(e.scene) && !((e.type == EV_LOOK || e.type == EV_EXTRAS) && e.scene == 0)) return false;
    switch (e.type)
    {
    case EV_HIT:
        return e.id < kMaxNetIds && e.kind >= ATK_SIDE && e.kind < ATK_END && e.level >= kPowerupMin &&
               e.level <= kPowerupMax && dir_valid(e.dir) && in_limit(e.pos, kWorldLimit);
    case EV_DAMAGE:
        if (!(e.id < kMaxNetIds || e.id == kNoThing) || e.kind >= DK_END || e.level < 1 || e.level > kPlayerHealthMax)
            return false;
        if (e.kind == DK_FROM) return e.sub < kDamageSubEnd && in_limit(e.pos, kWorldLimit);
        if (e.sub != 0) return false;
        if (e.kind == DK_PUSH) return in_limit(e.pos, kPushLimit);
        return e.pos[0] == 0.0f && e.pos[1] == 0.0f && e.pos[2] == 0.0f && in_limit(e.pos, 0.0f);
    case EV_PICKUP:
        return e.id < kMaxPickups && e.kind < PW_END;
    case EV_GRANT: return e.id < kMaxPickups && e.kind >= GR_YOURS && e.kind < GR_END;
    case EV_UPGRADE:
    case EV_UPGRADE_ACK:
        if (e.kind < UPG_TAUGHT || e.kind >= UPG_END ||
            e.sub >= (e.kind == UPG_TAUGHT ? kMoves : kPowerUps))
            return false;
        return e.type == EV_UPGRADE ? true : (e.level >= GR_YOURS && e.level < GR_END);
    case EV_LEVEL:
    case EV_READY:
    case EV_GO: return true;
    case EV_SHOW:
        if (e.id >= kMaxShows || e.kind < SHOW_CUTSCENE_START || e.kind >= SHOW_END) return false;
        return e.kind == SHOW_CUTSCENE_START ? (e.level & ~SHOWF_MASK) == 0 : e.level == 0;
    case EV_LOOK: return e.kind < CHAR_END && e.level < kCostumeChoices && e.sub < kCostumeChoices;
    case EV_TALK:
        if (e.id >= kMaxTalks || e.kind < TALK_START || e.kind >= TALK_END) return false;
        // Protocol 21: the guest sends only TALK_ASK, the host never.
        if ((e.kind == TALK_ASK) != (from == Role::Client)) return false;
        if (e.kind == TALK_ASK) return e.bits != 0 && e.level == 0; // `bits`: its text's asset ID
        if (e.kind == TALK_START) return e.level == 0; // `bits`: the text's asset ID (protocol 20)
        if (e.kind == TALK_STEP) return e.bits >= 1 && e.bits <= kMaxTalkSteps && (e.level & ~TALKF_MASK) == 0;
        return e.bits <= kMaxTalkSteps && e.level == 0;
    case EV_MOVIE: return e.id != 0 && e.id < kMaxMovies && e.kind >= MOVIE_START && e.kind < MOVIE_END;
    case EV_HIT_ANSWER: return e.id < kMaxNetIds && e.kind >= HA_BROKEN && e.kind < HA_END;
    case EV_LEVEL_STATE_REQ: return e.id != 0;
    case EV_LEVEL_STATE_ACK: return e.id != 0 && e.kind >= LBA_TAKEN && e.kind < LBA_END;
    case EV_PRESS:
        return e.id < kMaxStateThings && e.bits != 0 && (e.bits & ~(uint32_t)kPressBits) == 0 &&
               in_limit(e.pos, kWorldLimit);
    case EV_PRESS_ACK: return e.id < kMaxStateThings && e.kind >= PRA_DONE && e.kind < PRA_END;
    case EV_THING_HIT:
        return e.kind >= HE_HIT && e.kind < HE_END && e.level < THT_END &&
               e.id < (e.level == THT_WORLD ? (uint16_t)kMaxNetIds : (uint16_t)kMaxStateThings) &&
               in_limit(e.pos, kWorldLimit);
    case EV_JOIN_REQ: return e.id != 0;
    case EV_JOIN_ACK: return e.id != 0 && e.kind >= LBA_TAKEN && e.kind < LBA_END;
    case EV_EXTRAS:
    {
        Reader cheats(e.cheats, sizeof(e.cheats));
        const uint32_t version = cheats.u32();
        const uint32_t switches = cheats.u32();
        cheats.u32(); // original game's cheat flags
        cheats.u32(); // Extras rows 0..31
        cheats.u32(); // Extras rows 32..63
        const uint32_t multiplier = cheats.u32();
        const uint32_t challenges = cheats.u32(); // Enhancements > Challenges (protocol 13)
        const uint32_t ported = cheats.u32();     // the 0.9.9 port cheats' switches
        const uint32_t values = cheats.u32();     // and their values
        return (e.kind & ~XB_MASK) == 0 && (e.level & ~XB_MASK) == 0 && version == kCheatsVersion &&
               cheats_port_valid(switches) && multiplier <= kCheatsMultiplierMax &&
               (challenges & ~(uint32_t)kCheatsChallengeBits) == 0 &&
               (challenges & kCheatsRingsMask) <= kCheatsRingsMax &&
               cheats_values_valid(ported, values) && player_opts_valid(e.bits);
    }
    default: return false;
    }
}

bool player_opts_valid(uint32_t word)
{
    const uint32_t fogger = (word & kPlayerOptsFoggerMask) >> kPlayerOptsFoggerShift;
    return (word & ~(uint32_t)kPlayerOptsBits) == 0 &&
           (fogger == 0 || (fogger >= kPlayerOptsFoggerMin && fogger <= kPlayerOptsFoggerMax && fogger != 100));
}

bool cheats_port_valid(uint32_t port)
{
    const uint32_t spring = (port & kCheatsSpringMask) >> kCheatsSpringShift;
    return (port & ~(uint32_t)kCheatsPortBits) == 0 &&
           (spring == 0 || (spring >= 5 && spring <= kCheatsSpringMax));
}

bool cheats_values_valid(uint32_t switches, uint32_t values)
{
    return (switches & ~(uint32_t)kCheatsSwitchBits) == 0 && (values & ~(uint32_t)kCheatsValueBits) == 0 &&
           (values & 0x3u) <= kCheatsChoiceMax && ((values >> 2) & 0x3u) <= kCheatsSpeedMax &&
           ((values >> 4) & 0x3u) <= kCheatsChoiceMax &&
           ((values >> kCheatsNitroShift) & kCheatsNitroMask) <= kCheatsNitroMax;
}

// --- EV_PRESS: the host's checks (protocol 9) ----------------------------------------

bool press_bits_ok(uint32_t bits, uint8_t character)
{
    uint32_t own = character == CHAR_SPONGEBOB ? (uint32_t)kPressBitsSpongeBob :
                   character == CHAR_PATRICK   ? (uint32_t)kPressBitsPatrick :
                                                 0u;
    return bits != 0 && (bits & ~own) == 0;
}

float press_reach(uint32_t bits)
{
    // As the host's hits on breakables reach (iCoopCombat.cpp): a hit from
    // the player's own place, a throw, the SpongeBowl, the cruise bubble.
    float r = 0.0f;
    if (bits & (PB_MELEE | PB_BOUNCE | PB_BASH | PB_SLAM | PB_BELLY | PB_CARTWHEEL))
        r = 7.0f;
    if ((bits & PB_BUNGEE) && r < 15.0f)
        r = 15.0f;
    if ((bits & (PB_THROW | PB_THROW_FRUIT)) && r < 45.0f)
        r = 45.0f;
    if ((bits & PB_BOWL) && r < 60.0f)
        r = 60.0f;
    if ((bits & PB_CRUISE) && r < 150.0f)
        r = 150.0f;
    return r;
}

uint8_t press_answer(const GameEvent& e, const PressFacts& f)
{
    if (!f.level)
        return PRA_LEVEL;
    if (!f.in_table || !f.button)
        return PRA_NOT_BUTTON;
    if (!press_bits_ok(e.bits, f.character) || (e.bits & f.takes) == 0)
        return PRA_ATTACK;
    if (!f.on || !f.shown || !f.solid)
        return PRA_OFF;
    if (f.state != 0)
        return PRA_PRESSED;
    // NaN fails both.
    if (!f.placed || !(f.said >= 0.0f && f.said <= kPressSaidSlack))
        return PRA_PLACE;
    if (!(f.reach >= 0.0f && f.reach <= press_reach(e.bits) + kPressSlack))
        return PRA_REACH;
    if (!f.rate)
        return PRA_RATE;
    return PRA_DONE;
}

const char* press_answer_text(uint8_t a)
{
    switch (a)
    {
    case PRA_DONE: return "pressed";
    case PRA_PRESSED: return "pressed already";
    case PRA_LEVEL: return "not the host's level or state table";
    case PRA_NOT_BUTTON: return "not a button of the state table";
    case PRA_ATTACK: return "not an attack of the guest's character that this button takes";
    case PRA_OFF: return "switched off, hidden or not solid on the host";
    case PRA_REACH: return "out of reach";
    case PRA_RATE: return "too many presses a second";
    case PRA_PLACE: return "not a place the guest was seen at (its place is ignored for a while after it moved faster "
                           "than a player can, or its state is old)";
    default: return "an answer of no known kind";
    }
}

float thing_hit_reach(uint8_t kind)
{
    // As press_reach: a hit from the player's own place, a throw, the
    // SpongeBowl, the cruise bubble.
    switch (kind)
    {
    case HE_THROW: return 45.0f;
    case HE_BOWL: return 60.0f;
    case HE_CRUISE: return 150.0f;
    default: return 7.0f;
    }
}

uint8_t thing_hit_answer(const GameEvent& e, const ThingHitFacts& f)
{
    if (!f.level)
        return PRA_LEVEL;
    if (!f.in_table || !f.hittable)
        return PRA_NOT_BUTTON;
    if (!f.linked)
        return PRA_ATTACK;
    if (!f.on || !f.shown || !f.solid)
        return PRA_OFF;
    // NaN fails both.
    if (!f.placed || !(f.said >= 0.0f && f.said <= kPressSaidSlack))
        return PRA_PLACE;
    if (!(f.reach >= 0.0f && f.reach <= thing_hit_reach(e.kind) + kPressSlack))
        return PRA_REACH;
    if (!f.rate)
        return PRA_RATE;
    return PRA_DONE;
}

const char* thing_hit_answer_text(uint8_t a)
{
    switch (a)
    {
    case PRA_DONE: return "hit";
    case PRA_LEVEL: return "not the host's level or table";
    case PRA_NOT_BUTTON: return "not a mover or plain object of the table";
    case PRA_ATTACK: return "nothing of the thing's starts on this hit";
    case PRA_OFF: return "switched off, hidden or not solid on the host";
    case PRA_REACH: return "out of reach";
    case PRA_RATE: return "too many hits a second";
    case PRA_PLACE: return "not a place the guest was seen at";
    default: return "an answer of no known kind";
    }
}

bool hit_dir_unit(const int16_t dir[3], float out[3])
{
    double len = 0.0;
    for (int i = 0; i < 3; i++) len += (double)dir[i] * (double)dir[i];
    len = sqrt(len);
    for (int i = 0; i < 3; i++) out[i] = len > 0.0 ? (float)(dir[i] / len) : 0.0f;
    return len > 0.0;
}

void look_inbox_reset(LookInbox* in)
{
    memset(in, 0, sizeof(*in));
}

bool look_inbox_take(LookInbox* in, const GameEvent& e, uint64_t now_ns, bool* over_rate)
{
    if (over_rate != NULL) *over_rate = false;
    if (e.type != EV_LOOK || e.kind >= CHAR_END || e.level >= kCostumeChoices || e.sub >= kCostumeChoices)
    {
        return false;
    }
    if (in->in_window == 0 || now_ns - in->window_ns >= 1000000000ull)
    {
        in->window_ns = now_ns;
        in->in_window = 0;
    }
    if (in->in_window >= kLooksPerSecond)
    {
        in->over++;
        if (over_rate != NULL) *over_rate = true;
    }
    else
    {
        in->in_window++;
    }
    bool changed = !in->known || in->character != e.kind || in->costume[0] != e.level || in->costume[1] != e.sub ||
                   in->scene != e.scene;
    in->known = true;
    in->character = e.kind;
    in->costume[0] = e.level;
    in->costume[1] = e.sub;
    in->scene = e.scene;
    return changed;
}

void extras_inbox_reset(ExtrasInbox* in)
{
    memset(in, 0, sizeof(*in));
}

bool extras_inbox_take(ExtrasInbox* in, const GameEvent& e)
{
    if (e.type != EV_EXTRAS || (e.kind & ~XB_MASK) != 0 || (e.level & ~XB_MASK) != 0 ||
        !(e.scene == 0 || scene_valid(e.scene)))
    {
        return false;
    }
    bool changed = !in->known || in->now != e.kind || in->at_load != e.level || in->scene != e.scene;
    in->known = true;
    in->now = e.kind;
    in->at_load = e.level;
    in->scene = e.scene;
    return changed;
}

void level_signals_reset(LevelSignals* s)
{
    memset(s, 0, sizeof(*s));
}

bool level_signals_take(LevelSignals* s, const GameEvent& e)
{
    switch (e.type)
    {
    case EV_READY:
        s->ready_scene = e.scene;
        return true;
    case EV_GO:
        s->go_scene = e.scene;
        return true;
    case EV_LEVEL:
        if (s->go_scene == e.scene)
        {
            s->go_scene = 0;
        }
        return false;
    default:
        return false;
    }
}

// --- the guest's mailboxes for LEVEL_BLOCK, SAVE_PART and LEVEL_STATE (protocol 9) ---

void block_inbox_reset(BlockInbox* in)
{
    memset(in, 0, sizeof(*in));
}

void block_inbox_expect(BlockInbox* in, uint32_t scene, uint16_t req)
{
    in->want_scene = scene;
    in->want_req = req;
    in->have = false;
}

uint8_t block_inbox_offer(BlockInbox* in, const LevelBlock& b)
{
    if (!level_block_valid(b))
        return IN_UNASKED;
    if (in->want_scene != 0 && b.scene == in->want_scene && b.req == in->want_req)
    {
        if (in->have)
            return IN_AGAIN; // the first copy is kept
        in->blk = b;
        in->have = true;
        return IN_TAKEN;
    }
    if (in->taken_scene != 0 && b.scene == in->taken_scene && b.req == in->taken_req)
        return IN_AGAIN;
    return IN_UNASKED;
}

bool block_inbox_take(BlockInbox* in, LevelBlock* out)
{
    if (!in->have || in->want_scene == 0)
        return false;
    *out = in->blk;
    in->have = false;
    in->taken_scene = in->want_scene;
    in->taken_req = in->want_req;
    in->want_scene = 0;
    in->want_req = 0;
    return true;
}

void part_inbox_reset(PartInbox* in)
{
    memset(in, 0, sizeof(*in));
}

void part_inbox_expect(PartInbox* in, uint16_t req)
{
    in->want_req = req;
    for (size_t k = 0; k < SP_END; k++)
        in->have[k] = false;
}

uint8_t part_inbox_offer(PartInbox* in, const SavePart& p)
{
    if (!save_part_valid(p) || p.part >= SP_END)
        return IN_UNASKED;
    if (in->want_req != 0 && p.req == in->want_req)
    {
        if (in->have[p.part])
            return IN_AGAIN; // the first copy is kept
        in->part[p.part] = p;
        in->have[p.part] = true;
        return IN_TAKEN;
    }
    if (in->taken_req != 0 && p.req == in->taken_req)
        return IN_AGAIN;
    return IN_UNASKED;
}

bool part_inbox_take(PartInbox* in, SavePart* plyr, SavePart* cntr)
{
    if (in->want_req == 0 || !in->have[SP_PLYR] || !in->have[SP_CNTR])
        return false;
    *plyr = in->part[SP_PLYR];
    *cntr = in->part[SP_CNTR];
    in->have[SP_PLYR] = in->have[SP_CNTR] = false;
    in->taken_req = in->want_req;
    in->want_req = 0;
    return true;
}

void state_inbox_reset(StateInbox* in)
{
    memset(in, 0, sizeof(*in));
}

uint8_t state_inbox_offer(StateInbox* in, const LevelState& s)
{
    if (!level_state_valid(s) || s.part >= kStateParts)
        return IN_UNASKED;
    size_t k = s.part;
    if (in->known[k] && !frame_newer(s.seq, in->seq[k]))
        return IN_AGAIN; // an older one that came late, or the same again
    in->s[k] = s;
    in->have[k] = true;
    in->seq[k] = s.seq;
    in->known[k] = true;
    return IN_TAKEN;
}

bool state_inbox_take(StateInbox* in, LevelState* out)
{
    for (size_t k = 0; k < kStateParts; k++)
    {
        if (in->have[k])
        {
            *out = in->s[k];
            in->have[k] = false;
            return true;
        }
    }
    return false;
}

static void put_event(Writer& w, const GameEvent& e)
{
    w.u8(e.type);
    w.u32(e.scene);
    switch (e.type)
    {
    case EV_HIT:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        w.u8(e.level);
        for (int i = 0; i < 3; i++) w.i16(e.dir[i]);
        for (int i = 0; i < 3; i++) w.f32(e.pos[i]);
        break;
    case EV_DAMAGE:
        w.u16(e.id);
        w.u8(e.kind);
        w.u8(e.level);
        w.u8(e.sub);
        for (int i = 0; i < 3; i++) w.f32(e.pos[i]);
        break;
    case EV_PICKUP:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_GRANT:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_UPGRADE:
        w.u8(e.kind);
        w.u8(e.sub);
        break;
    case EV_UPGRADE_ACK:
        w.u8(e.kind);
        w.u8(e.sub);
        w.u8(e.level);
        break;
    case EV_SHOW:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        w.u8(e.level);
        break;
    case EV_TALK:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        w.u8(e.level);
        w.u32(e.bits);
        break;
    case EV_MOVIE:
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_HIT_ANSWER:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_LOOK:
        w.u8(e.kind);
        w.u8(e.level);
        w.u8(e.sub);
        break;
    case EV_LEVEL_STATE_REQ:
        w.u16(e.id);
        break;
    case EV_LEVEL_STATE_ACK:
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_PRESS:
        w.u32(e.table);
        w.u16(e.id);
        w.u32(e.bits);
        for (int i = 0; i < 3; i++) w.f32(e.pos[i]);
        break;
    case EV_PRESS_ACK:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_THING_HIT:
        w.u32(e.table);
        w.u16(e.id);
        w.u8(e.kind);
        w.u8(e.level);
        for (int i = 0; i < 3; i++) w.f32(e.pos[i]);
        break;
    case EV_JOIN_REQ:
        w.u16(e.id);
        break;
    case EV_JOIN_ACK:
        w.u16(e.id);
        w.u8(e.kind);
        break;
    case EV_EXTRAS:
        w.u8(e.kind);
        w.u8(e.level);
        w.bytes(e.cheats, sizeof(e.cheats));
        w.u32(e.bits);
        break;
    }
}

// One event: its type first (and whether `from` may send it), then the bytes
// that type takes checked against what is left, then each field.
static void get_event(Reader& r, Role from, GameEvent* e)
{
    memset(e, 0, sizeof *e);
    e->type = r.u8();
    size_t sz = event_size(e->type);
    if (sz == 0 || !event_from_ok(e->type, from) || r.left() < sz - 1) r.fail();
    if (!r.ok) return;
    e->scene = r.u32();
    switch (e->type)
    {
    case EV_HIT:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        e->level = r.u8();
        for (int i = 0; i < 3; i++) e->dir[i] = r.i16();
        for (int i = 0; i < 3; i++) e->pos[i] = r.f32(kWorldLimit);
        break;
    case EV_DAMAGE:
        e->id = r.u16();
        e->kind = r.u8();
        e->level = r.u8();
        e->sub = r.u8();
        for (int i = 0; i < 3; i++) e->pos[i] = r.f32(kWorldLimit);
        break;
    case EV_PICKUP:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_GRANT:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_UPGRADE:
        e->kind = r.u8();
        e->sub = r.u8();
        break;
    case EV_UPGRADE_ACK:
        e->kind = r.u8();
        e->sub = r.u8();
        e->level = r.u8();
        break;
    case EV_SHOW:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        e->level = r.u8();
        break;
    case EV_TALK:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        e->level = r.u8();
        e->bits = r.u32();
        break;
    case EV_MOVIE:
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_HIT_ANSWER:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_LOOK:
        e->kind = r.u8();
        e->level = r.u8();
        e->sub = r.u8();
        break;
    case EV_LEVEL_STATE_REQ:
        e->id = r.u16();
        break;
    case EV_LEVEL_STATE_ACK:
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_PRESS:
        e->table = r.u32();
        e->id = r.u16();
        e->bits = r.u32();
        for (int i = 0; i < 3; i++) e->pos[i] = r.f32(kWorldLimit);
        break;
    case EV_PRESS_ACK:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_THING_HIT:
        e->table = r.u32();
        e->id = r.u16();
        e->kind = r.u8();
        e->level = r.u8();
        for (int i = 0; i < 3; i++) e->pos[i] = r.f32(kWorldLimit);
        break;
    case EV_JOIN_REQ:
        e->id = r.u16();
        break;
    case EV_JOIN_ACK:
        e->id = r.u16();
        e->kind = r.u8();
        break;
    case EV_EXTRAS:
        e->kind = r.u8();
        e->level = r.u8();
        r.bytes(e->cheats, sizeof(e->cheats));
        e->bits = r.u32();
        break;
    }
    if (r.ok && !event_valid(*e, from)) r.fail();
}

static bool pickups_valid(const Pickups& k)
{
    if (!scene_valid(k.scene) || k.count < 1 || k.count > kMaxPickups) return false;
    unsigned bytes = (k.count + 7u) / 8u;
    if (k.count % 8 && ((k.bits[bytes - 1] | k.avail[bytes - 1]) >> (k.count % 8)))
        return false; // past the count
    for (unsigned i = 0; i < bytes; i++)
        if (k.bits[i] & k.avail[i])
            return false; // taken and there to be taken
    return true;
}

bool progress_valid(const Progress& g)
{
    // Any shiny count (kMaxShiny).
    if (g.tokens > kMaxTokens || g.range > kMaxRangeIdx ||
        g.unused > kMaxRange || g.spent > (int)kMaxRange || g.spent < -(int)kMaxRange ||
        g.chests > kMaxChests)
        return false;
    for (unsigned i = 0; i < kPowerUps; i++)
        if (g.powerup[i] > (i < kMoves ? 2 : 3))
            return false;
    return true;
}

static void put_progress(Writer& w, const Progress& g)
{
    w.u16(g.tokens);
    w.u32(g.shiny);
    w.u8(g.range);
    w.u8(g.unused);
    w.u8((uint8_t)g.spent);
    w.bytes(g.powerup, kPowerUps);
    w.u8(g.chests);
}

static void get_progress(Reader& r, Progress* g)
{
    memset(g, 0, sizeof *g);
    g->tokens = r.u16();
    g->shiny = r.u32();
    g->range = r.u8();
    g->unused = r.u8();
    g->spent = (int8_t)r.u8();
    r.bytes(g->powerup, kPowerUps);
    g->chests = r.u8();
    if (r.ok && !progress_valid(*g))
        r.fail();
}

bool counters_valid(const Counters& c)
{
    if (!scene_valid(c.scene) || c.counters > kMaxCounters || c.boxes > kMaxTextBoxes ||
        (c.counters == 0 && c.boxes == 0) || c.count > c.counters)
        return false;
    for (unsigned i = 0; i < c.count; i++)
    {
        if (c.e[i].index >= c.counters || (i > 0 && c.e[i].index <= c.e[i - 1].index))
            return false; // past the table, or not ascending (each once)
        if (c.e[i].value > (int)kCounterLimit || c.e[i].value < -(int)kCounterLimit)
            return false;
    }
    for (unsigned i = 0; i < kMaxTextBoxes; i++)
        if (c.text[i] > (i < c.boxes ? kMaxBoxTexts : 0))
            return false;
    return true;
}

void counters_merge(Counters* into, const Counters& newer)
{
    if (into->scene != newer.scene || into->table != newer.table ||
        into->counters != newer.counters || into->boxes != newer.boxes)
    {
        *into = newer;
        return;
    }
    Counters m = newer;
    m.count = 0;
    unsigned a = 0, b = 0;
    while (a < into->count || b < newer.count)
    {
        if (b < newer.count && (a >= into->count || newer.e[b].index <= into->e[a].index))
        {
            if (a < into->count && into->e[a].index == newer.e[b].index)
                a++;
            m.e[m.count++] = newer.e[b++];
        }
        else
        {
            m.e[m.count++] = into->e[a++];
        }
    }
    *into = m;
}

static void put_counters(Writer& w, const Counters& c)
{
    w.u32(c.scene);
    w.u32(c.table);
    w.u8(c.counters);
    w.u8(c.boxes);
    w.u8(c.count);
    for (unsigned i = 0; i < c.count; i++)
    {
        w.u8(c.e[i].index);
        w.i16(c.e[i].value);
    }
    w.bytes(c.text, c.boxes);
}

static void get_counters(Reader& r, Counters* c)
{
    memset(c, 0, sizeof *c);
    c->scene = r.u32();
    c->table = r.u32();
    c->counters = r.u8();
    c->boxes = r.u8();
    c->count = r.u8();
    if (c->counters > kMaxCounters || c->boxes > kMaxTextBoxes || c->count > c->counters)
        r.fail();
    if (!r.ok)
    {
        c->count = c->boxes = 0;
        return;
    }
    for (unsigned i = 0; i < c->count; i++)
    {
        c->e[i].index = r.u8();
        c->e[i].value = r.i16();
    }
    r.bytes(c->text, c->boxes); // both bounded above, and take() checks what is left
    if (r.ok && !counters_valid(*c))
        r.fail();
}

static void get_pickups(Reader& r, Pickups* k)
{
    memset(k, 0, sizeof *k);
    k->scene = r.u32();
    if (!scene_valid(k->scene)) r.fail();
    k->table = r.u32();
    k->count = r.u16();
    if (k->count < 1 || k->count > kMaxPickups) r.fail();
    if (!r.ok)
    {
        k->count = 0;
        return;
    }
    unsigned bytes = (k->count + 7u) / 8u;
    r.bytes(k->bits, bytes); // the count is bounded above, and take() checks what is left
    r.bytes(k->avail, bytes);
    if (r.ok && !pickups_valid(*k)) r.fail();
}

// --- LEVEL_BLOCK (protocol 9) -------------------------------------------------------

bool level_block_valid(const LevelBlock& b)
{
    if (!scene_valid(b.scene) || b.req == 0 || (b.flags & ~LB_FLAG_MASK))
        return false;
    if (b.flags & LB_HAS)
        return (b.w[0] & 1u) != 0; // the block's own first bit: there is one
    for (size_t i = 0; i < kBlockWords; i++)
        if (b.w[i] != 0)
            return false; // no block: nothing in it
    return true;
}

static void put_level_block(Writer& w, const LevelBlock& b)
{
    w.u32(b.scene);
    w.u16(b.req);
    w.u32(b.layout);
    w.u8(b.flags);
    for (size_t i = 0; i < kBlockWords; i++)
        w.u32(b.w[i]);
}

static void get_level_block(Reader& r, LevelBlock* b)
{
    memset(b, 0, sizeof *b);
    b->scene = r.u32();
    b->req = r.u16();
    b->layout = r.u32();
    b->flags = r.u8();
    for (size_t i = 0; i < kBlockWords; i++)
        b->w[i] = r.u32();
    if (r.ok && !level_block_valid(*b))
        r.fail();
}

// --- LEVEL_STATE (protocol 9) -------------------------------------------------------

bool level_state_valid(const LevelState& s)
{
    if (!scene_valid(s.scene) || s.things < 1 || s.things > kMaxStateThings || s.seq == 0 ||
        s.part >= level_state_parts(s.things))
        return false;
    unsigned n = level_state_part_size(s.things, s.part);
    unsigned bytes = (n + 7) / 8;
    if (n % 8 != 0)
    {
        uint8_t past = (uint8_t)(0xFFu << (n % 8)); // the bits past the part's last thing
        for (unsigned f = 0; f < SF_COUNT; f++)
            if (s.bits[f][bytes - 1] & past)
                return false;
    }
    return true;
}

uint8_t level_state_get(const LevelState& s, unsigned i)
{
    uint8_t v = 0;
    if (i >= kStatePartThings)
        return 0;
    for (unsigned f = 0; f < SF_COUNT; f++)
        if (s.bits[f][i >> 3] & (1u << (i & 7)))
            v |= (uint8_t)(1u << f);
    return v;
}

void level_state_put(LevelState* s, unsigned i, uint8_t fields)
{
    if (i >= kStatePartThings)
        return;
    for (unsigned f = 0; f < SF_COUNT; f++)
    {
        uint8_t m = (uint8_t)(1u << (i & 7));
        if (fields & (1u << f))
            s->bits[f][i >> 3] |= m;
        else
            s->bits[f][i >> 3] &= (uint8_t)~m;
    }
}

unsigned level_state_due(const LevelState& in, bool full, const uint8_t* use, const uint8_t* cur, uint8_t* seen,
                         uint8_t* due)
{
    unsigned n = level_state_part_size(in.things, in.part), got = 0;
    for (unsigned i = 0; i < n; i++)
    {
        uint8_t host = (uint8_t)(level_state_get(in, i) & kStateFieldMask);
        uint8_t was = full ? cur[i] : seen[i];
        uint8_t d = (uint8_t)((host ^ was) & use[i] & kStateFieldMask);
        seen[i] = host;
        if (d != 0)
        {
            due[i] |= d;
            got++;
        }
    }
    return got;
}

static void put_level_state(Writer& w, const LevelState& s)
{
    w.u32(s.scene);
    w.u32(s.table);
    w.u16(s.things);
    w.u8(s.part);
    w.u32(s.seq);
    unsigned bytes = (level_state_part_size(s.things, s.part) + 7) / 8;
    for (unsigned f = 0; f < SF_COUNT; f++)
        w.bytes(s.bits[f], bytes);
}

// The length is checked against the header before any bit is read: exactly
// the header and five arrays of the part's size.
static void get_level_state(Reader& r, size_t len, LevelState* s)
{
    memset(s, 0, sizeof *s);
    s->scene = r.u32();
    s->table = r.u32();
    s->things = r.u16();
    s->part = r.u8();
    s->seq = r.u32();
    if (s->things < 1 || s->things > kMaxStateThings || s->part >= level_state_parts(s->things))
        r.fail();
    if (!r.ok)
        return;
    unsigned bytes = (level_state_part_size(s->things, s->part) + 7) / 8;
    if (len != kStateHeaderSize + SF_COUNT * (size_t)bytes)
    {
        r.fail();
        return;
    }
    for (unsigned f = 0; f < SF_COUNT; f++)
        r.bytes(s->bits[f], bytes); // bounded by kStatePartThings / 8 above
    if (r.ok && !level_state_valid(*s))
        r.fail();
}

// --- SAVE_PART (protocol 9, Join level) --------------------------------------------

bool save_part_valid(const SavePart& p)
{
    size_t words = save_part_words(p.part);
    if (p.req == 0 || words == 0 || !scene_valid(p.scene) || (p.part == SP_PLYR && p.layout != 0))
        return false;
    if (!(p.w[0] & 1u))
        return false; // the client's own first bit: there is one
    for (size_t i = words; i < kSavePartMaxWords; i++)
        if (p.w[i] != 0)
            return false; // past the client: nothing
    return true;
}

static void put_save_part(Writer& w, const SavePart& p)
{
    w.u16(p.req);
    w.u8(p.part);
    w.u32(p.scene);
    w.u32(p.layout);
    size_t words = save_part_words(p.part);
    for (size_t i = 0; i < words; i++)
        w.u32(p.w[i]);
}

// The length is checked against the part before any word is read: exactly
// the header and that client's words.
static void get_save_part(Reader& r, size_t len, SavePart* p)
{
    memset(p, 0, sizeof *p);
    p->req = r.u16();
    p->part = r.u8();
    p->scene = r.u32();
    p->layout = r.u32();
    size_t words = save_part_words(p->part);
    if (!r.ok || words == 0 || len != kSavePartHeader + 4 * words)
    {
        r.fail();
        return;
    }
    for (size_t i = 0; i < words; i++)
        p->w[i] = r.u32(); // bounded by kSavePartMaxWords above
    if (r.ok && !save_part_valid(*p))
        r.fail();
}

uint32_t layout_hash(const PersistThing* t, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
    {
        uint8_t bytes[5] = { t[i].type, (uint8_t)t[i].id, (uint8_t)(t[i].id >> 8), (uint8_t)(t[i].id >> 16),
                             (uint8_t)(t[i].id >> 24) };
        for (int k = 0; k < 5; k++)
            h = (h ^ bytes[k]) * 16777619u;
    }
    return h;
}

const char* block_fault_text(uint8_t f)
{
    switch (f)
    {
    case BF_OK: return "none";
    case BF_EXISTS: return "the block says there is none";
    case BF_OFFSET: return "a screen offset out of range";
    case BF_PICKUP: return "a pickup state the game does not have";
    case BF_TIMER: return "a timer's state or time out of range";
    case BF_COUNTER: return "a counter's state or count out of range";
    case BF_TASKBOX: return "a task box state the game does not have";
    case BF_TELEBOX: return "a teleport box state the game does not have";
    case BF_RACETIMER: return "a race timer's best time out of range";
    case BF_KIND: return "a thing of no known kind";
    default: return "unknown";
    }
}

namespace {

// The game's own bit order (xserializer.cpp): bit t of the block is bit
// t % 32 of word t / 32; a bit field (Read_bn, Read_b1) takes its bits low
// first; a value of `bytes` bytes (Read(U8*), Read(S16*), Read(F32*)) takes
// its most significant byte first, each byte low bit first. Past kBlockBits
// every read gives 0, as rdbit does.
struct BlockBits
{
    uint32_t* w;
    size_t t = 0; // bits the level has read so far, past the end too
    size_t limit = kBlockBits; // the client's bits (a level's block; the save parts are their own size)

    uint32_t bit()
    {
        size_t i = t++;
        if (i >= limit)
            return 0;
        return (w[i >> 5] >> (i & 31)) & 1u;
    }
    uint32_t field(int n)
    {
        uint32_t v = 0;
        for (int i = 0; i < n; i++)
            v |= bit() << i;
        return v;
    }
    uint32_t value(int bytes)
    {
        uint32_t v = 0;
        for (int i = 0; i < 8 * bytes; i++)
        {
            uint32_t b = bit();
            int sig = bytes - 1 - (i >> 3);
            v |= b << (8 * sig + (i & 7));
        }
        return v;
    }
    float f32()
    {
        uint32_t u = value(4);
        float f;
        memcpy(&f, &u, 4);
        return f;
    }
    // The `n` bits just read, set to 0 in the block (those within it).
    void clear_last(int n)
    {
        for (size_t i = t - (size_t)n; i < t; i++)
            if (i < limit)
                w[i >> 5] &= ~(1u << (i & 31));
    }
    // Every bit past those read so far, set to 0 (the game never reads them).
    void clear_rest()
    {
        for (size_t i = t; i < limit; i++)
            w[i >> 5] &= ~(1u << (i & 31));
    }
};

} // namespace

uint8_t block_check(uint32_t w[kBlockWords], const PersistThing* t, size_t n, uint8_t* on, size_t* at,
                    size_t* bits)
{
    BlockBits r;
    r.w = w;
    if (at != NULL)
        *at = n;
    if (on != NULL)
        memset(on, 0, n);
    if (r.bit() == 0)
        return BF_EXISTS;
    for (int k = 0; k < 2; k++)
    {
        float f = r.f32(); // offsetx, offsety: the game keeps them within 0.2 (zScene.cpp)
        if (!(f >= -0.2f && f <= 0.2f))
            return BF_OFFSET;
    }
    for (size_t i = 0; i < n; i++)
    {
        if (at != NULL)
            *at = i;
        switch (t[i].kind)
        {
        case PK_NONE: break;
        case PK_BASE: r.bit(); break;
        case PK_DISPATCHER:
        {
            uint32_t b = r.bit();
            if (on != NULL)
                on[i] = (uint8_t)b;
            break;
        }
        case PK_ENT: r.field(2); break;
        case PK_PICKUP:
        {
            r.field(2);
            uint32_t state = r.field(8) & 0x7F; // 0x80 is a flag of its own
            r.bit();
            if (state & (state - 1))
                return BF_PICKUP; // a pickup is in one state at a time (zEntPickup_SetState)
            break;
        }
        case PK_TIMER:
        {
            r.bit();
            uint32_t state = r.value(1);
            float left = r.f32();
            float most = t[i].most > 0.0f ? t[i].most : 0.0f;
            // An expired timer ends a frame or so past 0.
            if (state > 1 || !(left >= -10.0f && left <= most + 1.0f))
                return BF_TIMER;
            break;
        }
        case PK_COUNTER:
        {
            r.bit();
            uint32_t state = r.value(1);
            int16_t count = (int16_t)r.value(2);
            if (state > 1 || count > (int)kCounterLimit || count < -(int)kCounterLimit)
                return BF_COUNTER;
            break;
        }
        case PK_BUTTON: r.field(4); break;
        case PK_TASKBOX:
        {
            uint32_t state = r.value(1);
            if (state > 5 && state != 255) // ztaskbox::state_enum, or its STATE_INVALID as a byte
                return BF_TASKBOX;
            break;
        }
        case PK_TELEBOX:
        {
            r.field(3);
            uint32_t player = r.value(4);
            if (player > 4)
                return BF_TELEBOX;
            r.clear_last(32); // the host's own player's place in it is not this player's
            break;
        }
        case PK_RACETIMER:
        {
            float best = r.f32();
            if (!(best >= -100000.0f && best <= 100000.0f))
                return BF_RACETIMER;
            break;
        }
        default: return BF_KIND;
        }
    }
    if (at != NULL)
        *at = n;
    if (bits != NULL)
        *bits = r.t;
    return BF_OK;
}

const char* part_fault_text(uint8_t f)
{
    switch (f)
    {
    case PF_OK: return "none";
    case PF_EXISTS: return "the part says there is none";
    case PF_PROGRESS: return "tokens, shiny objects, chests or upgrade points out of range";
    case PF_PICKUPS: return "a level's pickup count out of range";
    case PF_POWERUP: return "a move or the health out of range";
    case PF_COUNTER: return "a task counter's state or count out of range";
    default: return "unknown";
    }
}

uint8_t plyr_check(uint32_t w[kPlyrWords], PlyrValues* out, size_t* at, size_t* bits)
{
    // zSceneLoad's 'PLYR', field by field (zScene.cpp): the shiny objects,
    // the tokens, the chests found and opened (U32 each), the upgrade points
    // spent (S16), each level's chests and pickups (U32 each, 20 levels), the
    // ten moves (U8 each; 8 and 9 the characters' health).
    BlockBits r;
    r.w = w;
    r.limit = 32 * kPlyrWords;
    PlyrValues v;
    memset(&v, 0, sizeof v);
    if (at != NULL)
        *at = 0;
    if (out != NULL)
        memset(out, 0, sizeof *out);
    if (r.bit() == 0)
        return PF_EXISTS;
    v.shiny = r.value(4);
    v.tokens = r.value(4);
    v.chest_total = r.value(4);
    v.chest_opened = r.value(4);
    v.spent = (int16_t)r.value(2);
    for (int i = 0; i < 20; i++)
    {
        v.chest[i] = r.value(4);
        v.level_pickups[i] = r.value(4);
    }
    for (unsigned i = 0; i < kPowerUps; i++)
        v.powerup[i] = (uint8_t)r.value(1);
    // Any shiny count (kMaxShiny): a save made with gameplay.manliness_max keeps more.
    if (v.tokens > kMaxTokens || v.chest_total > 20 * kMaxChests ||
        v.chest_opened > 20 * kMaxChests || v.spent > (int)kMaxRange || v.spent < -(int)kMaxRange)
        return PF_PROGRESS;
    for (int i = 0; i < 20; i++)
    {
        if (at != NULL)
            *at = (size_t)i;
        if (v.chest[i] > kMaxChests)
            return PF_PROGRESS;
        if (v.level_pickups[i] > kCounterLimit)
            return PF_PICKUPS;
    }
    for (unsigned i = 0; i < kPowerUps; i++)
    {
        if (at != NULL)
            *at = i;
        if (v.powerup[i] > (i < kMoves ? 2 : 3))
            return PF_POWERUP;
    }
    if (at != NULL)
        *at = 0;
    if (bits != NULL)
        *bits = r.t;
    r.clear_rest();
    if (out != NULL)
        *out = v;
    return PF_OK;
}

uint8_t cntr_check(uint32_t w[kCntrWords], size_t counters, size_t* at, size_t* bits)
{
    // zSceneLoad's 'CNTR' (zScene.cpp): the menu's task counters as
    // xCounterLoad reads each (enabled, its state U8, its count S16), then
    // zGameExtras_Load's cheats (S32).
    BlockBits r;
    r.w = w;
    r.limit = 32 * kCntrWords;
    if (at != NULL)
        *at = counters;
    if (r.bit() == 0)
        return PF_EXISTS;
    for (size_t i = 0; i < counters; i++)
    {
        if (at != NULL)
            *at = i;
        r.bit();
        uint32_t state = r.value(1);
        int16_t count = (int16_t)r.value(2);
        if (state > 1 || count > (int)kCounterLimit || count < -(int)kCounterLimit)
            return PF_COUNTER;
    }
    if (at != NULL)
        *at = counters;
    r.value(4);
    r.clear_last(32); // the host's cheats: none of them here
    if (bits != NULL)
        *bits = r.t;
    r.clear_rest();
    return PF_OK;
}

// M1's four types, STALL, EVENT, REL_ACK, GHOST and BOWLS from either side;
// SNAPSHOT, PICKUPS, PROGRESS, COUNTERS, LEVEL_BLOCK, LEVEL_STATE and SAVE_PART
// only from the host and SNAP_ACK only from the guest (M2, M3, protocol 7,
// protocol 9, protocol 14). Everything else, INPUT (reserved) included, is a
// protocol violation.
// --- GHOST (protocol 14) ---------------------------------------------------------------

bool ghost_msg_valid(const GhostMsg& g)
{
    if (g.len > kGhostMsgMax)
        return false;
    if (g.len == 0)
        return g.id == 0;
    return ghost_body_valid(g.data, g.len);
}

static void get_ghost(Reader& r, size_t len, GhostMsg* g)
{
    if (len < kGhostHeader || len > kGhostHeader + kGhostMsgMax)
    {
        r.fail();
        return;
    }
    g->id = r.u16();
    g->ack = r.u16();
    g->len = (uint16_t)(len - kGhostHeader);
    r.bytes(g->data, g->len);
    if (r.ok && !ghost_msg_valid(*g))
        r.fail();
}

void ghost_out_reset(GhostOut* o)
{
    o->base = 0;
    o->count = 0;
    memset(o->len, 0, sizeof(o->len));
    memset(o->sent_at, 0, sizeof(o->sent_at));
    memset(o->sends, 0, sizeof(o->sends));
}

bool ghost_out_push(GhostOut* o, const uint8_t* d, size_t n)
{
    if (o->count >= kGhostWindow || d == NULL || n == 0 || n > kGhostMsgMax || !ghost_body_valid(d, n))
        return false;
    size_t k = (uint16_t)(o->base + o->count) % kGhostWindow;
    memcpy(o->data[k], d, n);
    o->len[k] = (uint16_t)n;
    o->sent_at[k] = 0;
    o->sends[k] = 0;
    o->count++;
    return true;
}

bool ghost_out_ack(GhostOut* o, uint16_t next)
{
    uint16_t done = (uint16_t)(next - o->base);
    if (done >= 0x8000)
        return true; // an older acknowledgement that came late: nothing new
    if (done > o->count)
        return false;
    for (uint16_t i = 0; i < done; i++)
    {
        size_t k = (uint16_t)(o->base + i) % kGhostWindow;
        o->len[k] = 0;
        o->sent_at[k] = 0;
        o->sends[k] = 0;
    }
    o->base = (uint16_t)(o->base + done);
    o->count = (uint8_t)(o->count - done);
    if (done > 0)
    {
        // The partner takes again: what is still on its way goes back to the
        // first wait (only a partner that takes nothing is backed off from).
        for (uint8_t i = 0; i < o->count; i++)
        {
            size_t k = (uint16_t)(o->base + i) % kGhostWindow;
            if (o->sends[k] > 1)
                o->sends[k] = 1;
        }
    }
    return true;
}

bool ghost_out_next(GhostOut* o, uint64_t now, uint64_t resend, GhostMsg* out)
{
    for (uint8_t i = 0; i < o->count; i++)
    {
        size_t k = (uint16_t)(o->base + i) % kGhostWindow;
        if (o->sent_at[k] != 0)
        {
            // Sent n times: the next waits resend << (n - 1), at most << kGhostBackoff.
            unsigned shift = o->sends[k] > 1 ? (unsigned)o->sends[k] - 1 : 0;
            shift = shift > (unsigned)kGhostBackoff ? (unsigned)kGhostBackoff : shift;
            if (now - o->sent_at[k] < (resend << shift))
                continue;
        }
        o->sent_at[k] = now != 0 ? now : 1;
        if (o->sends[k] < 255)
            o->sends[k]++;
        out->id = (uint16_t)(o->base + i);
        out->len = o->len[k];
        memcpy(out->data, o->data[k], o->len[k]);
        return true;
    }
    return false;
}

void ghost_in_reset(GhostIn* in)
{
    in->expect = 0;
    in->ack_due = false;
}

bool ghost_in_offer(GhostIn* in, const GhostMsg& g)
{
    if (g.len == 0)
        return false;
    in->ack_due = true;
    if (g.id != in->expect)
        return false;
    in->expect = (uint16_t)(in->expect + 1);
    return true;
}

// --- BOWLS (protocol 18) ---------------------------------------------------------------

static bool bowl_ball_valid(const BowlBall& b)
{
    if (b.flags & ~BB_MASK) return false;
    if ((b.flags & BB_LIGHTNING) && (!(b.flags & BB_UPGRADED) || (b.flags & BB_POPPED))) return false;
    for (int i = 0; i < 3; i++)
        if (!(b.pos[i] >= -kWorldLimit && b.pos[i] <= kWorldLimit)) return false; // NaN fails too
    return rot_valid(b.rot);
}

bool bowls_valid(const Bowls& b)
{
    if (!scene_valid(b.scene) || b.count < 1 || b.count > kMaxBowlBalls || b.zaps > kMaxBowlZaps) return false;
    unsigned lightning = 0, popped = 0;
    for (unsigned i = 0; i < b.count; i++)
    {
        if (!bowl_ball_valid(b.b[i])) return false;
        if (i > 0 && b.b[i].serial <= b.b[i - 1].serial) return false; // ascending, no repeats
        if (b.b[i].flags & BB_LIGHTNING) lightning++;
        if (b.b[i].flags & BB_POPPED) popped++;
    }
    if (lightning > 1 || (b.zaps > 0 && lightning != 1) || popped > kMaxBowlPops) return false;
    for (unsigned i = 0; i < b.zaps; i++)
        for (int k = 0; k < 3; k++)
            if (b.zap[i][k] == -32768) return false; // so +-32767 is the only full scale (canonical)
    return true;
}

static void put_bowls(Writer& w, const Bowls& b)
{
    w.u32(b.scene);
    w.u8(b.count);
    w.u8(b.zaps);
    for (unsigned i = 0; i < b.count; i++)
    {
        const BowlBall& e = b.b[i];
        w.u16(e.serial);
        w.u8(e.flags);
        for (int k = 0; k < 3; k++) w.f32(e.pos[k]);
        for (int k = 0; k < 4; k++) w.i16(e.rot[k]);
    }
    for (unsigned i = 0; i < b.zaps; i++)
        for (int k = 0; k < 3; k++) w.i16(b.zap[i][k]);
}

// Reads a whole BOWLS body of `len` bytes: the counts are checked against their
// limits and against `len` before any ball is read, then every rule as it is.
static void get_bowls(Reader& r, size_t len, Bowls* b)
{
    memset(b, 0, offsetof(Bowls, b));
    b->scene = r.u32();
    if (!scene_valid(b->scene)) r.fail();
    b->count = r.u8();
    b->zaps = r.u8();
    if (b->count < 1 || b->count > kMaxBowlBalls || b->zaps > kMaxBowlZaps) r.fail();
    if (!r.ok || len != kBowlsHeaderSize + kBowlBallSize * (size_t)b->count + kBowlZapSize * (size_t)b->zaps)
    {
        r.fail();
        b->count = 0;
        b->zaps = 0;
        return;
    }
    unsigned lightning = 0, popped = 0;
    for (unsigned i = 0; i < b->count && r.ok; i++)
    {
        BowlBall& e = b->b[i];
        e.serial = r.u16();
        if (i > 0 && e.serial <= b->b[i - 1].serial) r.fail();
        e.flags = r.u8();
        for (int k = 0; k < 3; k++) e.pos[k] = r.f32(kWorldLimit);
        for (int k = 0; k < 4; k++) e.rot[k] = r.i16();
        if (r.ok && !bowl_ball_valid(e)) r.fail();
        if (e.flags & BB_LIGHTNING) lightning++;
        if (e.flags & BB_POPPED) popped++;
    }
    if (lightning > 1 || (b->zaps > 0 && lightning != 1) || popped > kMaxBowlPops) r.fail();
    for (unsigned i = 0; i < b->zaps && r.ok; i++)
        for (int k = 0; k < 3; k++)
        {
            b->zap[i][k] = r.i16();
            if (b->zap[i][k] == -32768) r.fail();
        }
}

static bool msg_allowed(uint8_t type, Role from)
{
    switch (type)
    {
    case MSG_PLAYER_STATE:
    case MSG_PING:
    case MSG_PONG:
    case MSG_DISCONNECT:
    case MSG_STALL:
    case MSG_EVENT:
    case MSG_REL_ACK:
    case MSG_GHOST:
    case MSG_BOWLS: return true;
    case MSG_SNAPSHOT:
    case MSG_PICKUPS:
    case MSG_PROGRESS:
    case MSG_COUNTERS:
    case MSG_LEVEL_BLOCK:
    case MSG_LEVEL_STATE:
    case MSG_SAVE_PART:
        return from == Role::Host;
    case MSG_SNAP_ACK: return from == Role::Client;
    default: return false;
    }
}

bool parse_payload(const uint8_t* d, size_t n, Role from, Payload* p)
{
    payload_clear(p);
    if (n > kMaxPayload) return false;
    Reader r(d, n);
    uint8_t last = 0;
    while (r.ok && r.left())
    {
        uint8_t type = r.u8();
        uint16_t len = r.u16();
        if (!r.ok || !msg_allowed(type, from)) return false;
        if (type <= last) return false; // canonical order, no repeats
        last = type;
        const uint8_t* body = r.take(len);
        if (!body) return false;
        Reader b(body, len);
        switch (type)
        {
        case MSG_PLAYER_STATE:
            if (len != kPlayerStateSize) return false;
            get_pstate(b, &p->pstate);
            // Protocol 20: only the host runs a talk the other sees.
            if ((p->pstate.flags & PS_TALK) && from != Role::Host) return false;
            break;
        case MSG_SNAPSHOT: get_snapshot(b, &p->snap); break;
        case MSG_SNAP_ACK:
            p->snap_ack = b.u32();
            if (p->snap_ack == 0) b.fail();
            break;
        case MSG_PING: p->ping = b.u32(); break;
        case MSG_PONG: p->pong = b.u32(); break;
        case MSG_DISCONNECT:
            p->disconnect_reason = b.u8();
            if (p->disconnect_reason < 1 || p->disconnect_reason >= DC_END) b.fail();
            break;
        case MSG_STALL:
            p->stall_ms = b.u16();
            if (p->stall_ms == 0) b.fail();
            break;
        case MSG_EVENT:
            p->ev_first = b.u16();
            p->ev_count = b.u8();
            if (p->ev_count < 1 || p->ev_count > kMaxEventsPerMsg) b.fail();
            for (unsigned i = 0; i < p->ev_count && b.ok; i++)
            {
                get_event(b, from, &p->ev[i]);
                p->ev[i].rel_id = (uint16_t)(p->ev_first + i);
            }
            if (!b.ok) p->ev_count = 0;
            break;
        case MSG_REL_ACK: p->rel_ack = b.u16(); break;
        case MSG_PICKUPS: get_pickups(b, &p->pick); break;
        case MSG_PROGRESS:
            if (len != kProgressSize)
                return false;
            get_progress(b, &p->prog);
            break;
        case MSG_COUNTERS:
            get_counters(b, &p->cnt);
            break;
        case MSG_LEVEL_BLOCK:
            if (len != kLevelBlockSize)
                return false;
            get_level_block(b, &p->blk);
            break;
        case MSG_LEVEL_STATE:
            get_level_state(b, len, &p->lst);
            break;
        case MSG_SAVE_PART:
            get_save_part(b, len, &p->part);
            break;
        case MSG_GHOST:
            get_ghost(b, len, &p->ghost);
            break;
        case MSG_BOWLS:
            get_bowls(b, len, &p->bowls);
            break;
        }
        if (!b.done()) return false; // short, malformed, or trailing bytes
        p->has |= 1u << type;
    }
    return r.ok;
}

static size_t begin_msg(Writer& w, uint8_t type)
{
    w.u8(type);
    size_t at = w.len;
    w.u16(0);
    return at;
}

static void end_msg(Writer& w, size_t at)
{
    if (!w.ok) return;
    size_t body = w.len - at - 2;
    if (body > 0xFFFF) { w.ok = false; return; }
    w.buf[at] = (uint8_t)body;
    w.buf[at + 1] = (uint8_t)(body >> 8);
}

size_t encode_payload(const Payload& p, Role from, uint8_t* out, size_t cap)
{
    if (p.has & ~HAS_ALL) return 0;
    if ((p.has & HAS_HOST_ONLY) && from != Role::Host) return 0;
    if ((p.has & HAS_GUEST_ONLY) && from != Role::Client) return 0;
    if (cap > kMaxPayload) cap = kMaxPayload;
    Writer w(out, cap);
    size_t at;
    if (p.has & HAS_PSTATE)
    {
        if (!pstate_fields_valid(p.pstate)) return 0;
        if ((p.pstate.flags & PS_TALK) && from != Role::Host) return 0;
        at = begin_msg(w, MSG_PLAYER_STATE);
        put_pstate(w, p.pstate);
        end_msg(w, at);
    }
    if (p.has & HAS_SNAPSHOT)
    {
        if (!snapshot_valid(p.snap)) return 0;
        at = begin_msg(w, MSG_SNAPSHOT);
        put_snapshot(w, p.snap);
        end_msg(w, at);
    }
    if (p.has & HAS_EVENT)
    {
        if (p.ev_count < 1 || p.ev_count > kMaxEventsPerMsg) return 0;
        for (unsigned i = 0; i < p.ev_count; i++)
            if (!event_valid(p.ev[i], from)) return 0;
        at = begin_msg(w, MSG_EVENT);
        w.u16(p.ev_first);
        w.u8(p.ev_count);
        for (unsigned i = 0; i < p.ev_count; i++) put_event(w, p.ev[i]);
        end_msg(w, at);
    }
    if (p.has & HAS_REL_ACK)
    {
        at = begin_msg(w, MSG_REL_ACK);
        w.u16(p.rel_ack);
        end_msg(w, at);
    }
    if (p.has & HAS_SNAP_ACK)
    {
        if (p.snap_ack == 0) return 0;
        at = begin_msg(w, MSG_SNAP_ACK);
        w.u32(p.snap_ack);
        end_msg(w, at);
    }
    if (p.has & HAS_PING) { at = begin_msg(w, MSG_PING); w.u32(p.ping); end_msg(w, at); }
    if (p.has & HAS_PONG) { at = begin_msg(w, MSG_PONG); w.u32(p.pong); end_msg(w, at); }
    if (p.has & HAS_DISCONNECT)
    {
        if (p.disconnect_reason < 1 || p.disconnect_reason >= DC_END) return 0;
        at = begin_msg(w, MSG_DISCONNECT);
        w.u8(p.disconnect_reason);
        end_msg(w, at);
    }
    if (p.has & HAS_STALL)
    {
        if (p.stall_ms == 0) return 0;
        at = begin_msg(w, MSG_STALL);
        w.u16(p.stall_ms);
        end_msg(w, at);
    }
    if (p.has & HAS_PICKUPS)
    {
        if (!pickups_valid(p.pick)) return 0;
        at = begin_msg(w, MSG_PICKUPS);
        w.u32(p.pick.scene);
        w.u32(p.pick.table);
        w.u16(p.pick.count);
        w.bytes(p.pick.bits, (p.pick.count + 7u) / 8u);
        w.bytes(p.pick.avail, (p.pick.count + 7u) / 8u);
        end_msg(w, at);
    }
    if (p.has & HAS_PROGRESS)
    {
        if (!progress_valid(p.prog))
            return 0;
        at = begin_msg(w, MSG_PROGRESS);
        put_progress(w, p.prog);
        end_msg(w, at);
    }
    if (p.has & HAS_COUNTERS)
    {
        if (!counters_valid(p.cnt))
            return 0;
        at = begin_msg(w, MSG_COUNTERS);
        put_counters(w, p.cnt);
        end_msg(w, at);
    }
    if (p.has & HAS_LEVEL_BLOCK)
    {
        if (!level_block_valid(p.blk))
            return 0;
        at = begin_msg(w, MSG_LEVEL_BLOCK);
        put_level_block(w, p.blk);
        end_msg(w, at);
    }
    if (p.has & HAS_LEVEL_STATE)
    {
        if (!level_state_valid(p.lst))
            return 0;
        at = begin_msg(w, MSG_LEVEL_STATE);
        put_level_state(w, p.lst);
        end_msg(w, at);
    }
    if (p.has & HAS_SAVE_PART)
    {
        if (!save_part_valid(p.part))
            return 0;
        at = begin_msg(w, MSG_SAVE_PART);
        put_save_part(w, p.part);
        end_msg(w, at);
    }
    if (p.has & HAS_GHOST)
    {
        if (!ghost_msg_valid(p.ghost))
            return 0;
        at = begin_msg(w, MSG_GHOST);
        w.u16(p.ghost.id);
        w.u16(p.ghost.ack);
        w.bytes(p.ghost.data, p.ghost.len);
        end_msg(w, at);
    }
    if (p.has & HAS_BOWLS)
    {
        if (!bowls_valid(p.bowls))
            return 0;
        at = begin_msg(w, MSG_BOWLS);
        put_bowls(w, p.bowls);
        end_msg(w, at);
    }
    return w.ok ? w.len : 0;
}

void encode_data_header(uint8_t out[kDataHeader], const DataHeader& h)
{
    Writer w(out, kDataHeader);
    w.u8(PKT_DATA);
    w.u32(h.session_id);
    w.u32(h.seq);
    w.u32(h.ack);
    w.u32(h.ack_bits);
}

bool parse_data_header(const uint8_t* d, size_t n, DataHeader* h)
{
    if (n < kDataHeader + kTagSize || n > kMaxDatagram) return false;
    Reader r(d, kDataHeader);
    if (r.u8() != PKT_DATA) return false;
    h->session_id = r.u32();
    h->seq = r.u32();
    h->ack = r.u32();
    h->ack_bits = r.u32();
    return r.done() && h->session_id != 0;
}

} // namespace iNet
