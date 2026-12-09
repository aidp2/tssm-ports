// The PS2 release's water surface (iPs2Water.h). PC only, compiled with the
// game units; the arithmetic is in iPs2WaterGrid.cpp.

#include "iPs2Water.h"
#include "iPs2WaterGrid.h"

#include "iExtras.h"
#include "iFile.h"

#include "xIni.h"
#include "xString.h"

#include <rwcore.h>
#include <rpworld.h>

#include <chrono>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const S32 kMaxBodies = 16;
    const S32 kWaves = iPS2WATER_WAVES;
    const F32 kPi = 3.14159265f;

    // render_facades: the targets' view window and refraction near plane.
    const F32 kWindowX = 1.05f;
    const F32 kWindowY = 1.2f;
    const F32 kRefractNear = 0.2f;

    // light_dir: every body's asset is 0, so yaw 0 and pitch 45 degrees.
    const F32 kLightDir[3] = { 0.0f, -0.70710678f, 0.70710678f };

    struct Motion
    {
        U32 hash;
        char name[32];
        F32 lodDistMin;
        F32 lodDistInterval;
        iPs2WaterWaveParams wave;
        F32 colorMul[3];
        F32 ambient;
        F32 diffuse;
        F32 reflectanceMin;
        F32 reflectIntensity;
        F32 reflectMagnitude;
        F32 refractMin;
        iPs2WaterWave waves[kWaves];
        F32 maxHeight;

        // This frame: the LODs the bodies of this motion draw, and the
        // fields for them.
        S32 minLod;
        S32 maxLod;

        // The fields' last refresh: the update it followed and its LODs
        // (the scene is gathered twice a frame, before the early targets and
        // in xWaterRender, between the same two updates).
        U32 fieldSerial;
        S32 fieldMin;
        S32 fieldMax;
    };

    // One body (the PS2's tile batch).
    struct Body
    {
        bool used;
        bool visible;
        bool overfill;
        U32 assetFlags;
        Motion* motion;
        iPs2WaterTileSet tiles;
        iPs2WaterQuadtree tree;
        F32 sphere[4]; // the bound: the tile box +- the motion's max height
        iPs2WaterBatchTiles batch;
    };

    const S32 kMaxMotions = 32;
    Motion sMotions[kMaxMotions];
    S32 sMotionCount;
    bool sIniRead;

    Body sBodies[kMaxBodies];
    iPs2WaterField sFields[kMaxMotions][iPS2WATER_LODS];
    iPs2WaterRegion sRegions[iPS2WATER_MAX_REGIONS];
    F32 sTileWidth = 16.0f;
    bool sOn;
    bool sLogged;
    bool sCapLogged;
    U32 sDebug;
    U32 sUpdateSerial = 1; // iPs2WaterUpdate's count, never 0

    // TSSM_PS2WATER_DEBUG=time: the surfaces' CPU time, logged every 600
    // frames.
    double sTimeBuild;
    double sTimeDraw;
    U32 sTimeFrames;
    U32 sTimeVerts;

    enum
    {
        kDebugFlat = 1,
        kDebugRefract = 2,
        kDebugReflect = 4,
        kDebugLod = 8,
        kDebugTime = 16
    };

    // The draw's buffers: Im3D takes up to 10000 vertices and indices a call.
    const S32 kMaxVerts = 9800;
    const S32 kMaxIndices = 9800;
    const S32 kMaxInstances = 4096;
    RwIm3DVertex sRefract[kMaxVerts];
    RwIm3DVertex sReflect[kMaxVerts];
    RwIm3DVertex sReflectOver[kMaxVerts];
    RwImVertexIndex sIndices[kMaxIndices];
    iPs2WaterInstance sInstances[kMaxInstances];

    U32 ReadDebug()
    {
        const char* v = getenv("TSSM_PS2WATER_DEBUG");
        U32 f = 0;

        if (v != NULL)
        {
            f |= strstr(v, "flat") ? kDebugFlat : 0;
            f |= strstr(v, "refract") ? kDebugRefract : 0;
            f |= strstr(v, "reflect") ? kDebugReflect : 0;
            f |= strstr(v, "lod") ? kDebugLod : 0;
            f |= strstr(v, "time") ? kDebugTime : 0;
        }

        return f;
    }

    U32 IniUint(xIniFile* ini, const xIniSection& s, const char* key, U32 def)
    {
        for (S32 i = s.first; i < s.first + s.count; i++)
        {
            if (xStricmp(ini->Values[i].tok, key) == 0)
            {
                return (U32)strtoul(ini->Values[i].val, NULL, 10);
            }
        }

        return def;
    }

    F32 IniFloat(xIniFile* ini, const xIniSection& s, const char* key, F32 def)
    {
        for (S32 i = s.first; i < s.first + s.count; i++)
        {
            if (xStricmp(ini->Values[i].tok, key) == 0)
            {
                return (F32)atof(ini->Values[i].val);
            }
        }

        return def;
    }

    // zWaterStartup: water.ini, once.
    void ReadIni()
    {
        if (sIniRead)
        {
            return;
        }

        sIniRead = true;
        U32 size = 0;
        void* mem = iFileLoad("WATER.INI", NULL, &size);

        if (mem == NULL)
        {
            printf("tssm: ps2 water: water.ini could not be read\n");
            return;
        }

        xIniFile* ini = xIniParse((char*)mem, (S32)size);

        for (S32 i = 0; ini != NULL && i < ini->NumSections && sMotionCount < kMaxMotions; i++)
        {
            const xIniSection& s = ini->Sections[i];
            Motion& m = sMotions[sMotionCount++];
            memset(&m, 0, sizeof(m));
            m.hash = xStrHash(s.sec);
            snprintf(m.name, sizeof(m.name), "%s", s.sec);
            m.lodDistMin = IniFloat(ini, s, "lod_dist_min", 0.0f);
            m.lodDistInterval = IniFloat(ini, s, "lod_dist_interval", 16.0f);
            m.lodDistInterval = m.lodDistInterval > 0.0f ? m.lodDistInterval : 16.0f;
            m.wave.seed = (S32)IniUint(ini, s, "random_seed", 0);
            m.wave.amplitudeMin = IniFloat(ini, s, "amplitude_min", 0.0f);
            m.wave.gravity = IniFloat(ini, s, "gravity", 9.8f);
            m.wave.windSpeed = IniFloat(ini, s, "wind_speed", 5.0f);
            m.wave.windDir = IniFloat(ini, s, "wind_dir", 0.0f) * (kPi / 180.0f);
            m.wave.scaleAmplitude = IniFloat(ini, s, "scale_amplitude", 1.0f);
            m.wave.scaleSpeed = IniFloat(ini, s, "scale_speed", 1.0f);
            m.wave.scaleWaveLength = IniFloat(ini, s, "scale_wave_length", 1.0f);
            m.colorMul[0] = IniFloat(ini, s, "shading.color_mul_red", 128.0f);
            m.colorMul[1] = IniFloat(ini, s, "shading.color_mul_green", 128.0f);
            m.colorMul[2] = IniFloat(ini, s, "shading.color_mul_blue", 128.0f);
            m.ambient = IniFloat(ini, s, "shading.light_ambient", 1.0f);
            m.diffuse = IniFloat(ini, s, "shading.light_diffuse", 0.0f);
            m.reflectanceMin = IniFloat(ini, s, "shading.reflectance_min", 0.0f);
            m.reflectIntensity = IniFloat(ini, s, "shading.reflect_intensity", 1.0f);
            m.reflectMagnitude = IniFloat(ini, s, "shading.reflect_magnitude", 1.0f);
            m.refractMin = IniFloat(ini, s, "shading.refract_min", 0.1f);
        }

        if (ini != NULL)
        {
            xIniDestroy(ini);
        }

        // zWaterStartup sorts the sections by name, case-insensitively, and
        // keeps one of each.
        for (S32 i = 1; i < sMotionCount; i++)
        {
            for (S32 j = i; j > 0 && xStricmp(sMotions[j - 1].name, sMotions[j].name) > 0; j--)
            {
                Motion t = sMotions[j - 1];
                sMotions[j - 1] = sMotions[j];
                sMotions[j] = t;
            }
        }

        S32 kept = 0;

        for (S32 i = 0; i < sMotionCount; i++)
        {
            if (kept == 0 || xStricmp(sMotions[kept - 1].name, sMotions[i].name) != 0)
            {
                sMotions[kept++] = sMotions[i];
            }
        }

        sMotionCount = kept;

        RwFree(mem);
        printf("tssm: ps2 water: water.ini has %d sections\n", (int)sMotionCount);
    }

    Motion* MotionFor(U32 hash)
    {
        for (S32 i = 0; i < sMotionCount; i++)
        {
            if (sMotions[i].hash == hash)
            {
                return &sMotions[i];
            }
        }

        return NULL;
    }

    void FreeBody(Body& b)
    {
        iPs2WaterTileSetFree(&b.tiles);
        iPs2WaterQuadtreeFree(&b.tree);
        memset(&b, 0, sizeof(b));
    }

    // xWaterRender's view: the scene camera with its view window widened by
    // 1.05 and 1.2.
    void ViewFor(RwCamera* cam, iPs2WaterView* v)
    {
        const RwMatrix* m = RwFrameGetLTM(RwCameraGetFrame(cam));
        const RwV2d* vw = RwCameraGetViewWindow(cam);
        v->pos[0] = m->pos.x;
        v->pos[1] = m->pos.y;
        v->pos[2] = m->pos.z;
        v->right[0] = m->right.x;
        v->right[1] = m->right.y;
        v->right[2] = m->right.z;
        v->up[0] = m->up.x;
        v->up[1] = m->up.y;
        v->up[2] = m->up.z;
        v->at[0] = m->at.x;
        v->at[1] = m->at.y;
        v->at[2] = m->at.z;
        v->windowX = vw->x * kWindowX;
        v->windowY = vw->y * kWindowY;
        v->nearZ = RwCameraGetNearClipPlane(cam);
        v->farZ = RwCameraGetFarClipPlane(cam);
    }

    // A world point's position in the targets, 0..1 with v down: the scene
    // camera with the targets' widened view window.
    struct Projector
    {
        RwV3d pos, right, up, at;
        F32 sx, sy;

        void Init(RwCamera* cam)
        {
            const RwMatrix* m = RwFrameGetLTM(RwCameraGetFrame(cam));
            pos = m->pos;
            right = m->right;
            up = m->up;
            at = m->at;
            const RwV2d* vw = RwCameraGetViewWindow(cam);
            sx = 0.5f / (vw->x * kWindowX);
            sy = 0.5f / (vw->y * kWindowY);
        }

        void Uv(const F32* p, F32* u, F32* v) const
        {
            const F32 dx = p[0] - pos.x, dy = p[1] - pos.y, dz = p[2] - pos.z;
            F32 cz = dx * at.x + dy * at.y + dz * at.z;
            const F32 cx = dx * right.x + dy * right.y + dz * right.z;
            const F32 cy = dx * up.x + dy * up.y + dz * up.z;
            cz = cz > 0.01f ? cz : 0.01f;
            // RenderWare's camera right vector points to the screen's left.
            const F32 iz = 1.0f / cz;
            *u = 0.5f - cx * iz * sx;
            *v = 0.5f - cy * iz * sy;
        }
    };

    U8 Byte(F32 v)
    {
        v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        return (U8)(v * 255.0f + 0.5f);
    }

    // The per-draw constants of one body and LOD.
    struct Shade
    {
        const Motion* m;
        const iPs2WaterField* f;
        F32 y;
        F32 dxz;
        F32 cam[3];
        F32 bmin2;
        F32 binv;
        F32 reflectScale;
        Projector proj;
        F32 tint[3]; // TSSM_PS2WATER_DEBUG=lod
    };

    // One vertex of the VU1 loop: the geomorph, the eye vector, Fresnel,
    // light, and the two target coordinates. True when the reflection goes
    // past 1 (the second additive pass).
    bool ShadeVertex(const Shade& sh, F32 x, F32 z, S32 k, RwIm3DVertex* refr, RwIm3DVertex* refl,
                     RwIm3DVertex* over)
    {
        const Motion& m = *sh.m;
        const iPs2WaterField& f = *sh.f;
        const F32 n[3] = { f.nx[k], f.ny[k], f.nz[k] };
        F32 p[3] = { x, sh.y + f.ay[k], z };

        F32 ex = sh.cam[0] - p[0], ey = sh.cam[1] - p[1], ez = sh.cam[2] - p[2];
        const F32 d2 = ex * ex + ey * ey + ez * ez;
        F32 t = (d2 - sh.bmin2) * sh.binv;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        p[1] = sh.y + f.ay[k] + t * (f.by[k] - f.ay[k]);

        ex = sh.cam[0] - p[0];
        ey = sh.cam[1] - p[1];
        ez = sh.cam[2] - p[2];
        const F32 il = 1.0f / sqrtf(ex * ex + ey * ey + ez * ez + 1e-12f);
        ex *= il;
        ey *= il;
        ez *= il;

        const F32 c = n[0] * ex + n[1] * ey + n[2] * ez;
        const F32 s2 = 1.0f - c * c;
        const F32 k2 = 1.776889f * s2 - 1.0f;
        const F32 kk = k2 > 0.0f ? sqrtf(k2) : 0.0f;

        // The reflected ray's point, as it is (not mirrored about the plane,
        // though the target holds the mirrored models): the PS2's reflection
        // coordinates land above the vertex's own, by more with SC02's
        // reflect_magnitude of 7, as a GS dump of SC02 shows.
        const F32 rm = m.reflectMagnitude;
        const F32 q[3] = { p[0] + rm * (2.0f * c * n[0] - ex), p[1] + rm * (2.0f * c * n[1] - ey),
                           p[2] + rm * (2.0f * c * n[2] - ez) };

        const F32 a = 1.333f * c - kk;
        const F32 rf = m.refractMin;
        const F32 tp[3] = { p[0] + rf * (a * n[0] - 1.333f * ex),
                            p[1] + rf * (a * n[1] - 1.333f * ey),
                            p[2] + rf * (a * n[2] - 1.333f * ez) };

        const F32 r = m.reflectanceMin;
        F32 fr = 1.0f + (1.0f - r) * (-3.6f * c + 4.48125f * c * c - 1.865625f * c * c * c);
        fr = fr > 1.0f ? 1.0f : fr;

        F32 light = n[0] * -kLightDir[0] + n[1] * -kLightDir[1] + n[2] * -kLightDir[2];
        light = m.ambient + (m.diffuse * light > 0.0f ? m.diffuse * light : 0.0f);
        light = light > 1.0f ? 1.0f : light;

        F32 u0, v0, u1, v1;
        sh.proj.Uv(tp, &u0, &v0);
        sh.proj.Uv(q, &u1, &v1);

        F32 cr = m.colorMul[0] / 256.0f * light * (1.0f - fr);
        F32 cg = m.colorMul[1] / 256.0f * light * (1.0f - fr);
        F32 cb = m.colorMul[2] / 256.0f * light * (1.0f - fr);

        if (sDebug & kDebugReflect)
        {
            cr = cg = cb = 0.0f;
        }

        if (sDebug & kDebugLod)
        {
            // The level of detail's colour over the refraction, no reflection.
            cr = sh.tint[0];
            cg = sh.tint[1];
            cb = sh.tint[2];
        }

        RwIm3DVertexSetPos(refr, p[0], p[1], p[2]);
        RwIm3DVertexSetUV(refr, u0, v0);
        RwIm3DVertexSetRGBA(refr, Byte(cr), Byte(cg), Byte(cb), 0xFF);

        F32 grey = fr * (127.0f / 128.0f) * sh.reflectScale;

        if (sDebug & (kDebugRefract | kDebugLod))
        {
            grey = 0.0f;
        }

        const U8 g0 = Byte(grey);
        const U8 g1 = Byte(grey - 1.0f);
        RwIm3DVertexSetPos(refl, p[0], p[1], p[2]);
        RwIm3DVertexSetUV(refl, u1, v1);
        RwIm3DVertexSetRGBA(refl, g0, g0, g0, 0);

        // The part over 1 only where the reflection can pass 1 (SC02's x1.99).
        if (sh.reflectScale <= 1.0f)
        {
            return false;
        }

        *over = *refl;
        RwIm3DVertexSetRGBA(over, g1, g1, g1, 0);
        return g1 != 0;
    }

    struct Flush
    {
        RwTexture* refract;
        RwTexture* reflect;
        S32 verts;
        S32 indices;
        bool over;
        S32 draws;

        void Draw()
        {
            if (indices == 0)
            {
                return;
            }

            const U32 flags = rwIM3D_VERTEXXYZ | rwIM3D_VERTEXUV | rwIM3D_VERTEXRGBA;
            const auto t0 = std::chrono::steady_clock::now();
            sTimeVerts += (U32)verts;

            // The refraction stream: opaque, depth written.
            RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(refract));
            RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSCLAMP);
            RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void*)rwFILTERLINEAR);
            RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
            RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
            RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDZERO);
            RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);

            if (RwIm3DTransform(sRefract, verts, NULL, flags))
            {
                RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, sIndices, indices);
                RwIm3DEnd();
            }

            // The reflection stream, added (Cd + Cs * FIX / 128); past 1 in a
            // second pass, since a vertex colour stops at 1.
            RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(reflect));
            RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSCLAMP);
            RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void*)rwFILTERLINEAR);
            RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
            RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
            RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
            RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);

            if (RwIm3DTransform(sReflect, verts, NULL, flags))
            {
                RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, sIndices, indices);
                RwIm3DEnd();
            }

            if (over && RwIm3DTransform(sReflectOver, verts, NULL, flags))
            {
                RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, sIndices, indices);
                RwIm3DEnd();
            }

            sTimeDraw += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                             .count();
            draws++;
            verts = 0;
            indices = 0;
            over = false;
        }
    };

    // One tile instance: (w + 1)^2 vertices from its chunk of the field,
    // the cells split along the strips' diagonal.
    void DrawInstance(const Shade& sh, const iPs2WaterInstance& in, Flush& fl)
    {
        const S32 w = in.width;

        if (w <= 0)
        {
            return;
        }

        const S32 nv = (w + 1) * (w + 1);
        const S32 ni = w * w * 6;

        if (fl.verts + nv > kMaxVerts || fl.indices + ni > kMaxIndices)
        {
            fl.Draw();
        }

        const S32 n = sh.f->n;
        const S32 base = fl.verts;

        for (S32 a = 0; a <= w; a++)
        {
            const S32 row = ((in.ci * 16 + a) % n) * n;
            S32 col = (in.cj * 16) % n;

            for (S32 b = 0; b <= w; b++, col = col + 1 == n ? 0 : col + 1)
            {
                const S32 k = row + col;
                const S32 v = fl.verts++;
                fl.over |= ShadeVertex(sh, in.x + (F32)b * sh.dxz, in.z + (F32)a * sh.dxz, k,
                                       &sRefract[v], &sReflect[v], &sReflectOver[v]);
            }
        }

        for (S32 a = 0; a < w; a++)
        {
            for (S32 b = 0; b < w; b++)
            {
                const RwImVertexIndex i0 = (RwImVertexIndex)(base + a * (w + 1) + b);
                const RwImVertexIndex i1 = (RwImVertexIndex)(i0 + 1);
                const RwImVertexIndex i2 = (RwImVertexIndex)(i0 + w + 1);
                const RwImVertexIndex i3 = (RwImVertexIndex)(i2 + 1);
                sIndices[fl.indices++] = i0;
                sIndices[fl.indices++] = i2;
                sIndices[fl.indices++] = i1;
                sIndices[fl.indices++] = i1;
                sIndices[fl.indices++] = i2;
                sIndices[fl.indices++] = i3;
            }
        }
    }

    // refresh_heightmaps: the fields from the finest LOD in view to the
    // coarsest, each the previous one's every second sample; By is the next
    // coarser level's interpolation, except at the coarsest (By = Ay).
    void RefreshFields(S32 mi)
    {
        Motion& m = sMotions[mi];

        if (m.minLod > m.maxLod ||
            (m.fieldSerial == sUpdateSerial && m.fieldMin == m.minLod && m.fieldMax == m.maxLod))
        {
            return;
        }

        m.fieldSerial = sUpdateSerial;
        m.fieldMin = m.minLod;
        m.fieldMax = m.maxLod;

        iPs2WaterFieldCompute(m.waves, sTileWidth, 1 << (5 - m.minLod), (sDebug & kDebugFlat) != 0,
                              &sFields[mi][m.minLod]);

        for (S32 l = m.minLod; l <= m.maxLod; l++)
        {
            if (l > m.minLod)
            {
                iPs2WaterFieldPrune(sFields[mi][l - 1], &sFields[mi][l]);

                if (l == 4 && m.minLod <= 2)
                {
                    iPs2WaterFieldLod4Rows(sFields[mi][2], &sFields[mi][4]);
                }
            }

            if (l < m.maxLod)
            {
                iPs2WaterFieldDownsample(&sFields[mi][l]);
            }
        }
    }

    const F32 kLodTint[iPS2WATER_LODS][3] = { { 1.0f, 0.3f, 0.3f }, { 1.0f, 1.0f, 0.3f },
                                              { 0.3f, 1.0f, 0.3f }, { 0.3f, 1.0f, 1.0f },
                                              { 0.3f, 0.3f, 1.0f }, { 1.0f, 0.3f, 1.0f } };
} // namespace

bool iPs2WaterWanted(U32 sceneID)
{
    // The PS2 game has water bodies in these two levels only.
    if (!iExtrasWaterPs2AtLevelLoad() || (sceneID != 'SC02' && sceneID != 'B301'))
    {
        return false;
    }

    ReadIni();
    return sMotionCount > 0;
}

void iPs2WaterSceneInit(U32 sceneID, F32 tileWidth)
{
    iPs2WaterSceneExit();
    sDebug = ReadDebug();
    sLogged = false;
    sCapLogged = false;
    sTimeFrames = 0;
    sTimeBuild = sTimeDraw = 0.0;
    sTimeVerts = 0;

    if (!iExtrasWaterPs2AtLevelLoad())
    {
        return;
    }

    if (sceneID != 'SC02' && sceneID != 'B301')
    {
        printf("tssm: ps2 water: only SC02 and B301 have it; this level gets the Xbox water\n");
        return;
    }

    if (!iPs2WaterWanted(sceneID))
    {
        printf("tssm: ps2 water: no water.ini sections; the Xbox water is used\n");
        return;
    }

    // xWaterSceneEnter: the scene's tile width, 16 outside 5..1000.
    sTileWidth = tileWidth >= 5.0f && tileWidth <= 1000.0f ? tileWidth : 16.0f;

    // xWaterAddMotion: every section's waves made again in every scene.
    for (S32 i = 0; i < sMotionCount; i++)
    {
        Motion& m = sMotions[i];
        iPs2WaterMakeWaves(m.wave, sTileWidth, m.waves);
        m.fieldSerial = 0;
        m.maxHeight = iPs2WaterMaxHeight(m.waves);
    }

    sOn = true;
    printf("tssm: ps2 water: on in %c%c%c%c, %g-unit tiles\n", (char)(sceneID >> 24),
           (char)(sceneID >> 16), (char)(sceneID >> 8), (char)sceneID, sTileWidth);
}

bool iPs2WaterOn()
{
    return sOn;
}

void iPs2WaterAddBody(S32 index, const F32* world, U32 vertexCount, const RpTriangle* tris,
                      U32 triCount, U32 motion, U32 flags)
{
    if (!sOn || index < 0 || index >= kMaxBodies || vertexCount == 0)
    {
        return;
    }

    Body& b = sBodies[index];
    FreeBody(b);
    b.motion = MotionFor(motion);

    if (b.motion == NULL)
    {
        // zWaterBody::load: motion 0, the first section by name.
        b.motion = &sMotions[0];
        printf("tssm: ps2 water: body %d: no water.ini section %08X; %s's waves\n", (int)index,
               (unsigned)motion, b.motion->name);
    }

    U32* idx = (U32*)malloc((size_t)(triCount ? triCount : 1) * 3 * sizeof(U32));

    if (idx == NULL)
    {
        b.motion = NULL;
        return;
    }

    for (U32 t = 0; t < triCount; t++)
    {
        idx[3 * t] = tris[t].vertIndex[0];
        idx[3 * t + 1] = tris[t].vertIndex[1];
        idx[3 * t + 2] = tris[t].vertIndex[2];
    }

    // xWaterCreateTileSet, then xWaterAddBody's quadtree and bound.
    const bool made =
        iPs2WaterTileSetMake(&b.tiles, world, vertexCount, idx, triCount, sTileWidth) &&
        iPs2WaterQuadtreeMake(&b.tree, b.tiles, sTileWidth);
    free(idx);

    if (!made)
    {
        printf("tssm: ps2 water: body %d: its mesh gives no tiles\n", (int)index);
        FreeBody(b);
        return;
    }

    const Motion& m = *b.motion;
    const F32 lo[3] = { sTileWidth * (F32)b.tiles.gridx, b.tiles.y - m.maxHeight,
                        sTileWidth * (F32)b.tiles.gridz };
    const F32 hi[3] = { sTileWidth * (F32)b.tiles.sizex + lo[0], b.tiles.y + m.maxHeight,
                        sTileWidth * (F32)b.tiles.sizez + lo[2] };
    F32 r2 = 0.0f;

    for (S32 k = 0; k < 3; k++)
    {
        b.sphere[k] = 0.5f * (lo[k] + hi[k]);
        r2 += 0.25f * (hi[k] - lo[k]) * (hi[k] - lo[k]);
    }

    b.sphere[3] = sqrtf(r2);
    b.assetFlags = flags;
    b.visible = (flags & 1) != 0;
    b.overfill = (flags & 2) == 0;
    b.used = true;

    if (index == 0)
    {
        for (S32 w = 0; w < kWaves; w++)
        {
            const iPs2WaterWave& wv = m.waves[w];
            printf("tssm: ps2 water: %s wave %d: amplitude %.4f, k (%.3f, %.3f), speed %.3f\n",
                   m.name, (int)w, wv.amplitude, wv.fx, wv.fz, wv.speed);
        }
    }

    printf("tssm: ps2 water: body %d: motion %s, %dx%d tiles from (%d, %d) at y %.2f, %d in the "
           "mask (%u triangles), quadtree depth %d, %s, overfill %s\n",
           (int)index, m.name, (int)b.tiles.sizex, (int)b.tiles.sizez,
           (int)(b.tiles.gridx * sTileWidth), (int)(b.tiles.gridz * sTileWidth), b.tiles.y,
           (int)iPs2WaterTileSetCount(b.tiles), (unsigned)triCount, (int)b.tree.depth,
           b.visible ? "visible" : "hidden", b.overfill ? "on" : "off");
}

void iPs2WaterSetVisible(S32 index, bool visible)
{
    if (sOn && index >= 0 && index < kMaxBodies && sBodies[index].used &&
        sBodies[index].visible != visible)
    {
        sBodies[index].visible = visible;
        printf("tssm: ps2 water: body %d %s\n", (int)index, visible ? "shown" : "hidden");
    }
}

void iPs2WaterUpdate(F32 dt)
{
    if (!sOn)
    {
        return;
    }

    sUpdateSerial = sUpdateSerial + 1 == 0 ? 1 : sUpdateSerial + 1;

    for (S32 i = 0; i < sMotionCount; i++)
    {
        for (S32 w = 0; w < kWaves; w++)
        {
            iPs2WaterWave& wv = sMotions[i].waves[w];
            wv.phase = iPs2WaterWrapPhase(wv.phase + wv.speed * dt);
        }
    }
}

void iPs2WaterGather(RwCamera* cam)
{
    if (!sOn || cam == NULL)
    {
        return;
    }

    iPs2WaterView view;
    ViewFor(cam, &view);

    for (S32 i = 0; i < sMotionCount; i++)
    {
        sMotions[i].minLod = 5;
        sMotions[i].maxLod = 0;
    }

    for (S32 i = 0; i < kMaxBodies; i++)
    {
        Body& b = sBodies[i];
        b.batch.total = 0;

        if (!b.used || !b.visible)
        {
            continue;
        }

        Motion& m = *b.motion;
        iPs2WaterGatherTiles(b.tree, sRegions, m.lodDistMin, 1.0f / m.lodDistInterval, b.overfill,
                             view, &b.batch);

        if (b.batch.total > 0)
        {
            m.minLod = b.batch.minLod < m.minLod ? b.batch.minLod : m.minLod;
            m.maxLod = b.batch.maxLod > m.maxLod ? b.batch.maxLod : m.maxLod;
        }
    }

    for (S32 i = 0; i < sMotionCount; i++)
    {
        RefreshFields(i);
    }
}

bool iPs2WaterBodyDrawn(S32 index)
{
    return sOn && index >= 0 && index < kMaxBodies && sBodies[index].used &&
           sBodies[index].visible && sBodies[index].batch.total > 0;
}

bool iPs2WaterPlayerInRefraction(S32 index, const F32* pos)
{
    if (!iPs2WaterBodyDrawn(index) || pos == NULL)
    {
        return false;
    }

    const Body& b = sBodies[index];
    const F32 dx = pos[0] - b.sphere[0], dy = pos[1] - b.sphere[1], dz = pos[2] - b.sphere[2];
    const F32 r = b.sphere[3] + 1.0f;
    return dx * dx + dy * dy + dz * dz < r * r && pos[1] < b.tiles.y + 1.0f;
}

void iPs2WaterTargetCamera(F32* windowScale, F32* refractNear)
{
    windowScale[0] = kWindowX;
    windowScale[1] = kWindowY;
    *refractNear = kRefractNear;
}

void iPs2WaterDrawSurface(S32 index, RwCamera* cam, RwTexture* refract, RwTexture* reflect)
{
    if (!iPs2WaterBodyDrawn(index) || cam == NULL || refract == NULL || reflect == NULL)
    {
        return;
    }

    const Body& b = sBodies[index];
    const Motion& m = *b.motion;
    const S32 mi = (S32)(b.motion - sMotions);

    // ALPHA_2's FIX and the reflection stream's 127 scale.
    F32 fix = floorf(m.reflectIntensity * 128.0f + 0.5f);
    fix = fix < 0.0f ? 0.0f : fix > 255.0f ? 255.0f : fix;

    Shade sh;
    sh.m = &m;
    sh.f = NULL;
    sh.y = b.tiles.y;
    sh.dxz = 0.0f;
    sh.bmin2 = 0.0f;
    sh.binv = 0.0f;
    sh.reflectScale = fix / 128.0f;
    sh.proj.Init(cam);
    sh.cam[0] = sh.proj.pos.x;
    sh.cam[1] = sh.proj.pos.y;
    sh.cam[2] = sh.proj.pos.z;

    // States, put back at the end.
    void* raster = NULL;
    void* ztest = NULL;
    void* zwrite = NULL;
    void* valpha = NULL;
    void* src = NULL;
    void* dst = NULL;
    void* fog = NULL;
    void* cull = NULL;
    void* addrU = NULL;
    void* addrV = NULL;
    void* filter = NULL;
    void* atest = NULL;
    RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster);
    RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &ztest);
    RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &zwrite);
    RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &valpha);
    RwRenderStateGet(rwRENDERSTATESRCBLEND, &src);
    RwRenderStateGet(rwRENDERSTATEDESTBLEND, &dst);
    RwRenderStateGet(rwRENDERSTATEFOGENABLE, &fog);
    RwRenderStateGet(rwRENDERSTATECULLMODE, &cull);
    RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSU, &addrU);
    RwRenderStateGet(rwRENDERSTATETEXTUREADDRESSV, &addrV);
    RwRenderStateGet(rwRENDERSTATETEXTUREFILTER, &filter);
    RwRenderStateGet(rwRENDERSTATEALPHATESTFUNCTION, &atest);

    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, (void*)rwALPHATESTFUNCTIONALWAYS);

    const auto t0 = std::chrono::steady_clock::now();
    const double draw0 = sTimeDraw;
    Flush fl;
    fl.refract = refract;
    fl.reflect = reflect;
    fl.verts = 0;
    fl.indices = 0;
    fl.over = false;
    fl.draws = 0;
    S32 instances = 0;

    // render_batch_pipeline: each LOD from the finest, with its blend range
    // and its instances.
    for (S32 lod = b.batch.minLod; lod <= b.batch.maxLod; lod++)
    {
        if (b.batch.used[lod] == 0)
        {
            continue;
        }

        F32 blendMin, blendMax;
        iPs2WaterLodBlendRange(lod, m.lodDistMin, m.lodDistInterval, sTileWidth, &blendMin,
                               &blendMax);
        sh.f = &sFields[mi][lod];
        sh.dxz = sTileWidth / (F32)(1 << (5 - lod));
        sh.bmin2 = blendMin * blendMin;
        sh.binv = 1.0f / (blendMax * blendMax - sh.bmin2);

        for (S32 k = 0; k < 3; k++)
        {
            sh.tint[k] = (sDebug & kDebugLod) ? kLodTint[lod][k] : 1.0f;
        }

        const S32 n = iPs2WaterInstances(b.batch, lod, sTileWidth, sInstances, kMaxInstances);

        if (n >= kMaxInstances && !sCapLogged)
        {
            sCapLogged = true;
            printf("tssm: ps2 water: body %d, LOD %d: more than %d tile instances; the rest are "
                   "left out\n",
                   (int)index, (int)lod, (int)kMaxInstances);
        }

        for (S32 i = 0; i < n; i++)
        {
            DrawInstance(sh, sInstances[i], fl);
        }

        instances += n;
        fl.Draw();
    }

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, ztest);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, zwrite);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, valpha);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, src);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, dst);
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, fog);
    RwRenderStateSet(rwRENDERSTATECULLMODE, cull);
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, addrU);
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, addrV);
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, filter);
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, atest);

    sTimeBuild += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                      .count() -
                  (sTimeDraw - draw0);

    if ((sDebug & kDebugTime) && ++sTimeFrames == 600)
    {
        printf("tssm: ps2 water: time a surface (600 drawn): %.3f ms building %.0f vertices, "
               "%.3f ms drawing them\n",
               sTimeBuild / 600.0, sTimeVerts / 600.0, sTimeDraw / 600.0);
        sTimeFrames = 0;
        sTimeBuild = sTimeDraw = 0.0;
        sTimeVerts = 0;
    }

    if (!(sDebug & kDebugTime))
    {
        sTimeFrames = 0;
        sTimeBuild = sTimeDraw = 0.0;
        sTimeVerts = 0;
    }

    if (!sLogged)
    {
        sLogged = true;
        printf("tssm: ps2 water: the surface is drawn, body %d: LOD %d..%d, %d regions as %d "
               "instances in %d draws, reflection x%g, colour (%g, %g, %g)\n",
               (int)index, (int)b.batch.minLod, (int)b.batch.maxLod, (int)b.batch.total,
               (int)instances, (int)fl.draws, sh.reflectScale, m.colorMul[0], m.colorMul[1],
               m.colorMul[2]);
    }
}

void iPs2WaterClearBodies()
{
    for (S32 i = 0; i < kMaxBodies; i++)
    {
        FreeBody(sBodies[i]);
    }
}

void iPs2WaterSceneExit()
{
    for (S32 i = 0; i < kMaxBodies; i++)
    {
        FreeBody(sBodies[i]);
    }

    sOn = false;
}
