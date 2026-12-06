#ifndef IGHOSTDATA_H
#define IGHOSTDATA_H

#include <types.h>

#include <stddef.h>

#include <vector>

// PC-only: the time trial ghost's data (docs/GHOST.md). A run of a timed
// challenge, sampled on a fixed clock, and its file and network form ("the
// blob"). No game headers, no files, no clocks: everything here is a pure
// function of its arguments, so tssm_ghosttest checks it (malformed input
// included) without the game. The game side is iGhost.cpp.
//
// The blob, little-endian, version 1:
//
//   header (48 bytes)
//     0  magic "TGST"
//     4  u16 version (1)
//     6  u16 header size (48)
//     8  u32 scene (the level's four characters, as xScene::sceneID)
//    12  u8  task (1..5)
//    13  u8  samples a second (5..60)
//    14  u8  models in the model table (1..kMaxModels)
//    15  u8  reserved, 0
//    16  u16 animation states in the state table (0..kMaxAnims)
//    18  u16 reserved, 0
//    20  u32 samples (2..kMaxSamples)
//    24  f32 finish time, seconds from the challenge's start (0 < t <= kMaxTime)
//    28  f32 the model's scale (0.01..100)
//    32  u32 the game files it was recorded with: the platform ID of boot.HIP's
//            PLAT chunk as iFileAssetPlatform reads it (the Xbox files give "BX");
//            0 unknown
//    36  u32 reserved, 0
//    40  u32 reserved, 0
//    44  u32 CRC-32 of the whole blob with these four bytes as zero
//   models: per model, u32 model ID (xModelInstance::modelID), u8 kind
//           (kModel*), 3 bytes of 0
//   states: per state, u32 state ID (xAnimState::ID)
//   samples: kSampleSize bytes each
//     0  f32 x, y, z (the drawn root, world units)
//    12  s16 x4 rotation quaternion, x y z w, in 1/32767
//    20  u8  state (index in the state table; kNoAnim: keep the model's own)
//    21  u8  blend state (index; kNoAnim: none)
//    22  u16 state time, 1/1000 s
//    24  u16 blend state time, 1/1000 s
//    26  u8  blend weight of the blend state, 1/255
//    27  u8  model (index in the model table)
//    28  u8  flags (kSampleHidden, kSampleCut)
//    29  u8  0
//
// Everything is checked on the way in: sizes against the counts, the CRC,
// floats finite and inside their limits, indices inside their tables, the
// quaternion of unit length, reserved bytes zero and nothing after the end. A
// blob that is accepted encodes back to the same bytes.

namespace iGhost
{
    enum : U16
    {
        kVersion = 1
    };

    enum : U32
    {
        kHeaderSize = 48,
        kSampleSize = 30,
        kModelEntrySize = 8,
        kMaxModels = 8,
        kMaxAnims = 255,
        // 20 samples a second: 7 minutes. The longest timed challenge allows 5.5.
        kMaxSamples = 8400,
        kMaxBlob = kHeaderSize + kMaxModels * kModelEntrySize + kMaxAnims * 4 +
                   kMaxSamples * kSampleSize,
        kDefaultHz = 20
    };

    enum : U8
    {
        kNoAnim = 0xFF,
        kSampleHidden = 0x1, // the player was not drawn
        kSampleCut = 0x2,    // a jump (a checkpoint, a reset): no blend from the sample before
        kSampleFlags = 0x3
    };

    // What a model is, so another costume or another set of game files can
    // stand in for it.
    enum : U8
    {
        kModelSpongeBob = 0,
        kModelPatrick = 1,
        kModelSpongePat = 2,
        kModelCar = 3,
        kModelOther = 4,
        kModelKinds = 5
    };

    static const F32 kMaxTime = 3600.0f;
    static const F32 kWorldLimit = 100000.0f;
    // Farther than this between two samples is a jump, not a move (the car
    // does well under 5 units in a 20th of a second).
    static const F32 kCutDistance = 25.0f;

    struct Model
    {
        U32 id;
        U8 kind;
    };

    struct Sample
    {
        F32 pos[3];
        S16 rot[4];
        U8 anim;
        U8 blendAnim;
        U16 animTime;
        U16 blendTime;
        U8 blendWeight;
        U8 model;
        U8 flags;
    };

    struct Run
    {
        U32 scene;
        U8 task;
        U8 hz;
        U32 files;
        F32 finish;
        F32 scale;
        std::vector<Model> models;
        std::vector<U32> anims;
        std::vector<Sample> samples;

        Run();
        void Clear();
    };

    // The blob of `run`, or FALSE (and `out` empty) when the run breaks a rule
    // Decode would refuse it for.
    bool Encode(const Run& run, std::vector<U8>& out);

    // A run from a blob, or FALSE with a reason (constant text) and `out`
    // cleared.
    bool Decode(const U8* data, size_t size, Run* out, const char** why);

    // The blob's CRC as its header holds it (no check), or 0 when it is too
    // short to have one.
    U32 BlobCrc(const U8* data, size_t size);

    U32 Crc32(const U8* data, size_t size);

    // The game files' platform ID (up to four characters, as iFileAssetPlatform
    // reads it from boot.HIP; the Xbox files give "BX") as the u32 the header
    // holds, and back (`out` at least 5).
    U32 FilesTag(const char* platform);
    void FilesName(U32 tag, char* out);

    // --- rotations ---------------------------------------------------------------------

    // A quaternion (x, y, z, w) from a rotation's three rows (RenderWare's
    // right, up, at), and back. The rows may carry a scale; the quaternion
    // does not.
    void QuatFromRows(const F32 right[3], const F32 up[3], const F32 at[3], F32 q[4]);
    void RowsFromQuat(const F32 q[4], F32 right[3], F32 up[3], F32 at[3]);
    void PackQuat(const F32 q[4], S16 out[4]);
    void UnpackQuat(const S16 in[4], F32 q[4]);

    // --- recording ---------------------------------------------------------------------

    // The player as one frame left it.
    struct Frame
    {
        F32 pos[3];
        F32 quat[4];
        U32 modelId;
        U8 modelKind;
        U32 anim;      // 0: none
        F32 animTime;
        U32 blendAnim; // 0: none
        F32 blendTime;
        F32 blendWeight;
        bool hidden;
    };

    // Samples on the fixed clock from frames on the game's clock: each sample
    // is the frame before and the frame after it, blended at its time, so
    // 30, 60 and 120 frames a second give the same run.
    class Recorder
    {
    public:
        Recorder();
        void Begin(U32 scene, U8 task, U8 hz, U32 files);
        // The frame at `clock` (seconds since the start; never less than the
        // last one's).
        void Push(F32 clock, const Frame& f);
        // Ends the run at `finish` (the last frame pushed is its end) into
        // `out`. FALSE when the run is too long, too short or never began.
        bool Finish(F32 finish, Run* out, F32 scale = 1.0f);
        bool Active() const
        {
            return mActive;
        }
        bool Overflowed() const
        {
            return mOverflow;
        }
        U32 SampleCount() const
        {
            return (U32)mRun.samples.size();
        }
        void Stop()
        {
            mActive = false;
        }

    private:
        void Add(const Frame& f, bool cut);
        U8 ModelIndex(U32 id, U8 kind);
        U8 AnimIndex(U32 id);

        Run mRun;
        Frame mLast;
        F32 mLastClock;
        bool mHaveLast;
        bool mActive;
        bool mOverflow;
        bool mCutPending;
    };

    // --- playing back --------------------------------------------------------------------

    struct Pose
    {
        F32 pos[3];
        F32 quat[4];
        U8 model;      // index in the run's model table
        U32 anim;      // state ID, 0: keep the model's own
        F32 animTime;
        U32 blendAnim; // 0: none
        F32 blendTime;
        F32 blendWeight;
        bool hidden;
    };

    // The run at `t` seconds, between its two samples. Before the first sample
    // it is the first, after the last the last.
    void PoseAt(const Run& run, F32 t, Pose* out);

    // --- co-op ------------------------------------------------------------------------------

    enum CoopMode
    {
        kCoopFastest = 0, // both players see the faster player's ghost
        kCoopMine = 1     // each sees their own
    };

    // Whose ghost a player sees: TRUE for the partner's. `mine`/`theirs` are
    // the best times (seconds), <= 0 when that player has none.
    bool UsePartnerGhost(CoopMode mode, F32 mine, F32 theirs);

    // Which ghost is drawn while a challenge runs. Until the player has
    // control (`locked` FALSE) the choice follows what is known: the
    // partner's when it is wanted and has come whole, else this player's,
    // else none. From then on the ghost drawn is kept for the rest of the
    // run, so it never changes mid-race; only a run that has no ghost yet may
    // still get one (it appears where it is on the clock), and one that is
    // gone (deleted) is not drawn.
    enum GhostPick
    {
        kPickNone = 0,
        kPickMine = 1,
        kPickPartner = 2
    };
    GhostPick PickGhost(GhostPick current, bool locked, bool haveMine, bool partnerWanted,
                        bool partnerReady);

    // The challenge's clock when the player gets control: the start script's
    // countdown, 4.5 s in the Patty Wagon levels and 1 s on the slides.
    const F32 kControlCar = 4.5f;
    const F32 kControlSlide = 1.0f;
} // namespace iGhost

#endif
