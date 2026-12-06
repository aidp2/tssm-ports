#include "bmMaker.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "bmCgfx.h"
#include "bmHip.h"

namespace bm
{
namespace
{
const char* kCarStates[] = {"Idle01", "Drive", "DriveSlippy", "Boosting", "Reversing", "Crash", "SpinLeft",
                            "SpinRight", "Success", "Failed", "Death", "Jump", "JumpLandSquash"};

// xStrHash (src/SB/Core/x/xString.cpp)
uint32_t strHash(const std::string& s)
{
    uint32_t h = 0;
    for (unsigned char ch : s)
        h = h * 131 + (ch - (ch & (ch >> 1) & 0x20));
    return h;
}

// Which zCar state plays which animation file (the car's ATBL), for the report.
std::map<std::string, std::vector<std::string>> carStates(const Package& pkg, const Endian& en)
{
    std::map<uint32_t, std::string> names;
    for (const char* n : kCarStates)
        names[strHash(n)] = n;
    std::map<std::string, std::vector<std::string>> out;
    for (const Asset& a : pkg.assets())
    {
        if (std::strcmp(a.type, "ATBL") || lowerStr(a.name) != "patty_wagon_bind.atbl")
            continue;
        Bytes b = pkg.read(a);
        if (b.size() < 20)
            continue;
        uint32_t nraw = en.u32(&b[4]), nfiles = en.u32(&b[8]), nstates = en.u32(&b[12]);
        size_t o = 20 + 4 * (size_t)nraw;
        if (b.size() < o + 32 * (size_t)nfiles + 28 * (size_t)nstates)
            continue;
        std::vector<std::vector<uint32_t>> files;
        for (uint32_t i = 0; i < nfiles; ++i)
        {
            uint32_t nx = en.u16(&b[o + 32 * i + 12]), ny = en.u16(&b[o + 32 * i + 14]), rd = en.u32(&b[o + 32 * i + 16]);
            std::vector<uint32_t> idx;
            for (uint32_t k = 0; k < nx * ny && rd + 4 * (size_t)(k + 1) <= b.size(); ++k)
                idx.push_back(en.u32(&b[rd + 4 * (size_t)k]));
            files.push_back(idx);
        }
        o += 32 * (size_t)nfiles;
        for (uint32_t i = 0; i < nstates; ++i)
        {
            uint32_t sid = en.u32(&b[o + 28 * i]), fi = en.u32(&b[o + 28 * i + 4]);
            if (fi >= files.size())
                continue;
            const auto& idx = files[fi];
            for (size_t k = 0; k < idx.size(); ++k)
            {
                if (20 + 4 * (size_t)idx[k] + 4 > b.size())
                    continue;
                const Asset* as = pkg.byId(en.u32(&b[20 + 4 * (size_t)idx[k]]));
                if (!as)
                    continue;
                std::string where;
                if (idx.size() == 3)
                    where = std::string(" (leaning ") + (k == 0 ? "left" : (k == 1 ? "straight" : "right")) + ")";
                else if (idx.size() > 1)
                    where = " (blend " + std::to_string(k + 1) + " of " + std::to_string(idx.size()) + ")";
                char hex[16];
                std::snprintf(hex, sizeof hex, "%08X", sid);
                std::string nm = names.count(sid) ? names[sid] : std::string(hex);
                out[lowerStr(as->name)].push_back(nm + " state" + where);
            }
        }
    }
    return out;
}

// The script's render(): the rigid parts from the banner camera, back faces culled.
Image renderPreview(const Clump& clump, const std::vector<Image>& texFull, const Place& place,
                    const std::vector<V3>& pts, const std::vector<V3>& nrms, const std::vector<V2>& uvs,
                    const std::vector<Tri>& tris)
{
    const int w = 400, h = 240;
    const double aspect = 5.0 / 3.0;
    double f = 1.0 / std::tan(kCam.yfov / 2);
    double light[3] = {0.4, 0.7, 0.6};
    PSum ls;
    for (double x : light)
        ls.add(x * x);
    double lln = std::sqrt(ls.result());
    for (double& x : light)
        x /= lln;
    struct SP
    {
        double x, y, d;
    };
    std::vector<SP> sp(pts.size());
    std::vector<double> sh(pts.size());
    for (size_t i = 0; i < pts.size(); ++i)
    {
        V3 r = applyRot(place.rot, pts[i]);
        double x = r[0] * place.scale + place.offset[0], y = r[1] * place.scale + place.offset[1],
               z = r[2] * place.scale + place.offset[2];
        z -= kCam.pos[2];
        y -= kCam.pos[1];
        x -= kCam.pos[0];
        double d = -z;
        sp[i] = {(x * f / aspect / d * 0.5 + 0.5) * w, (0.5 - y * f / d * 0.5) * h, d};
        V3 n = applyRot(place.rot, nrms[i]);
        double ln = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (ln == 0.0)
            ln = 1.0;
        sh[i] = 0.55 + 0.45 * std::max(0.0, (n[0] * light[0] + n[1] * light[1] + n[2] * light[2]) / ln);
    }
    std::vector<double> zb((size_t)w * h, 1e30);
    Image img;
    img.w = w;
    img.h = h;
    img.px.resize((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; ++i)
    {
        img.px[4 * i] = img.px[4 * i + 1] = img.px[4 * i + 2] = 235;
        img.px[4 * i + 3] = 255;
    }
    for (const Tri& tr : tris)
    {
        const Image& tex = texFull[tr.m];
        const SP &A = sp[tr.a], &B = sp[tr.b], &C = sp[tr.c];
        int minx = std::max(0, (int)std::min({A.x, B.x, C.x})), maxx = std::min(w - 1, (int)std::max({A.x, B.x, C.x}) + 1);
        int miny = std::max(0, (int)std::min({A.y, B.y, C.y})), maxy = std::min(h - 1, (int)std::max({A.y, B.y, C.y}) + 1);
        double area = (B.x - A.x) * (C.y - A.y) - (B.y - A.y) * (C.x - A.x);
        if (area == 0 || area > 0 || minx > maxx || miny > maxy)
            continue;
        const V2 &ua = uvs[tr.a], &ub = uvs[tr.b], &uc = uvs[tr.c];
        double ia = 1 / A.d, ib = 1 / B.d, ic = 1 / C.d;
        for (int y = miny; y <= maxy; ++y)
        {
            double py = y + 0.5;
            for (int x = minx; x <= maxx; ++x)
            {
                double px = x + 0.5;
                double w0 = ((B.x - px) * (C.y - py) - (B.y - py) * (C.x - px)) / area;
                double w1 = ((C.x - px) * (A.y - py) - (C.y - py) * (A.x - px)) / area;
                double w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0)
                    continue;
                double iz = w0 * ia + w1 * ib + w2 * ic;
                double z = 1 / iz;
                size_t k = (size_t)y * w + x;
                if (z >= zb[k])
                    continue;
                double u = (w0 * ua[0] * ia + w1 * ub[0] * ib + w2 * uc[0] * ic) * z;
                double v = (w0 * ua[1] * ia + w1 * ub[1] * ib + w2 * uc[1] * ic) * z;
                auto pmod = [](int64_t a, int64_t m) { return ((a % m) + m) % m; };
                int64_t ty = pmod((int64_t)(v * tex.h), tex.h), tx = pmod((int64_t)(u * tex.w), tex.w);
                const uint8_t* t = &tex.px[((size_t)ty * tex.w + (size_t)tx) * 4];
                if (t[3] < 128)
                    continue;
                zb[k] = z;
                double s = w0 * sh[tr.a] + w1 * sh[tr.b] + w2 * sh[tr.c];
                img.px[4 * k] = (uint8_t)std::min(255, (int)(t[0] * s));
                img.px[4 * k + 1] = (uint8_t)std::min(255, (int)(t[1] * s));
                img.px[4 * k + 2] = (uint8_t)std::min(255, (int)(t[2] * s));
                img.px[4 * k + 3] = 255;
            }
        }
    }
    (void)clump;
    for (int y = 0; y < h; ++y)
    {
        if (kVisibleRows[0] <= y + 0.5 && y + 0.5 <= kVisibleRows[1])
            continue;
        for (int x = 0; x < w; ++x)
            for (int k = 0; k < 3; ++k)
                img.px[((size_t)y * w + x) * 4 + k] /= 3;
    }
    return img;
}

size_t vecBytes(const std::vector<Part>& parts)
{
    size_t n = 0;
    for (const Part& p : parts)
        n += p.pos.size() * sizeof(V3) * 2 + p.uv.size() * sizeof(V2) + p.idx.size() * 4 + p.src.size() * 4;
    return n;
}

// Whether the package at `path` was written by the PS2's packer: its PLAT chunk, near the start,
// holds "PS2" (src/SB/Core/pc/iGCPackage.cpp reads it the same way).
bool ps2Package(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    char head[4096] = {};
    f.read(head, sizeof head);
    const size_t got = (size_t)f.gcount();
    for (size_t i = 0; i + 12 <= got; i++)
        if (!std::memcmp(head + i, "PLAT", 4) && !std::memcmp(head + i + 8, "PS2", 4))
            return true;
    return false;
}

const char* releaseName(Release r)
{
    return r == Release::GameCube ? "GameCube" : (r == Release::PS2 ? "PlayStation 2" : "Xbox");
}

const char* releaseOption(int r)
{
    return r == 1 ? "gamecube" : (r == 2 ? "ps2" : "xbox");
}
}  // namespace

bool ps2GameFiles(const std::string& game)
{
    try
    {
        return ps2Package(findFile(game, "PL/PLY2.HIP"));
    }
    catch (const std::exception&)
    {
        return false;  // missing files: the maker's own run names them
    }
}

void makeBanner(const BannerOptions& opt, BannerResult& res, Report& rep)
{
    const std::string& game = opt.gameFiles;
    // ---- which release ----
    // The PS2's animations start "SKB1" like the Xbox's, so its packer's PLAT chunk is asked first.
    const bool ps2 = ps2GameFiles(game);
    Package ply2(findFile(game, "PL/PLY2.HIP"));
    Release release = Release::Xbox;
    {
        const Asset* a = ply2.byName(lowerStr(opt.anim));
        if (!a || std::strcmp(a->type, "ANIM"))
            fail("PL/PLY2.HIP has no ANIM %s", opt.anim.c_str());
        Bytes head = ply2.readPrefix(*a, 4);
        if (head.size() == 4 && !std::memcmp(head.data(), "SKB1", 4))
            release = ps2 ? Release::PS2 : Release::Xbox;
        else if (head.size() == 4 && !std::memcmp(head.data(), "1BKS", 4) && !ps2)
            release = Release::GameCube;
        else
            fail("PL/PLY2.HIP is not the Xbox's, the GameCube's or the PlayStation 2's (the animation starts "
                 "%02X%02X%02X%02X)",
                 head.size() > 0 ? head[0] : 0, head.size() > 1 ? head[1] : 0, head.size() > 2 ? head[2] : 0,
                 head.size() > 3 ? head[3] : 0);
        if (opt.forceRelease >= 0 && (Release)opt.forceRelease != release)
            fail("--release says %s, but the files are the %s release's", releaseOption(opt.forceRelease),
                 releaseName(release));
    }
    res.release = release;
    rep.log("release: %s (%s)", releaseName(release),
            release == Release::GameCube ? "big-endian packages and animations, native GX geometry and textures, "
                                           "DSP ADPCM sound"
            : release == Release::PS2    ? "little-endian packages and animations, the Xbox's model and animation formats, "
                                           "8-bit paletted PS2 textures, PS-ADPCM sound"
                                         : "little-endian packages and animations, DXT textures, Xbox ADPCM sound");
    const Endian en = endianOf(release);
    // ---- sound ----
    Clip clip;
    const bool men = opt.sound == BannerOptions::kSoundSpongeBob;
    if (men)
        findMenClip(game, release, clip, rep);
    else
        findMachoClip(game, release, clip, rep);
    std::vector<int16_t> fitted;
    {
        auto chans = decodeClip(clip);
        std::vector<int16_t> mono;
        if (chans.size() == 1)
            mono = chans[0];
        else
        {
            size_t n = chans[0].size();
            mono.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                int sum = 0;
                for (auto& c : chans)
                    sum += c[i];
                int len = (int)chans.size();
                int q = sum / len;
                if ((sum % len) != 0 && (sum < 0))
                    --q;  // Python's floor division
                mono[i] = (int16_t)q;
            }
        }
        SoundFit sf;
        fitted = fitSound(mono, clip.rate, rep, sf, men);
        rep.log("  banner_sound: 16-bit stereo %d Hz, %.3f s, %d bytes of samples (limit: stereo, %.1f s)", clip.rate,
                (double)fitted.size() / clip.rate, (int)(fitted.size() * 4), kSoundLimitSec);
        if ((double)fitted.size() / clip.rate > kSoundLimitSec)
            fail("the banner sound is over the limit");
    }
    res.bcwav = makeBcwav(fitted, clip.rate);
    clip = Clip();

    // ---- model ----
    auto get = [&](const std::string& name, const char* typ) {
        const Asset* a = ply2.byName(lowerStr(name));
        if (!a || std::strcmp(a->type, typ))
            fail("PL/PLY2.HIP has no %s %s", typ, name.c_str());
        rep.log("  %s %08X %s (%d bytes)", a->type, a->id, a->name.c_str(), a->size);
        return ply2.read(*a);
    };
    rep.log("model: PL/PLY2.HIP (the driving levels' player package)");
    Clump clump;
    {
        Bytes dff = get("patty_wagon_bind.dff", "MODL");
        Release geoRelease;
        clump.parse(dff, &geoRelease);
        if (geoRelease != (release == Release::PS2 ? Release::Xbox : release))
            fail("the car's model is from the other release than the animation");
        if (release == Release::GameCube)
        {
            rep.log("  GameCube native geometry: %d meshes (one per material), %d strip triangles in the display "
                    "lists, %d degenerate ones dropped",
                    clump.gcMeshes, clump.gcDisplayTriangles, clump.gcDroppedDegenerate);
            rep.log("  skin weights are stored in 128ths: sums of %.4f to %.4f per vertex (Xbox: floats)",
                    clump.gcWeightSumMin, clump.gcWeightSumMax);
        }
    }
    if (lowerStr(opt.anim).compare(0, 12, "patty_wagon_") != 0)
        fail("--anim takes one of the car's animations (patty_wagon_*.anm in PL/PLY2.HIP), not %s", opt.anim.c_str());
    SKB anim;
    {
        Bytes skb = get(opt.anim, "ANIM");
        anim.parse(skb);
    }
    auto states = carStates(ply2, en);
    std::vector<Image> texFull;
    std::string texList;
    for (const std::string& name : clump.textures)
    {
        Bytes rw = get(name + ".RW3", "RWTX");
        std::string tn, fmt;
        Image im;
        if (release == Release::GameCube)
            readGcTexture(rw, tn, im, fmt);
        else if (release == Release::PS2)
        {
            readPs2Texture(rw, tn, im);
            fmt = "8-bit paletted";
        }
        else
            readXboxTexture(rw, tn, im);
        texList += (texList.empty() ? "" : ", ") + name + " " + std::to_string(im.w) + "x" + std::to_string(im.h) +
                   (fmt.empty() ? "" : " " + fmt);
        texFull.push_back(std::move(im));
    }
    rep.log("  %d vertices, %d triangles, %d bones, textures %s", (int)clump.pos.size(), (int)clump.tris.size(),
            clump.numBones, texList.c_str());
    std::string st;
    auto sit = states.find(lowerStr(opt.anim));
    if (sit != states.end())
        for (size_t i = 0; i < sit->second.size(); ++i)
            st += (i ? ", " : "") + sit->second[i];
    rep.log("  animation: %s (the car's %s, zCar.cpp), %d bones, %d keys, %.3f s", opt.anim.c_str(),
            st.empty() ? "anim table does not use it" : st.c_str(), anim.bones, anim.kcount, anim.duration());
    if (anim.bones != (int)clump.hanim.size())
        fail("animation has %d bones, the model %d", anim.bones, (int)clump.hanim.size());

    Rot3 rot;
    V4 rootQ;
    viewRot(kCarYawDeg * (3.141592653589793 / 180.0), kCarPitchDeg * (3.141592653589793 / 180.0), rot, rootQ);
    LoopMotion motion(clump, anim);
    int rounds = 0;
    std::vector<int> choice = seamChoice(motion, rigidChoice(clump, anim), rounds);
    double scale;
    V3 offset;
    std::string how;
    if (opt.fit)
    {
        std::vector<Part> p0 = rigidParts(clump, anim, motion, choice, nullptr, nullptr, rounds);
        auto loop0 = loopPoints(clump, anim, p0);
        fitPlacement(loop0, opt.topMargin, opt.bottomMargin, kFitSide, scale, offset);
        char b[96];
        std::snprintf(b, sizeof b, "--fit (top %g, bottom %g of the visible height clear)", opt.topMargin,
                      opt.bottomMargin);
        how = b;
    }
    else
    {
        scale = opt.scale;
        offset = opt.offset;
        how = "--scale/--offset";
    }
    std::vector<Part> parts;
    std::vector<std::vector<V3>> loop;
    {
        Place pl{scale, rot, offset};
        parts = rigidParts(clump, anim, motion, choice, &pl, &rep, rounds);
        loop = loopPoints(clump, anim, parts);
        if (opt.fit)
            fitPlacement(loop, opt.topMargin, opt.bottomMargin, kFitSide, scale, offset);
    }
    Place place{scale, rot, offset};
    rep.log("placement (%s): scale %.4f, offset %.4f, %.4f, %.4f", how.c_str(), scale, offset[0], offset[1],
            offset[2]);
    if (!fitCheck(loop, scale, offset, rep, opt.fit ? opt.topMargin : kFitTop))
        rep.log("  the model leaves the HOME Menu's visible area: try --fit");
    res.scale = scale;
    res.offset = offset;
    // The biggest the model steps hold: the motion (skin per frame, bone moves, trajectories),
    // the parts and the loop together.
    size_t motionBytes = motion.skin.size() * clump.pos.size() * sizeof(V3) + motion.move.size() * clump.numBones * sizeof(M16) +
                         motion.trajBytes();
    size_t loopBytes = 0;
    for (auto& f : loop)
        loopBytes += f.size() * sizeof(V3);
    res.peakModelBytes = motionBytes + loopBytes + vecBytes(parts);
    rep.log("  model buffers at their biggest: motion %.1f MB (skin %.1f, bone moves %.1f, trajectories %.1f), "
            "loop %.1f MB, parts %.1f MB",
            motionBytes / 1048576.0, motion.skin.size() * clump.pos.size() * sizeof(V3) / 1048576.0,
            motion.move.size() * clump.numBones * sizeof(M16) / 1048576.0, motion.trajBytes() / 1048576.0,
            loopBytes / 1048576.0, vecBytes(parts) / 1048576.0);
    loop.clear();
    loop.shrink_to_fit();

    rep.log("two-sided sheets (the CGFX culls back faces, the game none):");
    {
        std::set<int> sheet = sheetTriangles(clump, rep);
        int added = 0;
        parts = twoSided(parts, sheet, added);
        rep.log("  %d back faces for %d sheet triangles and their skirt pieces", added, (int)sheet.size());
    }
    // The previews, before the motion is let go.
    if (opt.previews)
    {
        int frames = motion.frames;
        int shown[4] = {0, frames / 3, frames / 2, frames * 2 / 3};
        for (int fr : shown)
        {
            std::vector<V3> pts, nrms;
            std::vector<V2> uvs;
            std::vector<Tri> tris;
            posedParts(clump, anim, anim.duration() * fr / frames, parts, pts, nrms, uvs, tris);
            res.previews.push_back(pngBytes(renderPreview(clump, texFull, place, pts, nrms, uvs, tris)));
        }
        rep.log("preview: 400x240, the banner camera, frames %d, %d, %d, %d of %d of the rigid parts; the HOME "
                "Menu's bars darkened",
                shown[0], shown[1], shown[2], shown[3], frames);
    }
    {
        LoopMotion dropped = std::move(motion);
        (void)dropped;
    }

    // ---- the CGFX ----
    GltfLike g;
    buildGltfLike(clump, anim, texFull, place, parts, g, rep);
    texFull.clear();
    res.cgfx = writeCgfx(g, parts, rep);
    rep.log("CGFX: %d bytes (limit %d)%s", (int)res.cgfx.size(), (int)kCgfxLimit,
            res.cgfx.size() <= kCgfxLimit ? "" : "  ** TOO BIG **");
    if (res.cgfx.size() > kCgfxLimit)
        fail("the CGFX is over the HOME Menu's limit");
    {
        auto placed = cgfxDataPositions(res.cgfx);
        bool anyTex = false;
        std::string starts;
        std::string bad;
        for (const DataPos& d : placed)
        {
            anyTex |= d.kind == "texture";
            size_t past = d.pos % kCgfxDataAlign;
            char b[160];
            std::snprintf(b, sizeof b, "%s %s at 0x%zx%s", d.kind.c_str(), d.name.c_str(), d.pos,
                          past ? " ** past **" : "");
            starts += (starts.empty() ? "" : ", ") + std::string(b);
            if (past)
                bad += (bad.empty() ? "" : ", ") + d.kind + " " + d.name;
        }
        rep.log("  where its data starts (each a multiple of %d needed): %s", (int)kCgfxDataAlign, starts.c_str());
        if (!anyTex)
            fail("the CGFX has no textures; not making the .bnr");
        if (!bad.empty())
            fail("the CGFX has data off a %d-byte boundary (%s); not making the .bnr", (int)kCgfxDataAlign,
                 bad.c_str());
    }
    res.bnr = makeCbmd(res.cgfx, res.bcwav);
    rep.log("banner.bnr: %d bytes", (int)res.bnr.size());

    // ---- the icon ----
    if (opt.wantIcon)
    {
        std::string xbe = findXbe(game), bnr = findBnr(game), tpl = findSaveIcon(game);
        // The release's own picture first: the Xbox's life ring; the GameCube's save icon, then
        // its banner picture. A choice that the files cannot fill falls back the same way.
        int src = opt.iconSource;
        // The PS2 disc has no picture of these kinds (and an Xbox or GameCube one beside its files
        // is not its own): the standard icon stays.
        if (release == Release::PS2)
        {
            rep.log("icon: the PlayStation 2 files have no icon picture the maker reads: the default icon stays");
            return;
        }
        if (src == BannerOptions::kIconXbe && xbe.empty())
            src = BannerOptions::kIconAuto;
        if (src == BannerOptions::kIconGcSave && tpl.empty())
            src = BannerOptions::kIconAuto;
        if (src == BannerOptions::kIconGcBanner && bnr.empty())
            src = BannerOptions::kIconAuto;
        if (src == BannerOptions::kIconAuto)
        {
            if (release == Release::Xbox)
                src = !xbe.empty() ? BannerOptions::kIconXbe : BannerOptions::kIconAuto;
            else
                src = !tpl.empty() ? BannerOptions::kIconGcSave
                                   : (!bnr.empty() ? BannerOptions::kIconGcBanner
                                                   : (!xbe.empty() ? BannerOptions::kIconXbe : BannerOptions::kIconAuto));
        }
        Image full;
        bool whole = false, smooth = false;
        if (src == BannerOptions::kIconGcSave)
        {
            try
            {
                iconFromTpl(tpl, full, rep);
                smooth = true;
            }
            catch (const std::exception& e)
            {
                rep.log("icon: SBGCIcon.tpl could not be read (%s)", e.what());
                src = !bnr.empty() ? BannerOptions::kIconGcBanner : BannerOptions::kIconAuto;
            }
        }
        if (src == BannerOptions::kIconXbe)
            iconFromXbe(xbe, false, full, rep);
        else if (src == BannerOptions::kIconGcBanner)
            iconFromBnr(bnr, full, rep), whole = true;
        else if (!smooth)
        {
            rep.log("icon: no usable icon picture in the game files: the default icon stays");
            return;
        }
        res.iconSourcePng = pngBytes(full);
        Image i48 = smooth ? iconScaledSmooth(full, 48, &rep) : iconScaled(full, 48, &rep, whole),
              i24 = smooth ? iconScaledSmooth(full, 24, nullptr) : iconScaled(full, 24, nullptr, whole);
        res.icon48png = pngBytes(i48);
        res.icon24png = pngBytes(i24);
        SmdhNames names = opt.names;
        if (names.shortName.empty())
            names.shortName = u"TSSM Dehydrated";
        if (names.longName.empty())
            names.longName = names.shortName;
        if (names.publisher.empty())
            names.publisher = u"aidp2";
        res.icn = makeSmdh(names, i48, i24,
                           kSmdhFlagVisible | kSmdhFlagRecordUsage | kSmdhFlagNoSaveBackups | kSmdhFlagNew3ds,
                           kSmdhRegionFree);
        rep.log("icon.icn: %d bytes", (int)res.icn.size());
    }
}
}  // namespace bm
