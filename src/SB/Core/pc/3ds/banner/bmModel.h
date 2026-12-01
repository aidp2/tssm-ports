// The banner's model steps: pose the skin, split it into rigid parts with the seam-aware bone
// choice and skirts, place and fit it between the HOME Menu's bars, give the single sheets back
// faces, and the 60 Hz loop. A port of the model half of tools/3ds/banner_from_game_files.py
// (rel 0.9.7), step for step; numbers are doubles as in Python, and sum() is the compensated
// one Python 3.12 and later uses, so the results agree to the last bit where the libm does.
#pragma once

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "bmRw.h"
#include "bmUtil.h"

namespace bm
{
// ---- Heavy Iron's skeletal animation (SKB1) ----------------------------------------------
struct Qt
{
    V4 q;  // x y z w
    V3 t;
};
using Pose = std::vector<Qt>;

struct SKB
{
    struct Key
    {
        int time;
        int q[4];
        int tr[3];
    };
    int bones = 0, tcount = 0, kcount = 0;
    double scale[3] = {1, 1, 1};
    std::vector<Key> keys;
    std::vector<double> times;
    std::vector<int> offsets;
    void parse(const Bytes& b);
    double duration() const { return times.back(); }
    Pose eval(double time) const;
};

// ---- matrices (row-vector 4x4, as RenderWare keeps them) ---------------------------------
V4 qnorm(const V4& q);
M16 mFromQt(const V4& q, const V3& t);
M16 mMul(const M16& a, const M16& b);
V3 mPoint(const M16& m, const V3& v);
V3 mDir(const M16& m, const V3& v);
M16 mInv(const M16& m);
std::vector<int> hanimParents(const std::vector<HNode>& nodes);
std::vector<M16> poseWorld(const std::vector<HNode>& nodes, const Pose& local, bool unit);

// ---- the scene ---------------------------------------------------------------------------
struct Cam
{
    double pos[3] = {0.0, 1.0, 44.786};
    double yfov = 0.523599;
    double aspect = 5.0 / 3.0;
    double znear = 26.5;
};
extern const Cam kCam;
extern const double kVisibleRows[2];
constexpr double kBannerScale = 4.1695;
extern const double kBannerOffset[3];
constexpr double kFitTop = 0.15, kFitBottom = 0.05, kFitSide = 0.05;
constexpr double kCarYawDeg = -50.0, kCarPitchDeg = 24.0;

struct Rot3
{
    double m[3][3];
};
// Rx(pitch) * Ry(yaw) as rows, and its quaternion (xyzw).
void viewRot(double yaw, double pitch, Rot3& m, V4& q);
V3 applyRot(const Rot3& m, const V3& p);

struct Place
{
    double scale;
    Rot3 rot;
    V3 offset;
};
V2 screenXY(const V3& p, const Place& place);

// ---- the rigid parts ---------------------------------------------------------------------
struct Part
{
    int bone = 0, material = 0;
    std::vector<V3> pos, nrm;
    std::vector<V2> uv;
    std::vector<uint32_t> idx;
    std::vector<int> src;  // the skin triangle each triangle is (or is a piece of)
};

// A skirt copy: skin triangle u on bone `bone`; piece (barycentric corners) or the whole.
struct Skirt
{
    int tri, bone;
    bool whole;
    double piece[3][3];
};

class LoopMotion
{
public:
    LoopMotion(const Clump& c, const SKB& anim);
    const Clump& clump;
    int frames;
    std::vector<V3> pts0, nrm0;
    std::vector<M16> gl0;
    std::vector<std::vector<V3>> skin;  // [frame][vertex]: the game's skin
    std::vector<std::vector<M16>> move; // [frame][bone]: frame 0 to now
    std::vector<int> wid;               // welded corner ids
    std::map<std::pair<int, int>, std::vector<int>> edges;
    const std::vector<V3>& traj(int v, int b);
    double drift(int v, int b);
    double opening(int v, int a, int b);
    size_t trajBytes() const;

private:
    std::map<std::pair<int, int>, std::vector<V3>> traj_;
};

std::vector<V3> skinPoints(const Clump& c, const std::vector<M16>& world);
void skinMesh(const Clump& c, const std::vector<M16>& world, std::vector<V3>& pts, std::vector<V3>& nrms);

std::vector<int> rigidChoice(const Clump& c, const SKB& anim, int samples = 32);
std::vector<int> seamChoice(LoopMotion& m, std::vector<int> start, int& rounds, double weight = 0.5,
                            int maxRounds = 8);
std::vector<Skirt> seamSkirts(LoopMotion& m, const std::vector<int>& bone, const Place& place);
void seamReport(LoopMotion& m, const std::vector<int>& bone, const Place& place,
                const std::vector<Skirt>& copies, int rounds, Report& rep);
// With `place` null: the parts without skirts.
std::vector<Part> rigidParts(const Clump& c, const SKB& anim, LoopMotion& motion,
                             const std::vector<int>& choice, const Place* place, Report* rep, int rounds);

// The shipped model's points at each 60 Hz frame, turned by the banner's yaw and tip.
std::vector<std::vector<V3>> loopPoints(const Clump& c, const SKB& anim, const std::vector<Part>& parts);
struct Box
{
    double x0, x1, y0, y1;
};
Box screenBox(const std::vector<V3>& pts, double scale, const V3& offset);
void fitPlacement(const std::vector<std::vector<V3>>& loop, double top, double bottom, double side,
                  double& scale, V3& offset);
bool fitCheck(const std::vector<std::vector<V3>>& loop, double scale, const V3& offset, Report& rep,
              double top);

// Back faces for the single sheets.
std::set<int> sheetTriangles(const Clump& c, Report& rep);
std::vector<Part> twoSided(const std::vector<Part>& parts, const std::set<int>& sheet, int& added);

// The pose of the shipped model (rigid parts on their bones) at `time`, for a preview.
void posedParts(const Clump& c, const SKB& anim, double time, const std::vector<Part>& parts,
                std::vector<V3>& pts, std::vector<V3>& nrms, std::vector<V2>& uvs,
                std::vector<Tri>& tris);
}  // namespace bm
