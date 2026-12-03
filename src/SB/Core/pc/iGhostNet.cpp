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
        Reset(false);
    }

    void Exchange::Reset(bool isHost)
    {
        mTheirs.clear();
        mScene = 0;
        mTask = 0;
        mTime = 0.0f;
        mBlob.clear();
        mCrc = 0;
        mHave = false;
        mBestDue = false;
        mSending = false;
        mSendOffset = 0;
        mSends = 0;
        mLastPumpMs = 0;
        mTokens = 0.0f;
        mIsHost = isHost;
        mHostMine = false;
        mHostModeKnown = isHost;
        mDropped = 0;
    }

    void Exchange::SetHostMode(bool mine)
    {
        if (mIsHost && mine != mHostMine)
        {
            mHostMine = mine;
            // The guest follows it: tell it again with the challenge's best.
            mBestDue = mTask != 0;
        }
    }

    void Exchange::LocalBest(U32 scene, U8 task, F32 time, const U8* blob, size_t size)
    {
        const U32 crc = (blob != NULL) ? iGhost::BlobCrc(blob, size) : 0;
        const bool have = blob != NULL && size >= iGhost::kHeaderSize &&
                          size <= iGhost::kMaxBlob && Finite(time) && time > 0.0f &&
                          time <= iGhost::kMaxTime;
        if (scene != mScene || task != mTask || crc != mCrc || have != mHave)
        {
            mSending = false;
            mSendOffset = 0;
            mSends = 0;
        }
        mScene = scene;
        mTask = task;
        mHave = have;
        mTime = have ? time : 0.0f;
        mCrc = have ? crc : 0;
        if (have)
        {
            mBlob.assign(blob, blob + size);
        }
        else
        {
            mBlob.clear();
        }
        mBestDue = TaskOk(task);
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
            // Exactly one side is the host.
            if (!DecodeBest(m, n, &b) || ((b.flags & kBestHost) != 0) == mIsHost)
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
            if (b.flags & kBestHost)
            {
                mHostMine = (b.flags & kBestMine) != 0;
                mHostModeKnown = true;
            }
            return true;
        }
        case MSG_WANT:
        {
            Want w;
            if (!DecodeWant(m, n, &w))
            {
                break;
            }
            // Only the ghost of the challenge that started here, as last said.
            if (mHave && w.scene == mScene && w.task == mTask && w.crc == mCrc && !mSending &&
                mSends < kMaxSendsPerGhost)
            {
                mSending = true;
                mSendOffset = 0;
                mSends++;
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
            t->lastPartMs = nowMs;
            if (t->got[index])
            {
                return true;
            }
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

        if (mBestDue)
        {
            Best b;
            b.scene = mScene;
            b.task = mTask;
            b.flags = (U8)((mHave ? kBestHas : 0) | (mIsHost ? kBestHost : 0) |
                           (mIsHost && mHostMine ? kBestMine : 0));
            b.time = mHave ? mTime : 0.0f;
            b.size = mHave ? (U32)mBlob.size() : 0;
            b.crc = mHave ? mCrc : 0;
            size_t n = EncodeBest(b, buf, sizeof(buf));
            if (n == 0 || send(buf, n, ctx))
            {
                mBestDue = false;
            }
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

        if (mSending)
        {
            const U64 since = mLastPumpMs == 0 ? 0 : nowMs - mLastPumpMs;
            mTokens += (F32)since * (kSendBytesPerSec / 1000.0f);
            const F32 burst = (F32)kSendBytesPerSec / 4.0f;
            mTokens = mTokens > burst ? burst : mTokens;
            // The first part goes at once.
            if (mSendOffset == 0 && mTokens < (F32)kPartData)
            {
                mTokens = (F32)kPartData;
            }
            for (U32 k = 0; k < kPartsPerPump && mSendOffset < mBlob.size(); k++)
            {
                const U32 len = PartLength((U32)mBlob.size(), mSendOffset);
                if (mTokens < (F32)len)
                {
                    break;
                }
                Part p;
                p.scene = mScene;
                p.task = mTask;
                p.crc = mCrc;
                p.offset = mSendOffset;
                p.length = (U16)len;
                p.data = &mBlob[mSendOffset];
                size_t n = EncodePart(p, buf, sizeof(buf));
                if (n == 0 || !send(buf, n, ctx))
                {
                    break;
                }
                mTokens -= (F32)len;
                mSendOffset += len;
            }
            if (mSendOffset >= mBlob.size())
            {
                mSending = false;
            }
        }
        mLastPumpMs = nowMs;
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
