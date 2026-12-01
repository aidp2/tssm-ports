#include "bmRw.h"

#include <algorithm>
#include <map>

namespace bm
{
namespace
{
struct Chunk
{
    uint32_t type;
    size_t body, size;
};

// The chunks inside [o, end), as rw_chunks() yields them.
std::vector<Chunk> chunks(const Bytes& b, size_t o, size_t end)
{
    std::vector<Chunk> out;
    while (o + 12 <= end && o + 12 <= b.size())
    {
        uint32_t t = rd32(&b[o]), s = rd32(&b[o + 4]);
        out.push_back({t, o + 12, s});
        // A size past the file ends the list (o += s could wrap where size_t is 32-bit).
        if (s > b.size() - (o + 12))
            break;
        o += 12 + (size_t)s;
    }
    return out;
}

bool child(const Bytes& b, size_t o, size_t s, uint32_t t, size_t& co, size_t& cs)
{
    for (const Chunk& c : chunks(b, o, o + s))
        if (c.type == t)
        {
            co = c.body;
            cs = c.size;
            return true;
        }
    return false;
}

void need(bool ok, const char* what)
{
    if (!ok)
        fail("the car's model is not in the expected form (%s)", what);
}
}  // namespace


namespace
{
// Materials: the texture name of each.
void readMaterials(const Bytes& b, size_t geoO, size_t geoS, std::vector<std::string>& textures)
{
    size_t mo, ms;
    need(child(b, geoO, geoS, 0x08, mo, ms), "no materials");
    for (const Chunk& m : chunks(b, mo, mo + ms))
    {
        if (m.type != 0x07)
            continue;
        std::string name;
        size_t to, ts;
        if (child(b, m.body, m.size, 0x06, to, ts))
        {
            for (const Chunk& s : chunks(b, to, to + ts))
                if (s.type == 0x02)
                {
                    size_t n = 0;
                    while (n < s.size && b[s.body + n])
                        ++n;
                    name.assign(reinterpret_cast<const char*>(&b[s.body]), n);
                    break;
                }
        }
        textures.push_back(name);
    }
}
}  // namespace

void Clump::parse(const Bytes& b, Release* release)
{
    size_t co, cs, fo, fs, so, ss;
    need(child(b, 0, b.size(), 0x10, co, cs), "no clump");
    need(child(b, co, cs, 0x0E, fo, fs), "no frame list");
    need(child(b, fo, fs, 0x01, so, ss), "no frame list struct");
    // Frame extensions follow the struct: the HAnim of the last frame that has a hierarchy.
    for (const Chunk& c : chunks(b, so + ss, fo + fs))
    {
        if (c.type != 0x03)
            continue;
        size_t ho, hs;
        if (!child(b, c.body, c.size, 0x11E, ho, hs))
            continue;
        int nn = rdi32(&b[ho + 8]);
        if (nn > 0)
        {
            hanim.clear();
            for (int k = 0; k < nn; ++k)
            {
                const uint8_t* p = &b[ho + 20 + 12 * (size_t)k];
                hanim.push_back({rdi32(p), rdi32(p + 4), rdi32(p + 8)});
            }
        }
    }
    size_t go, gs, geo_o, geo_s;
    need(child(b, co, cs, 0x1A, go, gs), "no geometry list");
    need(child(b, go, gs, 0x0F, geo_o, geo_s), "no geometry");
    need(child(b, geo_o, geo_s, 0x01, so, ss), "no geometry struct");
    uint32_t flags = rd32(&b[so]);
    int nt = rdi32(&b[so + 4]), nv = rdi32(&b[so + 8]);
    if (release)
        *release = (flags & 0x01000000) ? Release::GameCube : Release::Xbox;
    if (flags & 0x01000000)
    {
        parseNative(b, geo_o, geo_s, so, ss);
        return;
    }
    size_t p = so + 16;
    if (flags & 0x08)
        p += 4 * (size_t)nv;
    uint32_t nsets = (flags >> 16) & 0xFF;
    if (!nsets)
        nsets = (flags & 0x80) ? 2 : ((flags & 0x04) ? 1 : 0);
    need(p + 8 * (size_t)nv * nsets + 8 * (size_t)nt + 16 + 8 + 24 * (size_t)nv <= b.size(), "cut short");
    uv.resize(nv);
    for (int i = 0; i < nv; ++i)
        uv[i] = {rdf32(&b[p + 8 * (size_t)i]), rdf32(&b[p + 8 * (size_t)i + 4])};
    p += 8 * (size_t)nv * nsets;
    tris.resize(nt);
    for (int i = 0; i < nt; ++i)
    {
        const uint8_t* q = &b[p + 8 * (size_t)i];
        int v1 = rd16(q), v0 = rd16(q + 2), mat = rd16(q + 4), v2 = rd16(q + 6);
        tris[i] = {v0, v1, v2, mat};
    }
    p += 8 * (size_t)nt;
    p += 16;  // bounding sphere
    uint32_t hasN = rd32(&b[p + 4]);
    p += 8;
    pos.resize(nv);
    for (int i = 0; i < nv; ++i)
        pos[i] = {rdf32(&b[p + 12 * (size_t)i]), rdf32(&b[p + 12 * (size_t)i + 4]),
                  rdf32(&b[p + 12 * (size_t)i + 8])};
    p += 12 * (size_t)nv;
    nrm.assign(nv, V3{0.0, 1.0, 0.0});
    if (hasN)
    {
        need(p + 12 * (size_t)nv <= b.size(), "cut short");
        for (int i = 0; i < nv; ++i)
            nrm[i] = {rdf32(&b[p + 12 * (size_t)i]), rdf32(&b[p + 12 * (size_t)i + 4]),
                      rdf32(&b[p + 12 * (size_t)i + 8])};
    }
    readMaterials(b, geo_o, geo_s, textures);
    // Skin
    size_t eo, es, ko, ks;
    need(child(b, geo_o, geo_s, 0x03, eo, es), "no geometry extension");
    need(child(b, eo, es, 0x116, ko, ks), "no skin");
    int nb = b[ko], nu = b[ko + 1];
    p = ko + 4 + (size_t)nu;
    need(p + 20 * (size_t)nv + 64 * (size_t)nb <= b.size(), "skin cut short");
    boneIdx.resize(nv);
    for (int i = 0; i < nv; ++i)
        for (int k = 0; k < 4; ++k)
            boneIdx[i][k] = b[p + 4 * (size_t)i + k];
    p += 4 * (size_t)nv;
    boneW.resize(nv);
    for (int i = 0; i < nv; ++i)
        for (int k = 0; k < 4; ++k)
            boneW[i][k] = rdf32(&b[p + 16 * (size_t)i + 4 * k]);
    p += 16 * (size_t)nv;
    invBind.resize(nb);
    for (int i = 0; i < nb; ++i)
    {
        M16 m;
        for (int k = 0; k < 16; ++k)
            m[k] = rdf32(&b[p + 64 * (size_t)i + 4 * k]);
        m[3] = m[7] = m[11] = 0.0;  // RwMatrix flags and padding
        m[15] = 1.0;
        invBind[i] = m;
    }
    numBones = nb;
}

namespace
{
struct Rgba
{
    int r, g, b, a;
};

void dxtColors(int c0, int c1, bool four, Rgba out[4])
{
    auto rgb = [](int c, int& r, int& g, int& b) {
        r = ((c >> 11) & 31) * 255 / 31;
        g = ((c >> 5) & 63) * 255 / 63;
        b = (c & 31) * 255 / 31;
    };
    int ar, ag, ab, br, bg, bb;
    rgb(c0, ar, ag, ab);
    rgb(c1, br, bg, bb);
    out[0] = {ar, ag, ab, 255};
    out[1] = {br, bg, bb, 255};
    if (four || c0 > c1)
    {
        out[2] = {(2 * ar + br) / 3, (2 * ag + bg) / 3, (2 * ab + bb) / 3, 255};
        out[3] = {(ar + 2 * br) / 3, (ag + 2 * bg) / 3, (ab + 2 * bb) / 3, 255};
    }
    else
    {
        out[2] = {(ar + br) / 2, (ag + bg) / 2, (ab + bb) / 2, 255};
        out[3] = {0, 0, 0, 0};
    }
}
}  // namespace

void decodeDxt(const uint8_t* data, size_t len, int w, int h, int kind, Image& out)
{
    out.w = w;
    out.h = h;
    out.px.assign((size_t)w * h * 4, 0);
    for (size_t i = 0; i < (size_t)w * h; ++i)
        out.px[4 * i + 3] = 255;
    size_t bs = kind == 1 ? 8 : 16;
    size_t o = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4)
        {
            if (o + bs > len)
                fail("the texture is cut short");
            int alpha[16];
            bool hasAlpha = false;
            if (kind == 3)
            {
                uint64_t abits = 0;
                for (int k = 7; k >= 0; --k)
                    abits = (abits << 8) | data[o + k];
                for (int i = 0; i < 16; ++i)
                    alpha[i] = (int)((abits >> (4 * i)) & 15) * 17;
                hasAlpha = true;
            }
            else if (kind == 5)
            {
                int a0 = data[o], a1 = data[o + 1];
                uint64_t abits = 0;
                for (int k = 7; k >= 2; --k)
                    abits = (abits << 8) | data[o + k];
                int tab[8] = {a0, a1, 0, 0, 0, 0, 0, 0};
                if (a0 > a1)
                    for (int i = 1; i < 7; ++i)
                        tab[1 + i] = ((7 - i) * a0 + i * a1) / 7;
                else
                {
                    for (int i = 1; i < 5; ++i)
                        tab[1 + i] = ((5 - i) * a0 + i * a1) / 5;
                    tab[6] = 0;
                    tab[7] = 255;
                }
                for (int i = 0; i < 16; ++i)
                    alpha[i] = tab[(abits >> (3 * i)) & 7];
                hasAlpha = true;
            }
            const uint8_t* cp = data + o + (bs - 8);
            int c0 = rd16(cp), c1 = rd16(cp + 2);
            uint32_t cbits = rd32(cp + 4);
            Rgba cols[4];
            dxtColors(c0, c1, kind != 1, cols);
            for (int i = 0; i < 16; ++i)
            {
                int x = bx + (i & 3), y = by + (i >> 2);
                if (x < w && y < h)
                {
                    Rgba c = cols[(cbits >> (2 * i)) & 3];
                    if (hasAlpha)
                        c.a = alpha[i];
                    uint8_t* d = &out.px[((size_t)y * w + x) * 4];
                    d[0] = (uint8_t)c.r;
                    d[1] = (uint8_t)c.g;
                    d[2] = (uint8_t)c.b;
                    d[3] = (uint8_t)c.a;
                }
            }
            o += bs;
        }
}

void readXboxTexture(const Bytes& b, std::string& name, Image& img)
{
    for (const Chunk& c : chunks(b, 0, b.size()))
    {
        if (c.type != 0x16)
            continue;
        for (const Chunk& t : chunks(b, c.body, c.body + c.size))
        {
            if (t.type != 0x15)
                continue;
            size_t so, ss;
            need(child(b, t.body, t.size, 0x01, so, ss), "no texture struct");
            need(so + 92 <= b.size(), "texture cut short");
            uint32_t plat = rd32(&b[so]);
            if (plat != 5)
                fail("not an Xbox texture (platform %u)", plat);
            size_t n = 0;
            while (n < 32 && b[so + 8 + n])
                ++n;
            name.assign(reinterpret_cast<const char*>(&b[so + 8]), n);
            int w = rd16(&b[so + 80]), h = rd16(&b[so + 82]);
            int comp = b[so + 87];
            int kind = comp == 0x0C ? 1 : (comp == 0x0E ? 3 : (comp == 0x0F ? 5 : 0));
            if (!kind)
                fail("texture %s: uncompressed Xbox texture (0x%X) not handled", name.c_str(), comp);
            decodeDxt(&b[so + 92], b.size() - (so + 92), w, h, kind, img);
            return;
        }
    }
    fail("no texture in the dictionary");
}

// =============================================================================================
// PS2 textures (third_party/librw/src/ps2/ps2raster.cpp: readNativeTexture, unswizzleRaster,
// convertCSM1_32, rasterToImage)
// =============================================================================================
namespace
{
// Where a pixel of a swizzled 8-bit raster lies within its block of four rows (librw's swizzle()).
uint32_t ps2Swizzle(uint32_t x, uint32_t y, uint32_t logw)
{
    auto X = [&](int n) { return (x >> n) & 1; };
    auto Y = [&](int n) { return (y >> n) & 1; };
    x ^= (Y(1) ^ Y(2)) << 2;
    uint32_t nx = (x & 7) | ((x >> 1) & ~7u);
    uint32_t ny = (y & 1) | ((y >> 1) & ~1u);
    uint32_t n = Y(1) | X(3) << 1;
    return n | nx << 2 | ny << (logw - 1 + 2);
}
}  // namespace

void readPs2Texture(const Bytes& b, std::string& name, Image& img)
{
    // Each level and the palette follow a 0x50-byte GS upload header (GIF tags, TRXPOS, TRXREG).
    constexpr size_t kGifHeader = 0x50;
    constexpr int kTexture = 0x4, kC8888 = 0x500, kPal8 = 0x2000, kPal4 = 0x4000, kKnown = 0x7 | 0xF00 | 0x1000 |
                                                                                          kPal8 | kPal4 | 0x8000;
    for (const Chunk& c : chunks(b, 0, b.size()))
    {
        if (c.type != 0x16)
            continue;
        for (const Chunk& t : chunks(b, c.body, c.body + c.size))
        {
            if (t.type != 0x15)
                continue;
            std::vector<Chunk> kids = chunks(b, t.body, t.body + t.size);
            // struct (platform, filtering), the name and mask strings, then the raster struct
            // Sizes are checked as size <= b.size() - body: a sum can wrap where size_t is 32-bit (3DS).
            need(kids.size() >= 4 && kids[0].type == 0x01 && kids[0].size >= 4 &&
                     kids[0].size <= b.size() - kids[0].body && kids[1].type == 0x02 && kids[3].type == 0x01 &&
                     kids[3].size <= b.size() - kids[3].body,
                 "no PS2 texture struct");
            uint32_t plat = rd32(&b[kids[0].body]);
            if (plat != 0x00325350)
                fail("not a PS2 texture (platform %08X)", plat);
            size_t n = 0;
            while (n < kids[1].size && kids[1].body + n < b.size() && b[kids[1].body + n])
                ++n;
            name.assign(reinterpret_cast<const char*>(&b[kids[1].body]), n);
            std::vector<Chunk> ras = chunks(b, kids[3].body, kids[3].body + kids[3].size);
            need(ras.size() >= 2 && ras[0].type == 0x01 && ras[0].size >= 0x40 &&
                     ras[0].size <= b.size() - ras[0].body && ras[1].type == 0x01 &&
                     ras[1].size <= b.size() - ras[1].body,
                 "no PS2 raster");
            const size_t po = ras[1].body, ps = ras[1].size;
            const uint8_t* e = &b[ras[0].body];
            int w = (int)rd32(e), h = (int)rd32(e + 4), depth = (int)rd32(e + 8);
            int fmt = rd16(e + 12), version = (int16_t)rd16(e + 14);
            uint32_t pixelSize = rd32(e + 0x30), paletteSize = rd32(e + 0x34);
            const char* why = nullptr;
            if ((fmt & ~kKnown) || (fmt & 0x7) != kTexture)
                why = "not a texture raster";
            else if (!(fmt & kPal8) || (fmt & kPal4) || depth != 8)
                why = (fmt & kPal4) ? "4-bit paletted" : "not 8-bit paletted";
            else if ((fmt & 0xF00) != kC8888)
                why = "palette not 32-bit";
            else if (version < 2)
                why = "an old-style raster (no upload headers)";
            else if (w < 16 || h < 4 || w > 1024 || h > 1024 || (w & (w - 1)) || (h & (h - 1)))
                why = "a size the reader does not handle";
            if (why)
                fail("texture %s: PS2 format 0x%X (%d-bit, version %d) not handled: %s", name.c_str(), fmt, depth,
                     version, why);
            size_t level0 = (size_t)w * h, pal = 256 * 4;
            if (pixelSize < kGifHeader + level0 || paletteSize < kGifHeader + pal ||
                (uint64_t)pixelSize + paletteSize > ps)
                fail("texture %s is cut short", name.c_str());
            // The level's upload (TRXREG) is 32-bit at half the width and height when it is swizzled.
            if (rd32(&b[po + 0x20]) != (uint32_t)w / 2 || rd32(&b[po + 0x24]) != (uint32_t)h / 2)
                fail("texture %s: PS2 pixels not in the swizzled layout", name.c_str());
            const uint8_t* px = &b[po + kGifHeader];
            const uint8_t* pl = &b[po + pixelSize + kGifHeader];
            // The 8-bit pixels are swizzled for the GS (uploaded as 32-bit at half the size); put them
            // back in rows four at a time, as unswizzleRaster does.
            int logw = 0;
            for (int i = 1; i < w; i *= 2)
                ++logw;
            uint32_t mask = (1u << (logw + 2)) - 1;
            std::vector<uint8_t> idx(level0);
            for (int y = 0; y < h; y += 4)
            {
                const uint8_t* blk = px + ((size_t)y << logw);
                for (int i = 0; i < 4; ++i)
                    for (int x = 0; x < w; ++x)
                        idx[((size_t)(y + i) << logw) + x] = blk[ps2Swizzle(x, y + i, logw) & mask];
            }
            // The palette's entries 8-15 and 16-23 of each 32 are swapped (CSM1), and its alpha runs
            // to 0x80 for opaque.
            uint8_t rgba[256][4];
            for (int i = 0; i < 256; ++i)
            {
                int j = (i & 0x18) == 0x10 || (i & 0x18) == 0x08 ? i ^ 0x18 : i;
                std::memcpy(rgba[i], pl + 4 * j, 4);
                rgba[i][3] = (uint8_t)std::min(255, rgba[i][3] * 255 / 128);
            }
            img.w = w;
            img.h = h;
            img.px.resize(level0 * 4);
            for (size_t i = 0; i < level0; ++i)
                std::memcpy(&img.px[4 * i], rgba[idx[i]], 4);
            return;
        }
    }
    fail("no texture in the dictionary");
}

Image downscale(const Image& in, int nw, int nh)
{
    int fx = in.w / nw, fy = in.h / nh;
    Image out;
    out.w = nw;
    out.h = nh;
    out.px.resize((size_t)nw * nh * 4);
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x)
        {
            int acc[4] = {0, 0, 0, 0};
            for (int yy = 0; yy < fy; ++yy)
            {
                size_t row = ((size_t)(y * fy + yy) * in.w + (size_t)x * fx) * 4;
                for (int xx = 0; xx < fx; ++xx)
                    for (int k = 0; k < 4; ++k)
                        acc[k] += in.px[row + 4 * (size_t)xx + k];
            }
            int n = fx * fy;
            for (int k = 0; k < 4; ++k)
                out.px[((size_t)y * nw + x) * 4 + k] = (uint8_t)(acc[k] / n);
        }
    return out;
}

// =============================================================================================
// GameCube native geometry (see third_party/librw/src/gcngeo.cpp, which this follows)
// =============================================================================================
namespace
{
constexpr uint32_t kGxPos = 9, kGxNrm = 10, kGxClr0 = 11, kGxTex0 = 13;
constexpr uint32_t kGxIndex8 = 2, kGxIndex16 = 3;

struct GxArray
{
    const uint8_t* data = nullptr;
    uint32_t count = 0, stride = 0;
    bool index16 = false, present = false;
};
}  // namespace

void Clump::parseNative(const Bytes& b, size_t geoO, size_t geoS, size_t so, size_t ss)
{
    int nv = rdi32(&b[so + 8]);
    need(nv > 0 && nv <= 0x10000, "bad vertex count");
    readMaterials(b, geoO, geoS, textures);
    (void)ss;

    size_t eo, es;
    need(child(b, geoO, geoS, 0x03, eo, es), "no geometry extension");

    // The meshes (BinMesh): which material each display list is for.
    size_t mo, ms;
    need(child(b, eo, es, 0x50E, mo, ms), "no mesh header");
    need(ms >= 12, "mesh header cut short");
    uint32_t numMeshes = rd32(&b[mo + 4]);
    need(numMeshes <= 0xFFFF && 12 + 8 * (size_t)numMeshes <= ms, "mesh header cut short");
    std::vector<int> meshMat(numMeshes);
    for (uint32_t m = 0; m < numMeshes; ++m)
        meshMat[m] = rdi32(&b[mo + 12 + 8 * (size_t)m + 4]);

    // The native chunk: platform (6), header size, data size (little-endian), then both raw.
    size_t no, ns, nso, nss;
    need(child(b, eo, es, 0x510, no, ns), "no native data");
    need(child(b, no, ns, 0x01, nso, nss), "no native data struct");
    need(nss >= 12 && rd32(&b[nso]) == 6, "native data is not GameCube's");
    size_t headerSize = rd32(&b[nso + 4]), dataSize = rd32(&b[nso + 8]);
    need(headerSize <= nss - 12 && dataSize <= nss - 12 - headerSize, "native data sizes overrun");
    const uint8_t* hdr = &b[nso + 12];
    const uint8_t* data = hdr + headerSize;
    need(headerSize >= 12, "native header too short");
    uint32_t numArrays = rdbe32(hdr + 8);
    need(numArrays <= 8 && headerSize == 12 + 8 * (size_t)numArrays + 8 * (size_t)numMeshes,
         "native header does not fit its arrays and meshes");

    static const uint32_t attribs[4] = {kGxPos, kGxNrm, kGxClr0, kGxTex0};
    static const uint32_t strides[4] = {12, 12, 4, 8};
    GxArray arr[4];
    uint32_t offs[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < numArrays; ++i)
    {
        const uint8_t* e = hdr + 12 + 8 * (size_t)i;
        uint32_t off = rdbe32(e), attr = e[4], stride = e[5], type = e[6];
        int a = 0;
        while (a < 4 && attribs[a] != attr)
            ++a;
        need(off <= dataSize, "vertex array outside the data");
        need(a < 4 && !arr[a].present && stride == strides[a] && e[7] == 0 &&
                 (type == kGxIndex8 || type == kGxIndex16),
             "unsupported vertex array");
        arr[a].present = true;
        arr[a].data = data + off;
        arr[a].stride = stride;
        arr[a].index16 = type == kGxIndex16;
        offs[a] = off;
    }
    need(arr[0].present, "no positions");
    const uint8_t* meshEntries = hdr + 12 + 8 * (size_t)numArrays;
    for (uint32_t m = 0; m < numMeshes; ++m)
    {
        uint32_t off = rdbe32(meshEntries + 8 * (size_t)m), size = rdbe32(meshEntries + 8 * (size_t)m + 4);
        need(off <= dataSize && size <= dataSize - off, "display list outside the data");
    }
    // An array runs to the next array or display list, or to the end.
    for (int a = 0; a < 4; ++a)
    {
        if (!arr[a].present)
            continue;
        uint32_t end = (uint32_t)dataSize;
        for (int c = 0; c < 4; ++c)
            if (arr[c].present && offs[c] > offs[a] && offs[c] < end)
                end = offs[c];
        for (uint32_t m = 0; m < numMeshes; ++m)
        {
            uint32_t off = rdbe32(meshEntries + 8 * (size_t)m);
            if (off > offs[a] && off < end)
                end = off;
        }
        arr[a].count = std::min<uint32_t>((end - offs[a]) / arr[a].stride, 0x10000);
    }

    // The skin: platform (6), bones / used bones / weights per vertex packed in a word, then raw.
    size_t ko, ks, kso, kss;
    need(child(b, eo, es, 0x116, ko, ks), "no skin");
    need(child(b, ko, ks, 0x01, kso, kss), "no skin struct");
    need(kss >= 20 && rd32(&b[kso]) == 6, "skin is not GameCube's");
    uint32_t packed = rd32(&b[kso + 4]);
    int nb = (int)(packed & 0xFF), nu = (int)((packed >> 8) & 0xFF), nw = (int)((packed >> 16) & 0xFF);
    need(nw <= 4 && nu <= nb, "bad skin counts");
    size_t n = nw >= 2 ? (size_t)nw * (size_t)nv : 0;
    size_t oBones = 8, oW = oBones + (size_t)nu, oMats = oW + 2 * n;
    need(oMats + 64 * (size_t)nb <= kss, "skin cut short");
    const uint8_t* sk = &b[kso];
    std::vector<uint8_t> usedBones(sk + oBones, sk + oBones + nu);
    for (auto& u : usedBones)
        if (u >= nb)
            u = 0;
    invBind.resize(nb);
    for (int i = 0; i < nb; ++i)
    {
        M16 m;
        for (int k = 0; k < 16; ++k)
            m[k] = rdbef32(sk + oMats + 64 * (size_t)i + 4 * (size_t)k);
        m[3] = m[7] = m[11] = 0.0;
        m[15] = 1.0;
        invBind[i] = m;
    }
    numBones = nb;
    bool hasMatrix = nw < 2;

    // Collect the vertices the display lists send: one per distinct (position, normal,
    // texcoord, matrix) -- the prelight colour is not used here -- and the runs.
    struct Key
    {
        uint32_t pos, nrm, tex, mtx;
        bool operator<(const Key& o) const
        {
            if (pos != o.pos)
                return pos < o.pos;
            if (nrm != o.nrm)
                return nrm < o.nrm;
            if (tex != o.tex)
                return tex < o.tex;
            return mtx < o.mtx;
        }
    };
    std::map<Key, int> ids;
    std::vector<Key> seq;  // every vertex the lists send, in order
    struct Run
    {
        size_t first, count;
        bool strip;
        int mat;
    };
    std::vector<Run> runs;
    uint32_t vertSize = hasMatrix ? 1 : 0;
    for (int a = 0; a < 4; ++a)
        if (arr[a].present)
            vertSize += arr[a].index16 ? 2 : 1;
    for (uint32_t m = 0; m < numMeshes; ++m)
    {
        const uint8_t* p = data + rdbe32(meshEntries + 8 * (size_t)m);
        const uint8_t* end = p + rdbe32(meshEntries + 8 * (size_t)m + 4);
        while (p < end)
        {
            uint32_t op = *p;
            if (op == 0)
            {
                ++p;
                continue;
            }
            need((op & 0xF8) == 0x98 || (op & 0xF8) == 0x90, "unknown display list command");
            need(end - p >= 3, "display list ends inside a primitive");
            uint32_t count = rdbe16(p + 1);
            p += 3;
            need((size_t)(end - p) >= (size_t)count * vertSize, "display list ends inside a primitive");
            need((op & 0xF8) != 0x90 || count % 3 == 0, "triangle list is not a multiple of three");
            runs.push_back({seq.size(), count, (op & 0xF8) == 0x98, meshMat[m]});
            for (uint32_t i = 0; i < count; ++i)
            {
                Key k{0, 0, 0, 0};
                if (hasMatrix)
                {
                    k.mtx = *p++;
                    need(k.mtx % 3 == 0, "matrix index is not a multiple of three");
                }
                for (int a = 0; a < 4; ++a)
                {
                    if (!arr[a].present)
                        continue;
                    uint32_t idx;
                    if (arr[a].index16)
                    {
                        idx = rdbe16(p);
                        p += 2;
                    }
                    else
                        idx = *p++;
                    need(idx < arr[a].count, "vertex index past the end of its array");
                    if (a == 0)
                        k.pos = idx;
                    else if (a == 1)
                        k.nrm = idx;
                    else if (a == 3)
                        k.tex = idx;
                }
                seq.push_back(k);
                ids.emplace(k, 0);
            }
        }
    }
    need(!ids.empty(), "no vertices");
    int next = 0;
    std::vector<Key> keys;
    keys.reserve(ids.size());
    for (auto& kv : ids)
    {
        kv.second = next++;
        keys.push_back(kv.first);
    }

    pos.resize(keys.size());
    nrm.assign(keys.size(), V3{0.0, 1.0, 0.0});
    uv.assign(keys.size(), V2{0.0, 0.0});
    boneIdx.assign(keys.size(), std::array<uint8_t, 4>{0, 0, 0, 0});
    boneW.assign(keys.size(), V4{0.0, 0.0, 0.0, 0.0});
    for (size_t v = 0; v < keys.size(); ++v)
    {
        const Key& k = keys[v];
        const uint8_t* q = arr[0].data + (size_t)k.pos * 12;
        pos[v] = {rdbef32(q), rdbef32(q + 4), rdbef32(q + 8)};
        if (arr[1].present)
        {
            q = arr[1].data + (size_t)k.nrm * 12;
            nrm[v] = {rdbef32(q), rdbef32(q + 4), rdbef32(q + 8)};
        }
        if (arr[3].present)
        {
            q = arr[3].data + (size_t)k.tex * 8;
            uv[v] = {rdbef32(q), rdbef32(q + 4)};
        }
        if (hasMatrix)
        {
            uint32_t used = k.mtx / 3;
            if (used < (uint32_t)nu)
                boneIdx[v][0] = usedBones[used];
            boneW[v][0] = 1.0;
        }
        else if (k.pos < (uint32_t)nv)
        {
            const uint8_t* ix = sk + oW + (size_t)k.pos * (size_t)nw;
            const uint8_t* wt = sk + oW + n + (size_t)k.pos * (size_t)nw;
            for (int j = 0; j < nw; ++j)
            {
                boneIdx[v][j] = ix[j] >= nb ? 0 : ix[j];
                boneW[v][j] = wt[j] / 128.0;
            }
        }
    }
    // Weights are stored in 128ths: say how far from a sum of one they are.
    if (!hasMatrix)
    {
        double lo = 1e9, hi = -1e9;
        for (size_t v = 0; v < keys.size(); ++v)
        {
            double sum = boneW[v][0] + boneW[v][1] + boneW[v][2] + boneW[v][3];
            lo = std::min(lo, sum);
            hi = std::max(hi, sum);
        }
        gcWeightSumMin = lo;
        gcWeightSumMax = hi;
        gcWeightedVerts = (int)keys.size();
    }

    // Triangles: a strip's j-th triangle is (j, j+1+j%2, j+2-j%2), as RenderWare's
    // generateTriangles does. The strips the GameCube instancer wrote begin on a doubled vertex
    // where the original strip's winding needed it, so the degenerate ones are dropped.
    gcMeshes = (int)numMeshes;
    for (const Run& r : runs)
    {
        std::vector<int> l(r.count);
        for (size_t i = 0; i < r.count; ++i)
            l[i] = ids[seq[r.first + i]];
        if (r.strip)
        {
            for (size_t j = 0; j + 2 < r.count; ++j)
            {
                int a = l[j], c1 = l[j + 1 + (j & 1)], c2 = l[j + 2 - (j & 1)];
                ++gcDisplayTriangles;
                if (a == c1 || c1 == c2 || a == c2)
                {
                    ++gcDroppedDegenerate;
                    continue;
                }
                tris.push_back({a, c1, c2, r.mat});
            }
        }
        else
            for (size_t j = 0; j + 2 < r.count; j += 3)
            {
                ++gcDisplayTriangles;
                if (l[j] == l[j + 1] || l[j + 1] == l[j + 2] || l[j] == l[j + 2])
                {
                    ++gcDroppedDegenerate;
                    continue;
                }
                tris.push_back({l[j], l[j + 1], l[j + 2], r.mat});
            }
    }
}

// =============================================================================================
// GameCube textures and the banner picture
// =============================================================================================
namespace
{
void gcRgb565(uint32_t v, uint8_t* o)
{
    uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, bl = v & 0x1F;
    o[0] = (uint8_t)(r << 3 | r >> 2);
    o[1] = (uint8_t)(g << 2 | g >> 4);
    o[2] = (uint8_t)(bl << 3 | bl >> 2);
    o[3] = 255;
}
// Top bit set: opaque RGB555. Clear: three bits of alpha, then RGB444.
void gcRgb5a3(uint32_t v, uint8_t* o)
{
    if (v & 0x8000)
    {
        uint32_t r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, bl = v & 0x1F;
        o[0] = (uint8_t)(r << 3 | r >> 2);
        o[1] = (uint8_t)(g << 3 | g >> 2);
        o[2] = (uint8_t)(bl << 3 | bl >> 2);
        o[3] = 255;
    }
    else
    {
        uint32_t a = (v >> 12) & 7;
        o[0] = (uint8_t)(((v >> 8) & 0xF) * 17);
        o[1] = (uint8_t)(((v >> 4) & 0xF) * 17);
        o[2] = (uint8_t)((v & 0xF) * 17);
        o[3] = (uint8_t)(a << 5 | a << 2 | a >> 1);
    }
}
void gcIa8(uint32_t v, uint8_t* o)
{
    o[0] = o[1] = o[2] = (uint8_t)(v & 0xFF);
    o[3] = (uint8_t)(v >> 8);
}
void gcPalette(uint32_t v, int pf, uint8_t* o)
{
    if (pf == 0)
        gcIa8(v, o);
    else if (pf == 1)
        gcRgb565(v, o);
    else
        gcRgb5a3(v, o);
}

enum
{
    kI4 = 0,
    kI8 = 1,
    kIA4 = 2,
    kIA8 = 3,
    kRGB565 = 4,
    kRGB5A3 = 5,
    kRGBA8 = 6,
    kC4 = 8,
    kC8 = 9,
    kCMPR = 14
};
const char* gcFormatName(int f)
{
    switch (f)
    {
        case kI4: return "I4";
        case kI8: return "I8";
        case kIA4: return "IA4";
        case kIA8: return "IA8";
        case kRGB565: return "RGB565";
        case kRGB5A3: return "RGB5A3";
        case kRGBA8: return "RGBA8";
        case kC4: return "C4";
        case kC8: return "C8";
        case kCMPR: return "CMPR";
    }
    return "?";
}
bool gcTile(int f, int& tw, int& th, int& tb)
{
    switch (f)
    {
        case kI4:
        case kC4:
        case kCMPR:
            tw = 8, th = 8, tb = 32;
            return true;
        case kI8:
        case kIA4:
        case kC8:
            tw = 8, th = 4, tb = 32;
            return true;
        case kIA8:
        case kRGB565:
        case kRGB5A3:
            tw = 4, th = 4, tb = 32;
            return true;
        case kRGBA8:
            tw = 4, th = 4, tb = 64;
            return true;
    }
    return false;
}

void gcDecodeTile(int f, const uint8_t* src, const uint8_t* pal, int pf, uint8_t* o)
{
    switch (f)
    {
        case kI4:
            for (int i = 0; i < 64; ++i)
            {
                uint32_t n = (src[i / 2] >> ((i & 1) ? 0 : 4)) & 0xF;
                o[i * 4] = o[i * 4 + 1] = o[i * 4 + 2] = o[i * 4 + 3] = (uint8_t)(n * 17);
            }
            break;
        case kI8:
            for (int i = 0; i < 32; ++i)
                o[i * 4] = o[i * 4 + 1] = o[i * 4 + 2] = o[i * 4 + 3] = src[i];
            break;
        case kIA4:
            for (int i = 0; i < 32; ++i)
            {
                o[i * 4] = o[i * 4 + 1] = o[i * 4 + 2] = (uint8_t)((src[i] & 0xF) * 17);
                o[i * 4 + 3] = (uint8_t)((src[i] >> 4) * 17);
            }
            break;
        case kIA8:
            for (int i = 0; i < 16; ++i)
                gcIa8(rdbe16(src + i * 2), o + i * 4);
            break;
        case kRGB565:
            for (int i = 0; i < 16; ++i)
                gcRgb565(rdbe16(src + i * 2), o + i * 4);
            break;
        case kRGB5A3:
            for (int i = 0; i < 16; ++i)
                gcRgb5a3(rdbe16(src + i * 2), o + i * 4);
            break;
        case kRGBA8:
            for (int i = 0; i < 16; ++i)
            {
                o[i * 4 + 3] = src[i * 2];
                o[i * 4 + 0] = src[i * 2 + 1];
                o[i * 4 + 1] = src[32 + i * 2];
                o[i * 4 + 2] = src[32 + i * 2 + 1];
            }
            break;
        case kC4:
            for (int i = 0; i < 64; ++i)
            {
                uint32_t n = (src[i / 2] >> ((i & 1) ? 0 : 4)) & 0xF;
                gcPalette(rdbe16(pal + n * 2), pf, o + i * 4);
            }
            break;
        case kC8:
            for (int i = 0; i < 32; ++i)
                gcPalette(rdbe16(pal + src[i] * 2), pf, o + i * 4);
            break;
        case kCMPR:
            // Four DXT1 blocks, left to right, top to bottom; big-endian endpoints; the
            // in-between colours are 5/8 and 3/8 blends, and the hole of the three-colour mode
            // is the in-between colour with alpha 0.
            for (int sb = 0; sb < 4; ++sb)
            {
                const uint8_t* blk = src + sb * 8;
                uint32_t c0 = rdbe16(blk), c1 = rdbe16(blk + 2);
                uint8_t c[4][4];
                gcRgb565(c0, c[0]);
                gcRgb565(c1, c[1]);
                for (int k = 0; k < 3; ++k)
                {
                    if (c0 > c1)
                    {
                        c[2][k] = (uint8_t)((c[0][k] * 5 + c[1][k] * 3) >> 3);
                        c[3][k] = (uint8_t)((c[1][k] * 5 + c[0][k] * 3) >> 3);
                    }
                    else
                    {
                        c[2][k] = (uint8_t)((c[0][k] + c[1][k]) / 2);
                        c[3][k] = c[2][k];
                    }
                }
                c[2][3] = 255;
                c[3][3] = c0 > c1 ? 255 : 0;
                int bx = (sb & 1) * 4, by = (sb >> 1) * 4;
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x)
                    {
                        uint32_t ix = (blk[4 + y] >> (6 - 2 * x)) & 3;
                        std::memcpy(o + ((by + y) * 8 + bx + x) * 4, c[ix], 4);
                    }
            }
            break;
    }
}
}  // namespace

void readGcTexture(const Bytes& b, std::string& name, Image& img, std::string& format)
{
    for (const Chunk& c : chunks(b, 0, b.size()))
    {
        if (c.type != 0x16)
            continue;
        for (const Chunk& t : chunks(b, c.body, c.body + c.size))
        {
            if (t.type != 0x15)
                continue;
            size_t so, ss;
            need(child(b, t.body, t.size, 0x01, so, ss), "no texture struct");
            need(ss >= 0x6C && ss <= b.size() - so && rdbe32(&b[so]) == 6, "not a GameCube texture");
            const uint8_t* s = &b[so];
            size_t n = 0;
            while (n < 32 && s[0x18 + n])
                ++n;
            name.assign(reinterpret_cast<const char*>(s + 0x18), n);
            int w = rdbe16(s + 0x5C), h = rdbe16(s + 0x5E);
            int fmt = s[0x62], pf = s[0x63];
            int tw, th, tb;
            if (!gcTile(fmt, tw, th, tb))
                fail("texture %s: GX format %d not handled", name.c_str(), fmt);
            if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
                fail("texture %s: bad size", name.c_str());
            size_t off = 0x68;
            const uint8_t* pal = s + off;
            if (fmt == kC4 || fmt == kC8)
                off += (fmt == kC4 ? 16 : 256) * 2;
            off += 4;
            size_t need0 = (size_t)((w + tw - 1) / tw) * (size_t)((h + th - 1) / th) * (size_t)tb;
            if (off + need0 > ss)
                fail("texture %s is cut short", name.c_str());
            format = gcFormatName(fmt);
            if (fmt == kC4 || fmt == kC8)
                format += pf == 0 ? " (IA8 palette)" : (pf == 1 ? " (RGB565 palette)" : " (RGB5A3 palette)");
            img.w = w;
            img.h = h;
            img.px.assign((size_t)w * h * 4, 0);
            const uint8_t* pix = s + off;
            uint8_t tile[8 * 8 * 4];
            for (int ty = 0; ty < (h + th - 1) / th; ++ty)
                for (int tx = 0; tx < (w + tw - 1) / tw; ++tx)
                {
                    gcDecodeTile(fmt, pix, pal, pf, tile);
                    pix += tb;
                    for (int y = 0; y < th && ty * th + y < h; ++y)
                        for (int x = 0; x < tw && tx * tw + x < w; ++x)
                            std::memcpy(&img.px[((size_t)(ty * th + y) * w + (size_t)(tx * tw + x)) * 4],
                                        tile + (y * tw + x) * 4, 4);
                }
            return;
        }
    }
    fail("no texture in the dictionary");
}

void readGcBanner(const Bytes& b, Image& img, std::string& title)
{
    if (b.size() < 0x20 + 0x1800 + 0x140 ||
        (std::memcmp(b.data(), "BNR1", 4) != 0 && std::memcmp(b.data(), "BNR2", 4) != 0))
        fail("opening.bnr is not a GameCube banner (BNR1 or BNR2)");
    img.w = 96;
    img.h = 32;
    img.px.assign(96 * 32 * 4, 0);
    const uint8_t* p = &b[0x20];
    for (int ty = 0; ty < 8; ++ty)
        for (int tx = 0; tx < 24; ++tx)
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                {
                    gcRgb5a3(rdbe16(p), &img.px[((size_t)(ty * 4 + y) * 96 + (size_t)(tx * 4 + x)) * 4]);
                    p += 2;
                }
    // The first language block: game name (32), maker (32), full title (64), ...
    const uint8_t* t = &b[0x1820];
    size_t n = 0;
    while (n < 32 && t[n])
        ++n;
    title.assign(reinterpret_cast<const char*>(t), n);
}

void readGcTpl(const Bytes& b, Image& img, int& frames)
{
    // TPL: 0x0020AF30, image count, table offset; the table's first entry points at the image
    // header (height, width, GX format, data offset). Only the first image is read.
    if (b.size() < 0x40 || rdbe32(b.data()) != 0x0020AF30)
        fail("not a GameCube TPL picture");
    frames = (int)rdbe32(&b[4]);
    uint32_t tab = rdbe32(&b[8]);
    if (frames < 1 || tab + 8 > b.size())
        fail("the TPL has no picture");
    uint32_t hdr = rdbe32(&b[tab]);
    if (hdr + 0x28 > b.size())
        fail("the TPL is cut short");
    int h = rdbe16(&b[hdr]), w = rdbe16(&b[hdr + 2]);
    uint32_t fmt = rdbe32(&b[hdr + 4]), off = rdbe32(&b[hdr + 8]);
    if (w <= 0 || h <= 0 || w > 512 || h > 512)
        fail("the TPL picture has a bad size");
    int tw = 4, th = 4, tb = 32;
    if (fmt == 4 || fmt == 5)
        tw = 4, th = 4, tb = 32;
    else if (fmt == 6)
        tw = 4, th = 4, tb = 64;
    else
        fail("the TPL picture is in GX format %u, which is not handled (RGB565, RGB5A3, RGBA32 are)", fmt);
    size_t need = (size_t)((w + 3) / 4) * ((h + 3) / 4) * tb;
    if ((size_t)off + need > b.size())
        fail("the TPL picture is cut short");
    img.w = w;
    img.h = h;
    img.px.assign((size_t)w * h * 4, 0);
    const uint8_t* p = &b[off];
    for (int ty = 0; ty < (h + 3) / 4; ++ty)
        for (int tx = 0; tx < (w + 3) / 4; ++tx)
        {
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x)
                {
                    uint8_t o[4];
                    if (fmt == 6)
                    {
                        // AR block (16 pairs), then GB block (16 pairs)
                        const uint8_t* ar = p + (y * 4 + x) * 2;
                        const uint8_t* gb = p + 32 + (y * 4 + x) * 2;
                        o[3] = ar[0], o[0] = ar[1], o[1] = gb[0], o[2] = gb[1];
                    }
                    else if (fmt == 5)
                        gcRgb5a3(rdbe16(p + (y * 4 + x) * 2), o);
                    else
                    {
                        uint32_t v = rdbe16(p + (y * 4 + x) * 2);
                        uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, bl = v & 0x1F;
                        o[0] = (uint8_t)(r << 3 | r >> 2);
                        o[1] = (uint8_t)(g << 2 | g >> 4);
                        o[2] = (uint8_t)(bl << 3 | bl >> 2);
                        o[3] = 255;
                    }
                    int X = tx * 4 + x, Y = ty * 4 + y;
                    if (X < w && Y < h)
                        std::memcpy(&img.px[((size_t)Y * w + X) * 4], o, 4);
                }
            p += tb;
        }
}
}  // namespace bm
