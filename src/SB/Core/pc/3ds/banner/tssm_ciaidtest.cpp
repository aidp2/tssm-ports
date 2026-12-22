// tssm_ciaidtest: the banner maker's CIA rebuild (bmCia.cpp) and its "Put back the standard
// look" run (bmRun.cpp) on a made-up .cia of the real layout: no game files, no real .cia.
//
// AM refuses a title whose content ID is the installed one's (0xC8E083FC): every run must give
// a new ID, the same banner made again and the standard look on a release included. And the
// new title must be whole: its sizes, hashes and versions, with the rest of the file as it was.
// Exit code 0 when every check passed.
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "bmCia.h"
#include "bmRun.h"
#include "bmSha256.h"

namespace
{
int sChecks, sFailed;

void Check(bool ok, const char* what)
{
    ++sChecks;
    if (!ok)
        ++sFailed;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct MemSource : bm::ByteSource
{
    const bm::Bytes& b;
    explicit MemSource(const bm::Bytes& bytes) : b(bytes) {}
    uint64_t size() override { return b.size(); }
    bool read(uint64_t off, void* dst, size_t n) override
    {
        if (off + n > b.size())
            return false;
        std::memcpy(dst, b.data() + off, n);
        return true;
    }
};
struct MemSink : bm::ByteSink
{
    bm::Bytes b;
    bool write(const void* d, size_t n) override
    {
        const uint8_t* p = static_cast<const uint8_t*>(d);
        b.insert(b.end(), p, p + n);
        return true;
    }
};

void Le(bm::Bytes& b, size_t at, uint64_t v, int n)
{
    for (int i = 0; i < n; ++i)
        b[at + i] = (uint8_t)(v >> (8 * i));
}
void Be(bm::Bytes& b, size_t at, uint64_t v, int n)
{
    for (int i = 0; i < n; ++i)
        b[at + i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}
uint64_t RdBe(const bm::Bytes& b, size_t at, int n)
{
    uint64_t v = 0;
    for (int i = 0; i < n; ++i)
        v = v << 8 | b[at + i];
    return v;
}

// The sections, as makerom lays a one-content .cia out.
const size_t kCert = 0x2040, kTicket = kCert + 0xA00, kTmd = kTicket + 0x380;
const size_t kTmdSize = 0x140 + 0xC4 + 0x24 * 64 + 0x30;
const size_t kContent = kTmd + ((kTmdSize + 63) & ~(size_t)63);
const size_t kExeFs = 0xA00, kTicketVer = kTicket + 0x140 + 0xA6;
const size_t kTmdVer = kTmd + 0x140 + 0x9C, kInfoHash = kTmd + 0x140 + 0xA4, kInfo = kTmd + 0x140 + 0xC4;
const size_t kChunk = kInfo + 0x24 * 64;
const uint16_t kRelease = 154;  // 0.9.10
const uint32_t kReleaseId = 0x27B374BF;
const uint64_t kTitle = 0x000400000F755300ull;

void PutHashes(bm::Bytes& b, size_t contentSize)
{
    bm::Sha256::hash(&b[kContent], contentSize, &b[kChunk + 0x10]);
    bm::Sha256::hash(&b[kChunk], 0x30, &b[kInfo + 4]);
    bm::Sha256::hash(&b[kInfo], 0x24 * 64, &b[kInfoHash]);
}

bm::Bytes Release(uint32_t id)
{
    struct { const char* name; size_t size; } files[] = {{".code", 0x1234}, {"banner", 0x456}, {"icon", 0x36C0}, {"logo", 0x200}};
    bm::Bytes ex(0x200, 0);
    int i = 0;
    for (auto& f : files)
    {
        const size_t at = ex.size();
        ex.resize(at + ((f.size + 0x1FF) & ~(size_t)0x1FF), 0);
        for (size_t k = 0; k < f.size; ++k)
            ex[at + k] = (uint8_t)(k * 7 + i * 31 + (k >> 8));
        std::memcpy(&ex[i * 16], f.name, std::strlen(f.name));
        Le(ex, i * 16 + 8, at - 0x200, 4);
        Le(ex, i * 16 + 12, f.size, 4);
        bm::Sha256::hash(&ex[at], f.size, &ex[0x200 - (i + 1) * 0x20]);
        ++i;
    }
    const size_t rom = (kExeFs + ex.size() + 0xFFF) & ~(size_t)0xFFF, content = rom + 0x2000;
    bm::Bytes b(kContent + content + 0x3AC0, 0);
    Le(b, 0, 0x2020, 4), Le(b, 8, 0xA00, 4), Le(b, 12, 0x350, 4), Le(b, 16, kTmdSize, 4), Le(b, 20, 0x3AC0, 4);
    Le(b, 24, content, 8);
    for (size_t k = kCert; k < kCert + 0xA00; ++k)
        b[k] = (uint8_t)(k * 13);
    Be(b, kTicket, 0x10004, 4), Be(b, kTicket + 0x140 + 0x9C, kTitle, 8), Be(b, kTicketVer, kRelease, 2);
    Be(b, kTmd, 0x10004, 4), Be(b, kTmd + 0x140 + 0x4C, kTitle, 8), Be(b, kTmdVer, kRelease, 2);
    Be(b, kTmdVer + 2, 1, 2);
    Be(b, kInfo + 2, 1, 2);
    Be(b, kChunk, id, 4), Be(b, kChunk + 8, content, 8);
    const size_t n = kContent;
    std::memcpy(&b[n + 0x100], "NCCH", 4);
    Le(b, n + 0x104, content / 0x200, 4);
    b[n + 0x18F] = 4;
    Le(b, n + 0x1A0, kExeFs / 0x200, 4), Le(b, n + 0x1A4, ex.size() / 0x200, 4), Le(b, n + 0x1A8, 1, 4);
    Le(b, n + 0x1B0, rom / 0x200, 4), Le(b, n + 0x1B4, 0x2000 / 0x200, 4);
    bm::Sha256::hash(ex.data(), 0x200, &b[n + 0x1C0]);
    std::memcpy(&b[n + kExeFs], ex.data(), ex.size());
    for (size_t k = 0; k < 0x2000; ++k)
        b[n + rom + k] = (uint8_t)(k * 3);
    for (size_t k = 0; k < 0x3AC0; ++k)
        b[n + content + k] = (uint8_t)(k * 5);
    PutHashes(b, content);
    return b;
}

// One run: `version` < 0 leaves the source's.
bm::Bytes Run(const bm::Bytes& src, const bm::Bytes& icon, const bm::Bytes& banner, int version)
{
    MemSource in(src);
    bm::CiaRebuild r(in);
    r.verifySource(nullptr, nullptr);
    r.setArt(icon, banner);
    if (version >= 0)
        r.setTitleVersion((uint16_t)version);
    r.prepare(nullptr, nullptr);
    MemSink out;
    r.emit(out, nullptr, nullptr);
    if (out.b.size() != r.outputSize())
        bm::fail("the run gave %d bytes, not %d", (int)out.b.size(), (int)r.outputSize());
    return out.b;
}
uint32_t IdOf(const bm::Bytes& cia)
{
    return (uint32_t)RdBe(cia, kChunk, 4);
}

// The file's own numbers and hashes, read here and by the maker's reader.
bool Whole(const bm::Bytes& cia, uint16_t version)
{
    const size_t content = (size_t)RdBe(cia, kChunk + 8, 8);
    uint64_t header = 0;
    for (int i = 7; i >= 0; --i)
        header = header << 8 | cia[24 + i];
    if (header != content || cia.size() != kContent + content + 0x3AC0)
        return false;
    bm::Bytes want = cia;
    PutHashes(want, content);
    if (want != cia || RdBe(cia, kTmdVer, 2) != version || RdBe(cia, kTicketVer, 2) != version)
        return false;
    MemSource s(cia);
    bm::CiaRebuild r(s);
    r.verifySource(nullptr, nullptr);
    return r.titleId() == kTitle && r.titleVersion() == version;
}
// Equal but for what a new version and content ID change: both versions, the ID and the two
// hashes over it.
bool SameButForId(bm::Bytes a, bm::Bytes b)
{
    for (bm::Bytes* p : {&a, &b})
    {
        Be(*p, kTicketVer, 0, 2), Be(*p, kTmdVer, 0, 2), Be(*p, kChunk, 0, 4);
        std::memset(&(*p)[kInfo + 4], 0, 32);
        std::memset(&(*p)[kInfoHash], 0, 32);
    }
    return a == b;
}

// The console's "Put back the standard look" (bmRun.cpp), over an installed `installed`.
struct StandardHost : bm::MakerHost
{
    MemSink sink;
    std::string iconSha, bannerSha;
    void say(const char*) override {}
    void progress(const char*, uint64_t, uint64_t) override {}
    bm::ByteSink* beginInstall(std::string&) override { return &sink; }
    bool finishInstall(bm::ByteSink*, std::string&) override { return true; }
    void cancelInstall(bm::ByteSink*) override {}
    bool packedArt(const char* what, char hex[65]) override
    {
        std::memcpy(hex, (std::strcmp(what, "icon") ? bannerSha : iconSha).c_str(), 65);
        return true;
    }
};
bm::Bytes Standard(const std::string& path, const bm::Bytes& release, uint16_t installed)
{
    StandardHost host;
    MemSource in(release);
    bm::CiaRebuild r(in);
    uint8_t h[32];
    char hex[65];
    r.sourceExeFsHash("icon", h), bm::toHex(h, 32, hex), host.iconSha = hex;
    r.sourceExeFsHash("banner", h), bm::toHex(h, 32, hex), host.bannerSha = hex;
    bm::MakerJob job;
    job.mode = bm::MakerJob::Standard;
    job.ciaCandidates.push_back(path);
    job.titleId = kTitle;
    job.sourceVersion = kRelease;
    job.titleVersion = installed;
    const bm::MakerResult res = bm::runMaker(job, host);
    if (!res.ok)
        bm::fail("the standard look: %s", res.message.c_str());
    return host.sink.b;
}
}  // namespace

int main()
{
    try
    {
        const bm::Bytes release = Release(kReleaseId), none;
        bm::Bytes icon(0x36C0), banner(0x4321), banner2(0x4321);
        for (size_t i = 0; i < icon.size(); ++i)
            icon[i] = (uint8_t)(i * 11);
        for (size_t i = 0; i < banner.size(); ++i)
            banner[i] = (uint8_t)(i * 17), banner2[i] = (uint8_t)(i * 19);

        Check(Whole(release, kRelease), "the made-up release is whole");
        Check(Run(release, none, none, -1) == release, "with nothing changed the release comes back byte for byte");

        // Make my banner three times with the same settings.
        const bm::Bytes one = Run(release, icon, banner, kRelease + 1), two = Run(release, icon, banner, kRelease + 2),
                        three = Run(release, icon, banner, kRelease + 3);
        Check(IdOf(one) != kReleaseId, "the first make does not have the release's content ID");
        Check(IdOf(two) != IdOf(one), "the same banner made again has another content ID");
        Check(IdOf(three) != IdOf(two) && IdOf(three) != IdOf(one) && IdOf(three) != kReleaseId,
              "and a third time another one again");
        Check(Whole(one, kRelease + 1) && Whole(two, kRelease + 2) && Whole(three, kRelease + 3),
              "all three are whole: sizes, hashes, title ID, versions");
        Check(SameButForId(one, two) && SameButForId(two, three), "they differ in the version, the ID and its hashes alone");
        const bm::Bytes other = Run(release, icon, banner2, kRelease + 2);
        Check(Whole(other, kRelease + 2) && IdOf(other) != IdOf(one), "another banner over the first has another ID");

        // A title 0.9.10 and older made has its content hash's first 4 bytes as its ID.
        Check(IdOf(two) != (uint32_t)RdBe(two, kChunk + 0x10, 4), "the same banner over one 0.9.10 made has another ID");

        // The standard look: on a fresh install, twice, and back over a made banner.
        const std::string path = "tssm_ciaidtest.cia";
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f || std::fwrite(release.data(), 1, release.size(), f) != release.size())
            bm::fail("cannot write %s", path.c_str());
        std::fclose(f);
        const bm::Bytes s1 = Standard(path, release, kRelease), s2 = Standard(path, release, kRelease + 1),
                        s3 = Standard(path, release, kRelease + 2);
        std::remove(path.c_str());
        Check(IdOf(s1) != kReleaseId, "the standard look on a release does not keep the release's ID");
        Check(IdOf(s2) != IdOf(s1) && IdOf(s3) != IdOf(s2) && IdOf(s2) != kReleaseId && IdOf(s3) != kReleaseId,
              "put back again, and again, it has another ID each time");
        Check(Whole(s1, kRelease + 1) && Whole(s2, kRelease + 2), "the standard look is whole");
        Check(SameButForId(s1, release) && SameButForId(s2, release), "and is the release in everything else");

        // The updater over a made title (i3DSBannerInstallCiaAs): the release as it is, one version up.
        const bm::Bytes up = Run(release, none, none, kRelease + 4);
        Check(Whole(up, kRelease + 4) && SameButForId(up, release) && IdOf(up) != kReleaseId && IdOf(up) != IdOf(three),
              "an update put in over a made title has an ID of its own");

        // Many runs: no version's ID comes back, whatever was made in between.
        {
            std::vector<uint32_t> ids;
            for (int v = kRelease + 1; v <= kRelease + 1500; ++v)
                ids.push_back(IdOf(Run(release, v % 3 ? icon : none, v % 3 ? banner : none, v)));
            ids.push_back(IdOf(Run(release, icon, banner, 0xFFFF)));
            std::sort(ids.begin(), ids.end());
            Check(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "1501 runs, 1501 IDs");
        }

        // A release that has by chance the very ID its new title would get.
        const bm::Bytes chance = Release(IdOf(two));
        const bm::Bytes made = Run(chance, icon, banner, kRelease + 2);
        Check(IdOf(made) != IdOf(chance) && (IdOf(made) & 0xFFFF) == kRelease + 2 && Whole(made, kRelease + 2),
              "a release with the new title's own ID: another ID, the version still in it");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL  %s\n", e.what());
        ++sFailed;
    }
    std::printf("tssm_ciaidtest: %d checks, %d failed\n", sChecks, sFailed);
    return sFailed ? 1 : 0;
}
