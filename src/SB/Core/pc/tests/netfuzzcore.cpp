// PC-only, co-op: the network fuzz targets (netfuzzcore.h).
#include "netfuzzcore.h"

#include "iCoopLocalCore.h"
#include "iNetCrypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace iNet {

void fuzz_fail(const char* what)
{
    fprintf(stderr, "FUZZ INVARIANT BROKEN: %s\n", what);
    fflush(stderr);
    abort();
}

#define CHECK(c)                     \
    do                               \
    {                                \
        if (!(c)) fuzz_fail(#c);     \
    } while (0)

static void check_float(float f, float limit) { CHECK(f == f && f >= -limit && f <= limit); }

static void check_local_line(void* ctx, bool ok, const iLocal::Line& l)
{
    (*(size_t*)ctx)++;
    if (ok) CHECK(l.kind == iLocal::LINE_QUIT || (l.kind == iLocal::LINE_HELLO && l.port >= 1024 && iLocal::code_valid(l.code)));
}

static bool starts_ci(const std::string& s, const char* prefix)
{
    size_t n = strlen(prefix);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++)
        if (toupper((unsigned char)s[i]) != toupper((unsigned char)prefix[i])) return false;
    return true;
}

static void validate_snapshot(const Snapshot& s)
{
    CHECK(scene_valid(s.scene));
    CHECK(s.things >= 1 && s.things <= kMaxNetIds);
    CHECK(s.seq != 0);
    CHECK(s.base == 0 || (s.seq - s.base >= 1 && s.seq - s.base <= kSnapBaseWindow));
    CHECK((s.flags & ~SNAP_FLAG_MASK) == 0);
    CHECK(s.count <= kMaxSnapEntries);
    for (unsigned i = 0; i < s.count; i++)
    {
        const SnapEntry& e = s.e[i];
        CHECK(e.id < s.things);
        CHECK(i == 0 || e.id > s.e[i - 1].id);
        CHECK(e.mask != 0 && (e.mask & ~SE_MASK) == 0);
        if (e.mask & SE_POS)
            for (int k = 0; k < 3; k++) check_float(e.pos[k], kWorldLimit);
        if (e.mask & SE_ROT)
        {
            bool any = false;
            for (int k = 0; k < 4; k++)
            {
                CHECK(e.rot[k] != -32768);
                any = any || e.rot[k] != 0;
            }
            CHECK(any);
        }
        if (e.mask & SE_ANIM)
        {
            check_float(e.anim_time, kAnimTimeLimit);
            CHECK(e.anim_time >= 0.0f);
        }
        if (e.mask & SE_FLAGS) CHECK((e.flags & ~WF_MASK) == 0);
    }
    CHECK(snapshot_size(s) <= kMaxPayload);
}

void validate_payload(const Payload& p, Role from)
{
    CHECK((p.has & ~HAS_ALL) == 0);
    if (p.has & HAS_HOST_ONLY) CHECK(from == Role::Host);
    if (p.has & HAS_GUEST_ONLY) CHECK(from == Role::Client);
    if (p.has & HAS_SNAPSHOT) validate_snapshot(p.snap);
    if (p.has & HAS_SNAP_ACK) CHECK(p.snap_ack != 0);
    if (p.has & HAS_PSTATE)
    {
        const PlayerState& s = p.pstate;
        CHECK(s.slot < kMaxPlayers);
        // Protocol 9: at the title, scene 0 and no other flag; else a level.
        if (s.flags & PS_TITLE)
            CHECK(s.flags == PS_TITLE && s.scene == 0);
        else
            CHECK(scene_valid(s.scene));
        CHECK(s.character < CHAR_END);
        CHECK((s.flags & ~PS_FLAG_MASK) == 0);
        // Protocol 20: only the host runs a talk the other sees.
        if (s.flags & PS_TALK) CHECK(from == Role::Host);
        for (int i = 0; i < 3; i++) check_float(s.pos[i], kWorldLimit);
        check_float(s.anim_time, kAnimTimeLimit);
        CHECK(s.anim_time >= 0.0f);
        CHECK(s.health <= kPlayerHealthMax);
        CHECK(s.model < kModelEnd || s.model == kModelUnknown);
        // Protocol 19: rot all zero (none) or no part of -32768; lean any.
        for (int i = 0; i < 4; i++) CHECK(s.rot[i] != -32768);
    }
    if (p.has & HAS_DISCONNECT) CHECK(p.disconnect_reason >= 1 && p.disconnect_reason < DC_END);
    if (p.has & HAS_STALL) CHECK(p.stall_ms != 0);
    // M3: every event's own rules, checked here field by field (not with the
    // parser's event_valid), and the pickup bits.
    if (p.has & HAS_EVENT)
    {
        CHECK(p.ev_count >= 1 && p.ev_count <= kMaxEventsPerMsg);
        for (unsigned i = 0; i < p.ev_count; i++)
        {
            const GameEvent& e = p.ev[i];
            CHECK(e.rel_id == (uint16_t)(p.ev_first + i));
            CHECK(scene_valid(e.scene) || ((e.type == EV_LOOK || e.type == EV_EXTRAS) && e.scene == 0));
            switch (e.type)
            {
            case EV_HIT:
                CHECK(from == Role::Client);
                CHECK(e.id < kMaxNetIds && e.kind >= ATK_SIDE && e.kind < ATK_END);
                CHECK(e.level >= kPowerupMin && e.level <= kPowerupMax);
                for (int k = 0; k < 3; k++)
                {
                    CHECK(e.dir[k] != -32768);
                    check_float(e.pos[k], kWorldLimit);
                }
                break;
            case EV_DAMAGE:
                CHECK(from == Role::Host);
                CHECK(e.id < kMaxNetIds || e.id == kNoThing);
                CHECK(e.kind < DK_END && e.level >= 1 && e.level <= kPlayerHealthMax);
                CHECK(e.kind == DK_FROM ? e.sub < kDamageSubEnd : e.sub == 0);
                for (int k = 0; k < 3; k++)
                    check_float(e.pos[k], e.kind == DK_FROM ? kWorldLimit : (e.kind == DK_PUSH ? kPushLimit : 0.0f));
                break;
            case EV_PICKUP:
                CHECK(from == Role::Client && e.id < kMaxPickups && e.kind < PW_END);
                break;
            case EV_GRANT:
                CHECK(from == Role::Host && e.id < kMaxPickups && e.kind >= GR_YOURS && e.kind < GR_END);
                break;
            // Protocol 7
            case EV_UPGRADE:
                CHECK(from == Role::Client && e.kind >= UPG_TAUGHT && e.kind < UPG_END);
                CHECK(e.sub < (e.kind == UPG_TAUGHT ? kMoves : kPowerUps));
                break;
            case EV_UPGRADE_ACK:
                CHECK(from == Role::Host && e.kind >= UPG_TAUGHT && e.kind < UPG_END);
                CHECK(e.sub < (e.kind == UPG_TAUGHT ? kMoves : kPowerUps));
                CHECK(e.level >= GR_YOURS && e.level < GR_END);
                break;
            // M4
            case EV_LEVEL:
            case EV_GO:
                CHECK(from == Role::Host && scene_valid(e.scene));
                break;
            case EV_READY:
                CHECK(from == Role::Client && scene_valid(e.scene));
                break;
            case EV_SHOW:
                CHECK(from == Role::Host && e.id < kMaxShows && e.kind >= SHOW_CUTSCENE_START && e.kind < SHOW_END);
                CHECK(e.kind == SHOW_CUTSCENE_START ? (e.level & ~SHOWF_MASK) == 0 : e.level == 0);
                break;
            case EV_LOOK:
                CHECK(e.kind < CHAR_END && e.level < kCostumeChoices && e.sub < kCostumeChoices);
                break;
            // Protocol 9
            case EV_LEVEL_STATE_REQ:
                CHECK(from == Role::Client && e.id != 0 && scene_valid(e.scene));
                break;
            case EV_LEVEL_STATE_ACK:
                CHECK(from == Role::Client && e.id != 0 && scene_valid(e.scene) &&
                      (e.kind == LBA_TAKEN || e.kind == LBA_REFUSED));
                break;
            case EV_PRESS:
                CHECK(from == Role::Client && scene_valid(e.scene) && e.id < kMaxStateThings);
                CHECK(e.bits != 0 && (e.bits & ~0x281FFu) == 0);
                for (int k = 0; k < 3; k++)
                    check_float(e.pos[k], kWorldLimit);
                break;
            case EV_PRESS_ACK:
                CHECK(from == Role::Host && scene_valid(e.scene) && e.id < kMaxStateThings);
                CHECK(e.kind >= PRA_DONE && e.kind < PRA_END);
                break;
            // Protocol 15
            case EV_THING_HIT:
                CHECK(from == Role::Client && scene_valid(e.scene) && e.kind >= HE_HIT && e.kind < HE_END);
                CHECK(e.level == THT_WORLD ? e.id < kMaxNetIds : (e.level == THT_STATE && e.id < kMaxStateThings));
                for (int k = 0; k < 3; k++)
                    check_float(e.pos[k], kWorldLimit);
                break;
            // Protocol 16
            case EV_TALK:
                CHECK(scene_valid(e.scene) && e.id < kMaxTalks && e.kind >= TALK_START && e.kind < TALK_END);
                // Protocol 21: the guest's only one is TALK_ASK, never the host's.
                CHECK((e.kind == TALK_ASK) == (from == Role::Client));
                if (e.kind == TALK_ASK)
                    CHECK(e.bits != 0 && e.level == 0); // its text's asset ID
                else if (e.kind == TALK_START)
                    CHECK(e.level == 0); // `bits`: its text's asset ID (protocol 20)
                else if (e.kind == TALK_STEP)
                    CHECK(e.bits >= 1 && e.bits <= kMaxTalkSteps && (e.level & ~TALKF_MASK) == 0);
                else
                    CHECK(e.bits <= kMaxTalkSteps && e.level == 0);
                break;
            case EV_MOVIE:
                CHECK(from == Role::Host && scene_valid(e.scene) && e.id != 0 && e.id < kMaxMovies &&
                      e.kind >= MOVIE_START && e.kind < MOVIE_END);
                break;
            // Protocol 19
            case EV_HIT_ANSWER:
                CHECK(from == Role::Host && scene_valid(e.scene) && e.id < kMaxNetIds);
                CHECK(e.kind == HA_BROKEN || e.kind == HA_WHOLE);
                break;
            case EV_JOIN_REQ:
                CHECK(from == Role::Client && e.id != 0 && scene_valid(e.scene));
                break;
            case EV_JOIN_ACK:
                CHECK(from == Role::Client && e.id != 0 && scene_valid(e.scene) &&
                      (e.kind == LBA_TAKEN || e.kind == LBA_REFUSED));
                break;
            // Protocol 10
            case EV_EXTRAS:
            {
                CHECK(from == Role::Host && e.kind <= 7 && e.level <= 7);
                // Protocol 12: the cheats record's version, port word and multiplier.
                {
                    const uint32_t version = (uint32_t)e.cheats[0] | (uint32_t)e.cheats[1] << 8 |
                                             (uint32_t)e.cheats[2] << 16 | (uint32_t)e.cheats[3] << 24;
                    const uint32_t port = (uint32_t)e.cheats[4] | (uint32_t)e.cheats[5] << 8 |
                                          (uint32_t)e.cheats[6] << 16 | (uint32_t)e.cheats[7] << 24;
                    const uint32_t mult = (uint32_t)e.cheats[20] | (uint32_t)e.cheats[21] << 8 |
                                          (uint32_t)e.cheats[22] << 16 | (uint32_t)e.cheats[23] << 24;
                    // Protocol 13: the challenges word.
                    const uint32_t ch = (uint32_t)e.cheats[24] | (uint32_t)e.cheats[25] << 8 |
                                        (uint32_t)e.cheats[26] << 16 | (uint32_t)e.cheats[27] << 24;
                    // Protocol 14: the record's switches and values.
                    const uint32_t sw = (uint32_t)e.cheats[28] | (uint32_t)e.cheats[29] << 8 |
                                        (uint32_t)e.cheats[30] << 16 | (uint32_t)e.cheats[31] << 24;
                    const uint32_t val = (uint32_t)e.cheats[32] | (uint32_t)e.cheats[33] << 8 |
                                         (uint32_t)e.cheats[34] << 16 | (uint32_t)e.cheats[35] << 24;
                    const uint32_t spring = (port & kCheatsSpringMask) >> kCheatsSpringShift;
                    CHECK(version == kCheatsVersion && (port & ~(uint32_t)kCheatsPortBits) == 0 &&
                          (spring == 0 || (spring >= 5 && spring <= 50)) && mult <= 2 &&
                          (ch & ~(uint32_t)kCheatsChallengeBits) == 0 && (ch & 7u) <= 4 &&
                          (sw & ~(uint32_t)kCheatsSwitchBits) == 0 && (val & 3u) <= 2 &&
                          ((val >> 2) & 3u) <= 1 && ((val >> 4) & 3u) <= 2 &&
                          ((val >> 8) & 0x7Fu) <= 99 && (val & ~(uint32_t)kCheatsValueBits) == 0);
                    // Protocol 14: the player options word.
                    const uint32_t fog = (e.bits & kPlayerOptsFoggerMask) >> kPlayerOptsFoggerShift;
                    CHECK((e.bits & ~(uint32_t)kPlayerOptsBits) == 0 &&
                          (fog == 0 || (fog >= 25 && fog <= 400 && fog != 100)));
                }
                // The guest's inbox takes exactly what the parser let through.
                ExtrasInbox in;
                extras_inbox_reset(&in);
                CHECK(extras_inbox_take(&in, e) && in.known && in.now == e.kind && in.at_load == e.level &&
                      in.scene == e.scene && !extras_inbox_take(&in, e));
                break;
            }
            default:
                fuzz_fail("an event of no known type was accepted");
            }
        }
    }
    if (p.has & HAS_PICKUPS)
    {
        CHECK(from == Role::Host);
        CHECK(scene_valid(p.pick.scene) && p.pick.count >= 1 && p.pick.count <= kMaxPickups);
        for (unsigned i = p.pick.count; i < kMaxPickups; i++)
        {
            CHECK(((p.pick.bits[i >> 3] >> (i & 7)) & 1) == 0);
            CHECK(((p.pick.avail[i >> 3] >> (i & 7)) & 1) == 0);
        }
        for (unsigned i = 0; i < kMaxPickups / 8; i++)
            CHECK((p.pick.bits[i] & p.pick.avail[i]) == 0);
    }
    if (p.has & HAS_PROGRESS)
    {
        CHECK(from == Role::Host);
        const Progress& g = p.prog;
        CHECK(g.tokens <= kMaxTokens && g.range <= kMaxRangeIdx &&
              g.unused <= kMaxRange && g.spent <= (int)kMaxRange && g.spent >= -(int)kMaxRange &&
              g.chests <= kMaxChests);
        for (unsigned i = 0; i < kPowerUps; i++)
            CHECK(g.powerup[i] <= (i < kMoves ? 2 : 3));
    }
    if (p.has & HAS_COUNTERS)
    {
        CHECK(from == Role::Host);
        const Counters& c = p.cnt;
        CHECK(scene_valid(c.scene) && c.counters <= kMaxCounters && c.boxes <= kMaxTextBoxes &&
              (c.counters || c.boxes) && c.count <= c.counters);
        for (unsigned i = 0; i < c.count; i++)
        {
            CHECK(c.e[i].index < c.counters && (i == 0 || c.e[i].index > c.e[i - 1].index));
            CHECK(c.e[i].value <= (int)kCounterLimit && c.e[i].value >= -(int)kCounterLimit);
        }
        for (unsigned i = 0; i < kMaxTextBoxes; i++)
            CHECK(c.text[i] <= (i < c.boxes ? kMaxBoxTexts : 0u));
    }
    if (p.has & HAS_LEVEL_BLOCK)
    {
        // Protocol 9: only the host's, for a level and a request; with a
        // block its first bit set, without one nothing in it.
        CHECK(from == Role::Host);
        const LevelBlock& b = p.blk;
        CHECK(scene_valid(b.scene) && b.req != 0 && (b.flags & ~LB_FLAG_MASK) == 0);
        if (b.flags & LB_HAS)
        {
            CHECK(b.w[0] & 1u);
        }
        else
        {
            for (size_t i = 0; i < kBlockWords; i++)
                CHECK(b.w[i] == 0);
        }
    }
    if (p.has & HAS_LEVEL_STATE)
    {
        // Protocol 9: only the host's; a table of 1..2048 things, a part
        // within it, a sequence number, no bit past the part's last thing.
        CHECK(from == Role::Host);
        const LevelState& s = p.lst;
        CHECK(scene_valid(s.scene) && s.things >= 1 && s.things <= kMaxStateThings && s.seq != 0);
        unsigned parts = (s.things + 1023u) / 1024u;
        CHECK(s.part < parts && parts <= kStateParts);
        unsigned n = s.things - 1024u * s.part;
        if (n > 1024u)
            n = 1024u;
        for (unsigned f = 0; f < SF_COUNT; f++)
            for (unsigned i = n; i < (n + 7u) / 8u * 8u; i++)
                CHECK(!(s.bits[f][i / 8] & (1u << (i % 8))));
    }
    if (p.has & HAS_GHOST)
    {
        // Protocol 14: either side's; an acknowledgement alone has no number,
        // and a message is one the ghost's own decoders take.
        const GhostMsg& g = p.ghost;
        CHECK(g.len <= kGhostMsgMax && ghost_msg_valid(g));
        CHECK(g.len > 0 ? ghost_body_valid(g.data, g.len) : g.id == 0);
    }
    if (p.has & HAS_BOWLS)
    {
        // Protocol 18: either side's; 1 to 32 balls in ascending numbers, the flags' rules (the
        // lightning ball upgraded and not popped, one at most), places within the world, turns
        // not all zero and without -32768, zaps only with the lightning ball, none -32768; at
        // most 16 popped.
        const Bowls& b = p.bowls;
        CHECK(scene_valid(b.scene) && b.count >= 1 && b.count <= kMaxBowlBalls && b.zaps <= kMaxBowlZaps);
        unsigned lightning = 0, popped = 0;
        for (unsigned i = 0; i < b.count; i++)
        {
            const BowlBall& e = b.b[i];
            CHECK((e.flags & ~BB_MASK) == 0);
            if (e.flags & BB_LIGHTNING)
            {
                CHECK((e.flags & BB_UPGRADED) && !(e.flags & BB_POPPED));
                lightning++;
            }
            if (e.flags & BB_POPPED) popped++;
            if (i > 0) CHECK(e.serial > b.b[i - 1].serial);
            for (int k = 0; k < 3; k++) check_float(e.pos[k], kWorldLimit);
            bool any = false;
            for (int k = 0; k < 4; k++)
            {
                CHECK(e.rot[k] != -32768);
                any = any || e.rot[k] != 0;
            }
            CHECK(any);
        }
        CHECK(lightning <= 1 && (b.zaps == 0 || lightning == 1) && popped <= kMaxBowlPops);
        for (unsigned i = 0; i < b.zaps; i++)
            for (int k = 0; k < 3; k++) CHECK(b.zap[i][k] != -32768);
        CHECK(bowls_msg_size(b) <= kMaxPayload);
    }
    if (p.has & HAS_SAVE_PART)
    {
        // Protocol 9: only the host's, for a request and a level; the progress
        // part 82 words (no layout), the counters part 100; the client's first
        // bit set and nothing past its words.
        CHECK(from == Role::Host);
        const SavePart& t = p.part;
        CHECK(t.req != 0 && scene_valid(t.scene) && (t.part == SP_PLYR || t.part == SP_CNTR));
        size_t words = t.part == SP_PLYR ? 82u : 100u;
        CHECK(t.part != SP_PLYR || t.layout == 0);
        CHECK(t.w[0] & 1u);
        for (size_t i = words; i < kSavePartMaxWords; i++)
            CHECK(t.w[i] == 0);
    }
}

// Protocol 9: a hostile host's block through the guest's checker, with a
// level of any kinds: the checker stays inside the block, says where a fault
// is, and a block it passes passes again unchanged after its own clearing
// (the teleport boxes' player state), with the same dispatchers.
uint64_t fuzz_block_check(const uint8_t* d, size_t n)
{
    static uint32_t w[kBlockWords], again[kBlockWords];
    static PersistThing t[600];
    static uint8_t on[600], on2[600];
    size_t things = n > 0 ? (d[0] * 3u) % 600u : 0;
    // Half the time only the kinds with no value to check, so the walk often
    // reaches the end and the accepting path.
    static const uint8_t plain[5] = { PK_NONE, PK_BASE, PK_DISPATCHER, PK_ENT, PK_BUTTON };
    bool onlyPlain = n > 0 && (d[0] & 2);
    for (size_t i = 0; i < things; i++)
    {
        uint8_t k = n > 1 + i ? d[1 + i] : (uint8_t)i;
        t[i].kind = onlyPlain ? plain[k % 5] : (uint8_t)(k % (PK_END + 1)); // PK_END: no known kind
        t[i].type = k;
        t[i].id = (uint32_t)i * 2654435761u;
        t[i].most = (float)(k & 15);
    }
    memset(w, 0, sizeof w);
    size_t from = n > 1 + things ? 1 + things : n;
    memcpy(w, d + from, n - from > sizeof w ? sizeof w : n - from);
    if (n > 2)
        w[0] |= d[n - 1] & 1; // the first bit: there is a block, most of the time
    if (n > 0 && (d[0] & 1))
    {
        w[0] &= 1u; // the screen offsets 0 (bits 1-64)
        w[1] = 0;
        w[2] &= ~1u;
    }
    size_t at = 9999, bits = 0;
    uint8_t f = block_check(w, t, things, on, &at, &bits);
    CHECK(f < BF_END && at <= things);
    if (f != BF_OK)
    {
        CHECK(at < things || f == BF_EXISTS || f == BF_OFFSET);
        return 0;
    }
    CHECK(at == things && bits >= 65);
    memcpy(again, w, sizeof w);
    size_t at2 = 0, bits2 = 0;
    CHECK(block_check(again, t, things, on2, &at2, &bits2) == BF_OK && bits2 == bits &&
          !memcmp(again, w, sizeof w) && !memcmp(on, on2, things));
    for (size_t i = 0; i < things; i++)
        CHECK(on[i] <= 1 && (t[i].kind == PK_DISPATCHER || on[i] == 0));
    return 1;
}

// Protocol 9: a hostile host's state table part through the guest's rule,
// with any of its own values: only the fields a thing's kind uses come due,
// exactly those that differ from what the rule compares with (this game's
// own values in full, the last seen otherwise), nothing due before is
// dropped, the host's values are kept as seen, and nothing past the part's
// things is touched.
uint64_t fuzz_state_due(const uint8_t* d, size_t n)
{
    static LevelState in;
    static uint8_t use[kStatePartThings + 8], cur[kStatePartThings + 8], seen[kStatePartThings + 8],
        due[kStatePartThings + 8], seen0[kStatePartThings + 8], due0[kStatePartThings + 8];
    memset(&in, 0, sizeof in);
    uint8_t h0 = n > 0 ? d[0] : 0, h1 = n > 1 ? d[1] : 0;
    in.things = (uint16_t)(1 + ((h0 | h1 << 8) % kMaxStateThings));
    in.part = (uint8_t)((h1 >> 7) & 1);
    if (in.part >= level_state_parts(in.things))
        in.part = 0;
    bool full = (h0 & 1) != 0;
    unsigned m = level_state_part_size(in.things, in.part);
    CHECK(m >= 1 && m <= kStatePartThings);
    size_t at = 2;
    for (unsigned f = 0; f < SF_COUNT; f++)
        for (unsigned k = 0; k < kStatePartThings / 8; k++)
            in.bits[f][k] = at < n ? d[at++] : (uint8_t)(k * 37 + f);
    for (unsigned i = 0; i < kStatePartThings + 8; i++)
    {
        uint8_t x = n > 0 ? d[(i * 7 + 3) % n] : (uint8_t)i;
        use[i] = (uint8_t)(x * 13);
        cur[i] = (uint8_t)(x ^ 0x5A);
        seen[i] = (uint8_t)(x * 3 + 1);
        due[i] = (uint8_t)((x & 0x80) ? x & 0x1F : 0);
    }
    memcpy(seen0, seen, sizeof seen);
    memcpy(due0, due, sizeof due);
    unsigned got = level_state_due(in, full, use, cur, seen, due);
    unsigned want = 0;
    for (unsigned i = 0; i < kStatePartThings + 8; i++)
    {
        if (i >= m)
        {
            CHECK(seen[i] == seen0[i] && due[i] == due0[i]);
            continue;
        }
        uint8_t host = level_state_get(in, i);
        CHECK(host <= kStateFieldMask && seen[i] == host);
        uint8_t dd = (uint8_t)((host ^ (full ? cur[i] : seen0[i])) & use[i] & kStateFieldMask);
        CHECK(due[i] == (uint8_t)(due0[i] | dd));
        want += dd != 0 ? 1 : 0;
    }
    CHECK(got == want);
    return got > 0 ? 1 : 0;
}

// Protocol 9: a hostile guest's press (any attack bits the parser lets
// through, any place) and any facts of the host's game through the host's
// rule: the answer is one of the rule's, the first check that fails in the
// rule's order, and PRA_DONE exactly when every check holds (NaN and
// infinite distances never pass).
uint64_t fuzz_press(const uint8_t* d, size_t n)
{
    uint8_t b[40];
    memset(b, 0, sizeof b);
    memcpy(b, d, n < sizeof b ? n : sizeof b);
    GameEvent e;
    memset(&e, 0, sizeof e);
    e.type = EV_PRESS;
    e.scene = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
    e.id = (uint16_t)((b[0] | b[1] << 8) % kMaxStateThings);
    uint32_t bits;
    memcpy(&bits, b + 2, 4);
    // Half the time one or two bits of a press, as the game sends them.
    e.bits = (b[38] & 1) ? (bits & 0x281FFu) : (1u << (bits % 18)) & 0x281FFu;
    if (e.bits == 0)
        e.bits = PB_MELEE;
    CHECK(event_valid(e, Role::Client));
    PressFacts f;
    memset(&f, 0, sizeof f);
    uint8_t flags = b[6];
    f.level = (flags & 1) || (b[39] & 1); // mostly true, so the later checks are reached
    f.in_table = (flags & 2) || (b[39] & 2);
    f.button = (flags & 4) || (b[39] & 4);
    memcpy(&f.takes, b + 7, 4);
    if (b[39] & 8)
        f.takes |= e.bits;
    f.character = (uint8_t)(b[11] % 3); // SpongeBob, Patrick, or none
    f.on = (flags & 8) || (b[39] & 16);
    f.shown = (flags & 16) || (b[39] & 16);
    f.solid = (flags & 32) || (b[39] & 16);
    f.state = (b[12] & 0x80) ? 0u : (uint32_t)(b[12] % 6);
    memcpy(&f.said, b + 13, 4);
    memcpy(&f.reach, b + 17, 4);
    if (b[39] & 32)
    {
        f.said = (float)(b[13] % 12);
        f.reach = (float)(b[17] % 160);
    }
    f.placed = !(b[21] & 0x80) || (b[39] & 128);
    f.rate = (flags & 64) || (b[39] & 64);
    uint8_t a = press_answer(e, f);
    CHECK(a >= PRA_DONE && a < PRA_END);
    CHECK(press_answer_text(a) != NULL);
    float r = press_reach(e.bits);
    CHECK(r >= 0.0f && r <= 150.0f);
    bool attack = press_bits_ok(e.bits, f.character) && (e.bits & f.takes) != 0;
    bool place = f.placed && f.said >= 0.0f && f.said <= kPressSaidSlack;
    bool reach = f.reach >= 0.0f && f.reach <= r + kPressSlack;
    uint8_t want = !f.level ? PRA_LEVEL :
                   !(f.in_table && f.button) ? PRA_NOT_BUTTON :
                   !attack ? PRA_ATTACK :
                   !(f.on && f.shown && f.solid) ? PRA_OFF :
                   f.state != 0 ? PRA_PRESSED :
                   !place ? PRA_PLACE :
                   !reach ? PRA_REACH :
                   !f.rate ? PRA_RATE : PRA_DONE;
    CHECK(a == want);
    if (f.character > 1)
        CHECK(a != PRA_DONE);
    return a == PRA_DONE ? 1 : 0;
}

// Protocol 9: the guest's mailboxes (iCoop.cpp's I/O thread keeps them by
// these rules) against a model of the rules, through any sequence of the
// host's blocks, save parts and state parts (two levels, a few request
// numbers, valid or not, copies, older state parts, numbers that wrap) and
// the game thread's waits and takes: a block or a part is taken only for the
// request waited on at that time, its first copy, once; a state part only
// when newer than the last of its part; nothing taken is ever not valid.
uint64_t fuzz_inbox(const uint8_t* d, size_t n)
{
    static BlockInbox bi;
    static PartInbox pi;
    static StateInbox si;
    block_inbox_reset(&bi);
    part_inbox_reset(&pi);
    state_inbox_reset(&si);
    static const uint32_t kScenes[3] = { 'B' | 'B' << 8 | '0' << 16 | '2' << 24, 'P' | 'T' << 8 | '0' << 16 | '1' << 24,
                                         0 };
    // The model.
    uint32_t want_s = 0, taken_s = 0, first_tag = 0;
    uint16_t want_r = 0, taken_r = 0;
    bool have = false;
    uint16_t p_want = 0, p_taken = 0;
    bool p_have[SP_END] = {};
    uint32_t p_tag[SP_END] = {};
    bool s_known[kStateParts] = {}, s_have[kStateParts] = {};
    uint32_t s_seq[kStateParts] = {};
    uint64_t took = 0;
    static LevelBlock b, gb;
    static SavePart sp, gp, gc;
    static LevelState st, gs;
    for (size_t i = 0; i + 1 < n; i += 2)
    {
        uint8_t op = d[i], a = d[i + 1];
        uint32_t tag = 0x1000u + (uint32_t)i;
        switch (op % 8)
        {
        case 0: // the game thread waits on a block (or on none)
            want_s = kScenes[a % 3];
            want_r = want_s != 0 ? (uint16_t)((a >> 2) & 3) : 0;
            block_inbox_expect(&bi, want_s, want_r);
            have = false;
            break;
        case 1: // a block comes
        {
            memset(&b, 0, sizeof b);
            b.scene = kScenes[a % 3];
            b.req = (uint16_t)((a >> 2) & 3);
            b.flags = (a & 0x40) ? LB_HAS : 0;
            if (a & 0x80)
                b.flags |= 0x02;
            if (b.flags & LB_HAS)
            {
                b.w[0] = (a & 0x20) ? 1u : 0u;
                b.w[1] = tag;
            }
            bool valid = level_block_valid(b);
            uint8_t want = !valid ? IN_UNASKED :
                           (want_s != 0 && b.scene == want_s && b.req == want_r) ? (have ? IN_AGAIN : IN_TAKEN) :
                           (taken_s != 0 && b.scene == taken_s && b.req == taken_r) ? IN_AGAIN :
                                                                                      IN_UNASKED;
            uint8_t r = block_inbox_offer(&bi, b);
            CHECK(r == want);
            if (r == IN_TAKEN)
            {
                have = true;
                first_tag = b.w[1];
            }
            break;
        }
        case 2: // the game thread takes the block
        {
            bool ok = block_inbox_take(&bi, &gb);
            CHECK(ok == (have && want_s != 0));
            if (ok)
            {
                CHECK(gb.scene == want_s && gb.req == want_r && level_block_valid(gb) && gb.w[1] == first_tag);
                taken_s = want_s;
                taken_r = want_r;
                want_s = 0;
                want_r = 0;
                have = false;
                took++;
            }
            break;
        }
        case 3: // the game thread waits on save parts (or on none)
            p_want = (uint16_t)(a & 3);
            part_inbox_expect(&pi, p_want);
            p_have[SP_PLYR] = p_have[SP_CNTR] = false;
            break;
        case 4: // a save part comes
        {
            memset(&sp, 0, sizeof sp);
            sp.part = (uint8_t)(a % 3); // 2: not a part
            sp.req = (uint16_t)((a >> 2) & 3);
            sp.scene = kScenes[(a >> 4) & 1];
            sp.layout = sp.part == SP_CNTR ? 0x7A5C0127u : 0;
            sp.w[0] = (a & 0x80) ? 0u : 1u;
            sp.w[1] = tag;
            bool valid = save_part_valid(sp) && sp.part < SP_END;
            uint8_t want = !valid                               ? IN_UNASKED :
                           (p_want != 0 && sp.req == p_want)   ? (p_have[sp.part] ? IN_AGAIN : IN_TAKEN) :
                           (p_taken != 0 && sp.req == p_taken) ? IN_AGAIN :
                                                                 IN_UNASKED;
            uint8_t r = part_inbox_offer(&pi, sp);
            CHECK(r == want);
            if (r == IN_TAKEN)
            {
                p_have[sp.part] = true;
                p_tag[sp.part] = tag;
            }
            break;
        }
        case 5: // the game thread takes the parts
        {
            bool ok = part_inbox_take(&pi, &gp, &gc);
            CHECK(ok == (p_want != 0 && p_have[SP_PLYR] && p_have[SP_CNTR]));
            if (ok)
            {
                CHECK(gp.part == SP_PLYR && gc.part == SP_CNTR && gp.req == p_want && gc.req == p_want &&
                      gp.w[1] == p_tag[SP_PLYR] && gc.w[1] == p_tag[SP_CNTR] && save_part_valid(gp) &&
                      save_part_valid(gc));
                p_taken = p_want;
                p_want = 0;
                p_have[SP_PLYR] = p_have[SP_CNTR] = false;
                took++;
            }
            break;
        }
        case 6: // a state part comes
        {
            memset(&st, 0, sizeof st);
            st.scene = kScenes[0];
            st.table = 0x5A7E7AB1;
            st.part = (uint8_t)((a >> 1) & 1);
            st.things = (a & 1) ? 1500 : 600; // one part only: part 1 is past it
            st.seq = (a & 0x80) ? 0xFFFFFFF0u + ((a >> 2) & 15) : (uint32_t)((a >> 2) & 15);
            level_state_put(&st, 0, (uint8_t)(a & kStateFieldMask));
            bool valid = level_state_valid(st) && st.part < kStateParts;
            size_t k = st.part;
            uint8_t want = !valid ? IN_UNASKED : (s_known[k] && !frame_newer(st.seq, s_seq[k])) ? IN_AGAIN : IN_TAKEN;
            uint8_t r = state_inbox_offer(&si, st);
            CHECK(r == want);
            if (r == IN_TAKEN)
            {
                s_known[k] = s_have[k] = true;
                s_seq[k] = st.seq;
            }
            break;
        }
        default: // the game thread takes a state part
        {
            bool ok = state_inbox_take(&si, &gs);
            size_t k = s_have[0] ? 0 : 1;
            CHECK(ok == (s_have[0] || s_have[1]));
            if (ok)
            {
                CHECK(gs.part == k && gs.seq == s_seq[k] && level_state_valid(gs));
                s_have[k] = false;
                took++;
            }
            break;
        }
        }
    }
    return took > 0 ? 1 : 0;
}

// Protocol 9: a hostile host's save parts through the guest's checks. The
// progress part: a part that passes holds only values in the game's ranges
// (checked again here field by field from the bits), and passes again
// unchanged after its own clearing. The counters part, with any count of
// task counters: the checker says where a fault is, and a part that passes
// has no cheats left in it and passes again unchanged. Neither reads or
// writes past its part.
uint64_t fuzz_part_check(const uint8_t* d, size_t n)
{
    static uint32_t w[kSavePartMaxWords + 4], again[kSavePartMaxWords + 4];
    memset(w, 0, sizeof w);
    bool counters = n > 0 && (d[0] & 1);
    size_t words = counters ? kCntrWords : kPlyrWords;
    size_t from = n > 2 ? 2 : n;
    memcpy(w, d + from, n - from > 4 * words ? 4 * words : n - from);
    // Guard words past the part: never touched.
    for (size_t i = words; i < kSavePartMaxWords + 4; i++)
        w[i] = 0xA5A5A5A5u;
    if (n > 1 && (d[1] & 1))
        w[0] |= 1; // there is one, most of the time
    if (!counters)
    {
        // Half the time every value 0 (the bits the game never reads kept),
        // so the accepting path and the clearing past the values are reached.
        if (n > 1 && (d[1] & 2))
        {
            for (size_t i = 0; i < 47; i++)
                w[i] = 0;
            w[47] &= 0xFFFFFFFEu; // bit 1504, the last move's top bit; bits 1505 on are past the values
            w[0] |= 1;
        }
        PlyrValues v;
        size_t at = 99, bits = 0;
        uint8_t f = plyr_check(w, &v, &at, &bits);
        CHECK(f < PF_END && f != PF_COUNTER);
        for (size_t i = words; i < kSavePartMaxWords + 4; i++)
            CHECK(w[i] == 0xA5A5A5A5u);
        if (f != PF_OK)
        {
            CHECK(at < 20);
            return 0;
        }
        CHECK(at == 0 && bits == 1505);
        CHECK(v.tokens <= kMaxTokens && v.chest_total <= 1980 && v.chest_opened <= 1980);
        CHECK(v.spent <= 15 && v.spent >= -15);
        for (int i = 0; i < 20; i++)
            CHECK(v.chest[i] <= kMaxChests && v.level_pickups[i] <= kCounterLimit);
        for (unsigned i = 0; i < kPowerUps; i++)
            CHECK(v.powerup[i] <= (i < kMoves ? 2 : 3));
        for (size_t t = bits; t < 32 * words; t++)
            CHECK(!(w[t >> 5] & (1u << (t & 31))));
        memcpy(again, w, sizeof w);
        PlyrValues v2;
        CHECK(plyr_check(again, &v2, nullptr, nullptr) == PF_OK && !memcmp(again, w, sizeof w) &&
              !memcmp(&v, &v2, sizeof v));
        return 1;
    }
    size_t tasks = n > 1 ? (d[1] >> 1) % 140u : 0;
    if (n > 0 && (d[0] & 2))
    {
        // Every counter 0 (its state and count) and its enabled bit kept, so
        // the accepting path is reached; the cheats and the bits past kept.
        for (size_t c = 0; c < tasks; c++)
            for (size_t t = 1 + 25 * c + 1; t < 1 + 25 * (c + 1) && t < 32 * words; t++)
                w[t >> 5] &= ~(1u << (t & 31));
    }
    size_t at = 9999, bits = 0;
    uint8_t f = cntr_check(w, tasks, &at, &bits);
    CHECK(f < PF_END && (f == PF_OK || f == PF_EXISTS || f == PF_COUNTER));
    for (size_t i = words; i < kSavePartMaxWords + 4; i++)
        CHECK(w[i] == 0xA5A5A5A5u);
    if (f != PF_OK)
    {
        CHECK(f == PF_EXISTS ? at == tasks : at < tasks);
        return 0;
    }
    CHECK(at == tasks && bits == 1 + 25 * tasks + 32);
    // The cheats (the 32 bits after the counters), within the part: 0.
    for (size_t t = bits - 32; t < bits && t < 32 * words; t++)
        CHECK(!(w[t >> 5] & (1u << (t & 31))));
    for (size_t t = bits; t < 32 * words; t++)
        CHECK(!(w[t >> 5] & (1u << (t & 31))));
    memcpy(again, w, sizeof w);
    size_t bits2 = 0;
    CHECK(cntr_check(again, tasks, nullptr, &bits2) == PF_OK && bits2 == bits && !memcmp(again, w, sizeof w));
    return 1;
}

// --- in-memory transport ------------------------------------------------------

static void host_send(void* ctx, const NetAddr& to, const uint8_t* d, size_t n)
{
    FuzzRig* r = (FuzzRig*)ctx;
    CHECK(n <= kMaxDatagram);
    if (addr_equal(to, r->client_addr)) r->to_client.push_back({ r->host_addr, to, std::vector<uint8_t>(d, d + n) });
}

static void client_send(void* ctx, const NetAddr& to, const uint8_t* d, size_t n)
{
    FuzzRig* r = (FuzzRig*)ctx;
    CHECK(n <= kMaxDatagram);
    r->to_host.push_back({ r->client_addr, to, std::vector<uint8_t>(d, d + n) });
}

// What the host receives came from the guest, and the other way round.
// M3: what the I/O thread does with a hostile peer's events and
// acknowledgements (iCoop.cpp), on the rig's own reliable queues: nothing it
// sends can push them past their window or deliver an event twice.
static void fuzz_deliver(void* ctx, const Event& e)
{
    FuzzRig* r = (FuzzRig*)ctx;
    r->events_delivered++;
    if (e.type == EV_PRESS)
        r->presses_delivered++;
    if (e.type == EV_PRESS_ACK)
        r->press_acks_delivered++;
    // M4 (review): a hostile peer's level signals through the receiver's
    // keeping of them: only EV_READY and EV_GO are kept, each naming a level.
    {
        bool kept = level_signals_take(&r->levels, e);
        CHECK(kept == (e.type == EV_READY || e.type == EV_GO));
        CHECK(r->levels.ready_scene == 0 || scene_valid(r->levels.ready_scene));
        CHECK(r->levels.go_scene == 0 || scene_valid(r->levels.go_scene));
        CHECK(e.type != EV_LEVEL || r->levels.go_scene != e.scene);
    }
    // M4: a hostile peer's looks through the receiver's inbox, many at the
    // same moment: each one is taken (the newest is what is known), and what
    // is known stays in range.
    if (e.type == EV_LOOK)
    {
        look_inbox_take(&r->looks, e, r->now, NULL);
        r->looks_taken++;
        CHECK(r->looks.known && r->looks.character == e.kind && r->looks.costume[0] == e.level &&
              r->looks.costume[1] == e.sub && r->looks.scene == e.scene);
        CHECK(r->looks.character < CHAR_END && r->looks.costume[0] < kCostumeChoices &&
              r->looks.costume[1] < kCostumeChoices && r->looks.in_window <= kLooksPerSecond);
    }
}

static void reliable_side(FuzzRig* r, ReliableOut& out, ReliableIn& in, const Payload& p)
{
    if (p.has & HAS_REL_ACK)
    {
        uint16_t base0 = out.base;
        uint8_t count0 = out.count;
        bool ok = out.ack(p.rel_ack);
        CHECK(out.count <= count0 && out.count <= kRelWindow);
        CHECK(ok || (out.base == base0 && out.count == count0)); // a bad one changes nothing
    }
    if (p.has & HAS_EVENT)
    {
        for (unsigned i = 0; i < p.ev_count; i++)
        {
            uint16_t expect0 = in.expect;
            in.offer(p.ev[i], fuzz_deliver, r);
            CHECK((uint16_t)(in.expect - expect0) <= kRelWindow);
        }
    }
    // Keep a few of this side's own events waiting, so acknowledgements have
    // something to clear.
    while (out.count < 4)
    {
        Event e;
        memset(&e, 0, sizeof e);
        e.type = EV_PICKUP;
        out.push(e);
    }
}

// Protocol 14: a GHOST at one end of the link. A bad acknowledgement changes
// nothing; the receiving end takes only the next message, and moves by one.
static void ghost_side(FuzzRig* r, GhostOut& out, GhostIn& in, const Payload& p)
{
    if (!(p.has & HAS_GHOST))
        return;
    r->ghosts_delivered++;
    uint16_t base0 = out.base;
    uint8_t count0 = out.count;
    bool ok = ghost_out_ack(&out, p.ghost.ack);
    CHECK(out.count <= count0 && out.count <= kGhostWindow);
    CHECK(ok || (out.base == base0 && out.count == count0));
    uint16_t expect0 = in.expect;
    if (ghost_in_offer(&in, p.ghost))
    {
        CHECK(p.ghost.id == expect0 && in.expect == (uint16_t)(expect0 + 1) && p.ghost.len > 0);
        r->ghosts_taken++;
    }
    else
        CHECK(in.expect == expect0);
    // A few of this side's own waiting, so acknowledgements have something to clear.
    static const uint8_t want[10] = { 2, 'B', 'B', '0', '1', 2, 1, 2, 3, 4 };
    while (out.count < 4)
    {
        bool pushed = ghost_out_push(&out, want, sizeof want);
        CHECK(pushed);
        if (!pushed)
            break;
    }
}

static void host_on_payload(void* ctx, const Payload& p)
{
    validate_payload(p, Role::Client);
    FuzzRig* r = (FuzzRig*)ctx;
    r->payloads_seen++;
    if (p.has & HAS_SNAP_ACK) r->acks_delivered++;
    if (p.has & (HAS_EVENT | HAS_REL_ACK)) r->events_seen++;
    for (unsigned i = 0; (p.has & HAS_EVENT) && i < p.ev_count; i++)
    {
        r->presses_seen += p.ev[i].type == EV_PRESS ? 1 : 0;
        r->join_reqs_seen += p.ev[i].type == EV_JOIN_REQ ? 1 : 0;
        r->join_acks_seen += p.ev[i].type == EV_JOIN_ACK ? 1 : 0;
    }
    reliable_side(r, r->host_out, r->host_in, p);
    ghost_side(r, r->host_gout, r->host_gin, p);
}

static void client_on_payload(void* ctx, const Payload& p)
{
    validate_payload(p, Role::Host);
    FuzzRig* r = (FuzzRig*)ctx;
    r->payloads_seen++;
    if (p.has & HAS_COUNTERS)
        r->take_counters(p.cnt, (uint8_t)r->payloads_seen);
    if (p.has & HAS_SNAPSHOT) r->snapshots_delivered++;
    // Protocol 9: into the guest's mailboxes, as iCoop.cpp's I/O thread
    // does (waiting on what came every other time), and the game thread's
    // take: only what was waited on, valid.
    if (p.has & HAS_LEVEL_BLOCK)
    {
        r->blocks_delivered++;
        if (r->blocks_delivered & 1)
            block_inbox_expect(&r->blk_in, p.blk.scene, p.blk.req);
        if (block_inbox_offer(&r->blk_in, p.blk) == IN_TAKEN)
        {
            static LevelBlock got;
            CHECK(block_inbox_take(&r->blk_in, &got) && level_block_valid(got) && got.scene == p.blk.scene &&
                  got.req == p.blk.req);
            r->inbox_taken++;
        }
    }
    if (p.has & HAS_LEVEL_STATE)
    {
        r->states_delivered++;
        if (state_inbox_offer(&r->state_in, p.lst) == IN_TAKEN)
        {
            static LevelState got;
            CHECK(state_inbox_take(&r->state_in, &got) && level_state_valid(got) && got.seq == p.lst.seq);
            r->inbox_taken++;
        }
    }
    if (p.has & HAS_SAVE_PART)
    {
        r->parts_delivered++;
        if ((r->parts_delivered & 3) == 1)
            part_inbox_expect(&r->part_in, p.part.req);
        part_inbox_offer(&r->part_in, p.part);
        static SavePart gp, gc;
        if (part_inbox_take(&r->part_in, &gp, &gc))
        {
            CHECK(gp.part == SP_PLYR && gc.part == SP_CNTR && gp.req == gc.req && save_part_valid(gp) &&
                  save_part_valid(gc));
            r->inbox_taken++;
        }
    }
    for (unsigned i = 0; (p.has & HAS_EVENT) && i < p.ev_count; i++)
        r->press_acks_seen += p.ev[i].type == EV_PRESS_ACK ? 1 : 0;
    if (p.has & (HAS_EVENT | HAS_REL_ACK | HAS_PICKUPS)) r->events_seen++;
    reliable_side(r, r->client_out, r->client_in, p);
    ghost_side(r, r->client_gout, r->client_gin, p);
}

void FuzzRig::pump()
{
    for (int round = 0; round < 8 && (!to_host.empty() || !to_client.empty()); round++)
    {
        std::vector<Q> h;
        h.swap(to_host);
        for (Q& q : h) host.on_datagram(q.from, q.d.data(), q.d.size(), now);
        std::vector<Q> c;
        c.swap(to_client);
        for (Q& q : c) client.on_datagram(q.from, q.d.data(), q.d.size(), now);
    }
    to_host.clear();
    to_client.clear();
}

static const uint8_t kBuild[kBuildIdSize] = { 'f', 'u', 'z', 'z', 'b', 'u', 'i', 'l', 'd' };
static uint8_t sAssets[kHashSize];

// The fixed nonce the fuzzing finder asked with, and the seeds carry.
static const uint8_t kFuzzNonce[kDiscNonce] = { 0x5E, 0xED, 0xD1, 0x5C, 0x00, 0x01, 0x02, 0x03 };

static Offer fuzz_offer()
{
    Offer o;
    memset(&o, 0, sizeof o);
    o.disc_version = kDiscVersion;
    o.proto = kProtoVersion;
    memcpy(o.nonce, kFuzzNonce, kDiscNonce);
    memcpy(o.build, kBuild, kIdPrefix);
    o.game_port = kDefaultPort;
    o.instance = 0x12345678;
    o.platform = PLAT_WINDOWS;
    o.scene = 'B' | 'B' << 8 | '0' << 16 | '2' << 24;
    snprintf(o.name, sizeof o.name, "Host");
    return o;
}

bool FuzzRig::init()
{
    addr_parse("192.0.2.1:2171", 0, &host_addr);
    addr_parse("198.51.100.7:50000", 0, &client_addr);
    addr_parse("203.0.113.9:40000", 0, &strangers[0]);
    addr_parse("[2001:db8::5]:40001", 0, &strangers[1]);
    addr_parse("198.51.100.7:50001", 0, &strangers[2]); // same IP, other port
    // The home network, on 192.168.0.0/24.
    memset(&responder, 0, sizeof responder);
    responder.offer = fuzz_offer();
    const uint8_t home[4] = { 192, 168, 0, 116 };
    memcpy(responder.ifs[0].ip, home, 4);
    responder.ifs[0].prefix = 24;
    responder.ifs_count = 1;
    memset(&finder, 0, sizeof finder);
    memcpy(finder.build, kBuild, kIdPrefix);
    finder.files_known = true;
    finder.disc_port = kDiscPort;
    finder.ifs[0] = responder.ifs[0];
    finder.ifs_count = 1;
    finder.asked(kFuzzNonce);
    sha256("assets", 6, sAssets);
    HostConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    memcpy(cfg.build_id, kBuild, sizeof kBuild);
    memcpy(cfg.asset_hash, sAssets, sizeof sAssets);
    strcpy(cfg.name, "Host");
    cfg.password = "fuzz-password";
    cfg.iters = kMinIters;
    NetIO io = { this, host_send, host_on_payload, nullptr };
    if (!host.init(cfg, io, now)) return false;
    return ensure_session();
}

bool FuzzRig::ensure_session()
{
    if (host.session().active && client.state() == ClientState::Connected) return true;
    if (host.session().active) host.close(now);
    to_host.clear();
    to_client.clear();
    NetIO io = { this, client_send, client_on_payload, nullptr };
    now += 30 * kNsPerSec; // let any ban or lockout from earlier fuzz input lapse
    if (!client.connect(host_addr, "fuzz-password", "Brother", kBuild, sAssets, io, now)) return false;
    pump();
    rehandshakes++;
    return client.state() == ClientState::Connected && host.session().active;
}

// A guest's COUNTERS not taken yet, with a newer on top (iCoop.cpp): still
// valid; the same table's holds every newer entry and the older ones it
// lacks, each once, and the newer's texts; another table's is the newer.
// Taken now and then (`seed`), as the game thread does.
void FuzzRig::take_counters(const Counters& c, uint8_t seed)
{
    CHECK(counters_valid(c));
    if (!cnt_have || (seed & 7) == 0)
    {
        cnt = c;
        cnt_have = true;
        return;
    }
    const Counters old = cnt;
    bool same = old.scene == c.scene && old.table == c.table && old.counters == c.counters &&
                old.boxes == c.boxes;
    counters_merge(&cnt, c);
    CHECK(counters_valid(cnt));
    CHECK(cnt.scene == c.scene && cnt.table == c.table && cnt.counters == c.counters &&
          cnt.boxes == c.boxes && !memcmp(cnt.text, c.text, sizeof c.text));
    if (!same)
    {
        CHECK(cnt.count == c.count);
        for (unsigned i = 0; i < c.count; i++)
            CHECK(cnt.e[i].index == c.e[i].index && cnt.e[i].value == c.e[i].value);
        return;
    }
    cnt_merged++;
    unsigned want = c.count;
    for (unsigned i = 0; i < old.count; i++)
    {
        bool inNewer = false;
        for (unsigned k = 0; k < c.count; k++)
            inNewer = inNewer || c.e[k].index == old.e[i].index;
        want += inNewer ? 0 : 1;
    }
    CHECK(cnt.count == want);
    for (unsigned i = 0; i < cnt.count; i++)
    {
        const CounterEntry* from = nullptr;
        for (unsigned k = 0; k < c.count && !from; k++)
            if (c.e[k].index == cnt.e[i].index)
                from = &c.e[k];
        for (unsigned k = 0; k < old.count && !from; k++)
            if (old.e[k].index == cnt.e[i].index)
                from = &old.e[k];
        CHECK(from != nullptr && from->value == cnt.e[i].value);
    }
}

void FuzzRig::run(uint8_t target, const uint8_t* d, size_t n)
{
    target %= FT_COUNT;
    tried[target]++;
    now += 1 + (n ? d[0] : 0) * kNsPerMs; // time moves, buckets refill, cookies age
    uint8_t buf[kMaxDatagram + 64];
    switch (target)
    {
    case FT_PARSE_PRE:
    {
        Hello h;
        Challenge c;
        Auth a;
        Welcome w;
        Reject r;
        size_t m;
        if (parse_hello(d, n, &h))
        {
            accepted[target]++;
            m = encode_hello(buf, sizeof buf, h);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        if (parse_challenge(d, n, &c))
        {
            accepted[target]++;
            CHECK(c.iters >= kMinIters && c.iters <= kMaxIters);
            m = encode_challenge(buf, sizeof buf, c);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        if (parse_auth(d, n, &a))
        {
            accepted[target]++;
            CHECK(name_valid(a.name, a.name_len) && a.name[a.name_len] == 0);
            m = encode_auth(buf, sizeof buf, a);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        if (parse_welcome(d, n, &w))
        {
            accepted[target]++;
            CHECK(w.slot >= 1 && w.slot < kMaxPlayers && w.session_id != 0 && name_valid(w.name, w.name_len));
            m = encode_welcome(buf, sizeof buf, w);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        if (parse_reject(d, n, &r))
        {
            accepted[target]++;
            CHECK(r.reason >= 1 && r.reason < REJ_END);
            m = encode_reject(buf, sizeof buf, r);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        DataHeader dh;
        if (parse_data_header(d, n, &dh)) CHECK(n >= kDataHeader + kTagSize && n <= kMaxDatagram);
        PlayerState ps;
        if (parse_player_state(d, n, &ps))
        {
            accepted[target]++;
            m = encode_player_state(ps, buf, sizeof buf);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        static Snapshot snap;
        if (parse_snapshot(d, n, &snap))
        {
            accepted[target]++;
            snapshots_parsed++;
            validate_snapshot(snap);
            CHECK(snapshot_size(snap) == n);
            m = encode_snapshot(snap, buf, sizeof buf);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        break;
    }
    case FT_PARSE_PAYLOAD:
    {
        static Payload p;
        for (int role = 0; role < 2; role++)
        {
            Role from = role ? Role::Client : Role::Host;
            if (!parse_payload(d, n, from, &p)) continue;
            accepted[target]++;
            if (p.has & HAS_SNAPSHOT) snapshots_parsed++;
            if (p.has & HAS_LEVEL_BLOCK) blocks_parsed++;
            if (p.has & HAS_LEVEL_STATE) states_parsed++;
            if (p.has & HAS_SAVE_PART) parts_parsed++;
            if (p.has & HAS_GHOST) ghosts_parsed++;
            validate_payload(p, from);
            if (p.has & HAS_COUNTERS)
                take_counters(p.cnt, n ? d[n - 1] : 0);
            size_t m = encode_payload(p, from, buf, sizeof buf);
            CHECK(m == n && (n == 0 || !memcmp(buf, d, n)));
        }
        break;
    }
    case FT_HOST_RAW:
    case FT_CLIENT_RAW:
    {
        if (!ensure_session()) fuzz_fail("could not re-establish the session");
        size_t len = n > kMaxDatagram + 32 ? kMaxDatagram + 32 : n;
        uint32_t before = host.session().id;
        uint64_t ok_before = host.session().pkts_in;
        if (target == FT_HOST_RAW)
        {
            const NetAddr& from = n > 1 ? ((d[1] & 3) == 3 ? client_addr : strangers[d[1] & 3]) : client_addr;
            host.on_datagram(from, d, len, now);
            // Raw bytes cannot carry a valid tag: the session must be untouched.
            CHECK(host.session().active && host.session().id == before && host.session().pkts_in == ok_before);
        }
        else
        {
            uint64_t c_before = client.session().pkts_in;
            client.on_datagram(host_addr, d, len, now);
            CHECK(client.state() == ClientState::Connected && client.session().pkts_in == c_before);
        }
        // Only replies to pre-session traffic come from raw input; they must
        // never be bigger than what provoked them.
        CHECK(host.stats().max_reply_ratio_x100 <= 100);
        for (const Q& q : to_client) CHECK(q.d.size() <= kMaxDatagram);
        to_client.clear();
        to_host.clear();
        break;
    }
    case FT_HOST_SEALED:
    case FT_CLIENT_SEALED:
    {
        if (!ensure_session()) fuzz_fail("could not re-establish the session");
        if (n > kMaxPayload) n = kMaxPayload;
        uint8_t pkt[kMaxDatagram];
        if (target == FT_HOST_SEALED)
        {
            size_t m = session_seal(client.session(), d, n, pkt, now);
            CHECK(m == kDataHeader + n + kTagSize);
            uint64_t bad = host.session().drop_parse;
            host.on_datagram(client_addr, pkt, m, now);
            if (host.session().active && host.session().drop_parse == bad) accepted[target]++;
        }
        else
        {
            size_t m = session_seal(host.session(), d, n, pkt, now);
            uint64_t bad = client.session().drop_parse;
            client.on_datagram(host_addr, pkt, m, now);
            if (client.state() == ClientState::Connected && client.session().drop_parse == bad) accepted[target]++;
        }
        // An authenticated peer can at worst get itself disconnected; its
        // bytes still went through the same parser and the same bounds.
        to_client.clear();
        to_host.clear();
        break;
    }
    case FT_LOCAL_LINE:
    {
        iLocal::Line l;
        if (iLocal::parse_line((const char*)d, n, &l))
        {
            accepted[target]++;
            char back[iLocal::kMaxLine + 1];
            size_t m = iLocal::format_line(l, back, sizeof back);
            CHECK(m == n + 1 && !memcmp(back, d, n) && back[n] == '\n');
        }
        size_t lines = 0, newlines = 0;
        for (size_t i = 0; i < n; i++) newlines += d[i] == '\n';
        iLocal::LineReader r;
        r.feed(d, n, check_local_line, &lines);
        CHECK(lines == newlines);
        break;
    }
    case FT_LOCAL_ENV:
    {
        std::vector<std::string> parent;
        size_t from = 0;
        for (size_t i = 0; i <= n; i++)
            if (i == n || d[i] == '\n')
            {
                parent.emplace_back((const char*)d + from, i - from);
                from = i + 1;
            }
        std::vector<std::string> set = { "TSSM_LOCAL_COOP=2", "TSSM_SAVE_DIR=E:/run/local2/saves" };
        std::vector<std::string> env = iLocal::child_env(parent, set);
        bool local = false, saves = false;
        for (const std::string& v : env)
        {
            CHECK(v.find('=', 1) != std::string::npos && v.find('\0') == std::string::npos);
            CHECK(!starts_ci(v, iLocal::kPassPrefix));
            local = local || v == set[0];
            saves = saves || v == set[1];
            CHECK(!starts_ci(v, "TSSM_SAVE_DIR=") || v == set[1]);
        }
        CHECK(local && saves);
        std::vector<char> block;
        CHECK(iLocal::env_block(env, &block)); // unique, well-formed names by construction
        CHECK(block.size() >= 2 && block[block.size() - 1] == 0 && block[block.size() - 2] == 0);
        accepted[target]++;
        break;
    }
    case FT_ADDR:
    {
        char s[80];
        size_t m = n < sizeof s - 1 ? n : sizeof s - 1;
        memcpy(s, d, m);
        s[m] = 0;
        NetAddr a;
        if (addr_parse(s, kDefaultPort, &a))
        {
            accepted[target]++;
            CHECK(a.port != 0);
            char back[80];
            addr_format(a, back, sizeof back);
            NetAddr b;
            CHECK(addr_parse(back, 0, &b) && addr_equal(a, b));
        }
        break;
    }
    case FT_DISC_PARSE:
    {
        Discover q;
        if (parse_discover(d, n, &q))
        {
            accepted[target]++;
            CHECK(n == kDiscoverSize && q.version >= 1 && !memcmp(q.nonce, d + 6, kDiscNonce));
            if (q.version == kDiscVersion)
            {
                size_t m = encode_discover(buf, sizeof buf, q.nonce);
                CHECK(m == n && !memcmp(buf, d, n));
            }
        }
        Offer o;
        OfferKind k = parse_offer(d, n, &o);
        if (k == OFFER_V1)
        {
            accepted[target]++;
            CHECK(n >= kOfferMin && n <= kOfferMax && o.game_port >= 1024 && o.instance != 0 &&
                  o.state <= OFFER_HAS_PLAYER && (o.scene == 0 || scene_valid(o.scene)) &&
                  name_valid(o.name, strlen(o.name)));
            size_t m = encode_offer(buf, sizeof buf, o);
            CHECK(m == n && !memcmp(buf, d, n));
        }
        else if (k == OFFER_NEWER)
        {
            CHECK(n >= kOfferPrefix && n < kDiscoverSize && o.disc_version > kDiscVersion);
        }
        break;
    }
    case FT_DISC_RESPONDER:
    {
        // Silence for every bad source; for the good one, an answer smaller
        // than the question that echoes its nonce.
        disc_now += 100 * kNsPerMs;
        static const char* bad[] = { "203.0.113.9:50000",   "192.168.0.51:1000",
                                     "10.5.0.3:50000",      "[fe80::1]:50000",
                                     "192.168.0.255:50000", "192.168.0.0:50000",
                                     "192.168.0.116:50000" };
        for (const char* b : bad)
        {
            NetAddr from;
            addr_parse(b, 0, &from);
            CHECK(responder.on_question(from, d, n, disc_now, buf, sizeof buf) == 0);
        }
        NetAddr from;
        addr_parse("192.168.0.50:50000", 0, &from);
        size_t m = responder.on_question(from, d, n, disc_now, buf, sizeof buf);
        if (m != 0)
        {
            accepted[target]++;
            disc_answered++;
            Offer o;
            CHECK(m < n && n == kDiscoverSize && parse_offer(buf, m, &o) == OFFER_V1 &&
                  !memcmp(o.nonce, d + 6, kDiscNonce));
        }
        break;
    }
    case FT_DISC_FINDER:
    {
        // An answer from the internet is never listed; from the home
        // network, only a well-formed one with the question's nonce.
        disc_now += kNsPerSec;
        finder.expire(disc_now);
        NetAddr from;
        addr_parse("203.0.113.9:2172", 0, &from);
        uint8_t before = finder.count;
        CHECK(!finder.on_answer(from, d, n, disc_now) && finder.count == before);
        addr_parse("192.168.0.23:2172", 0, &from);
        if (finder.on_answer(from, d, n, disc_now))
            accepted[target]++;
        CHECK(finder.count <= kMaxFound);
        for (uint8_t i = 0; i < finder.count; i++)
        {
            const Found& f = finder.list[i];
            if (f.newer)
                CHECK(f.addr.port == 0 && f.name[0] == 0 && f.kind == FOUND_VERSION);
            else
                CHECK(f.addr.port >= 1024 && f.state <= OFFER_HAS_PLAYER && f.instance != 0 &&
                      (f.scene == 0 || scene_valid(f.scene)) && name_valid(f.name, strlen(f.name)));
        }
        disc_listed += finder.count;
        break;
    }
    case FT_CODE:
    {
        char s[96];
        size_t m = n < sizeof s - 1 ? n : sizeof s - 1;
        memcpy(s, d, m);
        s[m] = 0;
        char out[kMaxPassword + 1];
        if (normalize_code(s, out, sizeof out))
        {
            accepted[target]++;
            size_t k = strlen(out);
            CHECK(k >= 1 && k <= kMaxPassword);
            for (size_t i = 0; i < k; i++)
            {
                char c = out[i];
                CHECK(c != ' ' && c != '-' && c != '\t' && !(c >= 'a' && c <= 'z') && c != 'O' &&
                      c != 'I' && c != 'L');
            }
            char again[kMaxPassword + 1];
            CHECK(normalize_code(out, again, sizeof again) && strcmp(out, again) == 0);
        }
        else
        {
            CHECK(out[0] == 0); // refused: no code left to use
        }
        break;
    }
    case FT_BLOCK_CHECK:
        accepted[target] += fuzz_block_check(d, n);
        break;
    case FT_STATE_DUE:
        accepted[target] += fuzz_state_due(d, n);
        break;
    case FT_PRESS:
        accepted[target] += fuzz_press(d, n);
        break;
    case FT_PART_CHECK:
        accepted[target] += fuzz_part_check(d, n);
        break;
    case FT_INBOX:
        accepted[target] += fuzz_inbox(d, n);
        break;
    }
}

std::vector<std::vector<uint8_t>> fuzz_seeds(FuzzRig& rig)
{
    std::vector<std::vector<uint8_t>> s;
    uint8_t b[kMaxDatagram];
    size_t n;
    Hello h;
    memset(&h, 0, sizeof h);
    h.version = kProtoVersion;
    n = encode_hello(b, sizeof b, h);
    s.emplace_back(b, b + n);
    Challenge c;
    memset(&c, 0, sizeof c);
    c.iters = kDefaultIters;
    n = encode_challenge(b, sizeof b, c);
    s.emplace_back(b, b + n);
    Auth a;
    memset(&a, 0, sizeof a);
    a.name_len = 7;
    memcpy(a.name, "Brother", 7);
    n = encode_auth(b, sizeof b, a);
    s.emplace_back(b, b + n);
    Welcome w;
    memset(&w, 0, sizeof w);
    w.session_id = 7;
    w.slot = 1;
    w.name_len = 4;
    memcpy(w.name, "Host", 4);
    n = encode_welcome(b, sizeof b, w);
    s.emplace_back(b, b + n);
    Reject r;
    memset(&r, 0, sizeof r);
    r.version = 1;
    r.reason = REJ_FULL;
    n = encode_reject(b, sizeof b, r);
    s.emplace_back(b, b + n);

    Payload p;
    payload_clear(&p);
    p.has = HAS_PSTATE | HAS_PING;
    p.pstate.slot = 1;
    p.pstate.frame = 9;
    p.pstate.scene = 'B' | 'B' << 8 | '0' << 16 | '2' << 24;
    p.pstate.character = CHAR_PATRICK;
    p.pstate.flags = PS_VISIBLE;
    p.pstate.pos[1] = 12.5f;
    p.pstate.anim = 0x1234;
    p.pstate.anim_time = 0.5f;
    p.pstate.health = 3;
    p.pstate.parts = 0x3FF;
    p.pstate.rot[0] = -1200; // protocol 19: a Patty Wagon tilted on a slope
    p.pstate.rot[1] = 16000;
    p.pstate.rot[3] = 28500;
    p.pstate.lean[0] = 120;
    p.pstate.lean[1] = 7;
    p.ping = 1;
    n = encode_payload(p, Role::Client, b, sizeof b);
    s.emplace_back(b, b + n);
    n = encode_player_state(p.pstate, b, sizeof b);
    s.emplace_back(b, b + n);
    p.pstate.slot = 0;
    p.has = HAS_PSTATE | HAS_PONG | HAS_DISCONNECT;
    p.pong = 5;
    p.disconnect_reason = DC_QUIT;
    n = encode_payload(p, Role::Host, b, sizeof b);
    s.emplace_back(b, b + n);
    // M2: a snapshot with every kind of entry, and its acknowledgement.
    static Snapshot sn;
    memset(&sn, 0, sizeof sn);
    sn.scene = p.pstate.scene;
    sn.table = 0xC0FFEE;
    sn.things = 300;
    sn.seq = 40;
    sn.base = 38;
    sn.host_ms = 123456;
    sn.flags = SNAP_COMPLETE;
    sn.count = 5;
    for (int i = 0; i < 5; i++)
    {
        SnapEntry& e = sn.e[i];
        e.id = (uint16_t)(i * 50 + 3);
        e.mask = (uint8_t)(i == 0 ? SE_MASK : (1 << (i - 1)));
        e.pos[0] = 10.0f * i;
        e.pos[1] = -2.5f;
        e.pos[2] = 7.0f;
        e.rot[3] = 32767;
        e.anim = 0xABCD0000u + i;
        e.anim_time = 0.25f * i;
        e.flags = WF_SHOWN | WF_ENABLED;
        e.alpha = 200;
    }
    static Payload sp;
    payload_clear(&sp);
    sp.has = HAS_PSTATE | HAS_SNAPSHOT | HAS_PING;
    sp.pstate = p.pstate;
    sp.snap = sn;
    sp.ping = 3;
    n = encode_payload(sp, Role::Host, b, sizeof b);
    s.emplace_back(b, b + n);
    n = encode_snapshot(sn, b, sizeof b);
    s.emplace_back(b, b + n);
    payload_clear(&sp);
    sp.has = HAS_PSTATE | HAS_SNAP_ACK;
    sp.pstate = p.pstate;
    sp.pstate.slot = 1;
    sp.snap_ack = 40;
    n = encode_payload(sp, Role::Client, b, sizeof b);
    s.emplace_back(b, b + n);
    // STALL from either side, with a goodbye before it.
    payload_clear(&sp);
    sp.has = HAS_PING | HAS_DISCONNECT | HAS_STALL;
    sp.ping = 9;
    sp.disconnect_reason = DC_STALLED;
    sp.stall_ms = 61000;
    n = encode_payload(sp, Role::Client, b, sizeof b);
    s.emplace_back(b, b + n);
    // M3: every event type from its side, acknowledgements, PICKUPS.
    {
        GameEvent g[4];
        memset(g, 0, sizeof g);
        g[0].type = EV_HIT;
        g[0].scene = p.pstate.scene;
        g[0].table = 0xC0FFEE;
        g[0].id = 126;
        g[0].kind = ATK_CARTWHEEL;
        g[0].level = 2;
        g[0].dir[0] = 32767;
        g[0].pos[0] = 11.5f;
        g[1].type = EV_PICKUP;
        g[1].scene = p.pstate.scene;
        g[1].table = 0xAFD4;
        g[1].id = 303;
        g[1].kind = PW_REVEALED;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT | HAS_REL_ACK | HAS_SNAP_ACK;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.ev_first = 0xFFFF;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        sp.rel_ack = 5;
        sp.snap_ack = 40;
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
        g[2].type = EV_DAMAGE;
        g[2].scene = p.pstate.scene;
        g[2].id = kNoThing;
        g[2].kind = DK_PUSH;
        g[2].level = 1;
        g[2].pos[1] = 12.0f;
        g[3].type = EV_GRANT;
        g[3].scene = p.pstate.scene;
        g[3].table = 0xAFD4;
        g[3].id = 303;
        g[3].kind = GR_YOURS;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT | HAS_REL_ACK | HAS_PICKUPS;
        sp.pstate = p.pstate;
        sp.ev_first = 0; // the first ids, so the rig's queue delivers them
        sp.ev_count = 2;
        sp.ev[0] = g[2];
        sp.ev[1] = g[3];
        sp.rel_ack = 2;
        sp.pick.scene = p.pstate.scene;
        sp.pick.table = 0xAFD4;
        sp.pick.count = 37;
        sp.pick.bits[0] = 0x5A;
        sp.pick.bits[4] = 0x1F;
        sp.pick.avail[0] = 0x81;
        sp.pick.avail[3] = 0xFF;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 7: the guest's car and lightning hits, a hit on a breakable,
    // a pickup its own script gave, its two kinds of move claims; the host's
    // answers and its PROGRESS.
    {
        GameEvent g[6];
        memset(g, 0, sizeof g);
        g[0].type = EV_HIT;
        g[0].scene = p.pstate.scene;
        g[0].table = 0xC0FFEE;
        g[0].id = 165;
        g[0].kind = ATK_CAR;
        g[0].level = 1;
        g[0].pos[2] = 308.0f;
        g[1] = g[0];
        g[1].id = 26;
        g[1].kind = ATK_ZAP;
        g[1].level = 2;
        g[2].type = EV_PICKUP;
        g[2].scene = p.pstate.scene;
        g[2].table = 0xAFD4;
        g[2].id = 209;
        g[2].kind = PW_GIVEN;
        g[3].type = EV_UPGRADE;
        g[3].scene = p.pstate.scene;
        g[3].kind = UPG_TAUGHT;
        g[3].sub = 1;
        g[4] = g[3];
        g[4].kind = UPG_BOUGHT;
        g[4].sub = 9;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.ev_first = 0;
        sp.ev_count = 5;
        for (int i = 0; i < 5; i++)
            sp.ev[i] = g[i];
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
        g[5].type = EV_UPGRADE_ACK;
        g[5].scene = p.pstate.scene;
        g[5].kind = UPG_BOUGHT;
        g[5].sub = 8;
        g[5].level = GR_NO;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT | HAS_PROGRESS;
        sp.pstate = p.pstate;
        sp.ev_first = 0;
        sp.ev_count = 1;
        sp.ev[0] = g[5];
        sp.prog.tokens = 5;
        sp.prog.shiny = 1250;
        sp.prog.range = 3;
        sp.prog.unused = 2;
        sp.prog.spent = -1;
        sp.prog.powerup[0] = 2;
        sp.prog.powerup[1] = 1;
        sp.prog.powerup[9] = 3;
        sp.prog.chests = 1;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        // COUNTERS: an arena's table, two counts that changed and both boxes;
        // the fullest one; one with boxes only.
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_COUNTERS;
        sp.pstate = p.pstate;
        sp.cnt.scene = p.pstate.scene;
        sp.cnt.table = 0xC7A16113;
        sp.cnt.counters = 6;
        sp.cnt.boxes = 2;
        sp.cnt.count = 2;
        sp.cnt.e[0].index = 1;
        sp.cnt.e[0].value = 49;
        sp.cnt.e[1].index = 4;
        sp.cnt.e[1].value = 0;
        sp.cnt.text[0] = 9;
        sp.cnt.text[1] = 1;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        // The same table's next: one count again, two others (merged with
        // the one before when the guest has not taken it yet).
        sp.cnt.count = 3;
        sp.cnt.e[0].index = 0;
        sp.cnt.e[0].value = 50;
        sp.cnt.e[1].index = 4;
        sp.cnt.e[1].value = 1;
        sp.cnt.e[2].index = 5;
        sp.cnt.e[2].value = (int16_t)(-(int)kCounterLimit);
        sp.cnt.text[0] = 3;
        sp.cnt.text[1] = 0;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        sp.cnt.counters = kMaxCounters;
        sp.cnt.boxes = kMaxTextBoxes;
        sp.cnt.count = kMaxCounters;
        for (unsigned i = 0; i < kMaxCounters; i++)
        {
            sp.cnt.e[i].index = (uint8_t)i;
            sp.cnt.e[i].value = (int16_t)(i & 1 ? kCounterLimit : -(int)i);
        }
        for (unsigned i = 0; i < kMaxTextBoxes; i++)
            sp.cnt.text[i] = (uint8_t)(i * 2);
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        sp.cnt.counters = 0;
        sp.cnt.count = 0;
        sp.cnt.boxes = 1;
        memset(sp.cnt.text, 0, sizeof sp.cnt.text);
        sp.cnt.text[0] = kMaxBoxTexts;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // M4: the host's level change, its go, a cutscene and a fly-through, and
    // its look; the guest's ready and its look; a state with a model.
    {
        GameEvent g[5];
        memset(g, 0, sizeof g);
        g[0].type = EV_LEVEL;
        g[0].scene = 'D' | 'E' << 8 | '0' << 16 | '1' << 24;
        g[1].type = EV_GO;
        g[1].scene = g[0].scene;
        g[2].type = EV_SHOW;
        g[2].scene = g[0].scene;
        g[2].table = 0x5EED;
        g[2].id = 3;
        g[2].kind = SHOW_CUTSCENE_START;
        g[2].level = SHOWF_PAUSE_MUSIC | SHOWF_LOAD_NOW;
        g[3].type = EV_SHOW;
        g[3].scene = g[0].scene;
        g[3].table = 0x5EED;
        g[3].id = 255;
        g[3].kind = SHOW_FLY_END;
        g[4].type = EV_LOOK;
        g[4].scene = g[0].scene;
        g[4].kind = CHAR_PATRICK;
        g[4].level = 2;
        g[4].sub = 4;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.model = 11;
        sp.ev_first = 0;
        sp.ev_count = 5;
        for (int i = 0; i < 5; i++) sp.ev[i] = g[i];
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        g[0].type = EV_READY;
        g[1] = g[4];
        g[1].scene = 0;
        g[1].kind = CHAR_SPONGEBOB;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.pstate.model = kModelUnknown;
        sp.ev_first = 0;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 9: the guest's request and acknowledgement; the host's level
    // block with one and without, beside a state.
    {
        GameEvent g[2];
        memset(g, 0, sizeof g);
        g[0].type = EV_LEVEL_STATE_REQ;
        g[0].scene = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
        g[0].id = 3;
        g[1] = g[0];
        g[1].type = EV_LEVEL_STATE_ACK;
        g[1].id = 2;
        g[1].kind = LBA_REFUSED;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.ev_first = 0;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
        payload_clear(&sp);
        sp.has = HAS_LEVEL_BLOCK;
        sp.blk.scene = g[0].scene;
        sp.blk.req = 3;
        sp.blk.layout = 0x5EED0009;
        sp.blk.flags = LB_HAS;
        for (size_t i = 0; i < kBlockWords; i++)
            sp.blk.w[i] = (uint32_t)(i * 0x01000193u) ^ 0x2545F491u;
        sp.blk.w[0] |= 1;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        sp.has = HAS_PSTATE | HAS_LEVEL_BLOCK;
        sp.pstate = p.pstate;
        sp.blk.flags = 0;
        memset(sp.blk.w, 0, sizeof sp.blk.w);
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 9: the level's state table, a full second part of 2048 things
    // and a short one with its padding bits, alone and beside a state.
    {
        payload_clear(&sp);
        sp.has = HAS_LEVEL_STATE;
        sp.lst.scene = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
        sp.lst.table = 0x7AB1E009;
        sp.lst.things = 2048;
        sp.lst.part = 1;
        sp.lst.seq = 41;
        for (unsigned i = 0; i < 1024; i++)
            level_state_put(&sp.lst, i, (uint8_t)((i * 0x9E37u) >> 5));
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        LevelState shortPart = sp.lst;
        memset(shortPart.bits, 0, sizeof shortPart.bits);
        shortPart.things = 13;
        shortPart.part = 0;
        for (unsigned i = 0; i < 13; i++)
            level_state_put(&shortPart, i, (uint8_t)(i * 5));
        sp.has = HAS_PSTATE | HAS_LEVEL_STATE;
        sp.pstate = p.pstate;
        sp.lst = shortPart;
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 9: the guest's button presses (a throw, and two bits at
    // once), and the host's answers, beside a state.
    {
        GameEvent g[3];
        memset(g, 0, sizeof g);
        g[0].type = EV_PRESS;
        g[0].scene = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
        g[0].table = 0x7AB1E009;
        g[0].id = 17;
        g[0].bits = PB_THROW;
        g[0].pos[0] = -5.0f;
        g[0].pos[1] = 8.0f;
        g[0].pos[2] = 37.0f;
        g[1] = g[0];
        g[1].id = 2047;
        g[1].bits = PB_THROW | PB_THROW_FRUIT;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.ev_first = 0;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
        g[2].type = EV_PRESS_ACK;
        g[2].scene = g[0].scene;
        g[2].table = g[0].table;
        g[2].id = 17;
        g[2].kind = PRA_PRESSED;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.ev_first = 0;
        sp.ev_count = 1;
        sp.ev[0] = g[2];
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 16: the host's talk (a start, a step answered yes, its stop)
    // and a story movie's start and end, beside a state.
    {
        GameEvent g[5];
        memset(g, 0, sizeof g);
        g[0].type = EV_TALK;
        g[0].scene = 'D' | 'E' << 8 | '0' << 16 | '1' << 24;
        g[0].table = 0x7A1CB0C5;
        g[0].id = 3;
        g[0].kind = TALK_START;
        g[0].bits = 0x3D6F7A17; // protocol 20: its text
        g[1] = g[0];
        g[1].kind = TALK_STEP;
        g[1].bits = 1;
        g[1].level = TALKF_YES;
        g[2] = g[0];
        g[2].kind = TALK_STOP;
        g[2].bits = 1;
        g[3].type = EV_MOVIE;
        g[3].scene = g[0].scene;
        g[3].id = 20;
        g[3].kind = MOVIE_START;
        g[4] = g[3];
        g[4].kind = MOVIE_STOP;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.ev_first = 0;
        sp.ev_count = 5;
        for (int i = 0; i < 5; i++)
            sp.ev[i] = g[i];
        sp.pstate.flags |= PS_TALK; // protocol 20: the host's talk the guest sees runs
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
        // Protocol 21: the guest's ask to lead its task's reminder talk.
        GameEvent ask = g[0];
        ask.kind = TALK_ASK;
        ask.bits = 0x0A7A160A;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.ev_first = 0;
        sp.ev_count = 1;
        sp.ev[0] = ask;
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 19: the host's answers to two of the guest's hits on crates
    // (one broke, one stays whole), beside a state.
    {
        GameEvent g[2];
        memset(g, 0, sizeof g);
        g[0].type = EV_HIT_ANSWER;
        g[0].scene = 'D' | 'E' << 8 | '0' << 16 | '2' << 24;
        g[0].table = 0x5B0C11A7;
        g[0].id = 212;
        g[0].kind = HA_BROKEN;
        g[1] = g[0];
        g[1].id = 1023;
        g[1].kind = HA_WHOLE;
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.ev_first = 0;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        n = encode_payload(sp, Role::Host, b, sizeof b);
        s.emplace_back(b, b + n);
    }
    // Protocol 9's Join level: a state at the title, the request and its
    // acknowledgement beside it, and the two save parts, each alone.
    {
        GameEvent g[2];
        memset(g, 0, sizeof g);
        g[0].type = EV_JOIN_REQ;
        g[0].scene = 'P' | 'T' << 8 | '0' << 16 | '1' << 24;
        g[0].id = 4;
        g[1] = g[0];
        g[1].type = EV_JOIN_ACK;
        g[1].kind = LBA_TAKEN;
        // Protocol 10: the host's extras, in a level and at its title.
        {
            GameEvent x[2];
            memset(x, 0, sizeof x);
            x[0].type = EV_EXTRAS;
            x[0].cheats[0] = kCheatsVersion;
            x[0].scene = g[0].scene;
            x[0].kind = XB_FRAME_LOCK | XB_CROWDS;
            x[0].level = XB_SPOTLIGHTS;
            // Protocol 12: a port word with every Gameplay bit and a springboard percent.
            x[0].cheats[4] = 0x07;
            x[0].cheats[6] = 0x3F;
            x[0].cheats[7] = 25;
            x[0].cheats[20] = 2;
            // Protocol 13: five rings and every challenge switch.
            x[0].cheats[24] = 0x7C;
            // Protocol 14: every 0.9.9 switch, the top choices and nitro limit.
            x[0].cheats[28] = 0xFF;
            x[0].cheats[29] = 0xFF;
            x[0].cheats[30] = 0x07;
            x[0].cheats[32] = 0x26;
            x[0].cheats[33] = 99;
            // Protocol 14: every upgrade off, the dash, Foggers at 400%.
            x[0].bits = 0xFFu | 0x100u | (400u << 16);
            x[1].type = EV_EXTRAS;
            x[1].cheats[0] = kCheatsVersion;
            x[1].kind = XB_MASK;
            x[1].level = XB_MASK;
            payload_clear(&sp);
            sp.has = HAS_EVENT;
            sp.ev_first = 0;
            sp.ev_count = 2;
            sp.ev[0] = x[0];
            sp.ev[1] = x[1];
            n = encode_payload(sp, Role::Host, b, sizeof b);
            s.emplace_back(b, b + n);
        }
        payload_clear(&sp);
        sp.has = HAS_PSTATE | HAS_EVENT;
        sp.pstate = p.pstate;
        sp.pstate.slot = 1;
        sp.pstate.flags = PS_TITLE;
        sp.pstate.scene = 0;
        sp.ev_first = 0;
        sp.ev_count = 2;
        sp.ev[0] = g[0];
        sp.ev[1] = g[1];
        n = encode_payload(sp, Role::Client, b, sizeof b);
        s.emplace_back(b, b + n);
        for (uint8_t part = 0; part < SP_END; part++)
        {
            payload_clear(&sp);
            sp.has = HAS_SAVE_PART;
            sp.part.req = 4;
            sp.part.part = part;
            sp.part.scene = g[0].scene;
            sp.part.layout = part == SP_CNTR ? 0x7A5C0127u : 0;
            for (size_t i = 0; i < save_part_words(part); i++)
                sp.part.w[i] = (uint32_t)(i * 0x01000193u) & 0x00810081u;
            sp.part.w[0] |= 1;
            n = encode_payload(sp, Role::Host, b, sizeof b);
            s.emplace_back(b, b + n);
        }
    }
    // Protocol 14: GHOST from either side: a BEST, a WANT, a PART, an
    // acknowledgement alone.
    {
        static Payload gp;
        static const uint8_t best[19] = { 1, 'B', 'B', '0', '1', 2, 0x3, 0, 0, 0x80, 0x41,
                                          0x00, 0x28, 0, 0, 0x78, 0x56, 0x34, 0x12 };
        static const uint8_t want[10] = { 2, 'B', 'B', '0', '1', 2, 0x78, 0x56, 0x34, 0x12 };
        static uint8_t part[16 + 40];
        static const uint8_t head[16] = { 3, 'D', 'E', '0', '2', 1, 0x78, 0x56, 0x34, 0x12, 0xC0, 3, 0, 0, 40, 0 };
        memcpy(part, head, 16);
        for (size_t i = 16; i < sizeof part; i++)
            part[i] = (uint8_t)(i * 37);
        const uint8_t* bodies[4] = { best, want, part, NULL };
        const size_t lens[4] = { sizeof best, sizeof want, sizeof part, 0 };
        for (int k = 0; k < 4; k++)
            for (int role = 0; role < 2; role++)
            {
                payload_clear(&gp);
                gp.has = HAS_GHOST;
                gp.ghost.id = lens[k] ? (uint16_t)k : 0;
                gp.ghost.ack = (uint16_t)(3 - k);
                gp.ghost.len = (uint16_t)lens[k];
                if (lens[k])
                    memcpy(gp.ghost.data, bodies[k], lens[k]);
                n = encode_payload(gp, role ? Role::Client : Role::Host, b, sizeof b);
                if (n)
                    s.emplace_back(b, b + n);
            }
    }
    // Protocol 18: BOWLS from either side, alone and with a PLAYER_STATE: a plain ball, one that
    // popped, the upgraded lightning ball with its zaps; and the most there can be.
    {
        static Payload bp;
        for (int role = 0; role < 2; role++)
        {
            payload_clear(&bp);
            bp.has = HAS_BOWLS;
            Bowls& w = bp.bowls;
            w.scene = 'B' | 'B' << 8 | '0' << 16 | '2' << 24;
            w.count = 3;
            w.zaps = 2;
            const uint16_t serials[3] = { 4, 5, 9 };
            const uint8_t flags[3] = { 0, BB_UPGRADED | BB_POPPED, BB_UPGRADED | BB_LIGHTNING };
            for (int i = 0; i < 3; i++)
            {
                w.b[i].serial = serials[i];
                w.b[i].flags = flags[i];
                w.b[i].pos[0] = 10.0f * i;
                w.b[i].pos[1] = -3.5f;
                w.b[i].pos[2] = 52.0f + i;
                w.b[i].rot[i] = 32767;
            }
            w.zap[0][0] = 250;
            w.zap[1][2] = -400;
            n = encode_payload(bp, role ? Role::Client : Role::Host, b, sizeof b);
            if (n)
                s.emplace_back(b, b + n);
            bp.has = HAS_PSTATE | HAS_BOWLS;
            bp.pstate.slot = (uint8_t)role;
            bp.pstate.frame = 4321;
            bp.pstate.scene = w.scene;
            bp.pstate.flags = PS_VISIBLE;
            bp.pstate.model = kModelUnknown;
            n = encode_payload(bp, role ? Role::Client : Role::Host, b, sizeof b);
            if (n)
                s.emplace_back(b, b + n);
        }
        payload_clear(&bp);
        bp.has = HAS_BOWLS;
        Bowls& w = bp.bowls;
        w.scene = 'T' | 'T' << 8 | '0' << 16 | '1' << 24;
        w.count = kMaxBowlBalls;
        w.zaps = kMaxBowlZaps;
        for (unsigned i = 0; i < kMaxBowlBalls; i++)
        {
            w.b[i].serial = (uint16_t)(65000 + 10 * i);
            w.b[i].flags = i == 0 ? (BB_UPGRADED | BB_LIGHTNING) : BB_UPGRADED;
            w.b[i].pos[1] = (float)i;
            w.b[i].rot[3] = -32767;
        }
        for (unsigned i = 0; i < kMaxBowlZaps; i++)
            w.zap[i][1] = (int16_t)(32767 - (int)i);
        n = encode_payload(bp, Role::Client, b, sizeof b);
        if (n)
            s.emplace_back(b, b + n);
        // The most popped balls (16) beside 16 rolling, from the host: one more popped is refused.
        w.zaps = 0;
        for (unsigned i = 0; i < kMaxBowlBalls; i++)
            w.b[i].flags = i < kMaxBowlPops ? (BB_UPGRADED | BB_POPPED) : 0;
        n = encode_payload(bp, Role::Host, b, sizeof b);
        if (n)
            s.emplace_back(b, b + n);
    }
    // A reserved later-milestone message, so the loop keeps knocking on it.
    uint8_t ev[8] = { MSG_INPUT, 4, 0, 1, 0, 0, 0, 0 };
    s.emplace_back(ev, ev + 7);
    // a sealed data packet each way
    uint8_t pl[7] = { MSG_PING, 4, 0, 1, 0, 0, 0 };
    n = session_seal(rig.client.session(), pl, 7, b, rig.now);
    s.emplace_back(b, b + n);
    n = session_seal(rig.host.session(), pl, 0, b, rig.now);
    s.emplace_back(b, b + n);
    // Local co-op's pipe lines, and an environment for Player 2's.
    const char* lines[] = { "hello 1 port=50123 code=K7QXM2PD9TRW0123456789AB", "quit",
                            "hello 1 port=1024 code=0123456789ABCDEFGHJKMNPQ\nquit\n",
                            "PATH=C:/Windows\n=C:=C:/games\nTSSM_COOP=host\nTSSM_CHILD_TSSM_INPUT=10:a\n"
                            "tssm_child_tssm_save_dir=x\nTSSM_LOCAL_PIPE=5\nTSSM_AUDIO=0" };
    for (const char* t : lines) s.emplace_back((const uint8_t*)t, (const uint8_t*)t + strlen(t));
    const char* addrs[] = { "203.0.113.5:2171", "[2001:db8::1]:7", "[::]:1", "1.2.3.4", "[::ffff:1]:9" };
    for (const char* t : addrs) s.emplace_back((const uint8_t*)t, (const uint8_t*)t + strlen(t));
    // The home network: questions of this version and a newer one; answers
    // with the shortest and longest names, a full game on another device,
    // and a newer version's.
    {
        uint8_t q[kDiscoverSize];
        n = encode_discover(q, sizeof q, kFuzzNonce);
        s.emplace_back(q, q + n);
        q[4] = 2;
        q[5] = 0x80;
        q[100] = 7;
        s.emplace_back(q, q + n);
        Offer o = fuzz_offer();
        snprintf(o.name, sizeof o.name, "H");
        n = encode_offer(b, sizeof b, o);
        s.emplace_back(b, b + n);
        snprintf(o.name, sizeof o.name, "Sixteen chars ok");
        o.state = OFFER_HAS_PLAYER;
        o.platform = 9;
        o.scene = 0;
        o.game_port = 65535;
        n = encode_offer(b, sizeof b, o);
        s.emplace_back(b, b + n);
        uint8_t newer[24] = { 'T', 'S', 'D', 'R', 2, 9, 0 };
        memcpy(newer + 7, kFuzzNonce, kDiscNonce);
        s.emplace_back(newer, newer + sizeof newer);
    }
    // Join codes as players type them.
    const char* codes[] = { "K7QX-M2PD-9TRW", "k7qx m2pd 9tro", "o1il-OIL0 lL",
                            "my own password!" };
    for (const char* t : codes)
        s.emplace_back((const uint8_t*)t, (const uint8_t*)t + strlen(t));
    return s;
}

} // namespace iNet
