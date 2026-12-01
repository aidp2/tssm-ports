#include <cstdlib>
// tssm_ciatest SOURCE.cia OUT.cia [--icon FILE.icn] [--banner FILE.bnr] [--version N] [--dump-exefs FILE]
//
// The host test of the banner maker's CIA rebuild (bmCia.cpp, the code the 3DS runs): reads the
// game's release .cia, swaps its icon and banner, writes the new .cia to OUT.cia, then reads
// OUT.cia back with the same reader and checks it (its NCCH hash against its own TMD, the
// ExeFS's files against the hashes in its header). Check it further with ctrtool; with no
// --icon and --banner the output must equal the source byte for byte.
#include <cstdio>
#include <fstream>

#include "bmCia.h"
#include "bmSha256.h"

namespace
{
struct FileSource : bm::ByteSource
{
    std::ifstream f;
    uint64_t n = 0;
    explicit FileSource(const char* path) : f(path, std::ios::binary)
    {
        if (!f)
            bm::fail("cannot open %s", path);
        f.seekg(0, std::ios::end);
        n = (uint64_t)f.tellg();
    }
    uint64_t size() override { return n; }
    bool read(uint64_t off, void* dst, size_t len) override
    {
        f.clear();
        f.seekg((std::streamoff)off);
        f.read(static_cast<char*>(dst), (std::streamsize)len);
        return (size_t)f.gcount() == len;
    }
};
struct FileSink : bm::ByteSink
{
    std::ofstream f;
    explicit FileSink(const char* path) : f(path, std::ios::binary)
    {
        if (!f)
            bm::fail("cannot write %s", path);
    }
    bool write(const void* d, size_t n) override
    {
        f.write(static_cast<const char*>(d), (std::streamsize)n);
        return (bool)f;
    }
};
bm::Bytes readAll(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        bm::fail("cannot open %s", path);
    return bm::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
void progress(void*, const char* what, uint64_t done, uint64_t total)
{
    if (done == total)
        std::printf("  %s: %llu bytes\n", what, (unsigned long long)total);
}
}  // namespace

int main(int argc, char** argv)
{
    try
    {
        const char *src = nullptr, *out = nullptr, *dump = nullptr;
        long version = -1;
        bm::Bytes icon, banner;
        for (int i = 1; i < argc; ++i)
        {
            std::string a = argv[i];
            if (a == "--icon" && i + 1 < argc)
                icon = readAll(argv[++i]);
            else if (a == "--banner" && i + 1 < argc)
                banner = readAll(argv[++i]);
            else if (a == "--version" && i + 1 < argc)
                version = std::strtol(argv[++i], nullptr, 0);
            else if (a == "--dump-exefs" && i + 1 < argc)
                dump = argv[++i];
            else if (!src)
                src = argv[i];
            else if (!out)
                out = argv[i];
            else
                bm::fail("too many arguments");
        }
        if (!src || !out)
        {
            std::fprintf(stderr, "usage: tssm_ciatest SOURCE.cia OUT.cia [--icon F.icn] [--banner F.bnr] [--dump-exefs FILE]\n");
            return 2;
        }
        FileSource in(src);
        bm::CiaRebuild r(in);
        std::printf("source: title %016llx version %u\n", (unsigned long long)r.titleId(), r.titleVersion());
        r.verifySource(progress, nullptr);
        r.setArt(icon, banner);
        if (version >= 0)
            r.setTitleVersion((uint16_t)version);
        r.prepare(progress, nullptr);
        std::printf("NCCH header signed again: %s\n", r.ncchResigned() ? "yes" : "no (left as it was)");
        if (dump)
        {
            bm::Bytes e = r.exeFsImage();
            FileSink d(dump);
            d.write(e.data(), e.size());
        }
        {
            FileSink o(out);
            r.emit(o, progress, nullptr);
        }
        std::printf("wrote %s: %llu bytes\n", out, (unsigned long long)r.outputSize());
        // Read it back.
        FileSource back(out);
        if (back.size() != r.outputSize())
            bm::fail("the file is %llu bytes, not %llu", (unsigned long long)back.size(),
                     (unsigned long long)r.outputSize());
        bm::CiaRebuild r2(back);
        r2.verifySource(progress, nullptr);
        bm::Bytes bi, bb;
        if (!r2.sourceExeFsFile("icon", bi) || !r2.sourceExeFsFile("banner", bb))
            bm::fail("the output has no icon or banner");
        uint8_t h[32], want[32];
        bm::Sha256::hash(bi.data(), bi.size(), h);
        r2.sourceExeFsHash("icon", want);
        if (std::memcmp(h, want, 32))
            bm::fail("the output's icon does not match its ExeFS hash");
        bm::Sha256::hash(bb.data(), bb.size(), h);
        r2.sourceExeFsHash("banner", want);
        if (std::memcmp(h, want, 32))
            bm::fail("the output's banner does not match its ExeFS hash");
        if ((!icon.empty() && bi != icon) || (!banner.empty() && bb != banner))
            bm::fail("the output's icon or banner is not the one given");
        std::printf("read back: title %016llx version %u, its own checks pass (icon %d bytes, banner %d bytes)\n",
                    (unsigned long long)r2.titleId(), r2.titleVersion(), (int)bi.size(), (int)bb.size());
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "tssm_ciatest: %s\n", e.what());
        return 1;
    }
}
