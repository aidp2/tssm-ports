#include "bmHip.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace bm
{
std::string lowerStr(const std::string& s)
{
    std::string r = s;
    for (char& c : r)
        c = (char)std::tolower((unsigned char)c);
    return r;
}

std::string findFile(const std::string& game, const std::string& rel)
{
    namespace fs = std::filesystem;
    fs::path cur = game;
    size_t pos = 0;
    while (pos <= rel.size())
    {
        size_t e = rel.find('/', pos);
        if (e == std::string::npos)
            e = rel.size();
        std::string part = rel.substr(pos, e - pos);
        pos = e + 1;
        std::string want = lowerStr(part);
        bool found = false;
        std::error_code ec;
        for (fs::directory_iterator it(cur, ec), end; !ec && it != end; it.increment(ec))
        {
            if (lowerStr(it->path().filename().string()) == want)
            {
                cur = it->path();
                found = true;
                break;
            }
        }
        if (!found)
            fail("not found in the game files: %s (looked in %s)", rel.c_str(), cur.string().c_str());
    }
    return cur.string();
}

namespace
{
bool readAt(std::ifstream& f, uint64_t pos, uint8_t* dst, size_t n)
{
    f.clear();
    f.seekg((std::streamoff)pos);
    f.read(reinterpret_cast<char*>(dst), (std::streamsize)n);
    return (size_t)f.gcount() == n;
}
}  // namespace

Package::Package(const std::string& path) : path_(path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        fail("cannot open %s", path.c_str());
    f.seekg(0, std::ios::end);
    uint64_t total = (uint64_t)f.tellg();
    uint8_t magic[4];
    if (!readAt(f, 0, magic, 4) || std::memcmp(magic, "HIPA", 4) != 0)
        fail("%s is not a HIP/HOP package", path.c_str());

    // Walk the chunks as the script's walk() does: HIPA is entered as if it were a sibling
    // sequence, PACK/DICT/ATOC/LTOC/STRM are entered, AHDR makes an asset (its ADBG child the
    // name), everything else (the data chunks) is skipped by its size.
    struct Frame { uint64_t o, end; };
    std::vector<Frame> stack;
    stack.push_back({0, total});
    while (!stack.empty())
    {
        Frame& fr = stack.back();
        if (fr.o + 8 > fr.end)
        {
            stack.pop_back();
            continue;
        }
        uint8_t h[8];
        if (!readAt(f, fr.o, h, 8))
        {
            stack.pop_back();
            continue;
        }
        uint32_t size = rdbe32(h + 4);
        uint64_t body = fr.o + 8;
        if (!std::memcmp(h, "HIPA", 4))
        {
            fr.o += 8;
            continue;
        }
        fr.o = body + size;
        if (!std::memcmp(h, "PACK", 4) || !std::memcmp(h, "DICT", 4) || !std::memcmp(h, "ATOC", 4) ||
            !std::memcmp(h, "LTOC", 4) || !std::memcmp(h, "STRM", 4))
        {
            stack.push_back({body, body + size});
        }
        else if (!std::memcmp(h, "AHDR", 4))
        {
            uint8_t a[24 + 12 + 256];
            size_t want = sizeof a;
            if (body + want > total)
                want = (size_t)(total - body);
            if (want < 24)
                continue;
            readAt(f, body, a, want);
            Asset as;
            as.id = rdbe32(a);
            std::memcpy(as.type, a + 4, 4);
            as.off = rdbe32(a + 8);
            as.size = (int32_t)rdbe32(a + 12);
            if (want >= 24 + 12 && !std::memcmp(a + 24, "ADBG", 4))
            {
                size_t n = 24 + 12;
                size_t e = n;
                while (e < want && a[e])
                    ++e;
                as.name.assign(reinterpret_cast<char*>(a) + n, e - n);
            }
            byid_[as.id] = assets_.size();
            byname_.emplace(lowerStr(as.name), assets_.size());
            assets_.push_back(as);
        }
    }
}

const Asset* Package::byId(uint32_t id) const
{
    auto it = byid_.find(id);
    return it == byid_.end() ? nullptr : &assets_[it->second];
}

const Asset* Package::byName(const std::string& lowerName) const
{
    auto it = byname_.find(lowerName);
    return it == byname_.end() ? nullptr : &assets_[it->second];
}

Bytes Package::readPrefix(const Asset& a, size_t n) const
{
    std::ifstream f(path_, std::ios::binary);
    size_t want = std::min<size_t>(n, a.size > 0 ? (size_t)a.size : 0);
    Bytes b(want);
    if (want && !readAt(f, a.off, b.data(), want))
        fail("%s: asset %08X is cut short", path_.c_str(), a.id);
    return b;
}

Bytes Package::readRange(const Asset& a, uint64_t off, size_t n) const
{
    if (a.size < 0 || off > (uint64_t)a.size || n > (uint64_t)a.size - off)
        fail("%s: asset %08X: %zu bytes at %llu are outside it", path_.c_str(), a.id, n, (unsigned long long)off);
    std::ifstream f(path_, std::ios::binary);
    Bytes b(n);
    if (n && !readAt(f, (uint64_t)a.off + off, b.data(), n))
        fail("%s: asset %08X is cut short", path_.c_str(), a.id);
    return b;
}

Bytes Package::read(const Asset& a) const
{
    return readPrefix(a, a.size > 0 ? (size_t)a.size : 0);
}
}  // namespace bm
