#ifndef IGHOSTNET_H
#define IGHOSTNET_H

#include <types.h>

#include <stddef.h>

#include <vector>

// PC-only: the time trial ghost's co-op exchange (docs/GHOST.md, "Co-op"). Each
// player tells the other their best time for the challenge that starts; the
// other answers with their own best for it (a BEST marked as an answer, which
// is not answered again), so both know both times even when only one of them
// started it. A ghost is sent only when the other asks for it (it is
// faster, and the other does not have that ghost yet). The ghost files stay on
// each player's own computer: a ghost that came from the partner lives in
// memory for the session.
//
// Pure: no sockets, no clocks, no game headers. Co-op's integration (the
// merge of v099-coop) carries the messages: each is at most kMaxMessage
// bytes, and must arrive whole and in order (co-op's reliable EVENT channel
// or a message type of its own; the plan is in docs/GHOST.md). Everything that
// comes in is checked as strictly as iNetProto's messages: exact sizes,
// reserved bits zero, floats finite and in range, offsets inside the ghost,
// and the finished ghost must decode (iGhostData.h) before it is used. Bad
// input is dropped and counted, never trusted.
//
// Messages (little-endian; the first byte is the type):
//   BEST (1)  u32 scene, u8 task, u8 flags, f32 time, u32 size, u32 crc   (19 bytes)
//             flags: kBestHas (a ghost: time, size and crc are its; else all 0),
//             kBestHost (from the host), kBestMine (the host's "Co-op ghost: My
//             own"; only with kBestHost), kBestReply (an answer to the
//             partner's BEST: not answered)
//   WANT (2)  u32 scene, u8 task, u32 crc                                 (10 bytes)
//   PART (3)  u32 scene, u8 task, u32 crc, u32 offset, u16 length, bytes  (16 + length)
//             offset a multiple of kPartData; length kPartData, or what is
//             left at the end
//   MODE (4)  u8 flags                                                    (2 bytes)
//             host to guest only: the host's "Co-op ghost", at the start of
//             every session and whenever it changes, whether or not either
//             player races with a ghost (kModeMine: My own; no other bit)

namespace iGhostNet
{
    enum : U8
    {
        MSG_BEST = 1,
        MSG_WANT = 2,
        MSG_PART = 3,
        MSG_MODE = 4
    };

    enum : U8
    {
        kModeMine = 0x1,
        kModeFlags = 0x1
    };

    enum : U8
    {
        kBestHas = 0x1,
        kBestHost = 0x2,
        kBestMine = 0x4,
        kBestReply = 0x8,
        kBestFlags = 0xF
    };

    enum : size_t
    {
        kBestSize = 19,
        kWantSize = 10,
        kModeSize = 2,
        kPartHeader = 16,
        kPartData = 960,
        kMaxMessage = kPartHeader + kPartData,
        // Challenges a session keeps the partner's best for (7 levels x 5 tasks).
        kMaxBests = 40,
        // This side's bests held to answer a WANT (the oldest goes first).
        kMaxOurs = 8
    };

    enum : U32
    {
        // Sending: at most this many bytes of ghost a second, and parts a call.
        kSendBytesPerSec = 64 * 1024,
        kPartsPerPump = 8,
        // Asking again for a ghost that has not come, at most this often (ms).
        kWantEveryMs = 5000,
        // A ghost that stops coming in is dropped after this long (ms).
        kReceiveTimeoutMs = 30000,
        // The same ghost is sent at most this many times a session.
        kMaxSendsPerGhost = 3
    };

    struct Best
    {
        U32 scene;
        U8 task;
        U8 flags;
        F32 time;
        U32 size;
        U32 crc;
    };

    struct Want
    {
        U32 scene;
        U8 task;
        U32 crc;
    };

    struct Part
    {
        U32 scene;
        U8 task;
        U32 crc;
        U32 offset;
        U16 length;
        const U8* data; // into the message
    };

    size_t EncodeBest(const Best& b, U8* out, size_t cap);
    size_t EncodeWant(const Want& w, U8* out, size_t cap);
    size_t EncodePart(const Part& p, U8* out, size_t cap);
    size_t EncodeMode(bool mine, U8* out, size_t cap);
    bool DecodeBest(const U8* m, size_t n, Best* out);
    bool DecodeWant(const U8* m, size_t n, Want* out);
    bool DecodePart(const U8* m, size_t n, Part* out);
    bool DecodeMode(const U8* m, size_t n, bool* mine);

    // Sends one message to the partner; FALSE when it could not be queued
    // (it is tried again later).
    typedef bool (*SendFn)(const U8* data, size_t n, void* ctx);

    // TRUE for a level whose challenges have a ghost (iGhost.cpp's list).
    typedef bool (*SceneFn)(U32 scene);

    // One session's exchange, on the game thread.
    class Exchange
    {
    public:
        Exchange();

        // A session starts or ends: everything from the partner is dropped.
        // A host says its choice (MODE) again at the next Pump.
        void Reset(bool isHost);

        // Only BESTs for levels `ok` takes are kept (NULL, the default: any).
        // Kept across Reset.
        void SetSceneFilter(SceneFn ok);

        // The host's choice ("Co-op ghost"): MODE when it changes, and with
        // this side's bests.
        void SetHostMode(bool mine);

        // This side's best for the challenge (scene, task) (`blob` NULL:
        // none): when it starts here, when a new best is set, and (`reply`)
        // to answer the partner's BEST. Sends BEST at the next Pump; the blob
        // is kept for a WANT (the last kMaxOurs challenges).
        void LocalBest(U32 scene, U8 task, F32 time, const U8* blob, size_t size,
                       bool reply = false);

        // Every held best becomes "none" (the saved ghosts were deleted).
        void ClearLocal();

        // A challenge the partner sent a BEST for since the last call (FALSE
        // when there is none). `answer`: one of them was not itself an answer,
        // so the game answers with its own best (LocalBest, `reply`). The game
        // also asks for the partner's ghost here when it will want it.
        bool TakeNews(U32* scene, U8* task, bool* answer);

        // A message from the partner, at `nowMs`. FALSE when it was dropped.
        bool Receive(const U8* m, size_t n, U64 nowMs);

        // Sends what is due: the host's MODE, this side's BEST, a WANT, ghost
        // parts (rate limited).
        void Pump(U64 nowMs, SendFn send, void* ctx);

        // Sends only the host's MODE when it is due (a game that races with
        // no ghost still says the session's choice).
        void PumpMode(SendFn send, void* ctx);

        // Asks for the partner's ghost of (scene, task) if they have one we
        // do not: the caller decided it wants it (iGhost::UsePartnerGhost).
        void Request(U32 scene, U8 task);

        // The partner's best for (scene, task); FALSE when none came.
        bool PartnerBest(U32 scene, U8 task, F32* time, U32* crc) const;

        // The partner's ghost for (scene, task) once whole and valid, else
        // NULL. It stays until the session ends or a newer one replaces it.
        const std::vector<U8>* PartnerGhost(U32 scene, U8 task) const;

        // The host's choice as this side should follow it: a guest takes the
        // host's from its MODE (or a BEST); a host its own.
        bool HostModeMine() const;
        bool HostModeKnown() const;

        U32 Dropped() const
        {
            return mDropped;
        }

    private:
        struct Theirs
        {
            U32 scene;
            U8 task;
            F32 time;
            U32 size;
            U32 crc;
            bool has;
            // The ghost: complete and checked, or coming in.
            std::vector<U8> blob;
            bool whole;
            std::vector<U8> got; // a flag per part
            U32 partsLeft;
            U64 lastPartMs;
            U64 lastWantMs;
            bool wanted;
            bool wantSent;
            bool news;   // a BEST came that the game has not taken
            bool answer; // ... and one of them wants an answer
        };

        // One of this side's bests, kept to answer a WANT.
        struct Ours
        {
            bool used;
            U32 scene;
            U8 task;
            F32 time;
            std::vector<U8> blob;
            U32 crc;
            bool have;
            bool bestDue;
            bool bestReply; // the BEST due is only an answer
            bool wantDue;   // asked for; sent when no other transfer runs
            U32 sends;
            U32 stamp;    // the newest is the highest
        };

        Theirs* Find(U32 scene, U8 task);
        const Theirs* Find(U32 scene, U8 task) const;
        Theirs* Make(U32 scene, U8 task);

        Ours* FindOurs(U32 scene, U8 task);
        const Ours* FindOurs(U32 scene, U8 task) const;
        void StopSending(S32 index);

        std::vector<Theirs> mTheirs;
        Ours mOurs[kMaxOurs];
        U32 mStamp;

        // Sending one of our ghosts (mOurs index; -1: none).
        S32 mSendIndex;
        U32 mSendOffset;
        U64 mLastPumpMs;
        F32 mTokens;

        bool mIsHost;
        bool mHostMine;
        bool mHostModeKnown;
        bool mModeDue; // host: MODE to send
        SceneFn mSceneOk;
        U32 mDropped;
    };
} // namespace iGhostNet

#endif
