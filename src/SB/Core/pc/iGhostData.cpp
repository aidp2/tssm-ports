// The time trial ghost's data (iGhostData.h): the blob, the fixed-clock
// recorder and the pose between two samples.

#include "iGhostData.h"

#include <math.h>
#include <string.h>

namespace iGhost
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

        void PutF32(U8* p, F32 f)
        {
            U32 v;
            memcpy(&v, &f, 4);
            PutU32(p, v);
        }

        U16 GetU16(const U8* p)
        {
            return (U16)(p[0] | (p[1] << 8));
        }

        U32 GetU32(const U8* p)
        {
            return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
        }

        F32 GetF32(const U8* p)
        {
            U32 v = GetU32(p);
            F32 f;
            memcpy(&f, &v, 4);
            return f;
        }

        bool Finite(F32 f)
        {
            return f == f && f - f == 0.0f;
        }

        size_t BlobSize(U32 models, U32 anims, U32 samples)
        {
            return kHeaderSize + (size_t)models * kModelEntrySize + (size_t)anims * 4 +
                   (size_t)samples * kSampleSize;
        }

        // A packed quaternion is of unit length within what 16 bits keep.
        bool UnitQuat(const S16 q[4])
        {
            F32 len = 0.0f;
            for (int i = 0; i < 4; i++)
            {
                F32 c = q[i] / 32767.0f;
                len += c * c;
            }
            return len > 0.98f && len < 1.02f;
        }

        // Why a run cannot be a blob, or NULL.
        const char* Check(const Run& r)
        {
            if (r.task < 1 || r.task > 5)
            {
                return "the task is not 1 to 5";
            }
            if (r.hz < 5 || r.hz > 60)
            {
                return "the sample rate is not 5 to 60 a second";
            }
            if (r.models.empty() || r.models.size() > kMaxModels)
            {
                return "the model table is empty or too long";
            }
            if (r.anims.size() > kMaxAnims)
            {
                return "the state table is too long";
            }
            if (r.samples.size() < 2 || r.samples.size() > kMaxSamples)
            {
                return "the sample count is out of range";
            }
            if (!Finite(r.finish) || r.finish <= 0.0f || r.finish > kMaxTime)
            {
                return "the finish time is out of range";
            }
            // The samples cover the run: the last one is at or after the finish
            // less one step, and none is far past it.
            const F32 span = (F32)(r.samples.size() - 1) / (F32)r.hz;
            if (span + 1.0f / r.hz < r.finish - 0.001f || span > r.finish + 1.0f / r.hz + 0.001f)
            {
                return "the samples do not span the run";
            }
            if (!Finite(r.scale) || r.scale < 0.01f || r.scale > 100.0f)
            {
                return "the scale is out of range";
            }
            for (size_t i = 0; i < r.models.size(); i++)
            {
                if (r.models[i].kind >= kModelKinds)
                {
                    return "a model's kind is unknown";
                }
            }
            for (size_t i = 0; i < r.anims.size(); i++)
            {
                if (r.anims[i] == 0)
                {
                    return "a state ID is 0";
                }
            }
            for (size_t i = 0; i < r.samples.size(); i++)
            {
                const Sample& s = r.samples[i];
                for (int k = 0; k < 3; k++)
                {
                    if (!Finite(s.pos[k]) || s.pos[k] < -kWorldLimit || s.pos[k] > kWorldLimit)
                    {
                        return "a position is out of the world";
                    }
                }
                if (!UnitQuat(s.rot))
                {
                    return "a rotation is not of unit length";
                }
                if (s.anim != kNoAnim && s.anim >= r.anims.size())
                {
                    return "a state index is out of the table";
                }
                if (s.blendAnim != kNoAnim && s.blendAnim >= r.anims.size())
                {
                    return "a blend state index is out of the table";
                }
                if (s.blendAnim == kNoAnim && (s.blendTime != 0 || s.blendWeight != 0))
                {
                    return "a blend without a state";
                }
                if (s.anim == kNoAnim && s.animTime != 0)
                {
                    return "a state time without a state";
                }
                if (s.model >= r.models.size())
                {
                    return "a model index is out of the table";
                }
                if (s.flags & ~kSampleFlags)
                {
                    return "a sample has unknown flags";
                }
            }
            return NULL;
        }

        U32 sCrcTable[256];
        bool sCrcReady;

        void CrcInit()
        {
            for (U32 i = 0; i < 256; i++)
            {
                U32 c = i;
                for (int k = 0; k < 8; k++)
                {
                    c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                }
                sCrcTable[i] = c;
            }
            sCrcReady = true;
        }

        F32 Clamp01(F32 f)
        {
            return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
        }

        U16 PackTime(F32 t)
        {
            if (!Finite(t) || t <= 0.0f)
            {
                return 0;
            }
            F32 ms = t * 1000.0f + 0.5f;
            return ms >= 65535.0f ? 65535 : (U16)ms;
        }

        void Lerp3(const F32 a[3], const F32 b[3], F32 f, F32 out[3])
        {
            for (int i = 0; i < 3; i++)
            {
                out[i] = a[i] + (b[i] - a[i]) * f;
            }
        }

        // Normalised blend along the shorter way.
        void Nlerp(const F32 a[4], const F32 b[4], F32 f, F32 out[4])
        {
            F32 dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
            F32 sign = dot < 0.0f ? -1.0f : 1.0f;
            F32 len = 0.0f;
            for (int i = 0; i < 4; i++)
            {
                out[i] = a[i] + (sign * b[i] - a[i]) * f;
                len += out[i] * out[i];
            }
            if (len < 1e-12f)
            {
                memcpy(out, b, sizeof(F32) * 4);
                return;
            }
            F32 inv = 1.0f / sqrtf(len);
            for (int i = 0; i < 4; i++)
            {
                out[i] *= inv;
            }
        }

        // Two frames blended at `f` (0: a, 1: b). An animation blends only
        // within one state that went forward; otherwise the nearer frame's.
        void LerpFrame(const Frame& a, const Frame& b, F32 f, Frame* out)
        {
            *out = f < 0.5f ? a : b;
            Lerp3(a.pos, b.pos, f, out->pos);
            Nlerp(a.quat, b.quat, f, out->quat);
            if (a.anim == b.anim && b.animTime >= a.animTime)
            {
                out->animTime = a.animTime + (b.animTime - a.animTime) * f;
            }
            if (a.blendAnim == b.blendAnim && b.blendTime >= a.blendTime)
            {
                out->blendTime = a.blendTime + (b.blendTime - a.blendTime) * f;
                out->blendWeight = a.blendWeight + (b.blendWeight - a.blendWeight) * f;
            }
        }
    } // namespace

    Run::Run()
    {
        Clear();
    }

    void Run::Clear()
    {
        scene = 0;
        task = 0;
        hz = kDefaultHz;
        files = 0;
        finish = 0.0f;
        scale = 1.0f;
        models.clear();
        anims.clear();
        samples.clear();
    }

    U32 Crc32(const U8* data, size_t size)
    {
        if (!sCrcReady)
        {
            CrcInit();
        }
        U32 c = 0xFFFFFFFFu;
        for (size_t i = 0; i < size; i++)
        {
            c = sCrcTable[(c ^ data[i]) & 0xFF] ^ (c >> 8);
        }
        return c ^ 0xFFFFFFFFu;
    }

    bool Encode(const Run& r, std::vector<U8>& out)
    {
        out.clear();
        if (Check(r) != NULL)
        {
            return false;
        }

        out.assign(BlobSize((U32)r.models.size(), (U32)r.anims.size(), (U32)r.samples.size()), 0);
        U8* p = &out[0];
        memcpy(p, "TGST", 4);
        PutU16(p + 4, kVersion);
        PutU16(p + 6, kHeaderSize);
        PutU32(p + 8, r.scene);
        p[12] = r.task;
        p[13] = r.hz;
        p[14] = (U8)r.models.size();
        PutU16(p + 16, (U16)r.anims.size());
        PutU32(p + 20, (U32)r.samples.size());
        PutF32(p + 24, r.finish);
        PutF32(p + 28, r.scale);
        PutU32(p + 32, r.files);

        U8* q = p + kHeaderSize;
        for (size_t i = 0; i < r.models.size(); i++, q += kModelEntrySize)
        {
            PutU32(q, r.models[i].id);
            q[4] = r.models[i].kind;
        }
        for (size_t i = 0; i < r.anims.size(); i++, q += 4)
        {
            PutU32(q, r.anims[i]);
        }
        for (size_t i = 0; i < r.samples.size(); i++, q += kSampleSize)
        {
            const Sample& s = r.samples[i];
            PutF32(q, s.pos[0]);
            PutF32(q + 4, s.pos[1]);
            PutF32(q + 8, s.pos[2]);
            for (int k = 0; k < 4; k++)
            {
                PutU16(q + 12 + 2 * k, (U16)s.rot[k]);
            }
            q[20] = s.anim;
            q[21] = s.blendAnim;
            PutU16(q + 22, s.animTime);
            PutU16(q + 24, s.blendTime);
            q[26] = s.blendWeight;
            q[27] = s.model;
            q[28] = s.flags;
        }

        PutU32(p + 44, Crc32(p, out.size()));
        return true;
    }

    U32 BlobCrc(const U8* data, size_t size)
    {
        return (data != NULL && size >= kHeaderSize) ? GetU32(data + 44) : 0;
    }

    bool Decode(const U8* data, size_t size, Run* out, const char** why)
    {
        const char* dummy;
        why = why ? why : &dummy;
        *why = NULL;
        out->Clear();

        if (data == NULL || size < kHeaderSize)
        {
            *why = "shorter than a header";
            return false;
        }
        if (size > kMaxBlob)
        {
            *why = "larger than a ghost can be";
            return false;
        }
        if (memcmp(data, "TGST", 4) != 0)
        {
            *why = "not a ghost";
            return false;
        }
        if (GetU16(data + 4) != kVersion)
        {
            *why = "a ghost of another version";
            return false;
        }
        if (GetU16(data + 6) != kHeaderSize || data[15] != 0 || GetU16(data + 18) != 0 ||
            GetU32(data + 36) != 0 || GetU32(data + 40) != 0)
        {
            *why = "a header this version does not write";
            return false;
        }

        const U32 models = data[14];
        const U32 anims = GetU16(data + 16);
        const U32 samples = GetU32(data + 20);
        if (models < 1 || models > kMaxModels || anims > kMaxAnims || samples < 2 ||
            samples > kMaxSamples)
        {
            *why = "a count is out of range";
            return false;
        }
        if (size != BlobSize(models, anims, samples))
        {
            *why = "the size does not match the counts";
            return false;
        }

        // The CRC over the blob with its own field as zero.
        U8 field[4];
        memcpy(field, data + 44, 4);
        U32 c = Crc32(data, 44);
        // Continue the CRC over four zero bytes and the rest, without a copy.
        {
            if (!sCrcReady)
            {
                CrcInit();
            }
            c ^= 0xFFFFFFFFu;
            static const U8 zero[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 4; i++)
            {
                c = sCrcTable[(c ^ zero[i]) & 0xFF] ^ (c >> 8);
            }
            for (size_t i = 48; i < size; i++)
            {
                c = sCrcTable[(c ^ data[i]) & 0xFF] ^ (c >> 8);
            }
            c ^= 0xFFFFFFFFu;
        }
        if (c != GetU32(field))
        {
            *why = "the CRC does not match (a damaged file)";
            return false;
        }

        Run& r = *out;
        r.scene = GetU32(data + 8);
        r.task = data[12];
        r.hz = data[13];
        r.finish = GetF32(data + 24);
        r.scale = GetF32(data + 28);
        r.files = GetU32(data + 32);

        const U8* q = data + kHeaderSize;
        r.models.resize(models);
        for (U32 i = 0; i < models; i++, q += kModelEntrySize)
        {
            r.models[i].id = GetU32(q);
            r.models[i].kind = q[4];
            if (q[5] != 0 || q[6] != 0 || q[7] != 0)
            {
                *why = "a model entry's padding is not zero";
                out->Clear();
                return false;
            }
        }
        r.anims.resize(anims);
        for (U32 i = 0; i < anims; i++, q += 4)
        {
            r.anims[i] = GetU32(q);
        }
        r.samples.resize(samples);
        for (U32 i = 0; i < samples; i++, q += kSampleSize)
        {
            Sample& s = r.samples[i];
            s.pos[0] = GetF32(q);
            s.pos[1] = GetF32(q + 4);
            s.pos[2] = GetF32(q + 8);
            for (int k = 0; k < 4; k++)
            {
                s.rot[k] = (S16)GetU16(q + 12 + 2 * k);
            }
            s.anim = q[20];
            s.blendAnim = q[21];
            s.animTime = GetU16(q + 22);
            s.blendTime = GetU16(q + 24);
            s.blendWeight = q[26];
            s.model = q[27];
            s.flags = q[28];
            if (q[29] != 0)
            {
                *why = "a sample's padding is not zero";
                out->Clear();
                return false;
            }
        }

        const char* bad = Check(r);
        if (bad != NULL)
        {
            *why = bad;
            out->Clear();
            return false;
        }
        return true;
    }

    U32 FilesTag(const char* platform)
    {
        U32 tag = 0;
        for (int i = 0; platform != NULL && platform[i] != '\0' && i < 4; i++)
        {
            tag |= (U32)(U8)platform[i] << (8 * i);
        }
        return tag;
    }

    void FilesName(U32 tag, char* out)
    {
        int n = 0;
        for (int i = 0; i < 4; i++)
        {
            char c = (char)(tag >> (8 * i));
            if (c == '\0')
            {
                break;
            }
            out[n++] = (c >= 0x20 && c < 0x7F) ? c : '?';
        }
        out[n] = '\0';
    }

    // --- rotations ---------------------------------------------------------------------------

    void QuatFromRows(const F32 right[3], const F32 up[3], const F32 at[3], F32 q[4])
    {
        // The rows without their scale: m[i][j] is row i's j.
        F32 m[3][3];
        const F32* rows[3] = { right, up, at };
        for (int i = 0; i < 3; i++)
        {
            F32 len = sqrtf(rows[i][0] * rows[i][0] + rows[i][1] * rows[i][1] +
                            rows[i][2] * rows[i][2]);
            F32 inv = len > 1e-6f ? 1.0f / len : 0.0f;
            for (int j = 0; j < 3; j++)
            {
                m[i][j] = rows[i][j] * inv;
            }
        }

        F32 trace = m[0][0] + m[1][1] + m[2][2];
        if (trace > 0.0f)
        {
            F32 s = sqrtf(trace + 1.0f) * 2.0f;
            q[3] = 0.25f * s;
            q[0] = (m[1][2] - m[2][1]) / s;
            q[1] = (m[2][0] - m[0][2]) / s;
            q[2] = (m[0][1] - m[1][0]) / s;
        }
        else if (m[0][0] > m[1][1] && m[0][0] > m[2][2])
        {
            F32 s = sqrtf(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
            q[3] = (m[1][2] - m[2][1]) / s;
            q[0] = 0.25f * s;
            q[1] = (m[1][0] + m[0][1]) / s;
            q[2] = (m[2][0] + m[0][2]) / s;
        }
        else if (m[1][1] > m[2][2])
        {
            F32 s = sqrtf(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
            q[3] = (m[2][0] - m[0][2]) / s;
            q[0] = (m[1][0] + m[0][1]) / s;
            q[1] = 0.25f * s;
            q[2] = (m[2][1] + m[1][2]) / s;
        }
        else
        {
            F32 s = sqrtf(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
            q[3] = (m[0][1] - m[1][0]) / s;
            q[0] = (m[2][0] + m[0][2]) / s;
            q[1] = (m[2][1] + m[1][2]) / s;
            q[2] = 0.25f * s;
        }

        F32 len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (!(len > 1e-6f) || !Finite(len))
        {
            q[0] = q[1] = q[2] = 0.0f;
            q[3] = 1.0f;
            return;
        }
        for (int i = 0; i < 4; i++)
        {
            q[i] /= len;
        }
    }

    void RowsFromQuat(const F32 q[4], F32 right[3], F32 up[3], F32 at[3])
    {
        const F32 x = q[0], y = q[1], z = q[2], w = q[3];
        right[0] = 1.0f - 2.0f * (y * y + z * z);
        right[1] = 2.0f * (x * y + z * w);
        right[2] = 2.0f * (x * z - y * w);
        up[0] = 2.0f * (x * y - z * w);
        up[1] = 1.0f - 2.0f * (x * x + z * z);
        up[2] = 2.0f * (y * z + x * w);
        at[0] = 2.0f * (x * z + y * w);
        at[1] = 2.0f * (y * z - x * w);
        at[2] = 1.0f - 2.0f * (x * x + y * y);
    }

    void PackQuat(const F32 q[4], S16 out[4])
    {
        F32 len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (!(len > 1e-6f) || !Finite(len))
        {
            out[0] = out[1] = out[2] = 0;
            out[3] = 32767;
            return;
        }
        for (int i = 0; i < 4; i++)
        {
            F32 c = q[i] / len * 32767.0f;
            c = c > 32767.0f ? 32767.0f : (c < -32767.0f ? -32767.0f : c);
            out[i] = (S16)(c < 0.0f ? c - 0.5f : c + 0.5f);
        }
    }

    void UnpackQuat(const S16 in[4], F32 q[4])
    {
        F32 len = 0.0f;
        for (int i = 0; i < 4; i++)
        {
            q[i] = in[i] / 32767.0f;
            len += q[i] * q[i];
        }
        if (len < 1e-6f)
        {
            q[0] = q[1] = q[2] = 0.0f;
            q[3] = 1.0f;
            return;
        }
        F32 inv = 1.0f / sqrtf(len);
        for (int i = 0; i < 4; i++)
        {
            q[i] *= inv;
        }
    }

    // --- recording ---------------------------------------------------------------------------

    Recorder::Recorder()
    {
        memset(&mLast, 0, sizeof(mLast));
        mLastClock = 0.0f;
        mHaveLast = false;
        mActive = false;
        mOverflow = false;
        mCutPending = false;
    }

    void Recorder::Begin(U32 scene, U8 task, U8 hz, U32 files)
    {
        mRun.Clear();
        mRun.scene = scene;
        mRun.task = task;
        mRun.hz = (hz < 5 || hz > 60) ? (U8)kDefaultHz : hz;
        mRun.files = files;
        mRun.samples.reserve(64 * mRun.hz);
        mHaveLast = false;
        mActive = true;
        mOverflow = false;
        mCutPending = false;
        mLastClock = 0.0f;
    }

    U8 Recorder::ModelIndex(U32 id, U8 kind)
    {
        for (size_t i = 0; i < mRun.models.size(); i++)
        {
            if (mRun.models[i].id == id && mRun.models[i].kind == kind)
            {
                return (U8)i;
            }
        }
        if (mRun.models.size() >= kMaxModels)
        {
            return 0;
        }
        Model m;
        m.id = id;
        m.kind = kind < kModelKinds ? kind : (U8)kModelOther;
        mRun.models.push_back(m);
        return (U8)(mRun.models.size() - 1);
    }

    U8 Recorder::AnimIndex(U32 id)
    {
        if (id == 0)
        {
            return kNoAnim;
        }
        for (size_t i = 0; i < mRun.anims.size(); i++)
        {
            if (mRun.anims[i] == id)
            {
                return (U8)i;
            }
        }
        if (mRun.anims.size() >= kMaxAnims)
        {
            return kNoAnim;
        }
        mRun.anims.push_back(id);
        return (U8)(mRun.anims.size() - 1);
    }

    void Recorder::Add(const Frame& f, bool cut)
    {
        if (mRun.samples.size() >= kMaxSamples)
        {
            mOverflow = true;
            mActive = false;
            return;
        }
        Sample s;
        memset(&s, 0, sizeof(s));
        for (int i = 0; i < 3; i++)
        {
            F32 c = Finite(f.pos[i]) ? f.pos[i] : 0.0f;
            s.pos[i] = c < -kWorldLimit ? -kWorldLimit : (c > kWorldLimit ? kWorldLimit : c);
        }
        PackQuat(f.quat, s.rot);
        s.anim = AnimIndex(f.anim);
        s.animTime = s.anim == kNoAnim ? 0 : PackTime(f.animTime);
        s.blendAnim = AnimIndex(f.blendAnim);
        if (s.blendAnim != kNoAnim)
        {
            s.blendTime = PackTime(f.blendTime);
            F32 w = Finite(f.blendWeight) ? Clamp01(f.blendWeight) : 0.0f;
            s.blendWeight = (U8)(w * 255.0f + 0.5f);
        }
        s.model = ModelIndex(f.modelId, f.modelKind);
        s.flags = (f.hidden ? kSampleHidden : 0) | (cut ? kSampleCut : 0);
        mRun.samples.push_back(s);
    }

    void Recorder::Push(F32 clock, const Frame& f)
    {
        if (!mActive || !Finite(clock))
        {
            return;
        }
        const F32 step = 1.0f / mRun.hz;
        if (!mHaveLast)
        {
            // The first frame is the run's start: sample 0 at its clock.
            mLast = f;
            mLastClock = clock;
            mHaveLast = true;
            Add(f, false);
            return;
        }
        if (clock < mLastClock)
        {
            clock = mLastClock;
        }

        F32 dx = f.pos[0] - mLast.pos[0];
        F32 dy = f.pos[1] - mLast.pos[1];
        F32 dz = f.pos[2] - mLast.pos[2];
        if (dx * dx + dy * dy + dz * dz > kCutDistance * kCutDistance)
        {
            mCutPending = true;
        }

        // Every grid time in (last clock, clock].
        for (;;)
        {
            const size_t next = mRun.samples.size();
            const F32 g = (F32)next * step;
            if (g > clock + 1e-6f || !mActive)
            {
                break;
            }
            Frame s;
            if (mCutPending || clock - mLastClock < 1e-6f)
            {
                s = f;
            }
            else
            {
                LerpFrame(mLast, f, Clamp01((g - mLastClock) / (clock - mLastClock)), &s);
            }
            Add(s, mCutPending);
            mCutPending = false;
        }

        mLast = f;
        mLastClock = clock;
    }

    bool Recorder::Finish(F32 finish, Run* out, F32 scale)
    {
        const bool ok = mActive && mHaveLast && !mOverflow && Finite(finish) && finish > 0.0f &&
                        finish <= kMaxTime;
        mActive = false;
        if (!ok)
        {
            return false;
        }

        // Up to the finish: drop samples past it, then end on the last frame
        // at the next grid time, so the run's span covers its finish.
        const F32 step = 1.0f / mRun.hz;
        while (mRun.samples.size() > 1 && (F32)(mRun.samples.size() - 1) * step > finish + 1e-4f)
        {
            mRun.samples.pop_back();
        }
        if ((F32)(mRun.samples.size() - 1) * step < finish - 1e-4f)
        {
            mActive = true;
            Add(mLast, false);
            mActive = false;
            if (mOverflow)
            {
                return false;
            }
        }
        if (mRun.samples.size() < 2)
        {
            return false;
        }

        mRun.finish = finish;
        mRun.scale = (Finite(scale) && scale >= 0.01f && scale <= 100.0f) ? scale : 1.0f;
        *out = mRun;
        return Check(*out) == NULL;
    }

    // --- playing back ------------------------------------------------------------------------

    void PoseAt(const Run& run, F32 t, Pose* out)
    {
        memset(out, 0, sizeof(*out));
        out->quat[3] = 1.0f;
        if (run.samples.empty())
        {
            out->hidden = true;
            return;
        }

        const F32 hz = (F32)(run.hz ? run.hz : kDefaultHz);
        F32 pos = Finite(t) ? t * hz : 0.0f;
        pos = pos < 0.0f ? 0.0f : pos;
        size_t i0 = (size_t)pos;
        F32 f = pos - (F32)i0;
        if (i0 >= run.samples.size() - 1)
        {
            i0 = run.samples.size() - 1;
            f = 0.0f;
        }
        const Sample& a = run.samples[i0];
        const Sample& b = run.samples[i0 + 1 < run.samples.size() ? i0 + 1 : i0];
        // No blend into a jump.
        if (b.flags & kSampleCut)
        {
            f = 0.0f;
        }

        F32 qa[4];
        F32 qb[4];
        UnpackQuat(a.rot, qa);
        UnpackQuat(b.rot, qb);
        Lerp3(a.pos, b.pos, f, out->pos);
        Nlerp(qa, qb, f, out->quat);

        const Sample& near = f < 0.5f ? a : b;
        out->model = near.model;
        out->hidden = (near.flags & kSampleHidden) != 0;

        out->anim = near.anim == kNoAnim ? 0 : run.anims[near.anim];
        out->animTime = near.animTime / 1000.0f;
        if (a.anim == b.anim && b.animTime >= a.animTime)
        {
            out->animTime = (a.animTime + (b.animTime - a.animTime) * f) / 1000.0f;
        }
        out->blendAnim = near.blendAnim == kNoAnim ? 0 : run.anims[near.blendAnim];
        out->blendTime = near.blendTime / 1000.0f;
        out->blendWeight = near.blendWeight / 255.0f;
        if (a.blendAnim == b.blendAnim && b.blendTime >= a.blendTime)
        {
            out->blendTime = (a.blendTime + (b.blendTime - a.blendTime) * f) / 1000.0f;
            out->blendWeight = (a.blendWeight + (b.blendWeight - a.blendWeight) * f) / 255.0f;
        }
    }

    bool UsePartnerGhost(CoopMode mode, F32 mine, F32 theirs)
    {
        if (mode != kCoopFastest || !Finite(theirs) || theirs <= 0.0f || theirs > kMaxTime)
        {
            return false;
        }
        if (!Finite(mine) || mine <= 0.0f)
        {
            return true;
        }
        return theirs < mine;
    }

    GhostPick PickGhost(GhostPick current, bool locked, bool haveMine, bool partnerWanted,
                        bool partnerReady)
    {
        GhostPick want = kPickNone;
        if (partnerWanted && partnerReady)
        {
            want = kPickPartner;
        }
        else if (haveMine)
        {
            want = kPickMine;
        }
        if (!locked || current == kPickNone)
        {
            return want;
        }
        if (current == kPickMine && !haveMine)
        {
            return kPickNone;
        }
        return current;
    }
} // namespace iGhost
