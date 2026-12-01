#include "bmCgfx.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <set>

namespace bm
{
namespace
{
// =============================================================================================
// The layout engine: pycgfx's BaseObject. An object lists its fields in file order. Three
// passes walk that list: its size, the laying out (children and strings in the order they are
// met, depth first), and the writing.
// =============================================================================================
struct Ctx;
class Obj;

struct Strings
{
    std::vector<std::string> order;
    std::map<std::string, uint32_t> pos;
    uint32_t total = 0, padding = 0, offset = 0;
    void add(const std::string& s)
    {
        std::string k = s;
        k.push_back('\0');
        if (!pos.count(k))
        {
            pos[k] = total;
            total += (uint32_t)k.size();
            order.push_back(k);
        }
    }
    uint32_t prepare(uint32_t off)
    {
        offset = off;
        padding = (uint32_t)((16 - ((uint64_t)off + total) % 16) % 16);
        padding ^= 8;  // content on 16, so the header sits halfway
        total += padding;
        return off + total;
    }
    uint32_t get(const std::string& s) const { return offset + pos.at(s + std::string(1, '\0')); }
    bool empty() const { return order.empty(); }
};

// pycgfx's IMAG table with the aligned writer's change: blobs in `aligned` start on 128.
struct Imag
{
    std::vector<Bytes> chunks;
    std::map<Bytes, uint32_t> pos;
    std::set<Bytes> aligned;
    uint32_t total = 0, padding = 0, offset = 0;
    static Bytes correct(const Bytes& b)
    {
        Bytes r = b;
        r.resize(b.size() + (16 - b.size() % 16) % 16, 0);
        return r;
    }
    void addAligned(const Bytes& b) { aligned.insert(correct(b)); }
    void add(const Bytes& raw)
    {
        Bytes s = correct(raw);
        if (pos.count(s))
            return;
        if (aligned.count(s) && total % kCgfxDataAlign)
        {
            uint32_t pad = kCgfxDataAlign - total % kCgfxDataAlign;
            chunks.push_back(Bytes(pad, 0));
            total += pad;
        }
        pos[s] = total;
        total += (uint32_t)s.size();
        chunks.push_back(std::move(s));
    }
    uint32_t prepare(uint32_t off)
    {
        offset = off;
        padding = (uint32_t)((16 - ((uint64_t)off + total) % 16) % 16);
        padding ^= 8;
        total += padding;
        return off + total;
    }
    uint32_t get(const Bytes& raw) const { return offset + pos.at(correct(raw)); }
    bool empty() const { return pos.empty(); }
};

struct Ctx
{
    Strings strings;
    Imag imag;
    uint8_t* out = nullptr;
};

class Lay
{
public:
    enum Mode { kSize, kPrepare, kWrite };
    struct Ev
    {
        Obj* obj = nullptr;
        bool hasStr = false;
        std::string str;
        const Bytes* blob = nullptr;
    };
    Lay(Mode m, Ctx* c, uint32_t base) : mode(m), ctx(c), base(base) {}
    Mode mode;
    Ctx* ctx;
    uint32_t base;
    uint32_t pos = 0;
    std::vector<Ev> ev;
    std::vector<Obj*> written;

    void i32(int64_t v)
    {
        if (mode == kWrite)
            wr32(ctx->out + base + pos, (uint32_t)v);
        pos += 4;
    }
    void u32(uint32_t v) { i32((int64_t)v); }
    void f32(double v)
    {
        if (mode == kWrite)
            wrf32(ctx->out + base + pos, (float)v);
        pos += 4;
    }
    void i16(int v)
    {
        if (mode == kWrite)
            wr16(ctx->out + base + pos, (uint32_t)v);
        pos += 2;
    }
    void u8(uint32_t v)
    {
        if (mode == kWrite)
            wr8(ctx->out + base + pos, v);
        pos += 1;
    }
    void pad(uint32_t n) { pos += n; }
    void sig(const char* s)
    {
        if (mode == kWrite)
            std::memcpy(ctx->out + base + pos, s, 4);
        pos += 4;
    }
    void str(const std::string& s);
    void nullstr() { i32(0); }
    void obj(Obj* o);
    void ref(const Obj* o);
    void blob(const Bytes& b);
    void vec3(double x, double y, double z)
    {
        f32(x);
        f32(y);
        f32(z);
    }
    void matIdentity()
    {
        const double m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        for (double v : m)
            f32(v);
    }
    void pica(uint32_t param, uint32_t head)
    {
        u32(param);
        u32(head);
    }
    void colorF(double r, double g, double b, double a)
    {
        f32(r);
        f32(g);
        f32(b);
        f32(a);
    }
    void colorBytesOf(double r, double g, double b, double a)
    {
        u8((uint32_t)(int)(r * 255));
        u8((uint32_t)(int)(g * 255));
        u8((uint32_t)(int)(b * 255));
        u8((uint32_t)(int)(a * 255));
    }
};

class Obj
{
public:
    uint32_t offset = 0;
    virtual ~Obj() {}
    virtual void layout(Lay& L) = 0;
    uint32_t size()
    {
        Lay L(Lay::kSize, nullptr, 0);
        layout(L);
        return L.pos;
    }
    uint32_t prepare(Ctx& c, uint32_t off)
    {
        offset = off;
        Lay L(Lay::kPrepare, &c, off);
        layout(L);
        uint32_t end = off + L.pos;
        for (Lay::Ev& e : L.ev)
        {
            if (e.obj)
                end = e.obj->prepare(c, end);
            else if (e.hasStr)
                c.strings.add(e.str);
            else if (e.blob)
                c.imag.add(*e.blob);
        }
        return end;
    }
    void write(Ctx& c)
    {
        Lay L(Lay::kWrite, &c, offset);
        layout(L);
        for (Obj* o : L.written)
            o->write(c);
    }
};

void Lay::str(const std::string& s)
{
    if (mode == kPrepare)
    {
        Ev e;
        e.hasStr = true;
        e.str = s;
        ev.push_back(e);
    }
    else if (mode == kWrite)
        wr32(ctx->out + base + pos, ctx->strings.get(s) - (base + pos));
    pos += 4;
}

void Lay::obj(Obj* o)
{
    if (mode == kPrepare && o)
    {
        Ev e;
        e.obj = o;
        ev.push_back(e);
    }
    else if (mode == kWrite)
    {
        wr32(ctx->out + base + pos, o ? o->offset - (base + pos) : 0);
        if (o)
            written.push_back(o);
    }
    pos += 4;
}

void Lay::ref(const Obj* o)
{
    if (mode == kWrite)
        wr32(ctx->out + base + pos, o ? o->offset - (base + pos) : 0);
    pos += 4;
}

void Lay::blob(const Bytes& b)
{
    if (mode == kPrepare && !b.empty())
    {
        Ev e;
        e.blob = &b;
        ev.push_back(e);
    }
    else if (mode == kWrite)
    {
        wr32(ctx->out + base + pos, (uint32_t)b.size());
        wr32(ctx->out + base + pos + 4, b.empty() ? 0 : ctx->imag.get(b) - (base + pos + 4));
    }
    pos += 8;
}

// ---- patricia tree for the DICTs (pycgfx patricia.py) ---------------------------------------
struct PNode
{
    int refbit = 0;
    PNode *left = nullptr, *right = nullptr;
    int idx = 0;
    std::string name;
};

struct PatTree
{
    size_t len;
    std::vector<std::unique_ptr<PNode>> store;
    PNode* root;
    static bool bit(const std::string& n, int b) { return ((unsigned char)n[b / 8] >> (b & 7)) & 1; }
    explicit PatTree(size_t maxlen) : len(maxlen)
    {
        store.emplace_back(new PNode);
        root = store.back().get();
        root->refbit = (int)maxlen * 8 - 1;
        root->left = root->right = root;
        root->idx = 0;
        root->name = std::string(maxlen, '\0');
    }
    std::string pad(const std::string& s) const
    {
        std::string r = s;
        r.resize(len, '\0');
        return r;
    }
    void withParent(const std::string& name, int minbit, PNode*& left, PNode*& current) const
    {
        current = root;
        left = current->left;
        while (current->refbit > left->refbit && left->refbit > minbit)
        {
            current = left;
            left = bit(name, current->refbit) ? current->right : current->left;
        }
    }
    PNode* find(const std::string& n) const
    {
        std::string name = pad(n);
        PNode *l, *c;
        withParent(name, -1, l, c);
        return l;
    }
    void add(const std::string& n, int index)
    {
        std::string name = pad(n);
        store.emplace_back(new PNode);
        PNode* nn = store.back().get();
        nn->name = name;
        nn->idx = index;
        PNode* left = find(name);
        int b = (int)len * 8 - 1;
        while (bit(left->name, b) == bit(name, b))
            --b;
        PNode* current;
        withParent(name, b, left, current);
        nn->refbit = b;
        nn->left = bit(name, b) ? left : nn;
        nn->right = bit(name, b) ? nn : left;
        if (bit(name, current->refbit))
            current->right = nn;
        else
            current->left = nn;
    }
};

struct DictNode
{
    int refbit = -1, left = 0, right = 0;
    bool hasName = false;
    std::string name;
    Obj* content = nullptr;
};

class Dict : public Obj
{
public:
    std::vector<DictNode> nodes;
    Dict() { nodes.emplace_back(); }
    int len() const { return (int)nodes.size() - 1; }
    void add(const std::string& name, Obj* content)
    {
        DictNode n;
        n.hasName = true;
        n.name = name;
        n.content = content;
        nodes.push_back(n);
        regenerate();
    }
    int indexOf(const std::string& name) const
    {
        for (size_t i = 1; i < nodes.size(); ++i)
            if (nodes[i].name == name)
                return (int)i - 1;
        return -1;
    }
    void regenerate()
    {
        size_t maxlen = 0;
        for (size_t i = 1; i < nodes.size(); ++i)
            maxlen = std::max(maxlen, nodes[i].name.size());
        PatTree tree(maxlen);
        std::vector<int> order;
        for (size_t i = 1; i < nodes.size(); ++i)
            order.push_back((int)i - 1);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return nodes[a + 1].name.size() > nodes[b + 1].name.size();
        });
        for (int i : order)
            tree.add(nodes[i + 1].name, i);
        tree.root->idx = -1;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            PNode* p = tree.find(nodes[i].hasName ? nodes[i].name : std::string());
            if (i != 0)
                nodes[i].refbit = p->refbit;
            nodes[i].left = p->left->idx + 1;
            nodes[i].right = p->right->idx + 1;
        }
    }
    void layout(Lay& L) override
    {
        L.sig("DICT");
        L.i32(12 + 16 * (int)nodes.size());
        L.i32(len());
        for (DictNode& n : nodes)
        {
            L.i32(n.refbit);
            L.i16(n.left);
            L.i16(n.right);
            if (n.hasName)
                L.str(n.name);
            else
                L.nullstr();
            L.obj(n.content);
        }
    }
};

struct DictInfo
{
    Dict d;
    void add(const std::string& n, Obj* c) { d.add(n, c); }
    int len() const { return d.len(); }
};

void dictInfo(Lay& L, DictInfo& di)
{
    L.i32(di.len());
    L.obj(di.len() ? &di.d : nullptr);
}

// A list's data: ints, or pointers to objects.
class IntList : public Obj
{
public:
    std::vector<int32_t> v;
    void layout(Lay& L) override
    {
        for (int32_t x : v)
            L.i32(x);
    }
};
class PtrList : public Obj
{
public:
    std::vector<Obj*> v;
    void layout(Lay& L) override
    {
        for (Obj* x : v)
            L.obj(x);
    }
};
void listInfo(Lay& L, Obj& data, size_t n)
{
    L.i32((int64_t)n);
    L.obj(n ? &data : nullptr);
}

// =============================================================================================
// The objects
// =============================================================================================
std::vector<std::unique_ptr<Obj>> gArena;
template <class T> T* make()
{
    T* t = new T();
    gArena.emplace_back(t);
    return t;
}

constexpr uint32_t kBoneIdentity = 1, kBoneTranslateZero = 2, kBoneRotateZero = 4, kBoneScaleOne = 8,
                   kBoneUniformScale = 16, kBoneNeedRendering = 64, kBoneLocalCalc = 128,
                   kBoneWorldCalc = 256;

class Bone : public Obj
{
public:
    std::string name;
    uint32_t flags = 0;
    int jointId = 0, parentId = -1;
    Bone *parent = nullptr, *child = nullptr, *prev = nullptr, *next = nullptr;
    V3 scale = {1, 1, 1}, rotation = {0, 0, 0}, position = {0, 0, 0};
    void layout(Lay& L) override
    {
        L.str(name);
        L.i32(flags);
        L.i32(jointId);
        L.i32(parentId);
        L.ref(parent);
        L.ref(child);
        L.ref(prev);
        L.ref(next);
        L.vec3(scale[0], scale[1], scale[2]);
        L.vec3(rotation[0], rotation[1], rotation[2]);
        L.vec3(position[0], position[1], position[2]);
        L.matIdentity();  // local
        L.matIdentity();  // world
        L.matIdentity();  // inverse base
        L.i32(0);         // billboard
        L.pad(8);
    }
};

class Skeleton : public Obj
{
public:
    DictInfo user, bones;
    Bone* root = nullptr;
    void layout(Lay& L) override
    {
        L.i32(0x2000000);
        L.sig("SOBJ");
        L.i32(0);
        L.str("");
        dictInfo(L, user);
        dictInfo(L, bones);
        L.ref(root);
        L.i32(0);
        L.i32(0);
    }
};

class Obb : public Obj
{
public:
    void layout(Lay& L) override
    {
        L.u32(0x80000000u);
        L.vec3(0, 0, 0);
        L.vec3(1, 0, 0);
        L.vec3(0, 1, 0);
        L.vec3(0, 0, 1);
        L.vec3(1, 1, 1);
    }
};

class IndexStream : public Obj
{
public:
    const Bytes* faceData = nullptr;
    void layout(Lay& L) override
    {
        L.i32(5123);  // unsigned short
        L.u8(0);      // primitive mode
        L.u8(1);      // visible
        L.pad(2);
        L.blob(*faceData);
        for (int i = 0; i < 7; ++i)
            L.i32(0);
    }
};

class Primitive : public Obj
{
public:
    PtrList indexStreams;
    IntList bufferObjects;
    void layout(Lay& L) override
    {
        listInfo(L, indexStreams, indexStreams.v.size());
        listInfo(L, bufferObjects, bufferObjects.v.size());
        L.i32(0);
        L.i32(0);
    }
};

class PrimitiveSet : public Obj
{
public:
    IntList relatedBones;
    PtrList primitives;
    int skinningMode = 0;
    void layout(Lay& L) override
    {
        listInfo(L, relatedBones, relatedBones.v.size());
        L.i32(skinningMode);
        listInfo(L, primitives, primitives.v.size());
    }
};

class VertexStream : public Obj
{
public:
    int usage = 0, components = 0;
    const Bytes* data = nullptr;
    int formatType = 0x1406;
    void layout(Lay& L) override
    {
        L.u32(0x40000001u);
        L.i32(usage);
        L.i32(0);  // flags
        L.i32(0);  // buffer object
        L.i32(0);  // location flag
        L.blob(*data);
        L.i32(0);  // location address
        L.i32(0);  // memory area
        L.i32(formatType);
        L.i32(components);
        L.f32(1.0);  // scale
        L.i32(0);    // vertex offset
    }
};

class Shape : public Obj
{
public:
    std::string name;
    DictInfo user;
    Obb obb;
    PtrList primitiveSets, vertexAttributes;
    void layout(Lay& L) override
    {
        L.u32(0x10000001u);
        L.sig("SOBJ");
        L.i32(0);
        L.str(name);
        dictInfo(L, user);
        L.i32(0);  // flags
        L.obj(&obb);
        L.vec3(0, 0, 0);
        listInfo(L, primitiveSets, primitiveSets.v.size());
        L.i32(0);  // base address
        listInfo(L, vertexAttributes, vertexAttributes.v.size());
        L.i32(0);  // blend shape
    }
};

class Cmdl;
class Mesh : public Obj
{
public:
    std::string name;
    DictInfo user;
    int shapeIndex = 0, materialIndex = 0;
    const Obj* owner = nullptr;
    void layout(Lay& L) override
    {
        L.u32(0x1000000u);
        L.sig("SOBJ");
        L.i32(0);
        L.str(name);
        dictInfo(L, user);
        L.i32(shapeIndex);
        L.i32(materialIndex);
        L.ref(owner);
        L.u8(1);  // is visible
        L.u8(0);  // priority
        L.i16(65535);
        L.pad(72);
        L.str("");  // mesh node name
    }
};

// ---- textures -------------------------------------------------------------------------------
class PixelImage : public Obj
{
public:
    int h = 0, w = 0;
    Bytes data;
    void layout(Lay& L) override
    {
        L.i32(h);
        L.i32(w);
        L.blob(data);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.i32(0);
    }
};

class ImageTexture : public Obj
{
public:
    std::string name;
    DictInfo user;
    int h = 0, w = 0;
    PixelImage image;
    void layout(Lay& L) override
    {
        L.u32(0x20000011u);
        L.sig("TXOB");
        L.i32(0x5000000);
        L.str(name);
        dictInfo(L, user);
        L.i32(h);
        L.i32(w);
        L.i32(0);  // gl format
        L.i32(0);  // gl type
        L.i32(1);  // mipmap levels
        L.pad(4);
        L.i32(0);  // location flag
        L.i32(4);  // hw format RGBA4
        L.obj(&image);
    }
};

class ReferenceTexture : public Obj
{
public:
    DictInfo user;
    const ImageTexture* tex = nullptr;
    std::string texName;
    void layout(Lay& L) override
    {
        L.u32(0x20000004u);
        L.sig("TXOB");
        L.i32(0x5000000);
        L.str("");
        dictInfo(L, user);
        L.str(texName);
        L.ref(tex);
    }
};

class TexInfo;
class Sampler : public Obj
{
public:
    const Obj* owner = nullptr;
    void layout(Lay& L) override
    {
        L.u32(0x80000000u);
        L.ref(owner);
        L.i32(0);
        L.colorF(0, 0, 0, 0);
    }
};

class TexInfo : public Obj
{
public:
    ReferenceTexture refTex;
    Sampler sampler;
    uint32_t cmd2head = 0;
    // pycgfx's commands as the material hash sees them (its flat_values()).
    std::vector<uint32_t> flat() const
    {
        std::vector<uint32_t> v = {0x80000000u, 0, 0, 0x1008E, 0xFF000000u, 0x809F0081u, 0, cmd2head};
        for (int i = 0; i < 4; ++i)
            v.insert(v.end(), {0, 0});
        v.push_back(0x38);
        return v;
    }
    void layout(Lay& L) override
    {
        L.u32(0x80000000u);
        L.i32(0);  // dynamic allocator
        L.obj(&refTex);
        L.obj(&sampler);
        std::vector<uint32_t> f = flat();
        for (size_t i = 2; i < 16; ++i)  // the 14 command words
            L.u32(f[i]);
        L.i32(0x38);
    }
};

// ---- materials ------------------------------------------------------------------------------
class RefLut : public Obj
{
public:
    std::string table;
    void layout(Lay& L) override
    {
        L.i32(0x40000000);
        L.str("LutSet");
        L.str(table);
        L.pad(4);
    }
};

class LightLut : public Obj
{
public:
    RefLut sampler;
    void layout(Lay& L) override
    {
        L.i32(0);
        L.i32(0);
        L.obj(&sampler);
    }
};

class LightTable : public Obj
{
public:
    LightLut dist0;
    void layout(Lay& L) override
    {
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.obj(&dist0);
        L.i32(0);
        L.i32(0);
    }
};

class FragShader : public Obj
{
public:
    LightTable table;
    void combiner(Lay& L, int i, int constant, int srcRgb, int srcAlpha, int combRgb, int combAlpha)
    {
        L.i32(constant);
        L.i16(srcRgb);
        L.i16(srcAlpha);
        L.u32(0x804F0000u | (uint32_t)((i < 4 ? 0xC0 : 0xD0) + i * 8));
        L.i32(0);  // tev ops
        L.i16(combRgb);
        L.i16(combAlpha);
        L.pad(4);
        L.i16(0);
        L.i16(0);
    }
    void layout(Lay& L) override
    {
        L.colorF(0, 0, 0, 0);  // buffer colour
        L.i32(2);              // fragment lighting: UseDistribution0
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.obj(&table);
        combiner(L, 0, 0, 0x030, 0x030, 1, 1);  // texture * primary colour
        combiner(L, 1, 0, 0x0F1, 0xFFF, 1, 0);  // * diffuse lighting
        combiner(L, 2, 0, 0xFE2, 0xFFF, 8, 0);  // + specular lighting
        for (int i = 3; i < 6; ++i)
            combiner(L, i, 0, 0xFFF, 0xFFF, 0, 0);
        L.pica(0x8070, 0xF0104);  // alpha test (off), function >=, cutoff 128
        L.pica(0xFF000000u, 0xF00FD);
        L.pica(0, 0x200E0);
        L.pica(0x400, 0x201C3);
    }
};

class LinkedShader : public Obj
{
public:
    DictInfo user;
    void layout(Lay& L) override
    {
        L.u32(0x80000001u);
        L.sig("SHDR");
        L.i32(0x5000000);
        L.str("");
        dictInfo(L, user);
        L.str("DefaultShader");
        L.pad(4);
    }
};

// CPython's tuple hash (3.8 and later, 64 bit) of a tuple of small ints, low 32 bits.
uint32_t pyTupleHash32(const std::vector<uint32_t>& items)
{
    const uint64_t P1 = 11400714785074694791ULL, P2 = 14029467366897019727ULL, P5 = 2870177450012600261ULL;
    uint64_t acc = P5;
    for (uint32_t it : items)
    {
        acc += (uint64_t)it * P2;
        acc = (acc << 31) | (acc >> 33);
        acc *= P1;
    }
    acc += (uint64_t)items.size() ^ (P5 ^ 3527539ULL);
    if (acc == (uint64_t)-1)
        acc = 1546275796ULL;
    return (uint32_t)(acc & 0xFFFFFFFFu);
}

class Material : public Obj
{
public:
    std::string name;
    DictInfo user;
    TexInfo texInfo;
    LinkedShader shader;
    FragShader fragShader;
    void layout(Lay& L) override
    {
        const double c0 = 1 - 0.9 * 1.0;  // roughness 1
        L.u32(0x8000000u);
        L.sig("MTOB");
        L.i32(0x6000000);
        L.str(name);
        dictInfo(L, user);
        L.i32(1);  // flags: FragmentLight
        L.i32(0);
        L.i32(0);
        // material colour: emission, ambient, diffuse, 2 specular, 6 constants
        const double col[11][4] = {{0, 0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1, 1}, {1, 1, 1, 0}, {0, 0, 0, 0},
                                   {c0, c0, c0, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
                                   {0, 0, 0, 0}, {0, 0, 0, 0}};
        for (auto& c : col)
            L.colorF(c[0], c[1], c[2], c[3]);
        for (auto& c : col)
            L.colorBytesOf(c[0], c[1], c[2], c[3]);
        L.i32(0);  // command cache
        // rasterisation: flags, cull mode (back), polygon offset unit, the cull command
        L.i32(0);
        L.i32(2);
        L.f32(0);
        L.pica(2, 0x00010040);
        // fragment operation: depth (mask and test), blend (opaque), stencil
        L.i32(3);
        L.pica(0x41, 0x10107);
        L.pica(0x3000000, 0x80126);
        L.i32(1);
        L.colorF(0, 0, 0, 1);
        L.pica(0xE40100, 0x803F0100u);
        L.pica((1u << 16) | (1u << 24), 0);  // src One, dst Zero, for colour and alpha
        L.pica(0xFF000000u, 0);
        L.pica(0, 0xD0105);
        L.pica(0, 0xF0106);
        L.i32(1);  // used texture coordinates
        for (int i = 0; i < 3; ++i)
        {
            L.i32(0);
            L.i32(0);
            L.i32(0);
            L.i32(0);
            L.f32(1);
            L.f32(1);
            L.f32(0);
            L.f32(0);
            L.f32(0);
            L.u8(0);
            L.pad(3);
            L.matIdentity();
        }
        L.obj(&texInfo);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.obj(&shader);
        L.obj(&fragShader);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.i32(0);
        L.u32(0);  // shading parameters hash
        L.u32(0);  // shader parameters hash
        L.u32(0);  // texture coordinators hash
        L.u32(pyTupleHash32(texInfo.flat()));
        L.u32(0);
        L.u32(0);
        L.u32(0);
        L.u32(0);
        L.u32(0);
        L.u32(pyTupleHash32({0, 0}));  // lighting table parameters
        L.u32(0);
        L.u32(0);
        L.u32(0);
        L.pad(4);
    }
};

class Luts;
class LutTable : public Obj
{
public:
    Bytes commands;
    void layout(Lay& L) override
    {
        L.u32(0x80000000u);
        L.str("");
        L.i32(1);
        L.blob(commands);
    }
};

class Luts : public Obj
{
public:
    DictInfo user, tables;
    void layout(Lay& L) override
    {
        L.u32(0x04000000u);
        L.sig("LUTS");
        L.i32(0x04000000);
        L.str("LutSet");
        dictInfo(L, user);
        dictInfo(L, tables);
    }
};

Bytes lutCommands(const std::vector<double>& lut)
{
    const uint8_t command[4] = {0xc8, 0x01, 0xff, 0x07};
    std::vector<uint32_t> fixed(256);
    for (int i = 0; i < 256; ++i)
    {
        int v = std::min((int)(lut[i] * 0x1000), 0xFFF);
        int d = 0;
        if (i < 255)
            d = std::min((int)(std::fabs(lut[i + 1] - lut[i]) * 0x800), 0x7FF);
        fixed[i] = ((uint32_t)d << 12) | (uint32_t)v;
    }
    Bytes out;
    auto word = [&](uint32_t w) { put32(out, w); };
    word(fixed[0]);
    out.insert(out.end(), command, command + 4);
    for (int i = 1; i < 128; ++i)
        word(fixed[i]);
    word(0);
    word(fixed[128]);
    out.insert(out.end(), command, command + 4);
    for (int i = 129; i < 256; ++i)
        word(fixed[i]);
    word(0);
    return out;
}

// ---- animation groups -----------------------------------------------------------------------
class Member : public Obj
{
public:
    uint32_t objectType = 0;
    bool hasPath = false, hasMember = false, hasBlendIdx = false;
    std::string path, member, blendIdx, parentName;
    int valueOffset = 0, valueSize = 0, unknown = 0, fieldType = 0, valueIndex = 0, fieldIndex = 0,
        parentIndex = 0;
    void layout(Lay& L) override
    {
        L.u32(objectType);
        hasPath ? L.str(path) : L.nullstr();
        hasMember ? L.str(member) : L.nullstr();
        hasBlendIdx ? L.str(blendIdx) : L.nullstr();
        L.i32(valueOffset);
        L.i32(valueSize);
        L.i32(unknown);
        L.i32(fieldType);
        L.i32(valueIndex);
        L.pad(4);
        if (fieldType <= 5)
        {
            L.str(parentName);
            L.i32(fieldIndex);
        }
        else
            L.i32(parentIndex);
    }
};

class AnimGroup : public Obj
{
public:
    int flags = 0, memberType = 0, evalTiming = 0;
    std::string name;
    DictInfo members;
    IntList blendOps;
    void layout(Lay& L) override
    {
        L.u32(0x80000000u);
        L.i32(flags);
        L.str(name);
        L.i32(memberType);
        dictInfo(L, members);
        listInfo(L, blendOps, blendOps.v.size());
        L.i32(evalTiming);
    }
};

// ---- scene objects --------------------------------------------------------------------------
class CenvLight : public Obj
{
public:
    void layout(Lay& L) override
    {
        L.i32(0);
        L.str("TheLight");
        L.i32(0);
    }
};
class CenvLightSet : public Obj
{
public:
    PtrList lights;
    void layout(Lay& L) override
    {
        L.i32(0);
        listInfo(L, lights, lights.v.size());
    }
};
class Cenv : public Obj
{
public:
    DictInfo user;
    PtrList cameras, lightSets, other;
    void layout(Lay& L) override
    {
        L.u32(0x800000u);
        L.sig("CENV");
        L.i32(0x6000000);
        L.str("Scene");
        dictInfo(L, user);
        listInfo(L, cameras, cameras.v.size());
        listInfo(L, lightSets, lightSets.v.size());
        listInfo(L, other, other.v.size());
    }
};

uint32_t floatTo20bit(float f)
{
    uint32_t casted;
    std::memcpy(&casted, &f, 4);
    uint32_t mantissa = casted & 0x7FFFFF;
    int exponent = (int)((casted >> 23) & 0xFF) - 0x7F;
    exponent = std::max(-0x3F, std::min(0x40, exponent));
    uint32_t sign = casted >> 31;
    return (sign << 19) | (((uint32_t)(exponent + 0x3F) & 0x7F) << 12) | (mantissa >> 13);
}

class Cflt : public Obj
{
public:
    DictInfo user, anims;
    void layout(Lay& L) override
    {
        L.u32(0x400000A2u);
        L.sig("CFLT");
        L.i32(0x6000000);
        L.str("TheLight");
        dictInfo(L, user);
        L.i32(1);  // flags
        L.i32(0);  // branch visible
        L.i32(0);  // children
        L.pad(4);
        dictInfo(L, anims);
        L.vec3(1, 1, 1);
        L.vec3(0, 0, 0);
        L.vec3(0, 0, 0);
        L.matIdentity();
        L.matIdentity();
        L.i32(1);  // enabled
        L.i32(0);  // type
        for (int i = 0; i < 4; ++i)
            L.colorF(1, 1, 1, 1);
        for (int i = 0; i < 4; ++i)
            L.colorBytesOf(1, 1, 1, 1);
        L.vec3(0, 0, -1);
        L.i32(0);
        L.i32(0);
        L.pad(8);
        L.u32(floatTo20bit(1.0f));
        L.u32(floatTo20bit(-0.0f));
        L.pad(4);
    }
};

// ---- skeletal animation ---------------------------------------------------------------------
struct Key
{
    double frame, value;
};

class Segment : public Obj
{
public:
    double start = 0, end = 0;
    std::vector<Key> keys;
    void layout(Lay& L) override
    {
        L.f32(start);
        L.f32(end);
        L.i32(1 << 2 | 6 << 5);  // linear, StepLinear64
        L.i32((int64_t)keys.size());
        L.f32(1 / (end - start));
        for (const Key& k : keys)
        {
            L.f32(k.frame);
            L.f32(k.value);
        }
    }
};

class Curve : public Obj
{
public:
    double start = 0, end = 600;
    Segment seg;
    void layout(Lay& L) override
    {
        L.f32(start);
        L.f32(end);
        L.u8(0);
        L.u8(0);
        L.pad(2);
        L.i32(0);
        L.i32(1);
        L.obj(&seg);
    }
};

class BoneTransform : public Obj
{
public:
    std::string path;
    Curve* scale[3] = {nullptr, nullptr, nullptr};
    Curve* rot[3] = {nullptr, nullptr, nullptr};
    Curve* pos[3] = {nullptr, nullptr, nullptr};
    void layout(Lay& L) override
    {
        static const uint32_t ignore[9] = {0x10000, 0x20000, 0x40000, 0x80000, 0x100000,
                                           0x200000, 0x800000, 0x1000000, 0x2000000};
        Curve* all[9] = {scale[0], scale[1], scale[2], rot[0], rot[1], rot[2], pos[0], pos[1], pos[2]};
        uint32_t flags = 0;
        for (int i = 0; i < 9; ++i)
            if (!all[i])
                flags |= ignore[i];
        L.u32(flags);
        L.str(path);
        L.str("");
        L.str("");
        L.i32(5);  // transform
        for (int i = 0; i < 9; ++i)
        {
            L.obj(all[i]);
            if (i == 5)
                L.pad(4);
        }
    }
};

class Canm : public Obj
{
public:
    DictInfo members, user;
    double frameSize = 600;
    void layout(Lay& L) override
    {
        L.sig("CANM");
        L.i32(0x05000000);
        L.str("COMMON");
        L.str("SkeletalAnimation");
        L.i32(1);  // looping
        L.f32(frameSize);
        dictInfo(L, members);
        dictInfo(L, user);
    }
};

// ---- the model and the whole file -----------------------------------------------------------
class Cmdl : public Obj
{
public:
    DictInfo user, animGroups, materials, meshNodes;
    PtrList meshes, shapes;
    Skeleton* skeleton = nullptr;
    void layout(Lay& L) override
    {
        L.u32(0x40000012u | 0x80);
        L.sig("CMDL");
        L.i32(0x7000000);
        L.str("COMMON");
        dictInfo(L, user);
        L.i32(1);  // flags
        L.i32(0);  // branch visible
        L.i32(0);  // children
        L.pad(4);
        dictInfo(L, animGroups);
        L.vec3(1, 1, 1);
        L.vec3(0, 0, 0);
        L.vec3(0, 0, 0);
        L.matIdentity();
        L.matIdentity();
        listInfo(L, meshes, meshes.v.size());
        dictInfo(L, materials);
        listInfo(L, shapes, shapes.v.size());
        dictInfo(L, meshNodes);
        L.i32(1);  // visible
        L.i32(0);  // cull mode
        L.i32(0);  // layer id
        L.obj(skeleton);
    }
};

class Top : public Obj
{
public:
    uint32_t fileSize = 0, sectionSize = 0, nrBlocks = 1;
    DictInfo models, textures, luts, materials, shaders, cameras, lights, fogs, scenes, skel, matAnim,
        visAnim, camAnim, lightAnim, emitters;
    void layout(Lay& L) override
    {
        L.sig("CGFX");
        L.i16(0xFEFF);
        L.i16(0x14);
        L.i32(0x5000000);
        L.u32(fileSize);
        L.u32(nrBlocks);
        L.sig("DATA");
        L.u32(sectionSize);
        DictInfo* d[15] = {&models, &textures, &luts, &materials, &shaders, &cameras, &lights, &fogs,
                           &scenes, &skel, &matAnim, &visAnim, &camAnim, &lightAnim, &emitters};
        for (DictInfo* x : d)
            dictInfo(L, *x);
    }
};

// ---- helpers --------------------------------------------------------------------------------
V3 quatToEuler(double x, double y, double z, double w)
{
    double t0 = 2 * (w * x + y * z);
    double t1 = 1 - 2 * (x * x + y * y);
    double ex = std::atan2(t0, t1);
    double t2 = std::max(-1.0, std::min(1.0, 2 * (w * y - z * x)));
    double ey = std::asin(t2);
    double t3 = 2 * (w * z + x * y);
    double t4 = 1 - 2 * (y * y + z * z);
    double ez = std::atan2(t3, t4);
    return {ex, ey, ez};
}



// Shared blobs the shapes hold (the vertex and index data), kept alive until the end.
struct ShapeData
{
    Bytes pos, nrm, uv, idx;
};
}  // namespace

// =============================================================================================
// pycgfx's convert_gltf() and write()
// =============================================================================================
Bytes writeCgfx(const GltfLike& g, const std::vector<Part>& parts, Report& rep)
{
    gArena.clear();
    const double kPi = 3.141592653589793;
    Top* cgfx = make<Top>();
    Luts* luts = make<Luts>();
    cgfx->luts.add("LutSet", luts);
    Cmdl* cmdl = make<Cmdl>();
    cgfx->models.add("COMMON", cmdl);
    Skeleton* skel = make<Skeleton>();
    cmdl->skeleton = skel;

    // The bones: a root, then the nodes depth first (make_bones).
    std::vector<Bone*> boneList;                 // in dictionary order
    std::vector<int> boneNode;                   // the glTF node each bone is (nodes.size() for the root)
    Bone* rootBone = make<Bone>();
    rootBone->name = "Scene root";
    for (;;)
    {
        bool clash = false;
        for (const GNode& n : g.nodes)
            if (n.name == rootBone->name)
                clash = true;
        if (!clash)
            break;
        rootBone->name += "_";
    }
    rootBone->flags = kBoneIdentity | kBoneNeedRendering;
    skel->root = rootBone;
    skel->bones.add(rootBone->name, rootBone);
    boneList.push_back(rootBone);
    boneNode.push_back((int)g.nodes.size());
    std::vector<int> nodeToBone(g.nodes.size() + 1, -1);
    nodeToBone[g.nodes.size()] = 0;

    std::vector<Bone*> initial;
    std::function<std::vector<Bone*>(const std::vector<int>&)> makeBones =
        [&](const std::vector<int>& ids) -> std::vector<Bone*> {
        std::vector<Bone*> bones;
        for (int id : ids)
        {
            const GNode& node = g.nodes[id];
            Bone* bone = make<Bone>();
            bone->name = node.name;
            skel->bones.add(bone->name, bone);
            boneList.push_back(bone);
            boneNode.push_back(id);
            nodeToBone[id] = (int)boneList.size() - 1;
            bone->flags = kBoneNeedRendering | kBoneLocalCalc | kBoneWorldCalc;
            if (!bones.empty())
            {
                bone->prev = bones.back();
                bones.back()->next = bone;
            }
            bones.push_back(bone);
            if (node.hasT)
                bone->position = {node.t[0], node.t[1], node.t[2]};
            if (node.hasS)
                bone->scale = {node.s[0], node.s[1], node.s[2]};
            if (node.hasR)
                bone->rotation = quatToEuler(node.r[0], node.r[1], node.r[2], node.r[3]);
            if (bone->position == V3{0, 0, 0})
                bone->flags |= kBoneTranslateZero;
            if (bone->scale == V3{1, 1, 1})
                bone->flags |= kBoneScaleOne;
            if (bone->scale[0] == bone->scale[1] && bone->scale[1] == bone->scale[2])
                bone->flags |= kBoneUniformScale;
            if (bone->rotation == V3{0, 0, 0})
                bone->flags |= kBoneRotateZero;
            const uint32_t allFlags = kBoneTranslateZero | kBoneRotateZero | kBoneScaleOne;
            if ((bone->flags & allFlags) == allFlags)
                bone->flags |= kBoneIdentity;
            if (!node.children.empty())
            {
                std::vector<Bone*> kids = makeBones(node.children);
                if (!kids.empty())
                {
                    bone->child = kids[0];
                    for (Bone* k : kids)
                        k->parent = bone;
                }
            }
        }
        return bones;
    };
    initial = makeBones({0});
    // (every bone has translateZero etc. judged as above; the sort by translucent materials
    // changes nothing for opaque ones)
    for (Bone* b : initial)
        b->parent = rootBone;
    rootBone->child = initial[0];
    for (size_t i = 0; i < boneList.size(); ++i)
        boneList[i]->jointId = (int)i;
    for (size_t i = 0; i < boneList.size(); ++i)
        boneList[i]->parentId = boneList[i]->parent ? boneList[i]->parent->jointId : -1;

    // Materials, meshes and shapes: for each bone with a mesh, in bone order.
    std::vector<ImageTexture*> texObjs(g.textures.size(), nullptr);
    std::map<std::string, int> matIndex;
    std::vector<Material*> mats;
    Material* lastMat = nullptr;  // pycgfx's `mtob`: the latest one made
    std::vector<ShapeData*> keep;
    for (size_t bi = 0; bi < boneList.size(); ++bi)
    {
        int nodeId = boneNode[bi];
        if (nodeId >= (int)g.nodes.size() || g.nodes[nodeId].mesh < 0)
            continue;
        const GMesh& gm = g.meshes[g.nodes[nodeId].mesh];
        const Part& part = parts[gm.part];
        int mi = part.material;
        const GTexture& gt = g.textures[mi];
        if (!matIndex.count(gt.name))
        {
            Material* m = make<Material>();
            m->name = gt.name;
            matIndex[gt.name] = cmdl->materials.len();
            cmdl->materials.add(m->name, m);
            mats.push_back(m);
            lastMat = m;
            m->fragShader.table.dist0.sampler.table = m->name;
            // the phong table for roughness 1
            std::vector<double> lut(256);
            double shininess = 4.0 * 200 / (1 + 1.0 * 100);
            for (int i = 0; i < 256; ++i)
                lut[i] = std::pow(i / 256.0, shininess);
            LutTable* lt = make<LutTable>();
            lt->commands = lutCommands(lut);
            luts->tables.add(m->name, lt);
            // the texture, once
            if (!texObjs[mi])
            {
                ImageTexture* t = make<ImageTexture>();
                t->name = gt.name;
                t->w = t->image.w = gt.w;
                t->h = t->image.h = gt.h;
                t->image.data = gt.pixels;
                texObjs[mi] = t;
                cgfx->textures.add(gt.name, t);
            }
            m->texInfo.refTex.tex = texObjs[mi];
            m->texInfo.refTex.texName = gt.name;
            m->texInfo.sampler.owner = &m->texInfo;
            // linear filters, repeat: 1 | 2 | (2 << 12) | (2 << 8)
            m->texInfo.cmd2head = 1 | 2 | (2u << 12) | (2u << 8);
        }
        Mesh* sm = make<Mesh>();
        cmdl->meshes.v.push_back(sm);
        sm->owner = cmdl;
        sm->name = gm.name + "_" + lastMat->name;
        sm->materialIndex = matIndex[gt.name];
        sm->shapeIndex = (int)cmdl->shapes.v.size();
        Shape* shape = make<Shape>();
        cmdl->shapes.v.push_back(shape);
        shape->name = sm->name;
        PrimitiveSet* ps = make<PrimitiveSet>();
        shape->primitiveSets.v.push_back(ps);
        ps->relatedBones.v.push_back((int)bi);
        Primitive* prim = make<Primitive>();
        ps->primitives.v.push_back(prim);
        ShapeData* sd = new ShapeData();
        keep.push_back(sd);
        sd->idx.resize(part.idx.size() * 2);
        for (size_t i = 0; i < part.idx.size(); ++i)
        {
            if (part.idx[i] > 65535)
                fail("a rigid part has more than 65535 vertices");
            wr16(&sd->idx[2 * i], part.idx[i]);
        }
        IndexStream* is = make<IndexStream>();
        is->faceData = &sd->idx;
        prim->indexStreams.v.push_back(is);
        prim->bufferObjects.v.push_back(0);
        sd->pos.resize(part.pos.size() * 12);
        sd->nrm.resize(part.pos.size() * 12);
        sd->uv.resize(part.pos.size() * 8);
        for (size_t i = 0; i < part.pos.size(); ++i)
            for (int k = 0; k < 3; ++k)
            {
                wrf32(&sd->pos[12 * i + 4 * k], (float)part.pos[i][k]);
                wrf32(&sd->nrm[12 * i + 4 * k], (float)part.nrm[i][k]);
            }
        for (size_t i = 0; i < part.pos.size(); ++i)
            for (int k = 0; k < 2; ++k)
                wrf32(&sd->uv[8 * i + 4 * k], (float)part.uv[i][k]);
        struct A { int usage, comps; const Bytes* data; };
        for (const A& a : {A{0, 3, &sd->pos}, A{1, 3, &sd->nrm}, A{4, 2, &sd->uv}})
        {
            VertexStream* vs = make<VertexStream>();
            vs->usage = a.usage;
            vs->components = a.comps;
            vs->data = a.data;
            shape->vertexAttributes.v.push_back(vs);
        }
    }

    // Animation groups.
    AnimGroup* vis = make<AnimGroup>();
    cmdl->animGroups.add("VisibilityAnimation", vis);
    vis->name = "VisibilityAnimation";
    vis->memberType = 3;
    vis->blendOps.v.push_back(0);
    auto addMember = [&](AnimGroup* grp, const std::string& key, Member* m) { grp->members.add(key, m); };
    {
        Member* m = make<Member>();
        addMember(vis, "IsVisible", m);
        m->objectType = 0x10000000;
        m->hasPath = true;
        m->path = "IsVisible";
        m->valueOffset = 212;
        m->valueSize = 1;
        m->fieldType = 6;
        m->valueIndex = 1;
    }
    for (size_t i = 0; i < cmdl->meshes.v.size(); ++i)
    {
        Member* m = make<Member>();
        std::string key = "Meshes[" + std::to_string(i) + "].IsVisible";
        addMember(vis, key, m);
        m->objectType = 0x01000000;
        m->hasPath = m->hasMember = true;
        m->path = key;
        m->member = std::to_string(i);
        m->valueOffset = 36;
        m->valueSize = 1;
        m->fieldType = 7;
        m->parentIndex = (int)i;
    }
    AnimGroup* sk = make<AnimGroup>();
    cmdl->animGroups.add("SkeletalAnimation", sk);
    sk->flags = 1;
    sk->name = "SkeletalAnimation";
    sk->memberType = 1;
    sk->blendOps.v.push_back(8);
    sk->evalTiming = 1;
    for (Bone* b : boneList)
    {
        Member* m = make<Member>();
        addMember(sk, b->name, m);
        m->objectType = 0x40000000;
        m->hasPath = m->hasMember = true;
        m->path = m->member = b->name;
        m->fieldType = 0;
        m->parentName = b->name;
    }
    AnimGroup* ma = make<AnimGroup>();
    cmdl->animGroups.add("MaterialAnimation", ma);
    ma->name = "MaterialAnimation";
    ma->memberType = 2;
    ma->evalTiming = 1;
    ma->blendOps.v = {3, 7, 5, 2};
    for (Material* mt : mats)
    {
        const std::string q = "Materials[\"" + mt->name + "\"]";
        auto add = [&](const std::string& key, const std::string& path, uint32_t type, const std::string& blend,
                       int off, int size, int unknown, int ftype, int fidx, int vidx) {
            Member* m = make<Member>();
            addMember(ma, key, m);
            m->objectType = type;
            m->hasPath = m->hasMember = m->hasBlendIdx = true;
            m->path = path;
            m->member = mt->name;
            m->blendIdx = blend;
            m->valueOffset = off;
            m->valueSize = size;
            m->unknown = unknown;
            m->fieldType = ftype;
            m->fieldIndex = fidx;
            m->valueIndex = vidx;
            m->parentName = mt->name;
        };
        const char* colors[11] = {"Emission", "Ambient", "Diffuse", "Specular0", "Specular1", "Constant0",
                                  "Constant1", "Constant2", "Constant3", "Constant4", "Constant5"};
        for (int i = 0; i < 11; ++i)
        {
            std::string k = q + ".MaterialColor." + colors[i];
            add(k, k, 0x08000000, "MaterialColor", 16 * i, 16, 0, 1, 0, i);
        }
        std::string k = q + ".TextureMappers[0].Texture";
        add(k, k, 0x20000000, "TextureMappers[0]", 8, 4, 1, 3, 0, 0);
        const std::string fo = q + ".FragmentOperation.TextureCoordinators[0]";
        add(q + ".TextureCoordinators[0].Scale", fo + ".Scale", 0x80000000u, "TextureCoordinators[0]", 16, 8, 2,
            5, 0, 0);
        add(q + ".TextureCoordinators[0].Rotate", fo + ".Rotate", 0x80000000u, "TextureCoordinators[0]", 24, 4,
            3, 5, 0, 1);
        add(q + ".TextureCoordinators[0].Translate", fo + ".Translate", 0x80000000u, "TextureCoordinators[0]",
            28, 8, 2, 5, 0, 2);
        std::string bc = q + ".FragmentOperation.BlendOperation.BlendColor";
        add(bc, bc, 0x04000000, "FragmentOperation.BlendOperation", 4, 16, 0, 4, 0, 0);
    }

    // The scene and the light.
    Cenv* cenv = make<Cenv>();
    cgfx->scenes.add("Scene", cenv);
    CenvLightSet* ls = make<CenvLightSet>();
    cenv->lightSets.v.push_back(ls);
    CenvLight* cl = make<CenvLight>();
    ls->lights.v.push_back(cl);
    Cflt* cflt = make<Cflt>();
    cgfx->lights.add("TheLight", cflt);

    // The skeletal animation.
    if (!g.channels.empty())
    {
        Canm* canm = make<Canm>();
        cgfx->skel.add("COMMON", canm);
        float maxTime = 0;
        for (float t : g.times)
            maxTime = std::max(maxTime, t);
        canm->frameSize = 60 * (double)maxTime;
        // channels sorted by node (stable), grouped by node
        std::vector<const GChannel*> order;
        for (const GChannel& c : g.channels)
            order.push_back(&c);
        std::stable_sort(order.begin(), order.end(),
                         [](const GChannel* a, const GChannel* b) { return a->node < b->node; });
        double tmin = g.times[0], tmax = g.times[0];
        for (float t : g.times)
        {
            tmin = std::min(tmin, (double)t);
            tmax = std::max(tmax, (double)t);
        }
        size_t i = 0;
        while (i < order.size())
        {
            int node = order[i]->node;
            BoneTransform* bt = make<BoneTransform>();
            bt->path = boneList[nodeToBone[node]]->name;
            canm->members.add(bt->path, bt);
            for (; i < order.size() && order[i]->node == node; ++i)
            {
                const GChannel& c = *order[i];
                int nc = c.rotation ? 3 : 3;
                Curve* cv[3];
                for (int k = 0; k < nc; ++k)
                {
                    cv[k] = make<Curve>();
                    cv[k]->start = tmin * 60;
                    cv[k]->end = tmax * 60;
                    cv[k]->seg.start = tmin * 60;
                    cv[k]->seg.end = tmax * 60;
                }
                if (c.rotation)
                {
                    for (int k = 0; k < 3; ++k)
                        bt->rot[k] = cv[k];
                    for (size_t s = 0; s < g.times.size(); ++s)
                    {
                        V3 e = quatToEuler(c.values[s][0], c.values[s][1], c.values[s][2], c.values[s][3]);
                        for (int k = 0; k < 3; ++k)
                        {
                            auto& keys = cv[k]->seg.keys;
                            if (!keys.empty())
                            {
                                double last = keys.back().value;
                                while (e[k] < last - kPi)
                                    e[k] += 2 * kPi;
                                while (e[k] > last + kPi)
                                    e[k] -= 2 * kPi;
                            }
                        }
                        for (int k = 0; k < 3; ++k)
                            cv[k]->seg.keys.push_back({(double)g.times[s] * 60, e[k]});
                    }
                }
                else
                {
                    for (int k = 0; k < 3; ++k)
                        bt->pos[k] = cv[k];
                    for (size_t s = 0; s < g.times.size(); ++s)
                        for (int k = 0; k < 3; ++k)
                            cv[k]->seg.keys.push_back({(double)g.times[s] * 60, (double)c.values[s][k]});
                }
            }
        }
    }

    // pycgfx_aligned's write().
    Ctx ctx;
    for (auto& kv : cgfx->textures.d.nodes)
        if (kv.content)
            ctx.imag.addAligned(static_cast<ImageTexture*>(kv.content)->image.data);
    for (auto& kv : luts->tables.d.nodes)
        if (kv.content)
            ctx.imag.addAligned(static_cast<LutTable*>(kv.content)->commands);
    uint32_t offset = cgfx->prepare(ctx, 0);
    offset = ctx.strings.prepare(offset);
    if (!ctx.imag.empty())
    {
        uint32_t pad = (kCgfxDataAlign - (offset + 8) % kCgfxDataAlign) % kCgfxDataAlign;
        ctx.strings.padding += pad;
        ctx.strings.total += pad;
        offset += pad;
    }
    cgfx->sectionSize = offset - 0x14;
    if (!ctx.imag.empty())
    {
        cgfx->nrBlocks = 2;
        offset += 8;
    }
    offset = ctx.imag.prepare(offset);
    cgfx->fileSize = offset;
    Bytes out(offset, 0);
    ctx.out = out.data();
    cgfx->write(ctx);
    // the string table, then IMAG
    size_t p = ctx.strings.offset;
    for (const std::string& s : ctx.strings.order)
    {
        std::memcpy(&out[p], s.data(), s.size());
        p += s.size();
    }
    p += ctx.strings.padding;
    if (!ctx.imag.empty())
    {
        std::memcpy(&out[p], "IMAG", 4);
        wr32(&out[p + 4], ctx.imag.total);
        p += 8;
        for (const Bytes& c : ctx.imag.chunks)
        {
            std::memcpy(&out[p], c.data(), c.size());
            p += c.size();
        }
    }
    for (ShapeData* s : keep)
        delete s;
    gArena.clear();
    if (out.size() > kCgfxLimit)
        rep.log("WARNING: CGFX is too big (%d bytes, max is %d bytes)", (int)out.size(), (int)kCgfxLimit);
    return out;
}

// =============================================================================================
// The script's build_gltf() for rigid parts
// =============================================================================================
static const uint8_t kSwizzle[64] = {
    0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15, 0x02, 0x03, 0x06, 0x07, 0x12, 0x13, 0x16, 0x17,
    0x08, 0x09, 0x0C, 0x0D, 0x18, 0x19, 0x1C, 0x1D, 0x0A, 0x0B, 0x0E, 0x0F, 0x1A, 0x1B, 0x1E, 0x1F,
    0x20, 0x21, 0x24, 0x25, 0x30, 0x31, 0x34, 0x35, 0x22, 0x23, 0x26, 0x27, 0x32, 0x33, 0x36, 0x37,
    0x28, 0x29, 0x2C, 0x2D, 0x38, 0x39, 0x3C, 0x3D, 0x2A, 0x2B, 0x2E, 0x2F, 0x3A, 0x3B, 0x3E, 0x3F};

Bytes swizzleRgba4(const Image& im)
{
    Bytes out;
    out.reserve((size_t)im.w * im.h * 2);
    for (int ty = 0; ty < im.h / 8; ++ty)
        for (int tx = 0; tx < im.w / 8; ++tx)
        {
            uint8_t tile[128];
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                {
                    int srcRow = im.h - 1 - (ty * 8 + y);  // flipped top to bottom
                    const uint8_t* px = &im.px[((size_t)srcRow * im.w + (tx * 8 + x)) * 4];
                    int r = px[0], gg = px[1], b = px[2], a = px[3];
                    int o = kSwizzle[y * 8 + x] * 2;
                    tile[o] = (uint8_t)((a >> 4) | (b & 0xF0));
                    tile[o + 1] = (uint8_t)((gg >> 4) | (r & 0xF0));
                }
            out.insert(out.end(), tile, tile + 128);
        }
    return out;
}

void buildGltfLike(const Clump& clump, const SKB& anim, const std::vector<Image>& texImages, const Place& place,
                   const std::vector<Part>& parts, GltfLike& g, Report& rep)
{
    Rot3 rm;
    V4 rootQ;
    viewRot(kCarYawDeg * (3.141592653589793 / 180.0), kCarPitchDeg * (3.141592653589793 / 180.0), rm, rootQ);
    size_t n = clump.hanim.size();
    std::vector<int> parents = hanimParents(clump.hanim);
    // Textures: halved to 128, one material each.
    for (size_t i = 0; i < clump.textures.size(); ++i)
    {
        GTexture t;
        t.name = clump.textures[i];
        const Image& im = texImages[i];
        Image small = im.w > 128 ? downscale(im, 128, 128) : im;
        t.w = small.w;
        t.h = small.h;
        t.pixels = swizzleRgba4(small);
        g.textures.push_back(std::move(t));
    }
    Pose rest = anim.eval(0.0);
    g.nodes.resize(1 + n);
    {
        GNode& r = g.nodes[0];
        r.name = "banner_root";
        r.hasT = r.hasR = r.hasS = true;
        for (int k = 0; k < 3; ++k)
        {
            r.t[k] = place.offset[k];
            r.s[k] = place.scale;
        }
        for (int k = 0; k < 4; ++k)
            r.r[k] = rootQ[k];
    }
    for (size_t i = 0; i < n; ++i)
    {
        GNode& nd = g.nodes[1 + i];
        char nm[32];
        std::snprintf(nm, sizeof nm, "bone%02d", (int)i);
        nd.name = nm;
        V4 q = qnorm(rest[i].q);
        nd.hasT = nd.hasR = true;
        for (int k = 0; k < 4; ++k)
            nd.r[k] = q[k];
        for (int k = 0; k < 3; ++k)
            nd.t[k] = rest[i].t[k];
    }
    for (size_t i = 0; i < n; ++i)
        g.nodes[parents[i] < 0 ? 0 : 1 + parents[i]].children.push_back(1 + (int)i);
    for (size_t pi = 0; pi < parts.size(); ++pi)
    {
        const Part& part = parts[pi];
        GMesh gm;
        char nm[64];
        std::snprintf(nm, sizeof nm, "bone%02d_%s", part.bone, clump.textures[part.material].c_str());
        gm.name = nm;
        gm.part = (int)pi;
        g.meshes.push_back(gm);
        GNode& bn = g.nodes[1 + part.bone];
        int meshIndex = (int)g.meshes.size() - 1;
        if (bn.mesh < 0)
            bn.mesh = meshIndex;
        else if (bn.mesh != meshIndex)
        {
            GNode extra;
            std::snprintf(nm, sizeof nm, "bone%02d_m%d", part.bone, part.material);
            extra.name = nm;
            extra.mesh = meshIndex;
            g.nodes.push_back(extra);
            g.nodes[1 + part.bone].children.push_back((int)g.nodes.size() - 1);
        }
    }
    // Animation: the bones' rotations and translations, sampled at 60 Hz.
    const int fps = 60;
    int steps = std::max(2, (int)std::nearbyint(anim.duration() * fps) + 1);
    std::vector<double> times(steps);
    for (int i = 0; i < steps; ++i)
        times[i] = anim.duration() * i / (steps - 1);
    std::vector<Pose> samples;
    for (double t : times)
        samples.push_back(anim.eval(t));
    g.duration = anim.duration();
    for (double t : times)
        g.times.push_back((float)t);
    int animated = 0;
    for (size_t i = 0; i < n; ++i)
    {
        std::vector<V4> qs;
        V4 prev{};
        bool havePrev = false;
        for (auto& s : samples)
        {
            V4 q = qnorm(s[i].q);
            if (havePrev)
            {
                PSum d;
                for (int k = 0; k < 4; ++k)
                    d.add(q[k] * prev[k]);
                if (d.result() < 0)
                    for (double& v : q)
                        v = -v;
            }
            qs.push_back(q);
            prev = q;
            havePrev = true;
        }
        std::vector<V3> ts;
        for (auto& s : samples)
            ts.push_back(s[i].t);
        auto isConst = [](const auto& vals, int dim) {
            for (const auto& v : vals)
            {
                double m = 0;
                for (int k = 0; k < dim; ++k)
                    m = std::max(m, std::fabs(v[k] - vals[0][k]));
                if (!(m < 1e-4))
                    return false;
            }
            return true;
        };
        if (!isConst(qs, 4))
        {
            GChannel c;
            c.node = 1 + (int)i;
            c.rotation = true;
            for (auto& q : qs)
                c.values.push_back({(float)q[0], (float)q[1], (float)q[2], (float)q[3]});
            g.channels.push_back(std::move(c));
            ++animated;
        }
        if (!isConst(ts, 3))
        {
            GChannel c;
            c.node = 1 + (int)i;
            c.rotation = false;
            for (auto& t : ts)
                c.values.push_back({(float)t[0], (float)t[1], (float)t[2], 0.0f});
            g.channels.push_back(std::move(c));
            ++animated;
        }
    }
    g.animatedChannels = animated;
    rep.log("glTF: rigid parts on the bones (frame 0 = the game's skin), %d meshes, %d nodes, %d animation samples "
            "(%d Hz) over %.3f s, %d animated channels of %d",
            (int)g.meshes.size(), (int)g.nodes.size(), steps, fps, anim.duration(), animated, (int)(2 * n));
}

// =============================================================================================
// cgfx_data_positions()
// =============================================================================================
std::vector<DataPos> cgfxDataPositions(const Bytes& b)
{
    auto i32 = [&](size_t o) -> int32_t {
        if (o + 4 > b.size())
            fail("offset 0x%zx outside the CGFX", o);
        return rdi32(&b[o]);
    };
    auto rel = [&](size_t o) -> size_t {
        int32_t v = i32(o);
        return v ? o + (size_t)(int64_t)v : 0;
    };
    auto entries = [&](size_t o) {
        std::vector<std::pair<std::string, size_t>> out;
        size_t d = rel(o + 4);
        int n = d ? i32(o) : 0;
        for (int k = 0; k < n; ++k)
        {
            size_t node = d + 12 + 16 * (size_t)(k + 1);
            size_t name = rel(node + 8);
            size_t e = name;
            while (e < b.size() && b[e])
                ++e;
            out.push_back({std::string(reinterpret_cast<const char*>(&b[name]), e - name), rel(node + 12)});
        }
        return out;
    };
    if (b.size() < 0x30 || std::memcmp(&b[0], "CGFX", 4) || std::memcmp(&b[0x14], "DATA", 4))
        fail("not a CGFX");
    std::vector<DataPos> found;
    for (auto& e : entries(0x24))
    {
        if ((uint32_t)i32(e.second) != 0x20000011u)
            continue;
        size_t img = rel(e.second + 56);
        found.push_back({"texture", e.first, rel(img + 12), (size_t)i32(img + 8)});
    }
    for (auto& s : entries(0x2C))
        for (auto& e : entries(s.second + 24))
            found.push_back({"lookup table", e.first, rel(e.second + 16), (size_t)i32(e.second + 12)});
    for (auto& d : found)
        if (!d.pos || d.pos + d.len > b.size())
            fail("%s %s: data outside the CGFX", d.kind.c_str(), d.name.c_str());
    return found;
}
}  // namespace bm
