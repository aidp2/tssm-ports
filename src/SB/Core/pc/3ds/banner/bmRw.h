// The car's RenderWare clump (frames' HAnim, geometry, skin) and the Xbox, PS2 and GameCube textures, read from
// the bytes of an asset. Port of the Clump, decode_dxt and read_xbox_texture of
// tools/3ds/banner_from_game_files.py.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "bmUtil.h"

namespace bm
{
using V3 = std::array<double, 3>;
using V2 = std::array<double, 2>;
using V4 = std::array<double, 4>;
using M16 = std::array<double, 16>;

struct HNode
{
    int id, index, flags;
};

struct Tri
{
    int a, b, c, m;  // corners (v0, v1, v2) and the material
};

struct Clump
{
    std::vector<HNode> hanim;
    std::vector<V2> uv;
    std::vector<Tri> tris;
    std::vector<V3> pos, nrm;
    std::vector<std::string> textures;  // one per material
    std::vector<std::array<uint8_t, 4>> boneIdx;
    std::vector<V4> boneW;
    std::vector<M16> invBind;
    int numBones = 0;
    // Xbox files: ordinary geometry. GameCube files: native geometry (GX display lists and
    // vertex arrays, big-endian inside little-endian RenderWare chunks), unpacked the way the
    // port's librw does (gcngeo.cpp). `release` is set to the one the geometry is from.
    void parse(const Bytes& b, Release* release = nullptr);
    // What the GameCube reader found, for the report.
    int gcMeshes = 0, gcDisplayTriangles = 0, gcDroppedDegenerate = 0, gcWeightedVerts = 0;
    double gcWeightSumMin = 1.0, gcWeightSumMax = 1.0;

private:
    void parseNative(const Bytes& b, size_t geoO, size_t geoS, size_t so, size_t ss);
};

// An RGBA picture, 8 bits a channel, rows top to bottom.
struct Image
{
    int w = 0, h = 0;
    std::vector<uint8_t> px;  // w*h*4
};

// The first texture of an Xbox RenderWare texture dictionary (DXT1/3/5).
void readXboxTexture(const Bytes& b, std::string& name, Image& img);
// The first texture of a PS2 one (8-bit, swizzled, with a 32-bit palette; level 0 only). Other PS2
// formats are refused by name.
void readPs2Texture(const Bytes& b, std::string& name, Image& img);
// The first texture of a GameCube one (GX CMPR, RGB5A3, I8, C8, ... decoded as the console's
// texture unit does). `format` gets the GX format's name for the report.
void readGcTexture(const Bytes& b, std::string& name, Image& img, std::string& format);
// A GameCube banner picture (opening.bnr, "BNR1"/"BNR2"): 96x32 RGB5A3, and the game's name.
void readGcBanner(const Bytes& b, Image& img, std::string& title);
// The first picture of a GameCube TPL (SBGCIcon.tpl: the memory-card save icon, 32x32 RGB5A3);
// `frames` gets the number of pictures in the file.
void readGcTpl(const Bytes& b, Image& img, int& frames);
// The same picture averaged down by whole factors to nw x nh.
Image downscale(const Image& in, int nw, int nh);
// DXT decode (kind 1, 3 or 5) of w*h pixels from `data`.
void decodeDxt(const uint8_t* data, size_t len, int w, int h, int kind, Image& out);
}  // namespace bm
