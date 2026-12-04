// tssm_ghosttest: the time trial ghost's data and co-op exchange (iGhostData.h,
// iGhostNet.h), without the game.
//
//   tssm_ghosttest [iterations]
//
// What it checks:
//   - rotations: a quaternion from a rotation's rows and back, scaled rows too,
//     and the 16-bit packing;
//   - the recorder: the same path recorded at 30, 60, 120 and 144 frames a
//     second gives the same samples (the fixed clock), a jump is marked, the
//     finish ends the run, an overlong run is refused;
//   - the blob: a round trip encodes back to the same bytes; every cut-short
//     length, every flipped byte (the CRC), and mutations with the CRC made
//     good again are refused or decode to something that encodes back the same
//     (canonical); random bytes never decode; nothing crashes;
//   - the pose between samples, and no blend into a jump;
//   - co-op: whose ghost (fastest / my own), and that it never changes once
//     the player has control; the messages' strict decoding; a host and a
//     guest exchanging bests and a ghost through a loopback (the host's
//     choice followed, the rate limit kept, late, duplicate and foreign parts
//     ignored, a ghost that does not decode refused and not asked for again);
//     only one side starting the challenge (the other answers with its best,
//     once, and its faster ghost travels), two ghosts asked for at once, a
//     deletion heard as "none"; and random messages into an exchange.

#include "iGhostData.h"
#include "iGhostNet.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <deque>
#include <vector>

static int sFailures;
static int sChecks;

#define CHECK(c)                                                                               \
    do                                                                                         \
    {                                                                                          \
        sChecks++;                                                                             \
        if (!(c))                                                                              \
        {                                                                                      \
            sFailures++;                                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                \
        }                                                                                      \
    } while (0)

// A small fixed generator, so every run tests the same inputs.
static U32 sSeed = 12345;
static U32 Rand()
{
    sSeed ^= sSeed << 13;
    sSeed ^= sSeed >> 17;
    sSeed ^= sSeed << 5;
    return sSeed;
}
static F32 RandF(F32 lo, F32 hi)
{
    return lo + (hi - lo) * (Rand() & 0xFFFFFF) / (F32)0xFFFFFF;
}

static bool Near(F32 a, F32 b, F32 eps)
{
    return fabsf(a - b) <= eps;
}

// --- rotations ---------------------------------------------------------------------------

static void QuatMulVec(const F32 q[4], const F32 v[3], F32 out[3])
{
    F32 r[3], u[3], a[3];
    iGhost::RowsFromQuat(q, r, u, a);
    for (int i = 0; i < 3; i++)
    {
        out[i] = v[0] * r[i] + v[1] * u[i] + v[2] * a[i];
    }
}

static void TestRotations()
{
    for (int k = 0; k < 2000; k++)
    {
        F32 q[4] = { RandF(-1, 1), RandF(-1, 1), RandF(-1, 1), RandF(-1, 1) };
        F32 len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (len < 0.1f)
        {
            continue;
        }
        for (int i = 0; i < 4; i++)
        {
            q[i] /= len;
        }
        F32 r[3], u[3], a[3];
        iGhost::RowsFromQuat(q, r, u, a);
        // Scaled rows give the same rotation.
        const F32 sc = RandF(0.5f, 3.0f);
        for (int i = 0; i < 3; i++)
        {
            r[i] *= sc;
            u[i] *= sc;
            a[i] *= sc;
        }
        F32 back[4];
        iGhost::QuatFromRows(r, u, a, back);
        const F32 dot = fabsf(q[0] * back[0] + q[1] * back[1] + q[2] * back[2] + q[3] * back[3]);
        CHECK(dot > 0.9999f);

        S16 packed[4];
        F32 unpacked[4];
        iGhost::PackQuat(q, packed);
        iGhost::UnpackQuat(packed, unpacked);
        const F32 v[3] = { 1.0f, 2.0f, 3.0f };
        F32 v1[3], v2[3];
        QuatMulVec(q, v, v1);
        QuatMulVec(unpacked, v, v2);
        CHECK(Near(v1[0], v2[0], 0.002f) && Near(v1[1], v2[1], 0.002f) &&
              Near(v1[2], v2[2], 0.002f));
    }
    // A degenerate matrix gives the identity, not a NaN.
    const F32 zero[3] = { 0, 0, 0 };
    F32 q[4];
    iGhost::QuatFromRows(zero, zero, zero, q);
    CHECK(q[0] == q[0] && q[3] == q[3]);
}

// --- recording ---------------------------------------------------------------------------

// A path: a car on a curve, turning, with a running animation.
static void PathAt(F32 t, iGhost::Frame* f)
{
    memset(f, 0, sizeof(*f));
    f->pos[0] = 30.0f * sinf(t * 0.2f);
    f->pos[1] = 2.0f + 0.5f * sinf(t);
    f->pos[2] = 12.0f * t;
    const F32 yaw = 0.3f * t;
    f->quat[0] = 0.0f;
    f->quat[1] = sinf(yaw * 0.5f);
    f->quat[2] = 0.0f;
    f->quat[3] = cosf(yaw * 0.5f);
    f->modelId = 0xC0FFEE01;
    f->modelKind = iGhost::kModelCar;
    // Two states taking turns, each running 2 seconds.
    f->anim = ((int)(t / 2.0f) & 1) ? 0x1111 : 0x2222;
    f->animTime = fmodf(t, 2.0f);
}

static bool Record(F32 fps, F32 finish, iGhost::Run* out, F32 jumpAt = -1.0f)
{
    iGhost::Recorder rec;
    rec.Begin('BB01', 2, iGhost::kDefaultHz, iGhost::FilesTag("XB"));
    const F32 dt = 1.0f / fps;
    F32 clock = 0.0f;
    for (int i = 0;; i++)
    {
        iGhost::Frame f;
        PathAt(clock, &f);
        if (jumpAt >= 0.0f && clock >= jumpAt)
        {
            f.pos[0] += 500.0f;
        }
        rec.Push(clock, f);
        if (clock >= finish - 1e-4f)
        {
            break;
        }
        clock += dt;
        if (clock > finish)
        {
            clock = finish;
        }
    }
    return rec.Finish(finish, out);
}

static void TestRecorder()
{
    iGhost::Run runs[4];
    const F32 rates[4] = { 30.0f, 60.0f, 120.0f, 144.0f };
    for (int i = 0; i < 4; i++)
    {
        CHECK(Record(rates[i], 31.37f, &runs[i]));
    }
    // 20 a second over 31.37 s: samples 0..628 (the last one at or just past the finish).
    CHECK(runs[0].samples.size() == 629);
    for (int i = 1; i < 4; i++)
    {
        CHECK(runs[i].samples.size() == runs[0].samples.size());
        CHECK(runs[i].finish == runs[0].finish);
    }
    // Each sample close to the path at its time, whatever the frame rate (the
    // linear blend between frames is the only error).
    F32 worst = 0.0f;
    for (int i = 0; i < 4; i++)
    {
        for (size_t k = 0; k + 1 < runs[i].samples.size(); k++)
        {
            iGhost::Frame f;
            PathAt(k / 20.0f, &f);
            for (int c = 0; c < 3; c++)
            {
                F32 d = fabsf(runs[i].samples[k].pos[c] - f.pos[c]);
                worst = d > worst ? d : worst;
            }
        }
    }
    printf("ghosttest: worst sample error over 30/60/120/144 fps: %.4f units\n", worst);
    CHECK(worst < 0.05f);
    // The state table and the model table.
    CHECK(runs[0].anims.size() == 2 && runs[0].models.size() == 1 &&
          runs[0].models[0].kind == iGhost::kModelCar);

    // A jump (a checkpoint) is a cut, and the pose does not blend into it.
    iGhost::Run jump;
    CHECK(Record(60.0f, 10.0f, &jump, 5.0f));
    int cuts = 0;
    size_t cutAt = 0;
    for (size_t k = 0; k < jump.samples.size(); k++)
    {
        if (jump.samples[k].flags & iGhost::kSampleCut)
        {
            cuts++;
            cutAt = k;
        }
    }
    CHECK(cuts == 1 && cutAt == 100);
    iGhost::Pose p;
    iGhost::PoseAt(jump, 99.5f / 20.0f, &p);
    CHECK(fabsf(p.pos[0] - jump.samples[99].pos[0]) < 0.001f);

    // Too long: refused. Never begun: refused. Too short a finish: refused.
    iGhost::Recorder rec;
    rec.Begin('BB01', 2, 20, 0);
    iGhost::Frame f;
    PathAt(0, &f);
    for (U32 i = 0; i <= iGhost::kMaxSamples + 10; i++)
    {
        rec.Push(i / 20.0f, f);
    }
    iGhost::Run r;
    CHECK(rec.Overflowed() && !rec.Finish(iGhost::kMaxSamples / 20.0f, &r));
    iGhost::Recorder idle;
    CHECK(!idle.Finish(1.0f, &r));
    iGhost::Recorder once;
    once.Begin('BB01', 2, 20, 0);
    once.Push(0.0f, f);
    CHECK(!once.Finish(0.0f, &r));
}

// --- the blob ------------------------------------------------------------------------------

static void TestBlob()
{
    iGhost::Run run;
    CHECK(Record(60.0f, 12.5f, &run));
    std::vector<U8> blob;
    CHECK(iGhost::Encode(run, blob));
    CHECK(blob.size() == iGhost::kHeaderSize + 8 + 4 * run.anims.size() +
                             iGhost::kSampleSize * run.samples.size());
    printf("ghosttest: a 12.5 s run is %u bytes (%u samples); the cap is %u bytes\n",
           (unsigned)blob.size(), (unsigned)run.samples.size(), (unsigned)iGhost::kMaxBlob);

    iGhost::Run back;
    const char* why = NULL;
    CHECK(iGhost::Decode(&blob[0], blob.size(), &back, &why));
    std::vector<U8> again;
    CHECK(iGhost::Encode(back, again) && again == blob);
    CHECK(back.scene == 'BB01' && back.task == 2 && back.finish == 12.5f);
    char files[8];
    iGhost::FilesName(back.files, files);
    CHECK(strcmp(files, "XB") == 0);

    // Every shorter length, and one byte more.
    int refused = 0;
    for (size_t n = 0; n < blob.size(); n++)
    {
        refused += !iGhost::Decode(&blob[0], n, &back, NULL);
    }
    CHECK(refused == (int)blob.size());
    std::vector<U8> longer = blob;
    longer.push_back(0);
    CHECK(!iGhost::Decode(&longer[0], longer.size(), &back, NULL));
    CHECK(!iGhost::Decode(NULL, 100, &back, NULL));

    // Every byte flipped: the CRC (or a check before it) refuses it.
    refused = 0;
    for (size_t i = 0; i < blob.size(); i++)
    {
        std::vector<U8> b = blob;
        b[i] ^= (U8)(1 + (Rand() % 255));
        refused += !iGhost::Decode(&b[0], b.size(), &back, NULL);
    }
    CHECK(refused == (int)blob.size());

    // Mutations with the CRC made good: refused, or canonical.
    int accepted = 0;
    int bad = 0;
    for (int k = 0; k < 20000; k++)
    {
        std::vector<U8> b = blob;
        const int edits = 1 + Rand() % 4;
        for (int e = 0; e < edits; e++)
        {
            // Mostly the header and the tables, where the checks are.
            size_t at = (Rand() & 1) ? Rand() % 80 : Rand() % b.size();
            b[at] = (U8)Rand();
        }
        memset(&b[44], 0, 4);
        U32 crc = iGhost::Crc32(&b[0], b.size());
        b[44] = (U8)crc;
        b[45] = (U8)(crc >> 8);
        b[46] = (U8)(crc >> 16);
        b[47] = (U8)(crc >> 24);
        iGhost::Run m;
        if (iGhost::Decode(&b[0], b.size(), &m, NULL))
        {
            accepted++;
            std::vector<U8> re;
            if (!iGhost::Encode(m, re) || re != b)
            {
                bad++;
            }
            // A decoded run can be posed anywhere without trouble.
            iGhost::Pose p;
            iGhost::PoseAt(m, RandF(-5.0f, 50.0f), &p);
            if (!(p.pos[0] == p.pos[0]) || p.model >= m.models.size())
            {
                bad++;
            }
        }
        else
        {
            CHECK(m.samples.empty() && m.models.empty());
        }
    }
    printf("ghosttest: %d of 20000 mutated blobs (CRC made good) decoded, all canonical\n",
           accepted);
    CHECK(bad == 0);

    // Random bytes, of random and of plausible sizes.
    for (int k = 0; k < 5000; k++)
    {
        std::vector<U8> b(Rand() % 4096);
        for (size_t i = 0; i < b.size(); i++)
        {
            b[i] = (U8)Rand();
        }
        if (b.size() >= 4 && (k & 1))
        {
            memcpy(&b[0], "TGST", 4);
        }
        iGhost::Run m;
        CHECK(!iGhost::Decode(b.empty() ? NULL : &b[0], b.size(), &m, NULL));
    }

    // Runs Encode refuses: what Decode would refuse.
    iGhost::Run r = run;
    r.task = 6;
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.finish = NAN;
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.samples[3].pos[1] = INFINITY;
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.samples[3].model = 1;
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.samples[3].anim = (U8)r.anims.size();
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.samples[3].rot[0] = r.samples[3].rot[1] = r.samples[3].rot[2] = r.samples[3].rot[3] = 0;
    CHECK(!iGhost::Encode(r, blob));
    r = run;
    r.finish = run.finish + 5.0f; // longer than its samples
    CHECK(!iGhost::Encode(r, blob));
}

static void TestPose()
{
    iGhost::Run run;
    CHECK(Record(60.0f, 8.0f, &run));
    iGhost::Pose p;
    // On a sample: that sample.
    iGhost::PoseAt(run, 2.0f, &p);
    CHECK(Near(p.pos[2], run.samples[40].pos[2], 0.0001f));
    // Between two: between them.
    iGhost::PoseAt(run, 2.025f, &p);
    CHECK(Near(p.pos[2], 0.5f * (run.samples[40].pos[2] + run.samples[41].pos[2]), 0.0001f));
    // Before the start and after the end: the first and the last.
    iGhost::PoseAt(run, -3.0f, &p);
    CHECK(p.pos[2] == run.samples[0].pos[2]);
    iGhost::PoseAt(run, 99.0f, &p);
    CHECK(p.pos[2] == run.samples.back().pos[2]);
    iGhost::PoseAt(run, NAN, &p);
    CHECK(p.pos[2] == run.samples[0].pos[2]);
    // The animation: its state and time.
    iGhost::PoseAt(run, 1.0f, &p);
    CHECK(p.anim == 0x2222 && Near(p.animTime, 1.0f, 0.002f));
    iGhost::PoseAt(run, 3.0f, &p);
    CHECK(p.anim == 0x1111 && Near(p.animTime, 1.0f, 0.002f));
    // An empty run: hidden.
    iGhost::Run empty;
    iGhost::PoseAt(empty, 1.0f, &p);
    CHECK(p.hidden);
}

// --- co-op ---------------------------------------------------------------------------------

static void TestCoopChoice()
{
    using namespace iGhost;
    CHECK(UsePartnerGhost(kCoopFastest, 60.0f, 50.0f));
    CHECK(!UsePartnerGhost(kCoopFastest, 50.0f, 60.0f));
    CHECK(!UsePartnerGhost(kCoopFastest, 50.0f, 50.0f));
    CHECK(UsePartnerGhost(kCoopFastest, 0.0f, 50.0f));
    CHECK(!UsePartnerGhost(kCoopFastest, 50.0f, 0.0f));
    CHECK(!UsePartnerGhost(kCoopFastest, 50.0f, NAN));
    CHECK(!UsePartnerGhost(kCoopFastest, 50.0f, -1.0f));
    CHECK(!UsePartnerGhost(kCoopMine, 60.0f, 50.0f));
    CHECK(!UsePartnerGhost(kCoopMine, 0.0f, 50.0f));
}

static void TestMessages()
{
    using namespace iGhostNet;
    U8 buf[kMaxMessage + 8];
    Best b = { 'GG02', 4, (U8)(kBestHas | kBestHost | kBestMine | kBestReply), 123.5f, 5000,
               0xDEADBEEF };
    size_t n = EncodeBest(b, buf, sizeof(buf));
    CHECK(n == kBestSize);
    Best b2;
    CHECK(DecodeBest(buf, n, &b2) && b2.scene == b.scene && b2.time == b.time &&
          b2.crc == b.crc && b2.flags == b.flags);
    CHECK(!DecodeBest(buf, n - 1, &b2));
    buf[6] |= 0x80; // a reserved flag
    CHECK(!DecodeBest(buf, n, &b2));
    // Mine without host; a time of NaN; a size beyond the cap; no ghost with a time.
    Best bad = b;
    bad.flags = kBestHas | kBestMine;
    CHECK(EncodeBest(bad, buf, sizeof(buf)) == 0);
    bad = b;
    bad.time = NAN;
    CHECK(EncodeBest(bad, buf, sizeof(buf)) == 0);
    bad = b;
    bad.size = iGhost::kMaxBlob + 1;
    CHECK(EncodeBest(bad, buf, sizeof(buf)) == 0);
    bad = b;
    bad.flags = kBestHost;
    CHECK(EncodeBest(bad, buf, sizeof(buf)) == 0);
    bad.time = 0.0f;
    bad.size = 0;
    bad.crc = 0;
    CHECK(EncodeBest(bad, buf, sizeof(buf)) == kBestSize);

    Want w = { 'DE02', 2, 77 };
    n = EncodeWant(w, buf, sizeof(buf));
    Want w2;
    CHECK(n == kWantSize && DecodeWant(buf, n, &w2) && w2.crc == 77 && w2.task == 2);
    buf[5] = 0;
    CHECK(!DecodeWant(buf, n, &w2));

    U8 data[kPartData];
    for (size_t i = 0; i < sizeof(data); i++)
    {
        data[i] = (U8)i;
    }
    Part p = { 'TR01', 5, 9, kPartData * 3, (U16)kPartData, data };
    n = EncodePart(p, buf, sizeof(buf));
    Part p2;
    CHECK(n == kMaxMessage && DecodePart(buf, n, &p2) && p2.offset == p.offset &&
          memcmp(p2.data, data, kPartData) == 0);
    CHECK(!DecodePart(buf, n - 1, &p2));
    p.offset = 5; // not on a part boundary
    CHECK(EncodePart(p, buf, sizeof(buf)) == 0);
    p.offset = 0;
    p.length = kPartData + 1;
    CHECK(EncodePart(p, buf, sizeof(buf)) == 0);

    // Random bytes: whatever decodes encodes back the same.
    int odd = 0;
    for (int k = 0; k < 100000; k++)
    {
        U8 m[kMaxMessage + 4];
        size_t len = Rand() % sizeof(m);
        for (size_t i = 0; i < len; i++)
        {
            m[i] = (U8)Rand();
        }
        if (len > 0)
        {
            m[0] = (U8)(1 + Rand() % 3);
        }
        U8 re[kMaxMessage + 4];
        if (DecodeBest(m, len, &b2))
        {
            odd += EncodeBest(b2, re, sizeof(re)) != len || memcmp(re, m, len) != 0;
        }
        if (DecodeWant(m, len, &w2))
        {
            odd += EncodeWant(w2, re, sizeof(re)) != len || memcmp(re, m, len) != 0;
        }
        if (DecodePart(m, len, &p2))
        {
            odd += EncodePart(p2, re, sizeof(re)) != len || memcmp(re, m, len) != 0;
        }
    }
    CHECK(odd == 0);
}

// A loopback: each side's messages queued for the other.
struct Wire
{
    std::deque<std::vector<U8>> q;
    size_t bytes;
    bool full;
};

static bool SendTo(const U8* data, size_t n, void* ctx)
{
    Wire* w = (Wire*)ctx;
    if (w->full)
    {
        return false;
    }
    w->q.push_back(std::vector<U8>(data, data + n));
    w->bytes += n;
    return true;
}

static void Deliver(Wire& w, iGhostNet::Exchange& to, U64 now)
{
    while (!w.q.empty())
    {
        to.Receive(&w.q.front()[0], w.q.front().size(), now);
        w.q.pop_front();
    }
}

static void TestExchange()
{
    using namespace iGhostNet;
    iGhost::Run fast;
    iGhost::Run slow;
    CHECK(Record(60.0f, 40.0f, &fast));
    CHECK(Record(60.0f, 55.0f, &slow));
    std::vector<U8> fastBlob;
    std::vector<U8> slowBlob;
    CHECK(iGhost::Encode(fast, fastBlob) && iGhost::Encode(slow, slowBlob));

    Exchange host;
    Exchange guest;
    host.Reset(true);
    guest.Reset(false);
    Wire toGuest = {};
    Wire toHost = {};

    // The host chose "My own": the guest follows it.
    host.SetHostMode(true);
    host.LocalBest('BB01', 2, fast.finish, &fastBlob[0], fastBlob.size());
    guest.LocalBest('BB01', 2, slow.finish, &slowBlob[0], slowBlob.size());
    U64 now = 1000;
    host.Pump(now, SendTo, &toGuest);
    guest.Pump(now, SendTo, &toHost);
    Deliver(toGuest, guest, now);
    Deliver(toHost, host, now);
    CHECK(guest.HostModeKnown() && guest.HostModeMine());
    F32 t = 0.0f;
    CHECK(guest.PartnerBest('BB01', 2, &t, NULL) && t == fast.finish);
    CHECK(host.PartnerBest('BB01', 2, &t, NULL) && t == slow.finish);
    // Nothing asked: no ghost travels (the host's MODE and BEST, the guest's BEST).
    CHECK(toGuest.bytes == kModeSize + kBestSize && toHost.bytes == kBestSize);

    // "Fastest player": the guest asks for the host's ghost; the host never asks for the slower.
    host.SetHostMode(false);
    host.Pump(now, SendTo, &toGuest);
    Deliver(toGuest, guest, now);
    CHECK(!guest.HostModeMine());
    CHECK(iGhost::UsePartnerGhost(iGhost::kCoopFastest, slow.finish, fast.finish));
    CHECK(!iGhost::UsePartnerGhost(iGhost::kCoopFastest, fast.finish, slow.finish));
    guest.Request('BB01', 2);
    size_t sentBefore = toGuest.bytes;
    U64 start = now;
    for (int frame = 0; frame < 60 * 30 && guest.PartnerGhost('BB01', 2) == NULL; frame++)
    {
        now += 16;
        guest.Pump(now, SendTo, &toHost);
        Deliver(toHost, host, now);
        host.Pump(now, SendTo, &toGuest);
        Deliver(toGuest, guest, now);
    }
    const std::vector<U8>* got = guest.PartnerGhost('BB01', 2);
    CHECK(got != NULL && *got == fastBlob);
    const F32 secs = (now - start) / 1000.0f;
    const F32 rate = (toGuest.bytes - sentBefore) / (secs > 0.001f ? secs : 0.001f);
    printf("ghosttest: a %u-byte ghost crossed in %.2f s (%.0f bytes/s, limit %u)\n",
           (unsigned)fastBlob.size(), secs, rate, (unsigned)kSendBytesPerSec);
    CHECK(rate <= kSendBytesPerSec * 1.3f);
    CHECK(host.PartnerGhost('BB01', 2) == NULL);

    // A part for a ghost not asked for, a stale crc, a duplicate: nothing changes.
    U8 buf[kMaxMessage];
    Part p = { 'BB01', 3, 1, 0, 10, &fastBlob[0] };
    size_t n = EncodePart(p, buf, sizeof(buf));
    CHECK(guest.Receive(buf, n, now));
    CHECK(guest.PartnerGhost('BB01', 3) == NULL);

    // A ghost whose parts arrive but which does not decode: refused, not asked for again.
    Exchange g2;
    g2.Reset(false);
    std::vector<U8> broken = fastBlob;
    broken[20] ^= 1; // the sample count: the CRC no longer matches
    Best b = { 'BB01', 2, (U8)(kBestHas | kBestHost), fast.finish, (U32)broken.size(),
               iGhost::BlobCrc(&broken[0], broken.size()) };
    n = EncodeBest(b, buf, sizeof(buf));
    CHECK(g2.Receive(buf, n, now));
    g2.Request('BB01', 2);
    Wire sink = {};
    g2.Pump(now, SendTo, &sink);
    CHECK(sink.q.size() == 1 && sink.q.front()[0] == MSG_WANT);
    for (U32 off = 0; off < broken.size(); off += kPartData)
    {
        Part bp = { 'BB01', 2, b.crc, off,
                    (U16)(broken.size() - off < kPartData ? broken.size() - off : kPartData),
                    &broken[off] };
        n = EncodePart(bp, buf, sizeof(buf));
        g2.Receive(buf, n, now);
    }
    CHECK(g2.PartnerGhost('BB01', 2) == NULL && g2.Dropped() == 1);
    sink.q.clear();
    g2.Pump(now + 60000, SendTo, &sink);
    CHECK(sink.q.empty());

    // A guest may not send a host's BEST; a host may not take a guest's for the host's.
    Exchange h2;
    h2.Reset(true);
    n = EncodeBest(b, buf, sizeof(buf));
    CHECK(!h2.Receive(buf, n, now));

    // Random messages into an exchange: no ghost appears, nothing breaks.
    Exchange g3;
    g3.Reset(false);
    for (int k = 0; k < 200000; k++)
    {
        U8 m[kMaxMessage + 4];
        size_t len = 1 + Rand() % (k < 100000 ? 40 : sizeof(m) - 1);
        for (size_t i = 0; i < len; i++)
        {
            m[i] = (U8)Rand();
        }
        m[0] = (U8)(Rand() % 5);
        if ((k & 7) == 0 && len >= kBestSize)
        {
            // A plausible BEST of a small ghost, so parts are taken in.
            Best rb = { 'BB01', (U8)(1 + Rand() % 5), (U8)(kBestHas | kBestHost), 10.0f,
                        (U32)(iGhost::kHeaderSize + Rand() % 2000), Rand() };
            len = EncodeBest(rb, m, sizeof(m));
            g3.Receive(m, len, k);
            g3.Request(rb.scene, rb.task);
            continue;
        }
        g3.Receive(m, len, k);
        if ((k & 1023) == 0)
        {
            Wire s = {};
            g3.Pump(k, SendTo, &s);
        }
    }
    for (U8 task = 1; task <= 5; task++)
    {
        CHECK(g3.PartnerGhost('BB01', task) == NULL);
    }
    printf("ghosttest: %u random co-op messages dropped\n", (unsigned)g3.Dropped());

    // A blocked wire: nothing is lost, the BEST goes once it can.
    Exchange h3;
    h3.Reset(true);
    h3.LocalBest('SC02', 4, fast.finish, &fastBlob[0], fastBlob.size());
    Wire blocked = {};
    blocked.full = true;
    h3.Pump(10, SendTo, &blocked);
    blocked.full = false;
    h3.Pump(20, SendTo, &blocked);
    CHECK(blocked.q.size() == 2 && blocked.q.front()[0] == MSG_MODE &&
          blocked.q.back()[0] == MSG_BEST);
}

static bool GhostLevel(U32 scene)
{
    static const U32 kLevels[] = { 'BB01', 'GG02', 'PT02', 'TT02', 'DE02', 'SC02', 'TR01' };
    for (size_t i = 0; i < sizeof(kLevels) / sizeof(kLevels[0]); i++)
    {
        if (kLevels[i] == scene)
        {
            return true;
        }
    }
    return false;
}

// Finding 10: the host's "Co-op ghost" reaches the guest at the session's
// start (MODE), before any challenge and whether or not either races with a
// ghost; again when it changes; only from a host.
static void TestMode()
{
    using namespace iGhostNet;
    U8 buf[8];
    bool mine = false;
    CHECK(EncodeMode(true, buf, sizeof(buf)) == kModeSize && DecodeMode(buf, kModeSize, &mine) && mine);
    CHECK(EncodeMode(false, buf, sizeof(buf)) == kModeSize && DecodeMode(buf, kModeSize, &mine) &&
          !mine);
    CHECK(EncodeMode(true, buf, 1) == 0);
    CHECK(!DecodeMode(buf, 1, &mine) && !DecodeMode(buf, 3, &mine));
    for (int bit = 1; bit < 8; bit++)
    {
        buf[1] = (U8)(1u << bit);
        CHECK(!DecodeMode(buf, kModeSize, &mine));
    }
    buf[0] = MSG_BEST;
    buf[1] = 0;
    CHECK(!DecodeMode(buf, kModeSize, &mine));

    Exchange host;
    Exchange guest;
    host.Reset(true);
    guest.Reset(false);
    CHECK(!guest.HostModeKnown());
    Wire toGuest = {};
    // No challenge, no best: only the choice goes, and only once.
    host.SetHostMode(true);
    host.PumpMode(SendTo, &toGuest);
    host.Pump(100, SendTo, &toGuest);
    CHECK(toGuest.q.size() == 1 && toGuest.bytes == kModeSize);
    Deliver(toGuest, guest, 100);
    CHECK(guest.HostModeKnown() && guest.HostModeMine());
    host.SetHostMode(false);
    host.PumpMode(SendTo, &toGuest);
    Deliver(toGuest, guest, 200);
    CHECK(guest.HostModeKnown() && !guest.HostModeMine());
    // A blocked wire: the MODE waits and goes later.
    Wire blocked = {};
    blocked.full = true;
    host.SetHostMode(true);
    host.PumpMode(SendTo, &blocked);
    blocked.full = false;
    host.PumpMode(SendTo, &blocked);
    CHECK(blocked.q.size() == 1 && blocked.q.front()[0] == MSG_MODE);
    // A new session: the host says it again; the guest forgets it.
    host.Reset(true);
    guest.Reset(false);
    CHECK(!guest.HostModeKnown());
    host.SetHostMode(true);
    host.Pump(300, SendTo, &toGuest);
    Deliver(toGuest, guest, 300);
    CHECK(guest.HostModeKnown() && guest.HostModeMine());
    // A guest's MODE: the host drops it; a guest sends none.
    EncodeMode(false, buf, sizeof(buf));
    const U32 dropped = host.Dropped();
    CHECK(!host.Receive(buf, kModeSize, 400) && host.Dropped() == dropped + 1);
    Wire fromGuest = {};
    guest.Pump(400, SendTo, &fromGuest);
    guest.PumpMode(SendTo, &fromGuest);
    CHECK(fromGuest.q.empty());
}

// N2: a partner's BESTs for levels without a ghost are dropped, so they
// cannot fill the 40 places and keep out a real challenge's best.
static void TestSceneFilter()
{
    using namespace iGhostNet;
    U8 buf[kMaxMessage];
    for (int filtered = 0; filtered < 2; filtered++)
    {
        Exchange g;
        g.Reset(false);
        if (filtered)
        {
            g.SetSceneFilter(GhostLevel);
        }
        int kept = 0;
        for (U32 i = 0; i < 60; i++)
        {
            Best junk = { 'XX00' + i, (U8)(1 + i % 5), kBestHost, 0.0f, 0, 0 };
            size_t n = EncodeBest(junk, buf, sizeof(buf));
            kept += g.Receive(buf, n, 1000) ? 1 : 0;
        }
        Best real = { 'BB01', 2, kBestHost, 0.0f, 0, 0 };
        size_t n = EncodeBest(real, buf, sizeof(buf));
        const bool took = g.Receive(buf, n, 1000);
        U32 s = 0;
        U8 t = 0;
        bool answer = false;
        bool realNews = false;
        while (g.TakeNews(&s, &t, &answer))
        {
            realNews = realNews || (s == 'BB01' && t == 2);
        }
        if (filtered)
        {
            CHECK(kept == 0 && took && realNews && g.Dropped() == 60);
        }
        else
        {
            // Without it (as before): 40 junk bests, and the real one refused.
            CHECK(kept == (int)kMaxBests && !took && !realNews);
        }
        printf("ghosttest: %s, 60 BESTs for other levels: %d kept; BB01's then %s\n",
               filtered ? "with the level check" : "without it", kept,
               realNews ? "taken" : "refused (the table is full)");
    }
    // The filter stays across a new session.
    Exchange g;
    g.SetSceneFilter(GhostLevel);
    g.Reset(false);
    Best junk = { 'MNU3', 1, kBestHost, 0.0f, 0, 0 };
    size_t n = EncodeBest(junk, buf, sizeof(buf));
    CHECK(!g.Receive(buf, n, 1));
}

// N3: copies of a part already here do not keep a stalled transfer alive:
// with only copies coming, it starts over (a new WANT) after kReceiveTimeoutMs.
static void TestPartTimeout()
{
    using namespace iGhostNet;
    iGhost::Run run;
    CHECK(Record(60.0f, 30.0f, &run));
    std::vector<U8> blob;
    CHECK(iGhost::Encode(run, blob) && blob.size() > kPartData);
    U8 buf[kMaxMessage];
    Exchange g;
    g.Reset(false);
    const U32 crc = iGhost::BlobCrc(&blob[0], blob.size());
    Best b = { run.scene, run.task, (U8)(kBestHas | kBestHost), run.finish, (U32)blob.size(), crc };
    size_t n = EncodeBest(b, buf, sizeof(buf));
    CHECK(g.Receive(buf, n, 1000));
    g.Request(run.scene, run.task);
    Wire w = {};
    g.Pump(1000, SendTo, &w);
    CHECK(w.q.size() == 1 && w.q.front()[0] == MSG_WANT);
    w.q.clear();
    Part p = { run.scene, run.task, crc, 0, (U16)kPartData, &blob[0] };
    n = EncodePart(p, buf, sizeof(buf));
    CHECK(g.Receive(buf, n, 1000));
    // Only copies of part 0, every second, for 40 s.
    bool restarted = false;
    U64 at = 0;
    for (U64 t = 2000; t <= 41000 && !restarted; t += 1000)
    {
        g.Receive(buf, n, t);
        g.Pump(t, SendTo, &w);
        if (!w.q.empty())
        {
            restarted = w.q.front()[0] == MSG_WANT;
            at = t;
            w.q.clear();
        }
    }
    CHECK(restarted && at > 1000 + kReceiveTimeoutMs && at <= 1000 + kReceiveTimeoutMs + 1000);
    printf("ghosttest: a transfer fed only copies of a part starts over after %.0f s\n",
           (at - 1000) / 1000.0);
    // New parts do keep it alive: part 1 every 20 s, never past the limit.
    Exchange g2;
    g2.Reset(false);
    n = EncodeBest(b, buf, sizeof(buf));
    g2.Receive(buf, n, 1000);
    g2.Request(run.scene, run.task);
    g2.Pump(1000, SendTo, &w);
    w.q.clear();
    U32 parts = (U32)((blob.size() + kPartData - 1) / kPartData);
    bool restarted2 = false;
    for (U32 k = 0; k + 1 < parts; k++)
    {
        const U32 off = k * kPartData;
        Part q = { run.scene, run.task, crc, off, (U16)kPartData, &blob[off] };
        n = EncodePart(q, buf, sizeof(buf));
        g2.Receive(buf, n, 1000 + (U64)k * 20000);
        g2.Pump(1000 + (U64)k * 20000 + 1, SendTo, &w);
        restarted2 = restarted2 || !w.q.empty();
        w.q.clear();
    }
    CHECK(!restarted2);
}

static void TestPick()
{
    using namespace iGhost;
    // Before the lock: whatever is known; the partner's only once it has come.
    CHECK(PickGhost(kPickNone, false, true, true, false) == kPickMine);
    CHECK(PickGhost(kPickMine, false, true, true, true) == kPickPartner);
    CHECK(PickGhost(kPickPartner, false, true, false, false) == kPickMine);
    CHECK(PickGhost(kPickNone, false, false, true, false) == kPickNone);
    CHECK(PickGhost(kPickNone, false, false, false, false) == kPickNone);
    // After it: the ghost drawn stays, whatever comes.
    CHECK(PickGhost(kPickMine, true, true, true, true) == kPickMine);
    CHECK(PickGhost(kPickPartner, true, true, false, false) == kPickPartner);
    // A run with none may still get one; one deleted is not drawn.
    CHECK(PickGhost(kPickNone, true, false, true, true) == kPickPartner);
    CHECK(PickGhost(kPickNone, true, true, false, false) == kPickMine);
    CHECK(PickGhost(kPickMine, true, false, false, false) == kPickNone);
    CHECK(PickGhost(kPickMine, true, false, true, true) == kPickNone);
}

// One player's side of a session for the loopback: the exchange, the bests on
// "disk" and what the game does with the news (iGhost.cpp's AnswerNews).
struct Side
{
    iGhostNet::Exchange ex;
    U32 scene[4];
    U8 task[4];
    const std::vector<U8>* blob[4];
    F32 time[4];
    int count;
    iGhost::CoopMode mode;
    bool isHost;

    // A guest follows the host's choice once known (iGhost.cpp's CoopMode).
    iGhost::CoopMode Mode() const
    {
        if (!isHost && ex.HostModeKnown())
        {
            return ex.HostModeMine() ? iGhost::kCoopMine : iGhost::kCoopFastest;
        }
        return mode;
    }

    int Find(U32 s, U8 t) const
    {
        for (int i = 0; i < count; i++)
        {
            if (scene[i] == s && task[i] == t)
            {
                return i;
            }
        }
        return -1;
    }

    void Announce(U32 s, U8 t, bool reply)
    {
        const int i = Find(s, t);
        if (i >= 0)
        {
            ex.LocalBest(s, t, time[i], &(*blob[i])[0], blob[i]->size(), reply);
        }
        else
        {
            ex.LocalBest(s, t, 0.0f, NULL, 0, reply);
        }
    }

    void Answer()
    {
        U32 s = 0;
        U8 t = 0;
        bool answer = false;
        while (ex.TakeNews(&s, &t, &answer))
        {
            if (answer)
            {
                Announce(s, t, true);
            }
            const int i = Find(s, t);
            F32 theirs = 0.0f;
            if (ex.PartnerBest(s, t, &theirs, NULL) &&
                iGhost::UsePartnerGhost(Mode(), i >= 0 ? time[i] : 0.0f, theirs))
            {
                ex.Request(s, t);
            }
        }
    }
};

static void Run2(Side& a, Side& b, Wire& toB, Wire& toA, U64& now, int frames)
{
    for (int f = 0; f < frames; f++)
    {
        now += 16;
        a.Answer();
        b.Answer();
        a.ex.Pump(now, SendTo, &toB);
        b.ex.Pump(now, SendTo, &toA);
        Deliver(toB, b.ex, now);
        Deliver(toA, a.ex, now);
    }
}

static void TestOneSideStarts()
{
    using namespace iGhostNet;
    iGhost::Run fast;
    iGhost::Run slow;
    iGhost::Run other;
    iGhost::Run fourth;
    CHECK(Record(60.0f, 40.0f, &fast));
    CHECK(Record(60.0f, 55.0f, &slow));
    CHECK(Record(60.0f, 30.0f, &other));
    CHECK(Record(60.0f, 35.0f, &fourth));
    std::vector<U8> fastBlob;
    std::vector<U8> slowBlob;
    std::vector<U8> otherBlob;
    std::vector<U8> fourthBlob;
    CHECK(iGhost::Encode(fast, fastBlob) && iGhost::Encode(slow, slowBlob));
    other.task = 3;
    fourth.task = 4;
    CHECK(iGhost::Encode(other, otherBlob) && iGhost::Encode(fourth, fourthBlob));

    // The host is slower and starts BB01 task 2; the guest, faster, has not
    // started it (it talks to Mindy elsewhere): the guest still answers, and
    // the host gets the guest's ghost.
    Side host = {};
    Side guest = {};
    host.ex.Reset(true);
    guest.ex.Reset(false);
    host.isHost = true;
    host.mode = guest.mode = iGhost::kCoopFastest;
    host.scene[0] = 'BB01';
    host.task[0] = 2;
    host.blob[0] = &slowBlob;
    host.time[0] = slow.finish;
    host.count = 1;
    guest.scene[0] = 'BB01';
    guest.task[0] = 2;
    guest.blob[0] = &fastBlob;
    guest.time[0] = fast.finish;
    guest.scene[1] = 'BB01';
    guest.task[1] = 3;
    guest.blob[1] = &otherBlob;
    guest.time[1] = other.finish;
    guest.scene[2] = 'BB01';
    guest.task[2] = 4;
    guest.blob[2] = &fourthBlob;
    guest.time[2] = fourth.finish;
    guest.count = 3;
    Wire toGuest = {};
    Wire toHost = {};
    U64 now = 1000;

    host.Announce('BB01', 2, false);
    Run2(host, guest, toGuest, toHost, now, 2);
    F32 t = 0.0f;
    CHECK(guest.ex.PartnerBest('BB01', 2, &t, NULL) && t == slow.finish);
    CHECK(host.ex.PartnerBest('BB01', 2, &t, NULL) && t == fast.finish);
    // One BEST each way (and the host's MODE): an answer is not answered.
    CHECK(toGuest.bytes == kModeSize + kBestSize && toHost.bytes == kBestSize);
    for (int f = 0; f < 60 * 10 && host.ex.PartnerGhost('BB01', 2) == NULL; f++)
    {
        Run2(host, guest, toGuest, toHost, now, 1);
    }
    const std::vector<U8>* got = host.ex.PartnerGhost('BB01', 2);
    CHECK(got != NULL && *got == fastBlob);
    CHECK(guest.ex.PartnerGhost('BB01', 2) == NULL);

    // The guest starts later, and the host already told its best: still one
    // answer, no endless back and forth.
    const size_t hostBytes = toGuest.bytes;
    const size_t guestBytes = toHost.bytes;
    guest.Announce('BB01', 2, false);
    Run2(host, guest, toGuest, toHost, now, 30);
    CHECK(toHost.bytes - guestBytes == kBestSize && toGuest.bytes - hostBytes == kBestSize);

    // Two challenges asked for at once: one transfer after the other, both whole.
    host.ex.LocalBest('BB01', 3, 0.0f, NULL, 0);
    host.ex.LocalBest('BB01', 4, 0.0f, NULL, 0);
    Run2(host, guest, toGuest, toHost, now, 2);
    CHECK(host.ex.PartnerBest('BB01', 3, &t, NULL) && t == other.finish);
    CHECK(host.ex.PartnerBest('BB01', 4, &t, NULL) && t == fourth.finish);
    for (int f = 0; f < 60 * 20 && (host.ex.PartnerGhost('BB01', 3) == NULL ||
                                     host.ex.PartnerGhost('BB01', 4) == NULL);
         f++)
    {
        Run2(host, guest, toGuest, toHost, now, 1);
    }
    got = host.ex.PartnerGhost('BB01', 3);
    CHECK(got != NULL && *got == otherBlob);
    got = host.ex.PartnerGhost('BB01', 4);
    CHECK(got != NULL && *got == fourthBlob);

    // A guest that announced nothing yet, the host's choice "My own": the
    // guest learns it from the host's answer and asks for nothing.
    Side h2 = {};
    Side g2 = {};
    h2.ex.Reset(true);
    g2.ex.Reset(false);
    h2.isHost = true;
    h2.mode = iGhost::kCoopMine;
    g2.mode = iGhost::kCoopFastest;
    h2.ex.SetHostMode(true);
    h2.scene[0] = g2.scene[0] = 'SC02';
    h2.task[0] = g2.task[0] = 4;
    h2.blob[0] = &fastBlob;
    h2.time[0] = fast.finish;
    g2.blob[0] = &slowBlob;
    g2.time[0] = slow.finish;
    h2.count = g2.count = 1;
    Wire w1 = {};
    Wire w2 = {};
    g2.Announce('SC02', 4, false);
    Run2(h2, g2, w1, w2, now, 30);
    CHECK(g2.ex.HostModeKnown() && g2.ex.HostModeMine());
    CHECK(g2.ex.PartnerBest('SC02', 4, &t, NULL) && t == fast.finish);
    CHECK(w2.bytes == kBestSize && w1.bytes == kModeSize + kBestSize);

    // The saved ghosts deleted: the partner hears "none" and is not sent one.
    host.ex.ClearLocal();
    Run2(host, guest, toGuest, toHost, now, 4);
    CHECK(!guest.ex.PartnerBest('BB01', 2, NULL, NULL));
}

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        sSeed = (U32)strtoul(argv[1], NULL, 10) | 1;
    }
    TestRotations();
    TestRecorder();
    TestBlob();
    TestPose();
    TestCoopChoice();
    TestPick();
    TestMessages();
    TestExchange();
    TestMode();
    TestSceneFilter();
    TestPartTimeout();
    TestOneSideStarts();
    if (sFailures != 0)
    {
        printf("tssm_ghosttest: %d of %d checks failed\n", sFailures, sChecks);
        return 1;
    }
    printf("tssm_ghosttest: all %d checks passed\n", sChecks);
    return 0;
}
