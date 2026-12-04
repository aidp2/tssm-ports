// PC-only, co-op: the fuzz targets of the network code, shared by the built-in
// mutation loop of tssm_nettest (tests/nettest.cpp) and the optional libFuzzer
// harness tssm_netfuzz (tests/netfuzz.cpp, built with TSSM_NETFUZZ=ON).
//
// Every target runs bytes through the real parsers and the real Host and
// Client, and checks invariants that must hold for ANY input: accepted input
// re-encodes byte for byte, every bound of an accepted payload holds when
// checked again independently, raw bytes never change a live session, and no
// reply before the session is larger than the datagram that provoked it.
#ifndef NETFUZZCORE_H
#define NETFUZZCORE_H

#include "iNetDisc.h"
#include "iNetSession.h"

#include <stddef.h>
#include <stdint.h>

#include <vector>

namespace iNet {

[[noreturn]] void fuzz_fail(const char* what);

// Independent re-check of every documented bound on an accepted payload.
void validate_payload(const Payload& p, Role from);
// Protocol 9: bytes as a level list and a block through block_check; 1 when it passed.
uint64_t fuzz_block_check(const uint8_t* d, size_t n);
// Protocol 9: bytes as a state table part and a guest's own values through
// level_state_due; 1 when a field came due.
uint64_t fuzz_state_due(const uint8_t* d, size_t n);
// Protocol 9: bytes as a guest's EV_PRESS and what the host's game found
// through press_answer; 1 when the press was taken.
uint64_t fuzz_press(const uint8_t* d, size_t n);
// Protocol 9: bytes as the host's save parts through the guest's checks
// (plyr_check, cntr_check); 1 when the part passed.
uint64_t fuzz_part_check(const uint8_t* d, size_t n);
// Protocol 9: bytes as a sequence of the host's LEVEL_BLOCK, SAVE_PART and
// LEVEL_STATE arrivals and the guest's game thread's waits and takes, through
// the guest's mailboxes (block_inbox_*, part_inbox_*, state_inbox_*) against
// a model of their rules; 1 when something was taken.
uint64_t fuzz_inbox(const uint8_t* d, size_t n);

enum FuzzTarget : uint8_t
{
    FT_PARSE_PRE,     // every handshake parser, canonical re-encode
    FT_PARSE_PAYLOAD, // payload parser, both roles, canonical re-encode
    FT_HOST_RAW,      // raw datagram into a host with a live session, from 4 addresses
    FT_CLIENT_RAW,    // raw datagram into a connected client, from the host's address
    FT_HOST_SEALED,   // payload sealed with the real guest key: an authenticated hostile guest
    FT_CLIENT_SEALED, // payload sealed with the real host key: an authenticated hostile host
    FT_ADDR,          // the join box's address parser
    FT_LOCAL_LINE,    // local co-op's pipe: the line reader and parser, canonical re-format
    FT_LOCAL_ENV,     // local co-op: Player 2's environment and its block
    FT_CODE, // protocol 8: a join code or password as both sides hash it
    FT_DISC_PARSE, // the home network: DISCOVER and OFFER, canonical re-encode
    FT_DISC_RESPONDER, // a question into a host's responder, from a good source and three bad ones
    FT_DISC_FINDER, // an answer into a joiner's finder, from a good source and a bad one
    FT_BLOCK_CHECK, // protocol 9: a host's level block through the guest's checker
    FT_STATE_DUE, // protocol 9: a host's state table part through the guest's rule
    FT_PRESS, // protocol 9: a guest's button press through the host's rule
    FT_PART_CHECK, // protocol 9: a host's save part through the guest's checks (Join level)
    FT_INBOX, // protocol 9: the guest's mailboxes for blocks, save parts and state parts
    FT_COUNT
};

struct FuzzRig
{
    struct Q
    {
        NetAddr from, to;
        std::vector<uint8_t> d;
    };
    std::vector<Q> to_host, to_client;
    NetAddr host_addr, client_addr, strangers[3];
    Host host;
    Client client;
    uint64_t now = 1000 * kNsPerSec;
    uint64_t tried[FT_COUNT] = {}, accepted[FT_COUNT] = {};
    uint64_t rehandshakes = 0, payloads_seen = 0;
    uint64_t snapshots_parsed = 0, snapshots_delivered = 0, acks_delivered = 0; // M2's messages reached
    uint64_t events_seen = 0, events_delivered = 0; // M3's
    uint64_t blocks_parsed = 0, blocks_delivered = 0; // protocol 9's LEVEL_BLOCK
    uint64_t states_parsed = 0, states_delivered = 0; // protocol 9's LEVEL_STATE
    // Protocol 9's EV_PRESS and EV_PRESS_ACK: in a payload that reached a session, and delivered in order.
    uint64_t presses_seen = 0, press_acks_seen = 0, presses_delivered = 0, press_acks_delivered = 0;
    // Protocol 9's Join level: SAVE_PART parsed and delivered, EV_JOIN_REQ and EV_JOIN_ACK that reached a host.
    uint64_t parts_parsed = 0, parts_delivered = 0, join_reqs_seen = 0, join_acks_seen = 0;
    // Protocol 14's GHOST: parsed, reached a session, and taken in order by a link's receiving end.
    uint64_t ghosts_parsed = 0, ghosts_delivered = 0, ghosts_taken = 0;
    GhostOut host_gout, client_gout; // each side's GHOST link, as iCoop.cpp's I/O thread keeps it
    GhostIn host_gin, client_gin;
    ReliableOut host_out, client_out; // M3: each side's reliable queues, as iCoop.cpp's I/O thread keeps them
    ReliableIn host_in, client_in;
    LookInbox looks = {}; // M4: delivered looks, as iCoopLook.cpp keeps the partner's
    uint64_t looks_taken = 0;
    LevelSignals levels = {}; // M4 (review): delivered EV_READY / EV_GO, as iCoop.cpp keeps them
    // Protocol 9: the guest's mailboxes, as iCoop.cpp's I/O thread keeps
    // them, fed the delivered blocks, parts and state parts.
    BlockInbox blk_in = {};
    PartInbox part_in = {};
    StateInbox state_in = {};
    uint64_t inbox_taken = 0;
    Counters cnt = {}; // COUNTERS not taken yet, merged as iCoop.cpp's I/O thread does
    bool cnt_have = false;
    uint64_t cnt_merged = 0; // merges of two of the same table
    // The home network: a host's responder and a joiner's finder, each with
    // its own clock (they keep rate limits of their own).
    Responder responder;
    Finder finder;
    uint64_t disc_now = 1000 * kNsPerSec;
    uint64_t disc_answered = 0, disc_listed = 0;

    bool init();
    bool ensure_session();
    void run(uint8_t target, const uint8_t* d, size_t n);
    void pump();
    void take_counters(const Counters& c, uint8_t seed);
};

// Valid messages of every kind, for seeding a mutation loop or a corpus.
std::vector<std::vector<uint8_t>> fuzz_seeds(FuzzRig& rig);

} // namespace iNet

#endif
