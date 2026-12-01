#include "bmModel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>

namespace bm
{
const Cam kCam = {};
const double kVisibleRows[2] = {40.0, 212.0};
static const double kPi = 3.141592653589793;
const double kBannerOffset[3] = {-1.4404, -5.0729, -0.0511};

// ---- SKB ---------------------------------------------------------------------------------
void SKB::parse(const Bytes& b)
{
    if (b.size() < 28)
        fail("the animation is cut short");
    // "SKB1" in the Xbox's little-endian files, "1BKS" in the GameCube's big-endian ones.
    Endian e;
    if (std::memcmp(b.data(), "SKB1", 4) == 0)
        e.big = false;
    else if (std::memcmp(b.data(), "1BKS", 4) == 0)
        e.big = true;
    else
        fail("the animation is not an SKB1 file");
    bones = e.u16(&b[8]);
    tcount = e.u16(&b[10]);
    kcount = (int)e.u32(&b[12]);
    for (int i = 0; i < 3; ++i)
        scale[i] = e.f32(&b[16 + 4 * i]);
    size_t p = 28;
    size_t rows = (size_t)std::max(1, tcount - 1);
    if (p + 16 * (size_t)kcount + 4 * (size_t)tcount + 2 * rows * (size_t)bones > b.size())
        fail("the animation is cut short");
    keys.resize(kcount);
    for (int i = 0; i < kcount; ++i)
    {
        const uint8_t* q = &b[p + 16 * (size_t)i];
        Key k;
        k.time = e.u16(q);
        for (int j = 0; j < 4; ++j)
            k.q[j] = (int16_t)e.u16(q + 2 + 2 * j);
        for (int j = 0; j < 3; ++j)
            k.tr[j] = (int16_t)e.u16(q + 10 + 2 * j);
        keys[i] = k;
    }
    p += 16 * (size_t)kcount;
    times.resize(tcount);
    for (int i = 0; i < tcount; ++i)
        times[i] = e.f32(&b[p + 4 * (size_t)i]);
    p += 4 * (size_t)tcount;
    offsets.resize(rows * bones);
    for (size_t i = 0; i < rows * bones; ++i)
        offsets[i] = e.u16(&b[p + 2 * i]);
}

V4 qnorm(const V4& q)
{
    PSum s;
    for (double v : q)
        s.add(v * v);
    double n = std::sqrt(s.result());
    if (n == 0.0)
        n = 1.0;
    return {q[0] / n, q[1] / n, q[2] / n, q[3] / n};
}

static V4 slerp(const V4& a, V4 b, double t)
{
    PSum ds;
    for (int i = 0; i < 4; ++i)
        ds.add(a[i] * b[i]);
    double d = ds.result();
    if (d < 0)
    {
        for (double& v : b)
            v = -v;
        d = -d;
    }
    if (d > 0.9995)
    {
        V4 r;
        for (int i = 0; i < 4; ++i)
            r[i] = a[i] + (b[i] - a[i]) * t;
        return qnorm(r);
    }
    double th = std::acos(std::min(1.0, d));
    double s = std::sin(th);
    double wa = std::sin((1 - t) * th) / s, wb = std::sin(t * th) / s;
    V4 r;
    for (int i = 0; i < 4; ++i)
        r[i] = wa * a[i] + wb * b[i];
    return r;
}

Pose SKB::eval(double time) const
{
    time = std::min(std::max(time, 0.0), times.back());
    int tidx = 0;
    while (tidx + 1 < tcount - 1 && times[tidx + 1] < time)
        ++tidx;
    Pose out(bones);
    for (int bone = 0; bone < bones; ++bone)
    {
        if (tcount == 1)
        {
            const Key& k = keys[2 * (size_t)bone];
            V4 q;
            for (int j = 0; j < 4; ++j)
                q[j] = k.q[j] / 32767.0;
            out[bone] = {q, {scale[0] * k.tr[0], scale[1] * k.tr[1], scale[2] * k.tr[2]}};
            continue;
        }
        int ki = offsets[(size_t)tidx * bones + bone];
        const Key &k0 = keys[ki], &k1 = keys[ki + 1];
        double t0 = times[k0.time], t1 = times[k1.time];
        double lerp = t1 == t0 ? 0.0 : (time - t0) / (t1 - t0);
        lerp = std::min(std::max(lerp, 0.0), 1.0);
        V4 q0, q1;
        for (int j = 0; j < 4; ++j)
        {
            q0[j] = k0.q[j] / 32767.0;
            q1[j] = k1.q[j] / 32767.0;
        }
        V4 q = slerp(q0, q1, lerp);
        V3 t;
        for (int j = 0; j < 3; ++j)
            t[j] = scale[j] * (k0.tr[j] + (k1.tr[j] - k0.tr[j]) * lerp);
        out[bone] = {q, t};
    }
    return out;
}

// ---- matrices ----------------------------------------------------------------------------
M16 mFromQt(const V4& q, const V3& t)
{
    double x = q[0], y = q[1], z = q[2], w = q[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 0,
            2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 0,
            2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y), 0,
            t[0], t[1], t[2], 1};
}

M16 mMul(const M16& a, const M16& b)
{
    M16 o;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
        {
            PSum s;
            for (int k = 0; k < 4; ++k)
                s.add(a[r * 4 + k] * b[k * 4 + c]);
            o[r * 4 + c] = s.result();
        }
    return o;
}

V3 mPoint(const M16& m, const V3& v)
{
    double x = v[0], y = v[1], z = v[2];
    return {x * m[0] + y * m[4] + z * m[8] + m[12], x * m[1] + y * m[5] + z * m[9] + m[13],
            x * m[2] + y * m[6] + z * m[10] + m[14]};
}

V3 mDir(const M16& m, const V3& v)
{
    double x = v[0], y = v[1], z = v[2];
    return {x * m[0] + y * m[4] + z * m[8], x * m[1] + y * m[5] + z * m[9],
            x * m[2] + y * m[6] + z * m[10]};
}

M16 mInv(const M16& m)
{
    double a[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            a[r][c] = m[r * 4 + c];
    double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                 a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                 a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    double inv[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            inv[r][c] = (a[(c + 1) % 3][(r + 1) % 3] * a[(c + 2) % 3][(r + 2) % 3] -
                         a[(c + 1) % 3][(r + 2) % 3] * a[(c + 2) % 3][(r + 1) % 3]) /
                        det;
    double it[3];
    for (int c = 0; c < 3; ++c)
    {
        PSum s;
        for (int k = 0; k < 3; ++k)
            s.add(m[12 + k] * inv[k][c]);
        it[c] = -s.result();
    }
    return {inv[0][0], inv[0][1], inv[0][2], 0, inv[1][0], inv[1][1], inv[1][2], 0,
            inv[2][0], inv[2][1], inv[2][2], 0, it[0], it[1], it[2], 1};
}

std::vector<int> hanimParents(const std::vector<HNode>& nodes)
{
    std::vector<int> parents;
    std::vector<int> stack{-1};
    int parent = -1;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i].flags & 2)  // PUSH
            stack.push_back(parent);
        parents.push_back(parent);
        if (nodes[i].flags & 1)  // POP
        {
            parent = stack.back();
            stack.pop_back();
        }
        else
            parent = (int)i;
    }
    return parents;
}

std::vector<M16> poseWorld(const std::vector<HNode>& nodes, const Pose& local, bool unit)
{
    std::vector<int> parents = hanimParents(nodes);
    std::vector<M16> world;
    world.reserve(local.size());
    for (size_t i = 0; i < local.size(); ++i)
    {
        M16 m = mFromQt(unit ? qnorm(local[i].q) : local[i].q, local[i].t);
        world.push_back(parents[i] < 0 ? m : mMul(m, world[parents[i]]));
    }
    return world;
}

// ---- the scene ---------------------------------------------------------------------------
void viewRot(double yaw, double pitch, Rot3& m, V4& q)
{
    double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    double r[3][3] = {{cy, 0.0, sy}, {sp * sy, cp, -sp * cy}, {-cp * sy, sp, cp * cy}};
    std::memcpy(m.m, r, sizeof r);
    double qy[4] = {0.0, std::sin(yaw / 2), 0.0, std::cos(yaw / 2)};
    double qx[4] = {std::sin(pitch / 2), 0.0, 0.0, std::cos(pitch / 2)};
    double x1 = qx[0], y1 = qx[1], z1 = qx[2], w1 = qx[3];
    double x2 = qy[0], y2 = qy[1], z2 = qy[2], w2 = qy[3];
    q = {w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2, w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
         w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2, w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2};
}

V3 applyRot(const Rot3& m, const V3& p)
{
    return {m.m[0][0] * p[0] + m.m[0][1] * p[1] + m.m[0][2] * p[2],
            m.m[1][0] * p[0] + m.m[1][1] * p[1] + m.m[1][2] * p[2],
            m.m[2][0] * p[0] + m.m[2][1] * p[1] + m.m[2][2] * p[2]};
}

V2 screenXY(const V3& p0, const Place& place)
{
    V3 r = applyRot(place.rot, p0);
    double x = r[0] * place.scale + place.offset[0];
    double y = r[1] * place.scale + place.offset[1];
    double z = r[2] * place.scale + place.offset[2];
    double f = 1.0 / std::tan(kCam.yfov / 2);
    double d = kCam.pos[2] - z;
    return {((x - kCam.pos[0]) * f / kCam.aspect / d * 0.5 + 0.5) * 400,
            (0.5 - (y - kCam.pos[1]) * f / d * 0.5) * 240};
}

// ---- skin --------------------------------------------------------------------------------
void skinMesh(const Clump& c, const std::vector<M16>& world, std::vector<V3>& pts, std::vector<V3>& nrms)
{
    std::vector<M16> mats(c.numBones);
    for (int i = 0; i < c.numBones; ++i)
        mats[i] = mMul(c.invBind[i], world[i]);
    size_t nv = c.pos.size();
    pts.resize(nv);
    nrms.resize(nv);
    for (size_t v = 0; v < nv; ++v)
    {
        V3 p = {0.0, 0.0, 0.0}, d = {0.0, 0.0, 0.0};
        for (int s = 0; s < 4; ++s)
        {
            double wt = c.boneW[v][s];
            if (wt > 0)
            {
                int i = c.boneIdx[v][s];
                V3 a = mPoint(mats[i], c.pos[v]), b = mDir(mats[i], c.nrm[v]);
                for (int k = 0; k < 3; ++k)
                {
                    p[k] += wt * a[k];
                    d[k] += wt * b[k];
                }
            }
        }
        PSum s;
        for (int k = 0; k < 3; ++k)
            s.add(d[k] * d[k]);
        double ln = std::sqrt(s.result());
        if (ln == 0.0)
            ln = 1.0;
        pts[v] = p;
        nrms[v] = {d[0] / ln, d[1] / ln, d[2] / ln};
    }
}

std::vector<V3> skinPoints(const Clump& c, const std::vector<M16>& world)
{
    std::vector<V3> p, n;
    skinMesh(c, world, p, n);
    return p;
}

// CPython's set of up to three small ints: the order a for-loop over it gives (an 8-slot table,
// slot = value & 7, a collision moves on by the perturbed probe).
static std::vector<int> pySetOrder(const std::vector<int>& items)
{
    int slot[8];
    bool used[8] = {false};
    for (int key : items)
    {
        size_t hash = (size_t)key, mask = 7, i = hash & mask, perturb = hash;
        bool dup = false;
        while (true)
        {
            if (!used[i])
                break;
            if (slot[i] == key)
            {
                dup = true;
                break;
            }
            perturb >>= 5;
            i = (i * 5 + 1 + perturb) & mask;
        }
        if (!dup)
        {
            used[i] = true;
            slot[i] = key;
        }
    }
    std::vector<int> out;
    for (int i = 0; i < 8; ++i)
        if (used[i])
            out.push_back(slot[i]);
    return out;
}

std::vector<int> rigidChoice(const Clump& c, const SKB& anim, int samples)
{
    auto gl0 = poseWorld(c.hanim, anim.eval(0.0), true);
    auto pts0 = skinPoints(c, poseWorld(c.hanim, anim.eval(0.0), false));
    std::vector<M16> inv0;
    for (auto& m : gl0)
        inv0.push_back(mInv(m));
    struct Moment
    {
        std::vector<V3> skin;
        std::vector<M16> move;
    };
    std::vector<Moment> moments;
    for (int k = 1; k < samples; ++k)
    {
        Pose local = anim.eval(anim.duration() * k / samples);
        auto gl = poseWorld(c.hanim, local, true);
        Moment mo;
        mo.skin = skinPoints(c, poseWorld(c.hanim, local, false));
        for (size_t i = 0; i < gl.size(); ++i)
            mo.move.push_back(mMul(inv0[i], gl[i]));
        moments.push_back(std::move(mo));
    }
    size_t nv = c.pos.size();
    std::vector<int> dom(nv);
    for (size_t v = 0; v < nv; ++v)
    {
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (c.boneW[v][k] > c.boneW[v][best])
                best = k;
        dom[v] = c.boneIdx[v][best];
    }
    auto error = [&](const int tri[3], int bone) {
        double worst = 0.0;
        for (const Moment& mo : moments)
            for (int i = 0; i < 3; ++i)
            {
                int v = tri[i];
                V3 p = mPoint(mo.move[bone], pts0[v]);
                PSum s;
                for (int k = 0; k < 3; ++k)
                {
                    double d = p[k] - mo.skin[v][k];
                    s.add(d * d);
                }
                worst = std::max(worst, s.result());
            }
        return worst;
    };
    std::vector<int> choice(c.tris.size());
    for (size_t t = 0; t < c.tris.size(); ++t)
    {
        const Tri& tr = c.tris[t];
        int tri[3] = {tr.a, tr.b, tr.c};
        std::vector<int> ds = {dom[tr.a], dom[tr.b], dom[tr.c]};
        int first = -1, bestCount = -1;
        for (int cand : pySetOrder(ds))
        {
            int cnt = (int)std::count(ds.begin(), ds.end(), cand);
            if (cnt > bestCount)
            {
                bestCount = cnt;
                first = cand;
            }
        }
        std::set<int> cs;
        for (int v : tri)
            for (int s = 0; s < 4; ++s)
                if (c.boneW[v][s] > 0)
                    cs.insert(c.boneIdx[v][s]);
        cs.erase(first);
        std::vector<int> cands{first};
        cands.insert(cands.end(), cs.begin(), cs.end());
        int best = cands[0];
        double bestErr = error(tri, best);
        for (size_t i = 1; i < cands.size(); ++i)
        {
            double e = error(tri, cands[i]);
            if (e < bestErr)
            {
                bestErr = e;
                best = cands[i];
            }
        }
        choice[t] = best;
    }
    return choice;
}

// ---- LoopMotion --------------------------------------------------------------------------
LoopMotion::LoopMotion(const Clump& c, const SKB& anim) : clump(c)
{
    frames = std::max(1, (int)std::nearbyint(anim.duration() * 60));
    {
        std::vector<V3> n;
        skinMesh(c, poseWorld(c.hanim, anim.eval(0.0), false), pts0, n);
        nrm0 = n;
    }
    gl0 = poseWorld(c.hanim, anim.eval(0.0), true);
    std::vector<M16> inv0;
    for (auto& m : gl0)
        inv0.push_back(mInv(m));
    for (int k = 0; k < frames; ++k)
    {
        Pose local = anim.eval(anim.duration() * k / frames);
        skin.push_back(skinPoints(c, poseWorld(c.hanim, local, false)));
        auto gl = poseWorld(c.hanim, local, true);
        std::vector<M16> mv;
        for (size_t i = 0; i < gl.size(); ++i)
            mv.push_back(mMul(inv0[i], gl[i]));
        move.push_back(std::move(mv));
    }
    std::map<std::array<double, 3>, int> key;
    wid.resize(pts0.size());
    for (size_t v = 0; v < pts0.size(); ++v)
    {
        std::array<double, 3> k = {round_digits(pts0[v][0], 5), round_digits(pts0[v][1], 5),
                                   round_digits(pts0[v][2], 5)};
        auto it = key.find(k);
        if (it == key.end())
            it = key.emplace(k, (int)key.size()).first;
        wid[v] = it->second;
    }
    for (size_t t = 0; t < c.tris.size(); ++t)
    {
        const Tri& tr = c.tris[t];
        int cs[3] = {tr.a, tr.b, tr.c};
        for (int i = 0; i < 3; ++i)
        {
            int u = cs[i], v = cs[(i + 1) % 3];
            int a = wid[u], b = wid[v];
            edges[{std::min(a, b), std::max(a, b)}].push_back((int)t);
        }
    }
}

const std::vector<V3>& LoopMotion::traj(int v, int b)
{
    auto it = traj_.find({v, b});
    if (it == traj_.end())
    {
        std::vector<V3> t;
        t.reserve(move.size());
        for (const auto& mv : move)
            t.push_back(mPoint(mv[b], pts0[v]));
        it = traj_.emplace(std::make_pair(v, b), std::move(t)).first;
    }
    return it->second;
}

size_t LoopMotion::trajBytes() const
{
    size_t n = 0;
    for (auto& kv : traj_)
        n += kv.second.size() * sizeof(V3);
    return n;
}

static double dist3(const V3& a, const V3& b)
{
    return hypot3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

double LoopMotion::drift(int v, int b)
{
    const auto& t = traj(v, b);
    double m = 0.0;
    bool first = true;
    for (size_t k = 0; k < t.size(); ++k)
    {
        double d = dist3(t[k], skin[k][v]);
        if (first || d > m)
            m = d;
        first = false;
    }
    return m;
}

double LoopMotion::opening(int v, int a, int b)
{
    if (a == b)
        return 0.0;
    const auto& ta = traj(v, a);
    const auto& tb = traj(v, b);
    double m = 0.0;
    bool first = true;
    for (size_t k = 0; k < ta.size(); ++k)
    {
        double d = dist3(ta[k], tb[k]);
        if (first || d > m)
            m = d;
        first = false;
    }
    return m;
}

// ---- seams -------------------------------------------------------------------------------
constexpr double kSeamMarginPx = 1.0;
constexpr double kSeamMinOpenPx = 0.05;
constexpr double kSeamCapPx = 32.0;
constexpr double kSeamMinPiecePx2 = 0.01;

std::vector<int> seamChoice(LoopMotion& m, std::vector<int> bone, int& roundsOut, double weight,
                            int rounds)
{
    const Clump& c = m.clump;
    size_t nt = c.tris.size();
    struct Nbr
    {
        int u;
        int ends[2];
        int nends;
    };
    std::vector<std::vector<Nbr>> nbr(nt);
    for (auto& kv : m.edges)  // std::map order = Python's sorted(edges.items())
    {
        const auto& e = kv.first;
        for (int t : kv.second)
        {
            Nbr n{};
            const Tri& tr = c.tris[t];
            int cs[3] = {tr.a, tr.b, tr.c};
            int ends[3], ne = 0;
            for (int v : cs)
                if (m.wid[v] == e.first || m.wid[v] == e.second)
                    ends[ne++] = v;
            n.nends = std::min(ne, 2);
            n.ends[0] = ends[0];
            n.ends[1] = ne > 1 ? ends[1] : -1;
            for (int u : kv.second)
                if (u != t)
                {
                    n.u = u;
                    nbr[t].push_back(n);
                }
        }
    }
    std::vector<std::set<int>> weighted(nt);
    for (size_t t = 0; t < nt; ++t)
    {
        const Tri& tr = c.tris[t];
        for (int v : {tr.a, tr.b, tr.c})
            for (int s = 0; s < 4; ++s)
                if (c.boneW[v][s] > 0)
                    weighted[t].insert(c.boneIdx[v][s]);
    }
    std::map<std::pair<int, int>, double> memo;
    auto drift = [&](int t, int b) {
        auto it = memo.find({t, b});
        if (it == memo.end())
        {
            const Tri& tr = c.tris[t];
            double d = std::max({m.drift(tr.a, b), m.drift(tr.b, b), m.drift(tr.c, b)});
            it = memo.emplace(std::make_pair(t, b), d).first;
        }
        return it->second;
    };
    auto cost = [&](int t, int b) {
        double cst = weight * drift(t, b);
        for (const Nbr& n : nbr[t])
            if (bone[n.u] != b)
            {
                double mx = m.opening(n.ends[0], b, bone[n.u]);
                if (n.nends > 1)
                    mx = std::max(mx, m.opening(n.ends[1], b, bone[n.u]));
                cst += mx;
            }
        return cst;
    };
    for (int n = 0; n < rounds; ++n)
    {
        int changed = 0;
        for (size_t t = 0; t < nt; ++t)
        {
            std::set<int> cs = weighted[t];
            for (const Nbr& nb : nbr[t])
                cs.insert(bone[nb.u]);
            int best = -1;
            double bestCost = 0;
            for (int b : cs)
            {
                double cc = cost((int)t, b);
                if (best < 0 || cc < bestCost)
                {
                    best = b;
                    bestCost = cc;
                }
            }
            if (cost((int)t, best) < cost((int)t, bone[t]) - 1e-12)
            {
                bone[t] = best;
                ++changed;
            }
        }
        if (!changed)
        {
            roundsOut = n + 1;
            return bone;
        }
    }
    roundsOut = rounds;
    return bone;
}

// The part of a triangle where its corner values d are below r, as triangles of barycentric
// corners.
static std::vector<std::array<std::array<double, 3>, 3>> clipTriangle(const double d[3], double r)
{
    const std::array<double, 3> corners[3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    std::vector<std::array<double, 3>> poly;
    for (int i = 0; i < 3; ++i)
    {
        int j = (i + 1) % 3;
        if (d[i] < r)
            poly.push_back(corners[i]);
        if ((d[i] < r) != (d[j] < r))
        {
            double t = (r - d[i]) / (d[j] - d[i]);
            std::array<double, 3> p;
            for (int k = 0; k < 3; ++k)
                p[k] = corners[i][k] + (corners[j][k] - corners[i][k]) * t;
            poly.push_back(p);
        }
    }
    std::vector<std::array<std::array<double, 3>, 3>> out;
    for (size_t k = 1; k + 1 < poly.size(); ++k)
        out.push_back({poly[0], poly[k], poly[k + 1]});
    return out;
}

std::vector<Skirt> seamSkirts(LoopMotion& m, const std::vector<int>& bone, const Place& place)
{
    const Clump& c = m.clump;
    const std::vector<int>& wid = m.wid;
    const double margin = kSeamMarginPx, minOpen = kSeamMinOpenPx, cap = kSeamCapPx;
    std::map<int, V2> scr0;
    for (size_t v = 0; v < m.pts0.size(); ++v)
        scr0.emplace(wid[v], screenXY(m.pts0[v], place));
    std::map<int, std::map<int, double>> adj;
    for (const Tri& tr : c.tris)
    {
        int cs[3] = {tr.a, tr.b, tr.c};
        for (int i = 0; i < 3; ++i)
        {
            int u = cs[i], v = cs[(i + 1) % 3];
            const V2 &p = scr0[wid[u]], &q = scr0[wid[v]];
            double L = hypot3(p[0] - q[0], p[1] - q[1], 0.0);
            adj[wid[u]][wid[v]] = L;
            adj[wid[v]][wid[u]] = L;
        }
    }
    std::map<std::array<int, 3>, double> memo;
    auto openPx = [&](int v, int a, int b) {
        std::array<int, 3> k = {v, std::min(a, b), std::max(a, b)};
        auto it = memo.find(k);
        if (it == memo.end())
        {
            double r = 0.0;
            if (a != b)
            {
                const auto& ta = m.traj(v, a);
                const auto& tb = m.traj(v, b);
                bool first = true;
                for (size_t i = 0; i < ta.size(); ++i)
                {
                    V2 p = screenXY(ta[i], place), q = screenXY(tb[i], place);
                    double d = hypot3(p[0] - q[0], p[1] - q[1], 0.0);
                    if (first || d > r)
                        r = d;
                    first = false;
                }
            }
            it = memo.emplace(k, r).first;
        }
        return it->second;
    };
    std::map<int, std::vector<int>> byBone;
    for (size_t t = 0; t < bone.size(); ++t)
        byBone[bone[t]].push_back((int)t);
    std::vector<Skirt> out;
    for (auto& kv : byBone)
    {
        int a = kv.first;
        std::map<int, double> dist;
        std::map<int, int> seed;
        using HE = std::pair<double, int>;
        std::priority_queue<HE, std::vector<HE>, std::greater<HE>> heap;
        for (int t : kv.second)
        {
            const Tri& tr = c.tris[t];
            for (int v : {tr.a, tr.b, tr.c})
                if (!dist.count(wid[v]))
                {
                    dist[wid[v]] = 0.0;
                    seed[wid[v]] = v;
                    heap.push({0.0, wid[v]});
                }
        }
        while (!heap.empty())
        {
            HE top = heap.top();
            heap.pop();
            double d = top.first;
            int w = top.second;
            if (d > dist[w] || d > cap + margin)
                continue;
            for (auto& xl : adj[w])
            {
                int x = xl.first;
                double L = xl.second;
                auto it = dist.find(x);
                double cur = it == dist.end() ? 1e30 : it->second;
                if (d + L < cur)
                {
                    dist[x] = d + L;
                    seed[x] = seed[w];
                    heap.push({d + L, x});
                }
            }
        }
        std::set<int> own(kv.second.begin(), kv.second.end());
        for (size_t u = 0; u < c.tris.size(); ++u)
        {
            if (own.count((int)u))
                continue;
            const Tri& tr = c.tris[u];
            int cs[3] = {tr.a, tr.b, tr.c};
            double ds[3];
            for (int i = 0; i < 3; ++i)
            {
                auto it = dist.find(wid[cs[i]]);
                ds[i] = it == dist.end() ? 1e30 : it->second;
            }
            double mn = std::min({ds[0], ds[1], ds[2]}), mx = std::max({ds[0], ds[1], ds[2]});
            if (mn > cap + margin)
                continue;
            double op = 0.0;
            bool firstOp = true;
            for (int i = 0; i < 3; ++i)
                if (ds[i] < 1e29)
                {
                    double o = openPx(seed[wid[cs[i]]], a, bone[u]);
                    if (firstOp || o > op)
                        op = o;
                    firstOp = false;
                }
            if (op < minOpen)
                continue;  // the two parts never pull apart here
            double r = margin + std::min(op, cap);
            if (mn >= r)
                continue;
            if (mx < r)
            {
                Skirt s{};
                s.tri = (int)u;
                s.bone = a;
                s.whole = true;
                out.push_back(s);
                continue;
            }
            V2 sp[3];
            for (int i = 0; i < 3; ++i)
                sp[i] = scr0[wid[cs[i]]];
            for (const auto& piece : clipTriangle(ds, r))
            {
                double q[3][2];
                for (int l = 0; l < 3; ++l)
                    for (int k = 0; k < 2; ++k)
                    {
                        PSum s;
                        for (int i = 0; i < 3; ++i)
                            s.add(piece[l][i] * sp[i][k]);
                        q[l][k] = s.result();
                    }
                double area = std::fabs((q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) -
                                        (q[1][1] - q[0][1]) * (q[2][0] - q[0][0])) /
                              2;
                if (area >= kSeamMinPiecePx2)
                {
                    Skirt s{};
                    s.tri = (int)u;
                    s.bone = a;
                    s.whole = false;
                    for (int l = 0; l < 3; ++l)
                        for (int i = 0; i < 3; ++i)
                            s.piece[l][i] = piece[l][i];
                    out.push_back(s);
                }
            }
        }
    }
    return out;
}

void seamReport(LoopMotion& m, const std::vector<int>& bone, const Place& place,
                const std::vector<Skirt>& copies, int rounds, Report& rep)
{
    double worst = 0.0;
    int nOpen = 0, nBorder = 0;
    for (auto& kv : m.edges)
    {
        std::set<int> bs;
        for (int t : kv.second)
            bs.insert(bone[t]);
        if (bs.size() < 2)
            continue;
        ++nBorder;
        const Tri& tr = m.clump.tris[kv.second[0]];
        double o = 0.0;
        for (int v : {tr.a, tr.b, tr.c})
        {
            if (m.wid[v] != kv.first.first && m.wid[v] != kv.first.second)
                continue;
            for (int x : bs)
                for (int y : bs)
                    if (x < y)
                    {
                        const auto& tx = m.traj(v, x);
                        const auto& ty = m.traj(v, y);
                        for (size_t i = 0; i < tx.size(); ++i)
                        {
                            V2 p = screenXY(tx[i], place), q = screenXY(ty[i], place);
                            o = std::max(o, hypot3(p[0] - q[0], p[1] - q[1], 0.0));
                        }
                    }
        }
        worst = std::max(worst, o);
        nOpen += o >= kSeamMinOpenPx;
    }
    int whole = 0, pieces = 0;
    for (const Skirt& s : copies)
        (s.whole ? whole : pieces)++;
    rep.log("  seams: bone choice settled in %d rounds; %d edges between parts, %d of them open >= %g px in the "
            "loop (the widest %.1f px); skirts (margin %g px): %d whole triangles, %d pieces",
            rounds, nBorder, nOpen, kSeamMinOpenPx, worst, kSeamMarginPx, whole, pieces);
}

// ---- rigid parts -------------------------------------------------------------------------
std::vector<Part> rigidParts(const Clump& c, const SKB& anim, LoopMotion& motion,
                             const std::vector<int>& choice, const Place* place, Report* rep, int rounds)
{
    (void)anim;
    std::vector<Skirt> copies;
    if (place)
    {
        copies = seamSkirts(motion, choice, *place);
        if (rep)
            seamReport(motion, choice, *place, copies, rounds, *rep);
    }
    struct Item
    {
        int t;
        const Skirt* piece;
    };
    std::map<std::pair<int, int>, std::vector<Item>> groups;
    for (size_t t = 0; t < c.tris.size(); ++t)
        groups[{choice[t], c.tris[t].m}].push_back({(int)t, nullptr});
    for (const Skirt& s : copies)
        groups[{s.bone, c.tris[s.tri].m}].push_back({s.tri, s.whole ? nullptr : &s});
    std::vector<Part> parts;
    for (auto& kv : groups)
    {
        int bone = kv.first.first, mat = kv.first.second;
        M16 inv = mInv(motion.gl0[bone]);
        Part part;
        part.bone = bone;
        part.material = mat;
        using Key = std::vector<std::pair<int, double>>;
        std::map<Key, int> remap;
        for (const Item& it : kv.second)
        {
            const Tri& tr = c.tris[it.t];
            int vs[3] = {tr.a, tr.b, tr.c};
            for (int k = 0; k < 3; ++k)
            {
                std::vector<std::pair<int, double>> mix;
                if (!it.piece)
                    mix.push_back({vs[k], 1.0});
                else
                    for (int i = 0; i < 3; ++i)
                        if (std::fabs(it.piece->piece[k][i]) > 1e-9)
                            mix.push_back({vs[i], it.piece->piece[k][i]});
                Key key;
                if (mix.size() == 1)
                    key.push_back({mix[0].first, -999.0});
                else
                {
                    for (auto& vl : mix)
                        key.push_back({vl.first, round_digits(vl.second, 6)});
                    std::sort(key.begin(), key.end());
                }
                auto f = remap.find(key);
                if (f == remap.end())
                {
                    f = remap.emplace(key, (int)part.pos.size()).first;
                    V3 p, n;
                    V2 uv;
                    for (int i = 0; i < 3; ++i)
                    {
                        PSum sp, sn;
                        for (auto& vl : mix)
                        {
                            sp.add(vl.second * motion.pts0[vl.first][i]);
                            sn.add(vl.second * motion.nrm0[vl.first][i]);
                        }
                        p[i] = sp.result();
                        n[i] = sn.result();
                    }
                    for (int i = 0; i < 2; ++i)
                    {
                        PSum su;
                        for (auto& vl : mix)
                            su.add(vl.second * c.uv[vl.first][i]);
                        uv[i] = su.result();
                    }
                    V3 d = mDir(inv, n);
                    PSum sl;
                    for (int i = 0; i < 3; ++i)
                        sl.add(d[i] * d[i]);
                    double ln = std::sqrt(sl.result());
                    if (ln == 0.0)
                        ln = 1.0;
                    part.pos.push_back(mPoint(inv, p));
                    part.nrm.push_back({d[0] / ln, d[1] / ln, d[2] / ln});
                    part.uv.push_back(uv);
                }
                part.idx.push_back((uint32_t)f->second);
            }
            part.src.push_back(it.t);
        }
        parts.push_back(std::move(part));
    }
    return parts;
}

void posedParts(const Clump& c, const SKB& anim, double time, const std::vector<Part>& parts,
                std::vector<V3>& pts, std::vector<V3>& nrms, std::vector<V2>& uvs, std::vector<Tri>& tris)
{
    auto world = poseWorld(c.hanim, anim.eval(time), true);
    pts.clear();
    nrms.clear();
    uvs.clear();
    tris.clear();
    for (const Part& part : parts)
    {
        const M16& mtx = world[part.bone];
        int base = (int)pts.size();
        for (const V3& p : part.pos)
            pts.push_back(mPoint(mtx, p));
        for (const V3& d : part.nrm)
            nrms.push_back(mDir(mtx, d));
        for (const V2& u : part.uv)
            uvs.push_back(u);
        for (size_t k = 0; k + 2 < part.idx.size(); k += 3)
            tris.push_back({base + (int)part.idx[k], base + (int)part.idx[k + 1], base + (int)part.idx[k + 2],
                            part.material});
    }
}

std::vector<std::vector<V3>> loopPoints(const Clump& c, const SKB& anim, const std::vector<Part>& parts)
{
    int frames = std::max(1, (int)std::nearbyint(anim.duration() * 60));
    Rot3 rot;
    V4 q;
    viewRot(kCarYawDeg * (kPi / 180.0), kCarPitchDeg * (kPi / 180.0), rot, q);
    std::vector<std::vector<V3>> out;
    for (int k = 0; k < frames; ++k)
    {
        std::vector<V3> pts, nrms;
        std::vector<V2> uvs;
        std::vector<Tri> tris;
        posedParts(c, anim, anim.duration() * k / frames, parts, pts, nrms, uvs, tris);
        for (V3& p : pts)
            p = applyRot(rot, p);
        out.push_back(std::move(pts));
    }
    return out;
}

static void boxOf(const std::vector<V3>& pts, double scale, const V3& offset, double& x0, double& x1, double& y0,
                  double& y1)
{
    double f = 1.0 / std::tan(kCam.yfov / 2);
    for (const V3& p : pts)
    {
        double d = kCam.pos[2] - (p[2] * scale + offset[2]);
        if (d < kCam.znear)
            fail("the model reaches in front of the banner camera's near plane");
        double x = ((p[0] * scale + offset[0] - kCam.pos[0]) * f / kCam.aspect / d * 0.5 + 0.5) * 400;
        double y = (0.5 - (p[1] * scale + offset[1] - kCam.pos[1]) * f / d * 0.5) * 240;
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
    }
}

Box screenBox(const std::vector<V3>& pts, double scale, const V3& offset)
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    boxOf(pts, scale, offset, x0, x1, y0, y1);
    return {x0, x1, y0, y1};
}

// The same over every frame of the loop, without making one list of them.
static Box loopBox(const std::vector<std::vector<V3>>& loop, double scale, const V3& offset)
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (const auto& f : loop)
        boxOf(f, scale, offset, x0, x1, y0, y1);
    return {x0, x1, y0, y1};
}

void fitPlacement(const std::vector<std::vector<V3>>& loop, double top, double bottom, double side,
                  double& scale, V3& offset)
{
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (const auto& f : loop)
        for (const V3& p : f)
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = std::min(lo[k], p[k]);
                hi[k] = std::max(hi[k], p[k]);
            }
    double cc[3];
    for (int k = 0; k < 3; ++k)
        cc[k] = (lo[k] + hi[k]) / 2;
    double vis = kVisibleRows[1] - kVisibleRows[0];
    double wantY0 = kVisibleRows[0] + top * vis, wantY1 = kVisibleRows[1] - bottom * vis;
    double wantW = 400 * (1 - 2 * side);
    double upp = 2 * std::tan(kCam.yfov / 2) * kCam.pos[2] / 240;
    double s = 1.0;
    V3 off = {-cc[0] * s, kCam.pos[1] - cc[1] * s, -cc[2] * s};
    for (int i = 0; i < 12; ++i)
    {
        Box b = loopBox(loop, s, off);
        double k = std::min((wantY1 - wantY0) / (b.y1 - b.y0), wantW / (b.x1 - b.x0));
        s *= k;
        off = {-cc[0] * s, kCam.pos[1] - cc[1] * s, -cc[2] * s};
        for (int j = 0; j < 4; ++j)
        {
            b = loopBox(loop, s, off);
            off[0] -= ((b.x0 + b.x1) / 2 - 200) * upp;
            if ((wantY1 - wantY0) / (b.y1 - b.y0) <= wantW / (b.x1 - b.x0))
                off[1] += ((b.y0 + b.y1) / 2 - (wantY0 + wantY1) / 2) * upp;
            else
                off[1] += (b.y0 - wantY0) * upp;
        }
    }
    scale = s;
    offset = off;
}

bool fitCheck(const std::vector<std::vector<V3>>& loop, double scale, const V3& offset, Report& rep,
              double top)
{
    double vis = kVisibleRows[1] - kVisibleRows[0];
    double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
    int f0 = 0, f1 = 0;
    for (size_t k = 0; k < loop.size(); ++k)
    {
        Box b = screenBox(loop[k], scale, offset);
        x0 = std::min(x0, b.x0);
        x1 = std::max(x1, b.x1);
        if (b.y0 < y0)
        {
            y0 = b.y0;
            f0 = (int)k;
        }
        if (b.y1 >= y1)
        {
            y1 = b.y1;
            f1 = (int)k;
        }
    }
    bool ok = y0 >= kVisibleRows[0] + top * vis - 0.5 && y1 <= kVisibleRows[1] && x0 >= 0 && x1 <= 400;
    rep.log("  fit over all %d frames: x %.1f..%.1f of 400, y %.1f (frame %d)..%.1f (frame %d); visible rows "
            "%g..%g: top %.1f px clear (%.1f %% of %g), bottom %.1f px (%.1f %%), sides %.1f / %.1f px%s",
            (int)loop.size(), x0, x1, y0, f0, y1, f1, kVisibleRows[0], kVisibleRows[1], y0 - kVisibleRows[0],
            100 * (y0 - kVisibleRows[0]) / vis, vis, kVisibleRows[1] - y1,
            100 * (kVisibleRows[1] - y1) / vis, x0, 400 - x1,
            ok ? "" : "  ** OUTSIDE THE VISIBLE AREA OR THE TOP MARGIN **");
    return ok;
}

// ---- two-sided sheets --------------------------------------------------------------------
static std::array<int, 3> wound(int a, int b, int c)
{
    std::array<int, 3> x = {a, b, c}, y = {b, c, a}, z = {c, a, b};
    return std::min(std::min(x, y), z);
}

std::set<int> sheetTriangles(const Clump& c, Report& rep)
{
    constexpr double kSheetMinDot = 0.5;
    std::vector<int> wid(c.pos.size());
    {
        std::map<std::array<double, 3>, int> key;
        for (size_t v = 0; v < c.pos.size(); ++v)
        {
            std::array<double, 3> k = {round_digits(c.pos[v][0], 5), round_digits(c.pos[v][1], 5),
                                       round_digits(c.pos[v][2], 5)};
            auto it = key.find(k);
            if (it == key.end())
                it = key.emplace(k, (int)key.size()).first;
            wid[v] = it->second;
        }
    }
    std::map<std::pair<int, int>, std::vector<int>> edges;
    for (size_t t = 0; t < c.tris.size(); ++t)
    {
        int cs[3] = {c.tris[t].a, c.tris[t].b, c.tris[t].c};
        for (int i = 0; i < 3; ++i)
        {
            int a = wid[cs[i]], b = wid[cs[(i + 1) % 3]];
            edges[{std::min(a, b), std::max(a, b)}].push_back((int)t);
        }
    }
    auto boneOf = [&](int t) {
        std::map<int, double> w;
        const Tri& tr = c.tris[t];
        for (int v : {tr.a, tr.b, tr.c})
            for (int s = 0; s < 4; ++s)
                w[c.boneIdx[v][s]] = (w.count(c.boneIdx[v][s]) ? w[c.boneIdx[v][s]] : 0.0) + c.boneW[v][s];
        int best = -1;
        for (auto& kv : w)
            if (best < 0 || kv.second > w[best])
                best = kv.first;
        return best;
    };
    std::set<std::array<int, 3>> faces;
    for (const Tri& tr : c.tris)
        faces.insert(wound(wid[tr.a], wid[tr.b], wid[tr.c]));
    auto faceNormal = [&](int t) {
        const Tri& tr = c.tris[t];
        const V3 &a = c.pos[tr.a], &b = c.pos[tr.b], &cc = c.pos[tr.c];
        double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {cc[0] - a[0], cc[1] - a[1], cc[2] - a[2]};
        double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        PSum s;
        for (double x : n)
            s.add(x * x);
        double ln = std::sqrt(s.result());
        if (ln == 0.0)
            ln = 1.0;
        return V3{n[0] / ln, n[1] / ln, n[2] / ln};
    };
    std::vector<char> seen(c.tris.size(), 0);
    std::set<int> sheet;
    for (size_t start = 0; start < c.tris.size(); ++start)
    {
        if (seen[start])
            continue;
        std::set<int> piece;
        std::vector<int> todo{(int)start};
        seen[start] = 1;
        while (!todo.empty())
        {
            int t = todo.back();
            todo.pop_back();
            piece.insert(t);
            int cs[3] = {c.tris[t].a, c.tris[t].b, c.tris[t].c};
            for (int i = 0; i < 3; ++i)
            {
                int a = wid[cs[i]], b = wid[cs[(i + 1) % 3]];
                for (int n : edges[{std::min(a, b), std::max(a, b)}])
                    if (!seen[n])
                    {
                        seen[n] = 1;
                        todo.push_back(n);
                    }
            }
        }
        std::set<int> bones;
        for (int t : piece)
            bones.insert(boneOf(t));
        int border = 0;
        for (auto& kv : edges)
            if (kv.second.size() == 1 && piece.count(kv.second[0]))
                ++border;
        std::set<int> twins;
        for (int t : piece)
        {
            const Tri& tr = c.tris[t];
            if (faces.count(wound(wid[tr.c], wid[tr.b], wid[tr.a])))
                twins.insert(t);
        }
        if (!border)
            continue;
        std::vector<V3> ns;
        for (int t : piece)
            ns.push_back(faceNormal(t));
        double mean[3];
        for (int i = 0; i < 3; ++i)
        {
            PSum s;
            for (auto& n : ns)
                s.add(n[i]);
            mean[i] = s.result();
        }
        PSum ms;
        for (double x : mean)
            ms.add(x * x);
        double ml = std::sqrt(ms.result());
        if (ml == 0.0)
            ml = 1.0;
        double flat = 1e30;
        for (auto& n : ns)
        {
            PSum s;
            for (int i = 0; i < 3; ++i)
                s.add(n[i] * mean[i]);
            flat = std::min(flat, s.result() / ml);
        }
        if (flat < kSheetMinDot)
            continue;
        int back = 0;
        for (int t : piece)
            if (!twins.count(t))
            {
                sheet.insert(t);
                ++back;
            }
        std::string bl;
        for (int b : bones)
            bl += (bl.empty() ? "" : ",") + std::to_string(b);
        rep.log("  sheet (bone%s %s): %d triangles, %d border edges, flatness %.2f, %d with a reversed twin: %d "
                "back faces",
                bones.size() > 1 ? "s" : "", bl.c_str(), (int)piece.size(), border, flat, (int)twins.size(), back);
    }
    return sheet;
}

std::vector<Part> twoSided(const std::vector<Part>& parts, const std::set<int>& sheet, int& added)
{
    std::vector<Part> out;
    added = 0;
    for (const Part& part : parts)
    {
        size_t nt = part.idx.size() / 3;
        std::vector<uint32_t> idx = part.idx;
        std::vector<int> src = part.src;
        std::vector<uint32_t> origin;
        std::map<uint32_t, uint32_t> copyOf;
        size_t count = part.pos.size();
        for (size_t k = 0; k < nt; ++k)
        {
            if (!sheet.count(part.src[k]))
                continue;
            uint32_t a = part.idx[3 * k], b = part.idx[3 * k + 1], c = part.idx[3 * k + 2];
            for (uint32_t v : {a, b, c})
                if (!copyOf.count(v))
                {
                    copyOf[v] = (uint32_t)(count + origin.size());
                    origin.push_back(v);
                }
            idx.push_back(copyOf[a]);
            idx.push_back(copyOf[c]);
            idx.push_back(copyOf[b]);
            src.push_back(part.src[k]);
        }
        added += (int)(idx.size() / 3 - nt);
        Part p = part;
        for (uint32_t v : origin)
        {
            p.pos.push_back(part.pos[v]);
            p.nrm.push_back({-part.nrm[v][0], -part.nrm[v][1], -part.nrm[v][2]});
            p.uv.push_back(part.uv[v]);
        }
        p.idx = idx;
        p.src = src;
        out.push_back(std::move(p));
    }
    return out;
}
}  // namespace bm
