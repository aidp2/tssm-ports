#include "bmCia.h"

#include <algorithm>

#include "bmRsa.h"
#include "bmSha256.h"
#include "bmNcchKey.inc"

namespace bm
{
namespace
{
uint64_t align(uint64_t v, uint64_t a)
{
    return (v + a - 1) / a * a;
}
uint16_t be16(const uint8_t* p)
{
    return rdbe16(p);
}
uint32_t be32(const uint8_t* p)
{
    return rdbe32(p);
}
uint64_t be64(const uint8_t* p)
{
    return ((uint64_t)rdbe32(p) << 32) | rdbe32(p + 4);
}
void putle32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}
void putle64(uint8_t* p, uint64_t v)
{
    putle32(p, (uint32_t)v);
    putle32(p + 4, (uint32_t)(v >> 32));
}
void putbe16(uint8_t* p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v;
}
void putbe32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}
void putbe64(uint8_t* p, uint64_t v)
{
    for (int i = 0; i < 8; ++i)
        p[i] = (uint8_t)(v >> (56 - 8 * i));
}

const uint32_t kUnit = 0x200;  // NCCH media unit
const uint32_t kSmdhSize = 0x36C0;
const uint32_t kMetaIconOff = 0x400;

size_t sigBlock(uint32_t type)
{
    switch (type)
    {
    case 0x10000:
    case 0x10003:
        return 4 + 0x200 + 0x3C;
    case 0x10001:
    case 0x10004:
        return 4 + 0x100 + 0x3C;
    case 0x10002:
    case 0x10005:
        return 4 + 0x3C + 0x40;
    default:
        return 0;
    }
}

bool hashEach(void* c, const uint8_t* p, size_t n)
{
    static_cast<Sha256*>(c)->update(p, n);
    return true;
}
bool sinkEach(void* c, const uint8_t* p, size_t n)
{
    return static_cast<ByteSink*>(c)->write(p, n);
}
}  // namespace

CiaRebuild::CiaRebuild(ByteSource& src) : src_(src)
{
    ciaHeader_.resize(0x2020);
    if (src_.size() < 0x2020 || !src_.read(0, ciaHeader_.data(), ciaHeader_.size()))
        fail("the file is too short to be a .cia");
    const uint8_t* h = ciaHeader_.data();
    hdrSize_ = rd32(h);
    uint16_t type = rd16(h + 4), ver = rd16(h + 6);
    certSize_ = rd32(h + 8), ticketSize_ = rd32(h + 12), tmdSize_ = rd32(h + 16), metaSize_ = rd32(h + 20);
    contentSize_ = (uint64_t)rd32(h + 24) | ((uint64_t)rd32(h + 28) << 32);
    if (hdrSize_ != 0x2020 || type != 0 || ver != 0)
        fail("the file is not a normal .cia (header %#x, type %u, version %u)", hdrSize_, type, ver);
    certOff_ = align(hdrSize_, 64);
    ticketOff_ = certOff_ + align(certSize_, 64);
    tmdOff_ = ticketOff_ + align(ticketSize_, 64);
    contentOff_ = tmdOff_ + align(tmdSize_, 64);
    metaOff_ = contentOff_ + align(contentSize_, 64);
    uint64_t end = metaOff_ + metaSize_;
    if (src_.size() < end)
        fail("the .cia is cut short (%llu of %llu bytes)", (unsigned long long)src_.size(), (unsigned long long)end);
    if (tmdSize_ < 0x200 || tmdSize_ > 0x10000)
        fail("the .cia's title metadata has a strange size");

    tmd_.resize(tmdSize_);
    if (!src_.read(tmdOff_, tmd_.data(), tmd_.size()))
        fail("cannot read the .cia's title metadata");
    size_t sb = sigBlock(be32(tmd_.data()));
    if (!sb)
        fail("the .cia's title metadata has an unknown signature type");
    tmdHdr_ = sb;
    if (tmdSize_ < tmdHdr_ + 0xC4 + 0x900 + 0x30)
        fail("the .cia's title metadata is too short");
    const uint8_t* th = tmd_.data() + tmdHdr_;
    titleId_ = be64(th + 0x4C);
    titleVersion_ = be16(th + 0x9C);
    uint16_t count = be16(th + 0x9E);
    if (count != 1)
        fail("the .cia has %u contents; only one is handled", count);
    const uint8_t* chunk = th + 0xC4 + 0x900;
    if (be16(chunk + 4) != 0 || (be16(chunk + 6) & 1))
        fail("the .cia's content is not content 0, or is encrypted");
    if (be64(chunk + 8) != contentSize_)
        fail("the .cia's header and title metadata disagree on the content's size");

    ncchHeader_.resize(0x200);
    if (!src_.read(contentOff_, ncchHeader_.data(), 0x200) || std::memcmp(&ncchHeader_[0x100], "NCCH", 4) != 0)
        fail("the .cia's content is not an NCCH");
    const uint8_t* n = ncchHeader_.data();
    if (!(n[0x188 + 7] & 4))
        fail("the .cia's content is encrypted (it needs a NoCrypto build; the game's own .cia is one)");
    if (rd32(n + 0x190) != 0 || rd32(n + 0x198) != 0 || rd32(n + 0x19C) != 0)
        fail("the .cia has a plain or logo region; not handled");
    exefsOff_ = (uint64_t)rd32(n + 0x1A0) * kUnit;
    exefsSize_ = (uint64_t)rd32(n + 0x1A4) * kUnit;
    romfsOff_ = (uint64_t)rd32(n + 0x1B0) * kUnit;
    romfsSize_ = (uint64_t)rd32(n + 0x1B4) * kUnit;
    if (exefsOff_ < 0x200 || exefsSize_ < 0x200 || romfsOff_ < exefsOff_ + exefsSize_ ||
        romfsOff_ + romfsSize_ > contentSize_ || rd32(n + 0x1A8) != 1)
        fail("the .cia's NCCH layout is not the usual one");
    if (rd32(n + 0x104) * (uint64_t)kUnit != contentSize_)
        fail("the NCCH's size and the CIA's content size differ");

    Bytes eh(0x200);
    if (!src_.read(contentOff_ + exefsOff_, eh.data(), 0x200))
        fail("cannot read the ExeFS header");
    for (int i = 0; i < 10; ++i)
    {
        const uint8_t* e = eh.data() + i * 16;
        if (!e[0])
            break;
        File f;
        std::memset(&f, 0, sizeof f);
        std::memcpy(f.name, e, 8);
        f.name[8] = 0;
        f.off = rd32(e + 8);
        f.size = rd32(e + 12);
        std::memcpy(f.hash, eh.data() + 0x200 - (i + 1) * 0x20, 32);
        if ((uint64_t)f.off + f.size + 0x200 > exefsSize_)
            fail("ExeFS file %s runs past the ExeFS", f.name);
        files_.push_back(f);
    }
    if (files_.empty())
        fail("the ExeFS has no files");
}

bool CiaRebuild::sourceExeFsFile(const char* name, Bytes& out)
{
    for (const File& f : files_)
        if (std::strcmp(f.name, name) == 0)
        {
            out.resize(f.size);
            return src_.read(contentOff_ + exefsOff_ + 0x200 + f.off, out.data(), f.size);
        }
    return false;
}

bool CiaRebuild::sourceExeFsHash(const char* name, uint8_t out[32])
{
    for (const File& f : files_)
        if (std::strcmp(f.name, name) == 0)
        {
            std::memcpy(out, f.hash, 32);
            return true;
        }
    return false;
}

void CiaRebuild::setArt(const Bytes& icon, const Bytes& banner)
{
    if (!icon.empty() && icon.size() != kSmdhSize)
        fail("the icon is %d bytes; an SMDH is %d", (int)icon.size(), (int)kSmdhSize);
    if (banner.size() > 0x200000)
        fail("the banner is too big");
    newIcon_ = icon;
    newBanner_ = banner;
    prepared_ = false;
}

void CiaRebuild::layout()
{
    // The ExeFS: its files in the source's order, each on a 0x200 boundary after the header.
    nfiles_ = files_;
    uint32_t off = 0;
    Bytes eh(0x200, 0);
    for (size_t i = 0; i < nfiles_.size(); ++i)
    {
        File& f = nfiles_[i];
        const Bytes* repl = std::strcmp(f.name, "icon") == 0 && !newIcon_.empty()       ? &newIcon_
                            : std::strcmp(f.name, "banner") == 0 && !newBanner_.empty() ? &newBanner_
                                                                                        : nullptr;
        if (repl)
        {
            f.size = (uint32_t)repl->size();
            Sha256::hash(repl->data(), repl->size(), f.hash);
        }
        f.off = off;
        off += (uint32_t)align(f.size, kUnit);
        uint8_t* e = eh.data() + i * 16;
        std::memcpy(e, f.name, std::strlen(f.name));
        putle32(e + 8, f.off);
        putle32(e + 12, f.size);
        std::memcpy(eh.data() + 0x200 - (i + 1) * 0x20, f.hash, 32);
    }
    newExeFsHeader_ = eh;
    newExefsSize_ = align(0x200 + (uint64_t)off, kUnit);
    newRomfsOff_ = romfsSize_ ? align(exefsOff_ + newExefsSize_, 0x1000) : exefsOff_ + newExefsSize_;
    newContentSize_ = newRomfsOff_ + romfsSize_;

    newNcchHeader_ = ncchHeader_;
    uint8_t* n = newNcchHeader_.data();
    putle32(n + 0x104, (uint32_t)(newContentSize_ / kUnit));
    putle32(n + 0x1A4, (uint32_t)(newExefsSize_ / kUnit));
    putle32(n + 0x1B0, (uint32_t)(newRomfsOff_ / kUnit));
    Sha256::hash(eh.data(), 0x200, n + 0x1C0);  // the ExeFS superblock hash: its header

    // The header's signature: makerom's test key, when the access descriptor says that is the
    // key (its "NCCH Hdr RSA Modulus", 0x700 into the NCCH). Otherwise the old one stays.
    resigned_ = false;
    uint8_t mod[256];
    if (exefsOff_ >= 0x800 && src_.read(contentOff_ + 0x700, mod, sizeof mod) &&
        std::memcmp(mod, kNcchTestModulus, sizeof mod) == 0)
    {
        uint8_t digest[32];
        Sha256::hash(n + 0x100, 0x100, digest);
        rsaSignSha256(kNcchTestModulus, kNcchTestPrivateExponent, digest, n);
        resigned_ = true;
    }
}

void CiaRebuild::buildContent()
{
    contentSegs_.clear();
    auto mem = [&](const Bytes& b) {
        Seg s;
        s.kind = Seg::Mem, s.mem = b, s.len = b.size();
        contentSegs_.push_back(std::move(s));
    };
    auto srcSeg = [&](uint64_t off, uint64_t len) {
        if (!len)
            return;
        Seg s;
        s.kind = Seg::Src, s.off = off, s.len = len;
        contentSegs_.push_back(std::move(s));
    };
    auto zero = [&](uint64_t len) {
        if (!len)
            return;
        Seg s;
        s.kind = Seg::Zero, s.len = len;
        contentSegs_.push_back(std::move(s));
    };
    mem(newNcchHeader_);
    srcSeg(contentOff_ + 0x200, exefsOff_ - 0x200);  // the extended header and its access descriptor
    mem(newExeFsHeader_);
    uint64_t at = 0;
    for (const File& f : nfiles_)
    {
        const bool icon = std::strcmp(f.name, "icon") == 0 && !newIcon_.empty();
        const bool banner = std::strcmp(f.name, "banner") == 0 && !newBanner_.empty();
        if (icon)
            mem(newIcon_);
        else if (banner)
            mem(newBanner_);
        else
            for (const File& o : files_)  // the source's own file, found by name
                if (std::strcmp(o.name, f.name) == 0)
                    srcSeg(contentOff_ + exefsOff_ + 0x200 + o.off, o.size);
        zero(align(f.size, kUnit) - f.size);
        at += align(f.size, kUnit);
    }
    zero(newExefsSize_ - 0x200 - at);
    zero(newRomfsOff_ - (exefsOff_ + newExefsSize_));
    srcSeg(contentOff_ + romfsOff_, romfsSize_);
}

void CiaRebuild::run(const std::vector<Seg>& segs, ProgressFn fn, void* ctx, const char* what,
                     bool (*each)(void*, const uint8_t*, size_t), void* eachCtx)
{
    uint64_t total = 0, done = 0;
    for (const Seg& s : segs)
        total += s.len;
    std::vector<uint8_t> buf(64 * 1024);
    uint64_t lastReport = 0;
    if (fn)
        fn(ctx, what, 0, total);
    for (const Seg& s : segs)
    {
        if (s.kind == Seg::Mem)
        {
            if (!each(eachCtx, s.mem.data(), s.mem.size()))
                fail("writing stopped");
            done += s.len;
            continue;
        }
        for (uint64_t at = 0; at < s.len;)
        {
            size_t n = (size_t)std::min<uint64_t>(buf.size(), s.len - at);
            if (s.kind == Seg::Src)
            {
                if (!src_.read(s.off + at, buf.data(), n))
                    fail("cannot read the .cia (at %llu)", (unsigned long long)(s.off + at));
            }
            else
                std::memset(buf.data(), 0, n);
            if (!each(eachCtx, buf.data(), n))
                fail("writing stopped");
            at += n, done += n;
            if (fn && done - lastReport >= 256 * 1024)
                fn(ctx, what, done, total), lastReport = done;
        }
    }
    if (fn)
        fn(ctx, what, total, total);
}

void CiaRebuild::verifySource(ProgressFn fn, void* ctx)
{
    std::vector<Seg> segs(1);
    segs[0].kind = Seg::Src, segs[0].off = contentOff_, segs[0].len = contentSize_;
    Sha256 sha;
    run(segs, fn, ctx, "Checking the game's .cia", hashEach, &sha);
    uint8_t got[32];
    sha.final(got);
    if (std::memcmp(got, tmd_.data() + tmdHdr_ + 0xC4 + 0x900 + 0x10, 32) != 0)
        fail("the .cia is damaged: its content does not match its own title metadata");
    Bytes eh(0x200);
    src_.read(contentOff_ + exefsOff_, eh.data(), 0x200);
    uint8_t hh[32];
    Sha256::hash(eh.data(), 0x200, hh);
    if (std::memcmp(hh, ncchHeader_.data() + 0x1C0, 32) != 0)
        fail("the .cia's ExeFS does not match its NCCH header");
}

void CiaRebuild::prepare(ProgressFn fn, void* ctx)
{
    layout();
    buildContent();
    uint64_t total = 0;
    for (const Seg& s : contentSegs_)
        total += s.len;
    if (total != newContentSize_)
        fail("internal: the new content is %llu bytes, not %llu", (unsigned long long)total,
             (unsigned long long)newContentSize_);
    Sha256 sha;
    run(contentSegs_, fn, ctx, "Preparing your title", hashEach, &sha);
    uint8_t digest[32];
    sha.final(digest);

    newTmd_ = tmd_;
    uint8_t* th = newTmd_.data() + tmdHdr_;
    uint8_t* info = th + 0xC4;
    uint8_t* chunk = info + 0x900;
    putbe64(chunk + 8, newContentSize_);
    // Every new title gets a content ID of its own. The installed title's content file is
    // named by its ID and is open while the game runs, so AM refuses (0xC8E083FC) a stream
    // with the same ID; FBI, run as another program, takes the same file. The content alone
    // does not tell two titles apart: the same banner made twice, or the standard look put
    // back twice, is the same content. The title version does, since every run counts it up:
    // it is the ID's low half, so no two versions share an ID. The other half is not from the
    // hash's first bytes, which are the ID a title made by 0.9.10 or older has.
    const bool changed = std::memcmp(chunk + 0x10, digest, 32) != 0;
    if (changed || setVersion_)
    {
        const uint32_t oldId = be32(chunk);
        uint32_t newId = setVersion_ ? (uint32_t)be16(digest + 4) << 16 | newVersion_ : be32(digest);
        if (newId == oldId)
            newId ^= 0x10000;  // the half the version is not in
        putbe32(chunk, newId);
    }
    std::memcpy(chunk + 0x10, digest, 32);
    // content info record 0 holds the hash of the chunk records it covers
    if (be16(info) != 0 || be16(info + 2) != 1)
        fail("the title metadata's content info is not the usual one");
    Sha256::hash(chunk, 0x30, info + 4);
    Sha256::hash(info, 0x24 * 64, th + 0xA4);

    newTicket_.clear();
    if (setVersion_)
    {
        putbe16(th + 0x9C, newVersion_);
        newTicket_.resize(ticketSize_);
        if (!src_.read(ticketOff_, newTicket_.data(), newTicket_.size()))
            fail("cannot read the .cia's ticket");
        const size_t tb = sigBlock(be32(newTicket_.data()));
        if (!tb || ticketSize_ < tb + 0xA8)
            fail("the .cia's ticket has an unknown layout");
        putbe16(newTicket_.data() + tb + 0xA6, newVersion_);
    }
    newCiaHeader_ = ciaHeader_;
    putle64(newCiaHeader_.data() + 24, newContentSize_);

    // The whole CIA, in order.
    ciaSegs_.clear();
    auto mem = [&](const Bytes& b) {
        Seg s;
        s.kind = Seg::Mem, s.mem = b, s.len = b.size();
        ciaSegs_.push_back(std::move(s));
    };
    auto srcSeg = [&](uint64_t off, uint64_t len) {
        if (!len)
            return;
        Seg s;
        s.kind = Seg::Src, s.off = off, s.len = len;
        ciaSegs_.push_back(std::move(s));
    };
    auto zero = [&](uint64_t len) {
        if (!len)
            return;
        Seg s;
        s.kind = Seg::Zero, s.len = len;
        ciaSegs_.push_back(std::move(s));
    };
    mem(newCiaHeader_);
    zero(certOff_ - hdrSize_);
    srcSeg(certOff_, certSize_);
    zero(align(certSize_, 64) - certSize_);
    if (!newTicket_.empty())
        mem(newTicket_);
    else
        srcSeg(ticketOff_, ticketSize_);
    zero(align(ticketSize_, 64) - ticketSize_);
    mem(newTmd_);
    zero(align(tmdSize_, 64) - tmdSize_);
    for (const Seg& s : contentSegs_)
        ciaSegs_.push_back(s);
    zero(align(newContentSize_, 64) - newContentSize_);
    if (metaSize_)
    {
        if (!newIcon_.empty() && metaSize_ >= kMetaIconOff + kSmdhSize)
        {
            srcSeg(metaOff_, kMetaIconOff);
            mem(newIcon_);
            srcSeg(metaOff_ + kMetaIconOff + kSmdhSize, metaSize_ - kMetaIconOff - kSmdhSize);
        }
        else
            srcSeg(metaOff_, metaSize_);
    }
    outSize_ = 0;
    for (const Seg& s : ciaSegs_)
        outSize_ += s.len;
    prepared_ = true;
}

void CiaRebuild::emit(ByteSink& sink, ProgressFn fn, void* ctx)
{
    if (!prepared_)
        fail("internal: emit before prepare");
    run(ciaSegs_, fn, ctx, "Installing", sinkEach, &sink);
}

Bytes CiaRebuild::exeFsImage()
{
    layout();
    buildContent();
    Bytes out;
    uint64_t at = 0;
    for (const Seg& s : contentSegs_)
    {
        if (at >= exefsOff_ && at + s.len <= exefsOff_ + newExefsSize_)
        {
            Bytes b(s.len, 0);
            if (s.kind == Seg::Mem)
                b = s.mem;
            else if (s.kind == Seg::Src)
                src_.read(s.off, b.data(), (size_t)s.len);
            out.insert(out.end(), b.begin(), b.end());
        }
        at += s.len;
    }
    return out;
}
}  // namespace bm
