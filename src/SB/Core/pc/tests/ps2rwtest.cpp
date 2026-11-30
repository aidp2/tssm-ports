// tssm_ps2rwtest: the PS2 RenderWare data -- native textures and the native
// world geometry of the JSP clumps -- read with the port's librw
// (src/ps2hiworld.cpp, ps2raster.cpp) over every package of an extracted PS2
// disc, without the game or a render device.
//
//     tssm_ps2rwtest <PS2 files> [<Xbox files>] [--fuzz N] [--seed S] [--pkg TEXT]
//                    [--dump DIR]
//
// --dump writes every stored level of each texture read as DIR/<asset>_L<n>.png
// (with --pkg, to look at one package's).
//
// Textures (RWTX, TEXS): each dictionary read, and every stored level of each
// texture turned into an image, as the port's conversion does (lock the level,
// toImage). A level past 0 must look like the one above it halved: within
// 20 dB PSNR of level 0 box-filtered to its size (a level unswizzled twice is
// a checkerboard, far below). Each dictionary is also given its texture names
// as the game's view gives them (iPS2PackageRestoreTextureNames) and read
// again; with an Xbox folder the names must be the Xbox textures' of the same
// asset, in order.
//
// World geometry (JSP clumps): each read with Clump::streamRead, which
// de-instances it. Every geometry must come out ordinary (not native) with
// more than the one vertex of the stub a refused read leaves. With an Xbox
// folder each geometry is compared with the Xbox geometry at the same place of
// the same asset: the triangles with three distinct positions must be as many.
//
// With --fuzz every texture chunk and every native data chunk (all but its
// platform word, which picks the reader) is damaged N times and read again from
// a copy that ends at an inaccessible page: nothing may read outside it. Run
// it under AddressSanitizer as well.
//
// Exit code 0 when every texture reads, every geometry de-instances and none
// differs from the Xbox by more than that.

// librw first: the decomp's types.h defines `null`, which librw uses as a
// namespace.
#include <rw.h>

#include "iGCPackage.h"
#include "iModPackage.h"

#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
    const U32 kRWTX = 0x52575458;
    const U32 kTEXS = 0x54455853;
    const U32 kJSP = 0x4A535020;

    U32 RdLE(const U8* p)
    {
        return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
    }

    U64 sRandom = 0x9E3779B97F4A7C15ull;
    U32 Rand()
    {
        sRandom ^= sRandom << 13;
        sRandom ^= sRandom >> 7;
        sRandom ^= sRandom << 17;
        return (U32)(sRandom >> 16);
    }

    struct Package
    {
        std::vector<U8> bytes;
        iModPkgToc toc;
        std::map<U32, S32> byId;
    };

    bool LoadPackage(const fs::path& path, Package* pkg)
    {
        FILE* fp = fopen(path.string().c_str(), "rb");
        if (fp == NULL)
        {
            return false;
        }
        bool ok = iModPkgReadToc(fp, NULL, &pkg->toc);
        fseek(fp, 0, SEEK_END);
        long len = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        ok = ok && len > 0;
        if (ok)
        {
            pkg->bytes.resize((size_t)len);
            ok = fread(pkg->bytes.data(), 1, (size_t)len, fp) == (size_t)len;
        }
        fclose(fp);
        for (size_t i = 0; ok && i < pkg->toc.assets.size(); i++)
        {
            pkg->byId[pkg->toc.assets[i].id] = (S32)i;
        }
        return ok;
    }

    bool AssetBytes(const Package& pkg, const iModPkgTocAsset& a, const U8** p)
    {
        if (a.off > pkg.bytes.size() || a.size > pkg.bytes.size() - a.off)
        {
            return false;
        }
        *p = pkg.bytes.data() + a.off;
        return true;
    }

    std::map<std::string, fs::path> FindPackages(const fs::path& root)
    {
        std::map<std::string, fs::path> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec))
        {
            if (ec || !it->is_regular_file())
            {
                continue;
            }
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext != ".hip" && ext != ".hop")
            {
                continue;
            }
            std::string rel = fs::relative(it->path(), root).generic_string();
            std::transform(rel.begin(), rel.end(), rel.begin(), ::tolower);
            out[rel] = it->path();
        }
        return out;
    }

    // A copy of `n` bytes that ends where an inaccessible page begins.
    struct Guarded
    {
        U8* base = NULL;
        size_t total = 0;
        U8* data = NULL;

        void Make(const U8* src, size_t n)
        {
            Free();
#ifdef _WIN32
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            size_t page = si.dwPageSize;
#else
            size_t page = (size_t)sysconf(_SC_PAGESIZE);
#endif
            size_t body = (n + page - 1) / page * page;
            total = body + page;
#ifdef _WIN32
            base = (U8*)VirtualAlloc(NULL, total, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            DWORD old;
            VirtualProtect(base + body, page, PAGE_NOACCESS, &old);
#else
            base = (U8*)mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            mprotect(base + body, page, PROT_NONE);
#endif
            data = base + body - n;
            memcpy(data, src, n);
        }

        void Free()
        {
            if (base != NULL)
            {
#ifdef _WIN32
                VirtualFree(base, 0, MEM_RELEASE);
#else
                munmap(base, total);
#endif
            }
            base = NULL;
            data = NULL;
        }

        ~Guarded()
        {
            Free();
        }
    };

    struct Chunk
    {
        U32 type, size, body;
    };

    bool ChunkAt(const U8* d, U32 n, U32 o, Chunk* c)
    {
        if (o > n || n - o < 12)
        {
            return false;
        }
        c->type = RdLE(d + o);
        c->size = RdLE(d + o + 4);
        c->body = o + 12;
        return c->size <= n - c->body;
    }

    // The bodies of every NATIVEDATA (0x510) and texture native (0x15) chunk:
    // what the fuzzing damages.
    void NativeChunks(const U8* d, U32 end, U32 o, int depth, std::vector<std::pair<U32, U32> >* out)
    {
        Chunk c;
        while (depth < 12 && ChunkAt(d, end, o, &c))
        {
            if (c.type == 0x510 && c.size > 16)
            {
                // Past the STRUCT header and the platform word, which decides
                // which of librw's readers runs.
                out->push_back(std::make_pair(c.body + 16, c.size - 16));
            }
            else if (c.type == 0x15)
            {
                out->push_back(std::make_pair(c.body, c.size));
            }
            else
            {
                switch (c.type)
                {
                case 0x10: case 0x0E: case 0x1A: case 0x0F: case 0x14: case 0x03: case 0x08:
                case 0x07: case 0x16:
                    NativeChunks(d, c.body + c.size, c.body, depth + 1, out);
                    break;
                }
            }
            o = c.body + c.size;
        }
    }

    void StartLibrw()
    {
        rw::platform = rw::PLATFORM_NULL;
        rw::Engine::init(NULL);
        rw::registerMeshPlugin();
        rw::registerNativeDataPlugin();
        rw::registerAtomicRightsPlugin();
        rw::registerMaterialRightsPlugin();
        rw::registerSkinPlugin();
        rw::registerHAnimPlugin();
        rw::registerMatFXPlugin();
        rw::registerUVAnimPlugin();
        rw::registerUserDataPlugin();
        rw::EngineOpenParams params;
        rw::Engine::open(&params);
        rw::Engine::start();
        rw::Texture::setLoadTextures(0);
    }

    rw::Clump* ReadClump(const U8* d, U32 n)
    {
        rw::StreamMemory s;
        s.open((rw::uint8*)d, n);
        rw::Clump* c = NULL;
        if (rw::findChunk(&s, rw::ID_CLUMP, NULL, NULL))
        {
            c = rw::Clump::streamRead(&s);
        }
        s.close();
        return c;
    }

    bool SamePos(const rw::V3d& a, const rw::V3d& b)
    {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }

    // Each geometry's count of triangles with three distinct positions, in
    // atomic order; -1 for one still native or stubbed.
    void Geometries(rw::Clump* c, std::vector<S32>* tris)
    {
        FORLIST(lnk, c->atomics)
        {
            rw::Geometry* g = rw::Atomic::fromClump(lnk)->geometry;
            bool ok = g != NULL && !(g->flags & rw::Geometry::NATIVE) && g->numVertices > 1 &&
                      g->instData == NULL && g->numMorphTargets > 0 &&
                      g->morphTargets[0].vertices != NULL;
            S32 n = 0;
            for (S32 i = 0; ok && i < g->numTriangles; i++)
            {
                const rw::V3d* v = g->morphTargets[0].vertices;
                const rw::Triangle& t = g->triangles[i];
                if (!SamePos(v[t.v[0]], v[t.v[1]]) && !SamePos(v[t.v[1]], v[t.v[2]]) &&
                    !SamePos(v[t.v[0]], v[t.v[2]]))
                {
                    n++;
                }
            }
            tris->push_back(ok ? n : -1);
        }
    }

    // The levels' comparison: how many stored levels past 0, how many of
    // them below 20 dB against level 0 box-filtered, and the worst.
    S32 sLevels, sLevelsLow;
    double sLevelWorst = 1e9;
    std::vector<std::string> sLevelNotes;

    // RGB of an image (palettized or not) as 8-bit triples.
    std::vector<U8> Rgb(rw::Image* img)
    {
        std::vector<U8> out;
        img->unpalettize();
        if (img->depth != 24 && img->depth != 32)
        {
            img->convertTo32();
        }
        out.resize((size_t)img->width * img->height * 3);
        for (S32 y = 0; y < img->height; y++)
        {
            for (S32 x = 0; x < img->width; x++)
            {
                const U8* p = img->pixels + y * img->stride + x * img->bpp;
                memcpy(&out[((size_t)y * img->width + x) * 3], p, 3);
            }
        }
        return out;
    }

    std::string sDumpDir;

    void DumpLevels(rw::Texture* t, const char* asset)
    {
        rw::Raster* r = t->raster;
        for (S32 i = 0; i < r->getNumLevels(); i++)
        {
            if (i > 0)
            {
                r->lock(i, rw::Raster::LOCKREAD);
            }
            rw::Image* img = r->toImage();
            if (i > 0)
            {
                r->unlock(i);
            }
            if (img == NULL)
            {
                continue;
            }
            img->unpalettize();
            if (img->depth != 32)
            {
                img->convertTo32();
            }
            std::string file = sDumpDir + "/" + asset + "_L" + std::to_string(i) + ".png";
            rw::writePNG(img, file.c_str());
            img->destroy();
        }
    }

    // Each stored level past 0 against level 0 box-filtered to its size.
    void CheckLevels(rw::Texture* t, const char* where)
    {
        rw::Raster* r = t->raster;
        S32 levels = r->getNumLevels();
        if (levels < 2)
        {
            return;
        }
        rw::Image* base = r->toImage();
        if (base == NULL)
        {
            return;
        }
        std::vector<U8> b = Rgb(base);
        S32 bw = base->width, bh = base->height;
        base->destroy();
        for (S32 i = 1; i < levels; i++)
        {
            r->lock(i, rw::Raster::LOCKREAD);
            rw::Image* img = r->toImage();
            r->unlock(i);
            if (img == NULL)
            {
                continue;
            }
            std::vector<U8> l = Rgb(img);
            S32 w = img->width, h = img->height;
            img->destroy();
            S32 fx = bw / (w > 0 ? w : 1), fy = bh / (h > 0 ? h : 1);
            double se = 0;
            for (S32 y = 0; y < h; y++)
            {
                for (S32 x = 0; x < w; x++)
                {
                    for (S32 c = 0; c < 3; c++)
                    {
                        double sum = 0;
                        for (S32 v = 0; v < fy; v++)
                        {
                            for (S32 u = 0; u < fx; u++)
                            {
                                sum += b[(((size_t)(y * fy + v)) * bw + (x * fx + u)) * 3 + c];
                            }
                        }
                        double e = sum / (fx * fy) - l[((size_t)y * w + x) * 3 + c];
                        se += e * e;
                    }
                }
            }
            double mse = se / ((double)w * h * 3);
            double psnr = mse <= 1e-9 ? 99.0 : 10.0 * log10(255.0 * 255.0 / mse);
            sLevels++;
            sLevelWorst = psnr < sLevelWorst ? psnr : sLevelWorst;
            if (psnr < 20.0)
            {
                sLevelsLow++;
                if (sLevelNotes.size() < 16)
                {
                    char line[256];
                    snprintf(line, sizeof(line), "%s '%s' level %d (%dx%d): %.1f dB", where,
                             t->name, (int)i, (int)w, (int)h, psnr);
                    sLevelNotes.push_back(line);
                }
            }
        }
    }

    // The Xbox texture names of a dictionary, from its bytes: each native
    // texture's struct holds the name at +8.
    std::vector<std::string> XboxNames(const U8* d, U32 n)
    {
        std::vector<std::string> out;
        Chunk dict, c;
        if (!ChunkAt(d, n, 0, &dict) || dict.type != 0x16)
        {
            return out;
        }
        U32 o = dict.body;
        while (ChunkAt(d, dict.body + dict.size, o, &c))
        {
            Chunk s;
            if (c.type == 0x15 && ChunkAt(d, c.body + c.size, c.body, &s) && s.type == 1 &&
                s.size >= 8 + 32)
            {
                char name[33];
                memcpy(name, d + s.body + 8, 32);
                name[32] = '\0';
                out.push_back(name);
            }
            o = c.body + c.size;
        }
        return out;
    }

    // Reads a dictionary and turns level 0 of each texture into an image.
    // Returns how many textures, or -1 when the read failed. `names` gets
    // each texture's name; `where` turns on the levels' check.
    S32 ReadTextures(const U8* d, U32 n, S32* images, std::vector<std::string>* names = NULL,
                     const char* where = NULL)
    {
        rw::StreamMemory s;
        s.open((rw::uint8*)d, n);
        S32 count = -1;
        if (rw::findChunk(&s, rw::ID_TEXDICTIONARY, NULL, NULL))
        {
            rw::TexDictionary* dict = rw::TexDictionary::streamRead(&s);
            if (dict != NULL)
            {
                count = 0;
                FORLIST(lnk, dict->textures)
                {
                    rw::Texture* t = rw::Texture::fromDict(lnk);
                    count++;
                    if (names != NULL)
                    {
                        names->push_back(t->name);
                    }
                    if (t->raster != NULL && where != NULL)
                    {
                        CheckLevels(t, where);
                        if (!sDumpDir.empty())
                        {
                            const char* sp = strrchr(where, ' ');
                            DumpLevels(t, sp != NULL ? sp + 1 : where);
                        }
                    }
                    if (t->raster != NULL)
                    {
                        rw::Image* img = t->raster->toImage();
                        if (img != NULL)
                        {
                            (*images)++;
                            img->destroy();
                        }
                    }
                }
                dict->destroy();
            }
        }
        s.close();
        return count;
    }
} // namespace

int main(int argc, char** argv)
{
    std::vector<std::string> paths;
    S32 fuzz = 0;
    std::string only;
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc)
        {
            fuzz = atoi(argv[++i]);
        }
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
        {
            sRandom = strtoull(argv[++i], NULL, 0) | 1;
        }
        else if (strcmp(argv[i], "--pkg") == 0 && i + 1 < argc)
        {
            only = argv[++i];
        }
        else if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc)
        {
            sDumpDir = argv[++i];
        }
        else
        {
            paths.push_back(argv[i]);
        }
    }
    if (paths.empty())
    {
        printf("usage: tssm_ps2rwtest <PS2 files> [<Xbox files>] [--fuzz N] [--seed S] "
               "[--pkg TEXT]\n");
        return 2;
    }

    StartLibrw();
    std::map<std::string, fs::path> ps2 = FindPackages(paths[0]);
    std::map<std::string, fs::path> xbox;
    if (paths.size() > 1)
    {
        xbox = FindPackages(paths[1]);
    }

    S32 dicts = 0, dictsBad = 0, textures = 0, images = 0;
    S32 clumps = 0, clumpsBad = 0, geos = 0, geosBad = 0, pairs = 0, pairsOff = 0;
    S64 tris = 0, xtris = 0;
    S32 fuzzed = 0, shown = 0;
    S32 namedDicts = 0, named = 0, namesSame = 0, namesOff = 0, namesNoTwin = 0, namesXboxEmpty = 0;
    Guarded g;

    for (auto& kv : ps2)
    {
        if (!only.empty() && kv.first.find(only) == std::string::npos)
        {
            continue;
        }
        Package pkg;
        if (!LoadPackage(kv.second, &pkg))
        {
            printf("cannot read %s\n", kv.first.c_str());
            continue;
        }
        Package xpkg;
        bool haveX = xbox.count(kv.first) != 0 && LoadPackage(xbox[kv.first], &xpkg);

        for (const iModPkgTocAsset& a : pkg.toc.assets)
        {
            const U8* d;
            if ((a.type != kRWTX && a.type != kTEXS && a.type != kJSP) || a.size < 12 ||
                !AssetBytes(pkg, a, &d))
            {
                continue;
            }

            if (a.type == kJSP)
            {
                if (RdLE(d) != 0x10)
                {
                    continue; // JSPINFO
                }
                clumps++;
                g.Make(d, a.size);
                rw::Clump* c = ReadClump(g.data, a.size);
                if (c == NULL)
                {
                    clumpsBad++;
                    printf("%s %08x: clump does not read\n", kv.first.c_str(), a.id);
                    continue;
                }
                std::vector<S32> t;
                Geometries(c, &t);
                c->destroy();
                std::vector<S32> xt;
                if (haveX && xpkg.byId.count(a.id))
                {
                    const iModPkgTocAsset& xa = xpkg.toc.assets[xpkg.byId[a.id]];
                    const U8* xd;
                    rw::Clump* xc = AssetBytes(xpkg, xa, &xd) ? ReadClump(xd, xa.size) : NULL;
                    if (xc != NULL)
                    {
                        Geometries(xc, &xt);
                        xc->destroy();
                    }
                }
                for (size_t i = 0; i < t.size(); i++)
                {
                    geos++;
                    if (t[i] < 0)
                    {
                        geosBad++;
                        if (shown++ < 16)
                        {
                            printf("%s %08x: geometry %d still native or stubbed\n",
                                   kv.first.c_str(), a.id, (int)i);
                        }
                        continue;
                    }
                    tris += t[i];
                    if (i < xt.size() && xt[i] >= 0)
                    {
                        pairs++;
                        xtris += xt[i];
                        if (t[i] != xt[i])
                        {
                            pairsOff++;
                            if (shown++ < 16)
                            {
                                printf("%s %08x: geometry %d has %d triangles, the Xbox's %d\n",
                                       kv.first.c_str(), a.id, (int)i, (int)t[i], (int)xt[i]);
                            }
                        }
                    }
                }
            }
            else
            {
                dicts++;
                g.Make(d, a.size);
                std::string where = kv.first + " " + a.name;
                S32 n = ReadTextures(g.data, a.size, &images, NULL, where.c_str());
                if (n < 0)
                {
                    dictsBad++;
                    printf("%s %08x: texture dictionary does not read\n", kv.first.c_str(), a.id);
                }
                else
                {
                    textures += n;
                }

                // The names the game's view gives it, read back by librw.
                U32 need = 0;
                if (iPS2PackageRestoreTextureNames(g.data, a.size, a.name.c_str(), NULL, 0,
                                                   &need) != 0)
                {
                    std::vector<U8> nb(need);
                    U32 got = 0;
                    U32 k = iPS2PackageRestoreTextureNames(g.data, a.size, a.name.c_str(),
                                                           nb.data(), need, &got);
                    std::vector<std::string> names;
                    S32 unused = 0;
                    Guarded gn;
                    gn.Make(nb.data(), got);
                    S32 m = k != 0 ? ReadTextures(gn.data, got, &unused, &names) : -1;
                    namedDicts++;
                    if (m != n || got != need)
                    {
                        dictsBad++;
                        printf("%s %08x: the named dictionary reads %d textures, the file %d\n",
                               kv.first.c_str(), a.id, (int)m, (int)n);
                    }
                    named += (S32)k;
                    std::vector<std::string> xn;
                    if (haveX && xpkg.byId.count(a.id))
                    {
                        const iModPkgTocAsset& xa = xpkg.toc.assets[xpkg.byId[a.id]];
                        const U8* xd;
                        if (AssetBytes(xpkg, xa, &xd))
                        {
                            xn = XboxNames(xd, xa.size);
                        }
                    }
                    if (xn.empty())
                    {
                        namesNoTwin += (S32)names.size();
                    }
                    for (size_t i = 0; !xn.empty() && i < names.size(); i++)
                    {
                        if (i < xn.size() && names[i] == xn[i])
                        {
                            namesSame++;
                        }
                        else if (i < xn.size() && xn[i].empty())
                        {
                            // 12 Xbox textures are unnamed; these get the
                            // asset's name, as the GameCube's do.
                            namesXboxEmpty++;
                        }
                        else
                        {
                            namesOff++;
                            if (shown++ < 16)
                            {
                                printf("%s %08x: texture %d named '%s', the Xbox's '%s'\n",
                                       kv.first.c_str(), a.id, (int)i, names[i].c_str(),
                                       i < xn.size() ? xn[i].c_str() : "(none)");
                            }
                        }
                    }
                }
            }

            // Damaged copies: nothing may read outside them.
            if (fuzz > 0)
            {
                std::vector<std::pair<U32, U32> > natives;
                NativeChunks(d, a.size, 0, 0, &natives);
                std::vector<U8> copy(d, d + a.size);
                for (auto& nc : natives)
                {
                    for (S32 k = 0; k < fuzz; k++)
                    {
                        memcpy(copy.data(), d, a.size);
                        U32 hits = 1 + Rand() % 8;
                        for (U32 h = 0; h < hits && nc.second > 0; h++)
                        {
                            U32 at = nc.first + Rand() % nc.second;
                            copy[at] = (Rand() & 1) ? (U8)Rand() : copy[at] ^ (U8)(1 << (Rand() & 7));
                        }
                        // Sometimes cut short inside the chunk.
                        U32 n = a.size;
                        if ((Rand() & 3) == 0 && nc.second > 0)
                        {
                            n = nc.first + Rand() % nc.second;
                        }
                        g.Make(copy.data(), n);
                        if (a.type == kJSP)
                        {
                            rw::Clump* c = ReadClump(g.data, n);
                            if (c != NULL)
                            {
                                c->destroy();
                            }
                        }
                        else
                        {
                            S32 unused = 0;
                            ReadTextures(g.data, n, &unused);
                            // And its names given, from the damaged copy.
                            U32 need = 0;
                            if (iPS2PackageRestoreTextureNames(g.data, n, a.name.c_str(), NULL, 0,
                                                               &need) != 0)
                            {
                                Guarded out;
                                std::vector<U8> zero(need);
                                out.Make(zero.data(), need);
                                U32 got = 0;
                                iPS2PackageRestoreTextureNames(g.data, n, a.name.c_str(),
                                                               out.data, need, &got);
                                if (got > need)
                                {
                                    namesOff++;
                                }
                            }
                        }
                        fuzzed++;
                    }
                }
            }
        }
    }

    printf("textures: %d dictionaries, %d unreadable; %d textures, %d level-0 images\n", dicts,
           dictsBad, textures, images);
    printf("world clumps: %d, %d unreadable; %d geometries, %d native or stubbed; %lld "
           "triangles\n",
           clumps, clumpsBad, geos, geosBad, (long long)tris);
    printf("stored levels past 0: %d, %d below 20 dB against level 0 halved (worst %.1f dB)\n",
           sLevels, sLevelsLow, sLevels > 0 ? sLevelWorst : 0.0);
    for (const std::string& s : sLevelNotes)
    {
        printf("  %s\n", s.c_str());
    }
    printf("names: %d dictionaries named, %d names given\n", namedDicts, named);
    if (!xbox.empty())
    {
        printf("against the Xbox: %d geometry pairs, %lld triangles there, %d pairs off\n", pairs,
               (long long)xtris, pairsOff);
        printf("against the Xbox: %d texture names the same, %d different, %d named where the "
               "Xbox's is unnamed, %d with no twin\n",
               namesSame, namesOff, namesXboxEmpty, namesNoTwin);
    }
    if (fuzz > 0)
    {
        printf("fuzz: %d damaged reads, none outside its copy\n", fuzzed);
    }
    bool ok = dictsBad == 0 && textures == images && clumpsBad == 0 && geosBad == 0 && pairsOff == 0 &&
              dicts + clumps > 0 && sLevelsLow == 0 && namesOff == 0;
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
