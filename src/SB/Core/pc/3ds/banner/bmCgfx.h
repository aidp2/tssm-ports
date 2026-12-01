// The CGFX writer: the subset tools/3ds/pycgfx_aligned.py (pycgfx at 6c2e0cd) writes for the banner
// car. One model on a rigid skeleton (every mesh rides one bone), skeletal animation, materials
// with one RGBA4 texture, a phong lookup table, textures and lookup tables on 128-byte
// boundaries, at most 0x80000 bytes.
//
// The input mirrors the glTF the script hands pycgfx (nodes, meshes, materials, animation
// samples), so each pycgfx step has its counterpart here.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "bmModel.h"
#include "bmRw.h"
#include "bmUtil.h"

namespace bm
{
constexpr size_t kCgfxLimit = 0x80000;
constexpr uint32_t kCgfxDataAlign = 128;

struct GNode
{
    std::string name;
    bool hasT = false, hasR = false, hasS = false;
    double t[3] = {0, 0, 0}, r[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
    std::vector<int> children;
    int mesh = -1;  // index into GltfLike::meshes
};

struct GMesh
{
    std::string name;
    int part = 0;  // index into the parts
};

// One animated channel (a node's rotation quaternion or translation), sampled at `times`.
struct GChannel
{
    int node;
    bool rotation;
    std::vector<std::array<float, 4>> values;  // 4 for a rotation, 3 (and 0) for a translation
};

struct GTexture
{
    std::string name;  // also the material's name
    int w = 0, h = 0;
    Bytes pixels;  // RGBA4, 8x8 tiles in the 3DS's order, top row first after the flip
};

struct GltfLike
{
    std::vector<GNode> nodes;  // 0 is the placement root
    std::vector<GMesh> meshes;
    std::vector<GTexture> textures;
    std::vector<float> times;
    std::vector<GChannel> channels;
    double duration = 0;
    int animatedChannels = 0;
};

// The glTF the script's build_gltf() makes (rigid parts on the bones).
void buildGltfLike(const Clump& clump, const SKB& anim, const std::vector<Image>& texImages, const Place& place,
                   const std::vector<Part>& parts, GltfLike& g, Report& rep);
// RGBA4 pixels in the 3DS's tile order, the picture flipped top to bottom as pycgfx does.
Bytes swizzleRgba4(const Image& im);

// pycgfx's convert_gltf() and the aligned write().
Bytes writeCgfx(const GltfLike& g, const std::vector<Part>& parts, Report& rep);

// Where each texture's pixels and each lookup table's commands start in a CGFX (the script's
// cgfx_data_positions()): {kind, name, file position, length}.
struct DataPos
{
    std::string kind, name;
    size_t pos, len;
};
std::vector<DataPos> cgfxDataPositions(const Bytes& b);
}  // namespace bm
