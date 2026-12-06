// The time trial ghost's co-op exchange (iGhostNet.h).

#include "iGhostNet.h"

#include "iGhostData.h"

#include <string.h>

namespace iGhostNet
{
    namespace
    {
        void PutU16(U8* p, U16 v)
        {
            p[0] = (U8)v;
            p[1] = (U8)(v >> 8);
        }

        void PutU32(U8* p, U32 v)
        {
            p[0] = (U8)v;
            p[1] = (U8)(v >> 8);
            p[2] = (U8)(v >> 16);
            p[3] = (U8)(v >> 24);
        }

        U16 GetU16(const U8* p)
        {
            return (U16)(p[0] | (p[1] << 8));
        }

        U32 GetU32(const U8* p)
        {
            return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
        }

        bool Finite(F32 f)
        {
            return f == f && f - f == 0.0f;
        }

        bool TaskOk(U8 task)
        {
            return task >= 1 && task <= 5;
        }

        U32 PartLength(U32 size, U32 offset)
        {
            return size - offset < kPartData ? size - offset : (U32)kPartData;
        }

        U32 PartCount(U32 size)
        {
            return (size + kPartData - 1) / kPartData;
        }
    } // namespace

    size_t EncodeBest(const Best& b, U8* out, size_t cap)
    {
        if (cap < kBestSize || !TaskOk(b.task) || (b.flags & ~kBestFlags) ||
            ((b.flags & kBestMine) && !(b.flags & kBestHost)))
        {
            return 0;
        }
        if (b.flags & kBestHas)
        {
            if (!Finite(b.time) || b.time <= 0.0f || b.time > iGhost::kMaxTime ||
                b.size < iGhost::kHeaderSize || b.size > iGhost::kMaxBlob)
            {
                return 0;
            }
        }
        else if (b.time != 0.0f || b.size != 0 || b.crc != 0)
        {
            return 0;
        }
        out[0] = MSG_BEST;
        PutU32(out + 1, b.scene);
        out[5] = b.task;
        out[6] = b.flags;
        U32 t;
        memcpy(&t, &b.time, 4);
        PutU32(out + 7, t);
        PutU32(out + 11, b.size);
        PutU32(out + 15, b.crc);
        return kBestSize;
    }

    bool DecodeBest(const U8* m, size_t n, Best* out)
    {
        if (m == NULL || n != kBestSize || m[0] != MSG_BEST)
        {
            return false;
        }
        Best b;
        b.scene = GetU32(m + 1);
        b.task = m[5];
        b.flags = m[6];
        U32 t = GetU32(m + 7);
        memcpy(&b.time, &t, 4);
        b.size = GetU32(m + 11);
        b.crc = GetU32(m + 15);
        U8 check[kBestSize];
        if (EncodeBest(b, check, sizeof(check)) != kBestSize || memcmp(check, m, kBestSize) != 0)
        {
            return false;
        }
        *out = b;
        return true;
    }

    size_t EncodeWant(const Want& w, U8* out, size_t cap)
    {
        if (cap < kWantSize || !TaskOk(w.task))
        {
            return 0;
        }
        out[0] = MSG_WANT;
        PutU32(out + 1, w.scene);
        out[5] = w.task;
        PutU32(out + 6, w.crc);
        return kWantSize;
    }

    bool DecodeWant(const U8* m, size_t n, Want* out)
    {
        if (m == NULL || n != kWantSize || m[0] != MSG_WANT || !TaskOk(m[5]))
        {
            return false;
        }
        out->scene = GetU32(m + 1);
        out->task = m[5];
        out->crc = GetU32(m + 6);
        return true;
    }

    size_t EncodePart(const Part& p, U8* out, size_t cap)
    {
        if (!TaskOk(p.task) || p.length == 0 || p.length > kPartData ||
            p.offset % kPartData != 0 || p.offset >= iGhost::kMaxBlob ||
            p.offset + p.length > iGhost::kMaxBlob || cap < kPartHeader + p.length ||
            p.data == NULL)
        {
            return 0;
        }
        out[0] = MSG_PART;
        PutU32(out + 1, p.scene);
        out[5] = p.task;
        PutU32(out + 6, p.crc);
        PutU32(out + 10, p.offset);
        PutU16(out + 14, p.length);
        memcpy(out + kPartHeader, p.data, p.length);
        return kPartHeader + p.length;
    }

    size_t EncodeMode(bool mine, U8* out, size_t cap)
    {
        if (cap < kModeSize)
        {
            return 0;
        }
        out[0] = MSG_MODE;
        out[1] = mine ? kModeMine : 0;
        return kModeSize;
    }

    bool DecodeMode(const U8* m, size_t n, bool* mine)
    {
        if (m == NULL || n != kModeSize || m[0] != MSG_MODE || (m[1] & ~kModeFlags) != 0)
        {
            return false;
        }
        *mine = (m[1] & kModeMine) != 0;
        return true;
    }

    bool DecodePart(const U8* m, size_t n, Part* out)
    {
        if (m == NULL || n < kPartHeader + 1 || n > kMaxMessage || m[0] != MSG_PART ||
            !TaskOk(m[5]))
        {
            return false;
        }
        Part p;
        p.scene = GetU32(m + 1);
        p.task = m[5];
        p.crc = GetU32(m + 6);
        p.offset = GetU32(m + 10);
        p.length = GetU16(m + 14);
        p.data = m + kPartHeader;
        if (p.length == 0 || p.length > kPartData || n != kPartHeader + (size_t)p.length ||
            p.offset % kPartData != 0 || p.offset >= iGhost::kMaxBlob ||
            p.offset + p.length > iGhost::kMaxBlob)
        {
            return false;
        }
        *out = p;
        return true;
    }

    // --- the exchange ------------------------------------------------------------------------

    Exchange::Exchange()
    {
        mSceneOk = NULL;
        Reset(false);
    }

    void Exchange::SetSceneFilter(SceneFn ok)
    {
        mSceneOk = ok;
    }

    void Exchange::Reset(bool isHost)
    {
        mTheirs.clear();
        for (U32 i = 0; i < kMaxOurs; i++)
        {
            Ours& o = mOurs[i];
            o.used = false;
            o.scene = 0;
            o.task = 0;
            o.time = 0.0f;
            o.blob.clear();
            o.crc = 0;
            o.have = false;
            o.bestDue = false;
            o.bestReply = false;
            o.wantDue = false;
            o.sends = 0;
            o.stamp = 0;
        }
        mStamp = 0;
        mSendIndex = -1;
        mSendOffset = 0;
        mLastPumpMs = 0;
        mTokens = 0.0f;
        mIsHost = isHost;
        mHostMine = false;
        mHostModeKnown = isHost;
        mModeDue = isHost;
        mDropped = 0;
    }

    void Exchange::SetHostMode(bool mine)
    {
        if (mIsHost && mine != mHostMine)
        {
            mHostMine = mine;
            mModeDue = true;
            // The guest follows it: tell it again with the bests (as answers,
            // so the guest does not answer them all).
            for (U32 i = 0; i < kMaxOurs; i++)
            {
                Ours& o = mOurs[i];
                if (o.used && !o.bestDue)
                {
                    o.bestDue = true;
                    o.bestReply = true;
                }
            }
        }
    }

    Exchange::Ours* Exchange::FindOurs(U32 scene, U8 task)
    {
        for (U32 i = 0; i < kMaxOurs; i++)
        {
            if (mOurs[i].used && mOurs[i].scene == scene && mOurs[i].task == task)
            {
                return &mOurs[i];
            }
        }
        return NULL;
    }

    const Exchange::Ours* Exchange::FindOurs(U32 scene, U8 task) const
    {
        for (U32 i = 0; i < kMaxOurs; i++)
        {
            if (mOurs[i].used && mOurs[i].scene == scene && mOurs[i].task == task)
            {
                return &mOurs[i];
            }
        }
        return NULL;
    }

    void Exchange::StopSending(S32 index)
    {
        if (mSendIndex == index)
        {
            mSendIndex = -1;
            mSendOffset = 0;
        }
    }

    void Exchange::LocalBest(U32 scene, U8 task, F32 time, const U8* blob, size_t size,
                             bool reply)
    {
        if (!TaskOk(task))
        {
            return;
        }
        const U32 crc = (blob != NULL) ? iGhost::BlobCrc(blob, size) : 0;
        const bool have = blob != NULL && size >= iGhost::kHeaderSize &&
                          size <= iGhost::kMaxBlob && Finite(time) && time > 0.0f &&
                          time <= iGhost::kMaxTime;
        Ours* o = FindOurs(scene, task);
        if (o == NULL)
        {
            // A free place, else the oldest not being sent.
            for (U32 i = 0; i < kMaxOurs; i++)
            {
                if (!mOurs[i].used)
                {
                    o = &mOurs[i];
                    break;
                }
                if ((S32)i != mSendIndex && (o == NULL || mOurs[i].stamp < o->stamp))
                {
                    o = &mOurs[i];
                }
            }
            o->used = true;
            o->scene = scene;
            o->task = task;
            o->have = !have; // below: another ghost
        }
        const S32 index = (S32)(o - mOurs);
        if (crc != o->crc || have != o->have)
        {
            StopSending(index);
            o->wantDue = false;
            o->sends = 0;
        }
        o->have = have;
        o->time = have ? time : 0.0f;
        o->crc = have ? crc : 0;
        if (have)
        {
            o->blob.assign(blob, blob + size);
        }
        else
        {
            o->blob.clear();
        }
        // An announcement already due stays one (the partner answers it).
        o->bestReply = reply && (!o->bestDue || o->bestReply);
        o->bestDue = true;
        o->stamp = ++mStamp;
    }

    void Exchange::ClearLocal()
    {
        for (U32 i = 0; i < kMaxOurs; i++)
        {
            Ours& o = mOurs[i];
            if (o.used && o.have)
            {
                StopSending((S32)i);
                o.have = false;
                o.time = 0.0f;
                o.crc = 0;
                o.blob.clear();
                o.wantDue = false;
                o.sends = 0;
                if (!o.bestDue)
                {
                    o.bestDue = true;
                    o.bestReply = true;
                }
            }
        }
    }

    bool Exchange::TakeNews(U32* scene, U8* task, bool* answer)
    {
        for (size_t i = 0; i < mTheirs.size(); i++)
        {
            if (mTheirs[i].news)
            {
                mTheirs[i].news = false;
                *scene = mTheirs[i].scene;
                *task = mTheirs[i].task;
                *answer = mTheirs[i].answer;
                mTheirs[i].answer = false;
                return true;
            }
        }
        return false;
    }

    Exchange::Theirs* Exchange::Find(U32 scene, U8 task)
    {
        for (size_t i = 0; i < mTheirs.size(); i++)
        {
            if (mTheirs[i].scene == scene && mTheirs[i].task == task)
            {
                return &mTheirs[i];
            }
        }
        return NULL;
    }

    const Exchange::Theirs* Exchange::Find(U32 scene, U8 task) const
    {
        for (size_t i = 0; i < mTheirs.size(); i++)
        {
            if (mTheirs[i].scene == scene && mTheirs[i].task == task)
            {
                return &mTheirs[i];
            }
        }
        return NULL;
    }

    Exchange::Theirs* Exchange::Make(U32 scene, U8 task)
    {
        Theirs* t = Find(scene, task);
        if (t != NULL)
        {
            return t;
        }
        if (mTheirs.size() >= kMaxBests)
        {
            return NULL;
        }
        Theirs n;
        n.scene = scene;
        n.task = task;
        n.time = 0.0f;
        n.size = 0;
        n.crc = 0;
        n.has = false;
        n.whole = false;
        n.partsLeft = 0;
        n.lastPartMs = 0;
        n.lastWantMs = 0;
        n.wanted = false;
        n.wantSent = false;
        n.news = false;
        n.answer = false;
        mTheirs.push_back(n);
        return &mTheirs.back();
    }

    bool Exchange::Receive(const U8* m, size_t n, U64 nowMs)
    {
        if (m == NULL || n == 0 || n > kMaxMessage)
        {
            mDropped++;
            return false;
        }

        switch (m[0])
        {
        case MSG_BEST:
        {
            Best b;
            // Exactly one side is the host; only a level with a ghost (the
            // partner cannot fill the table with others).
            if (!DecodeBest(m, n, &b) || ((b.flags & kBestHost) != 0) == mIsHost ||
                (mSceneOk != NULL && !mSceneOk(b.scene)))
            {
                break;
            }
            Theirs* t = Make(b.scene, b.task);
            if (t == NULL)
            {
                break;
            }
            const bool has = (b.flags & kBestHas) != 0;
            if (has != t->has || b.crc != t->crc || b.size != t->size)
            {
                // Another ghost (or none): what came of the old one goes.
                t->blob.clear();
                t->got.clear();
                t->whole = false;
                t->partsLeft = 0;
                t->wantSent = false;
            }
            t->has = has;
            t->time = b.time;
            t->size = b.size;
            t->crc = b.crc;
            t->news = true;
            t->answer = t->answer || (b.flags & kBestReply) == 0;
            if (b.flags & kBestHost)
            {
                mHostMine = (b.flags & kBestMine) != 0;
                mHostModeKnown = true;
            }
            return true;
        }
        case MSG_MODE:
        {
            bool mine = false;
            // From the host only.
            if (!DecodeMode(m, n, &mine) || mIsHost)
            {
                break;
            }
            mHostMine = mine;
            mHostModeKnown = true;
            return true;
        }
        case MSG_WANT:
        {
            Want w;
            if (!DecodeWant(m, n, &w))
            {
                break;
            }
            // Only a ghost this side holds, as last said; one transfer at a
            // time, the others wait their turn.
            Ours* o = FindOurs(w.scene, w.task);
            if (o != NULL && o->have && w.crc == o->crc && (S32)(o - mOurs) != mSendIndex &&
                o->sends < kMaxSendsPerGhost)
            {
                o->wantDue = true;
            }
            return true;
        }
        case MSG_PART:
        {
            Part p;
            if (!DecodePart(m, n, &p))
            {
                break;
            }
            Theirs* t = Find(p.scene, p.task);
            if (t == NULL || !t->has || !t->wanted || t->whole || p.crc != t->crc ||
                p.offset >= t->size || p.length != PartLength(t->size, p.offset))
            {
                // Late or unasked for: not an error of the partner's, nothing kept.
                return true;
            }
            if (t->blob.size() != t->size)
            {
                t->blob.assign(t->size, 0);
                t->got.assign(PartCount(t->size), 0);
                t->partsLeft = PartCount(t->size);
            }
            const U32 index = p.offset / kPartData;
            if (t->got[index])
            {
                // A copy of a part already here keeps nothing alive: only a new
                // part counts as progress (kReceiveTimeoutMs).
                return true;
            }
            t->lastPartMs = nowMs;
            memcpy(&t->blob[p.offset], p.data, p.length);
            t->got[index] = 1;
            t->partsLeft--;
            if (t->partsLeft == 0)
            {
                iGhost::Run run;
                const char* why = NULL;
                if (iGhost::Decode(&t->blob[0], t->blob.size(), &run, &why) &&
                    run.scene == t->scene && run.task == t->task &&
                    iGhost::BlobCrc(&t->blob[0], t->blob.size()) == t->crc)
                {
                    t->whole = true;
                    t->got.clear();
                }
                else
                {
                    // A ghost that does not decode is not asked for again.
                    t->blob.clear();
                    t->got.clear();
                    t->wanted = false;
                    mDropped++;
                    return false;
                }
            }
            return true;
        }
        default:
            break;
        }

        mDropped++;
        return false;
    }

    void Exchange::Request(U32 scene, U8 task)
    {
        Theirs* t = Find(scene, task);
        if (t != NULL && t->has && !t->whole && !t->wanted)
        {
            t->wanted = true;
            t->wantSent = false;
        }
    }

    void Exchange::Pump(U64 nowMs, SendFn send, void* ctx)
    {
        if (send == NULL)
        {
            return;
        }
        U8 buf[kMaxMessage];

        PumpMode(send, ctx);

        for (U32 i = 0; i < kMaxOurs; i++)
        {
            Ours& o = mOurs[i];
            if (!o.used || !o.bestDue)
            {
                continue;
            }
            Best b;
            b.scene = o.scene;
            b.task = o.task;
            b.flags = (U8)((o.have ? kBestHas : 0) | (mIsHost ? kBestHost : 0) |
                           (mIsHost && mHostMine ? kBestMine : 0) |
                           (o.bestReply ? kBestReply : 0));
            b.time = o.have ? o.time : 0.0f;
            b.size = o.have ? (U32)o.blob.size() : 0;
            b.crc = o.have ? o.crc : 0;
            size_t n = EncodeBest(b, buf, sizeof(buf));
            if (n != 0 && !send(buf, n, ctx))
            {
                break; // the rest next time
            }
            o.bestDue = false;
        }

        for (size_t i = 0; i < mTheirs.size(); i++)
        {
            Theirs& t = mTheirs[i];
            if (!t.wanted || !t.has || t.whole)
            {
                continue;
            }
            // Parts that stopped coming: start over.
            if (t.partsLeft != 0 && nowMs - t.lastPartMs > kReceiveTimeoutMs)
            {
                t.blob.clear();
                t.got.clear();
                t.partsLeft = 0;
                t.wantSent = false;
            }
            if (t.partsLeft != 0)
            {
                continue;
            }
            if (t.wantSent && nowMs - t.lastWantMs < kWantEveryMs)
            {
                continue;
            }
            Want w;
            w.scene = t.scene;
            w.task = t.task;
            w.crc = t.crc;
            size_t n = EncodeWant(w, buf, sizeof(buf));
            if (n != 0 && send(buf, n, ctx))
            {
                t.wantSent = true;
                t.lastWantMs = nowMs;
            }
        }

        if (mSendIndex < 0)
        {
            // The next ghost asked for, the one asked for first being the oldest held.
            for (U32 i = 0; i < kMaxOurs; i++)
            {
                Ours& o = mOurs[i];
                if (!o.used || !o.wantDue)
                {
                    continue;
                }
                o.wantDue = false;
                if (o.have && o.sends < kMaxSendsPerGhost)
                {
                    o.sends++;
                    mSendIndex = (S32)i;
                    mSendOffset = 0;
                    break;
                }
            }
        }
        if (mSendIndex >= 0)
        {
            Ours& o = mOurs[mSendIndex];
            const U64 since = mLastPumpMs == 0 ? 0 : nowMs - mLastPumpMs;
            mTokens += (F32)since * (kSendBytesPerSec / 1000.0f);
            const F32 burst = (F32)kSendBytesPerSec / 4.0f;
            mTokens = mTokens > burst ? burst : mTokens;
            // The first part goes at once.
            if (mSendOffset == 0 && mTokens < (F32)kPartData)
            {
                mTokens = (F32)kPartData;
            }
            for (U32 k = 0; k < kPartsPerPump && mSendOffset < o.blob.size(); k++)
            {
                const U32 len = PartLength((U32)o.blob.size(), mSendOffset);
                if (mTokens < (F32)len)
                {
                    break;
                }
                Part p;
                p.scene = o.scene;
                p.task = o.task;
                p.crc = o.crc;
                p.offset = mSendOffset;
                p.length = (U16)len;
                p.data = &o.blob[mSendOffset];
                size_t n = EncodePart(p, buf, sizeof(buf));
                if (n == 0 || !send(buf, n, ctx))
                {
                    break;
                }
                mTokens -= (F32)len;
                mSendOffset += len;
            }
            if (mSendOffset >= o.blob.size())
            {
                StopSending(mSendIndex);
            }
        }
        mLastPumpMs = nowMs;
    }

    void Exchange::PumpMode(SendFn send, void* ctx)
    {
        if (!mIsHost || !mModeDue || send == NULL)
        {
            return;
        }
        U8 buf[kModeSize];
        const size_t n = EncodeMode(mHostMine, buf, sizeof(buf));
        if (n != 0 && send(buf, n, ctx))
        {
            mModeDue = false;
        }
    }

    bool Exchange::PartnerBest(U32 scene, U8 task, F32* time, U32* crc) const
    {
        const Theirs* t = Find(scene, task);
        if (t == NULL || !t->has)
        {
            return false;
        }
        if (time != NULL)
        {
            *time = t->time;
        }
        if (crc != NULL)
        {
            *crc = t->crc;
        }
        return true;
    }

    const std::vector<U8>* Exchange::PartnerGhost(U32 scene, U8 task) const
    {
        const Theirs* t = Find(scene, task);
        return (t != NULL && t->has && t->whole) ? &t->blob : NULL;
    }

    bool Exchange::HostModeMine() const
    {
        return mHostMine;
    }

    bool Exchange::HostModeKnown() const
    {
        return mHostModeKnown;
    }
} // namespace iGhostNet
