// The CIA rebuild of the 3DS banner maker (plain C++, no libctru): takes the game's own .cia
// (the public release), swaps the ExeFS's `icon` and `banner` (and the icon the CIA's meta
// section holds), and streams out the new CIA: the same title, the same .code, logo and RomFS,
// with the ExeFS header and its hashes, the NCCH header, the TMD's content size, hash and
// content-info hash, and the CIA header's content size rewritten. Nothing is written to a file
// by this code: the caller gives a sink (the 3DS's AM install, or a file in the host test).
//
// Three passes over the source, none of which holds the content in memory:
//   verifySource  hashes the source's NCCH and compares it with its TMD (it is the right file, whole)
//   prepare       hashes the new NCCH, which makes the new TMD
//   emit          the new CIA, in order, to the sink
// Signatures (NCCH, ticket, TMD) are kept as they are: the release's are the test-key ones
// makerom writes (a console with signature patches installs them, as it does the release itself).
//
// Why from a .cia and not from the running title: the system lets a program read its own ExeFS
// icon, banner and logo and its RomFS, but not .code, and not the NCCH header, the extended
// header, the ticket or the TMD, which a new install needs.
#pragma once

#include <string>
#include <vector>

#include "bmUtil.h"

namespace bm
{
struct ByteSource
{
    virtual ~ByteSource() {}
    virtual uint64_t size() = 0;
    virtual bool read(uint64_t off, void* dst, size_t n) = 0;
};
struct ByteSink
{
    virtual ~ByteSink() {}
    virtual bool write(const void* data, size_t n) = 0;
};
// what: a short phrase for the screen; done/total in bytes.
typedef void (*ProgressFn)(void* ctx, const char* what, uint64_t done, uint64_t total);

class CiaRebuild
{
public:
    // Reads the headers; fail() (std::runtime_error) in plain words when the file is not a CIA
    // of one NoCrypto content with an ExeFS and a RomFS.
    explicit CiaRebuild(ByteSource& src);

    uint64_t titleId() const { return titleId_; }
    uint16_t titleVersion() const { return titleVersion_; }
    // One of the source's own ExeFS files ("icon", "banner", ".code", "logo"); false if absent.
    bool sourceExeFsFile(const char* name, Bytes& out);
    // The source's SHA-256 of ExeFS file `name`, from its ExeFS header; false if absent.
    bool sourceExeFsHash(const char* name, uint8_t out[32]);

    // What to swap. Empty = keep the source's. An icon is an SMDH of 0x36C0 bytes; the CIA's meta
    // section gets it too. Call before prepare().
    void setArt(const Bytes& icon, const Bytes& banner);
    // The new title's version (TMD and ticket). The HOME Menu refreshes its cached icon and name
    // only when the installed version changes, so the maker gives every run a different one.
    void setTitleVersion(uint16_t v) { newVersion_ = v, setVersion_ = true; }

    void verifySource(ProgressFn fn, void* ctx);
    void prepare(ProgressFn fn, void* ctx);
    // After prepare(): whether the NCCH header was signed again (the key is makerom's test key).
    bool ncchResigned() const { return resigned_; }
    uint64_t outputSize() const { return outSize_; }  // after prepare()
    void emit(ByteSink& sink, ProgressFn fn, void* ctx);

    // The new ExeFS (header and files, as laid out in the new NCCH), after setArt(): for the tests.
    Bytes exeFsImage();

private:
    struct Seg
    {
        enum Kind { Mem, Src, Zero } kind;
        Bytes mem;
        uint64_t off = 0, len = 0;
    };
    struct File
    {
        char name[9];
        uint32_t off, size;
        uint8_t hash[32];
    };
    void layout();
    void run(const std::vector<Seg>& segs, ProgressFn fn, void* ctx, const char* what,
             bool (*each)(void*, const uint8_t*, size_t), void* eachCtx);
    void buildContent();

    ByteSource& src_;
    uint64_t titleId_ = 0;
    uint16_t titleVersion_ = 0;
    // source layout
    uint32_t certSize_ = 0, ticketSize_ = 0, tmdSize_ = 0, metaSize_ = 0, hdrSize_ = 0;
    uint64_t certOff_ = 0, ticketOff_ = 0, tmdOff_ = 0, contentOff_ = 0, metaOff_ = 0, contentSize_ = 0;
    Bytes ciaHeader_, tmd_, ncchHeader_;
    size_t tmdHdr_ = 0;  // offset of the TMD header within the TMD
    uint64_t exefsOff_ = 0, exefsSize_ = 0, romfsOff_ = 0, romfsSize_ = 0;  // bytes, within the NCCH
    std::vector<File> files_;
    Bytes newIcon_, newBanner_;
    // the new layout
    std::vector<File> nfiles_;
    Bytes newExeFsHeader_, newNcchHeader_;
    uint64_t newExefsSize_ = 0, newRomfsOff_ = 0, newContentSize_ = 0;
    std::vector<Seg> contentSegs_, ciaSegs_;
    bool prepared_ = false;
    Bytes newTmd_, newCiaHeader_, newTicket_;
    uint16_t newVersion_ = 0;
    bool setVersion_ = false;
    uint64_t outSize_ = 0;
    bool resigned_ = false;
};
}  // namespace bm
