#include "bmFiles.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "bmHip.h"

namespace bm
{
// =============================================================================================
// The clip
// =============================================================================================
namespace
{
bool textAsset(const Package& pkg, const Endian& en, const std::string& name, std::string& out)
{
    const Asset* a = pkg.byName(lowerStr(name));
    if (!a || std::strcmp(a->type, "TEXT") != 0)
        return false;
    Bytes d = pkg.read(*a);
    if (d.size() < 4)
    {
        out.clear();
        return true;
    }
    size_t n = std::min<size_t>(en.u32(d.data()), d.size() - 4);
    out.assign(reinterpret_cast<const char*>(&d[4]), n);
    return true;
}

std::vector<uint32_t> groupItems(const Package& pkg, const Endian& en, uint32_t id)
{
    const Asset* a = pkg.byId(id);
    if (!a)
        fail("%s has no group %08X", pkg.path().c_str(), id);
    Bytes d = pkg.read(*a);
    if (d.size() < 12)
        fail("group %08X is cut short", id);
    size_t n = en.u16(&d[8]);
    if (d.size() < 12 + 4 * n)
        fail("group %08X is cut short", id);
    std::vector<uint32_t> items(n);
    for (size_t i = 0; i < n; ++i)
        items[i] = en.u32(&d[12 + 4 * i]);
    return items;
}
}  // namespace

namespace
{
// One sound of the GameCube sound table (an SNDI asset, see src/SB/Core/pc/iSndGC.h): its
// 32-byte header, the FSB3 sound banks, the bank offsets and the sorted sound list. Only the
// entry for `sndId`, its bank's headers and its own bytes are read.
void gcClip(const Package& pkg, uint32_t sndId, Clip& clip, Report& rep)
{
    constexpr uint32_t kHeader = 0x20, kWav = 8, kFsbHeader = 24, kFullHeader = 80, kDspInfo = 0x2E, kBasic = 8;
    const Asset* tab = nullptr;
    Bytes t;
    uint32_t nWav = 0, nBanks = 0, tail = 0, sum = 0;
    for (const Asset& a : pkg.assets())
    {
        if (std::strcmp(a.type, "SNDI") != 0 || a.size < (int32_t)kHeader)
            continue;
        Bytes h = pkg.readRange(a, 0, kHeader);
        uint32_t s = rdbe32(&h[4]);
        if (s > (uint32_t)a.size - kHeader || rdbe32(&h[8]) || rdbe32(&h[12]) || rdbe32(&h[16]) || rdbe32(&h[20]))
            continue;  // the runtime pointers are zero in a GameCube table
        nWav = rdbe16(&h[0x18]);
        nBanks = h[0x1E];
        sum = s;
        tail = kHeader + s;
        uint64_t tailBytes = (uint64_t)4 * nBanks + (uint64_t)kWav * nWav;
        if (tailBytes > (uint64_t)a.size - tail)
            continue;
        t = pkg.readRange(a, tail, (size_t)tailBytes);
        for (uint32_t i = 0; i < nWav; ++i)
            if (rdbe32(&t[4 * (size_t)nBanks + kWav * (size_t)i]) == sndId)
            {
                tab = &a;
                break;
            }
        if (tab)
            break;
    }
    if (!tab)
        fail("no sound table entry for %08X", sndId);
    const uint8_t* w = nullptr;
    for (uint32_t i = 0; i < nWav; ++i)
        if (rdbe32(&t[4 * (size_t)nBanks + kWav * (size_t)i]) == sndId)
            w = &t[4 * (size_t)nBanks + kWav * (size_t)i];
    bool streamed = (w[4] & 0x2) != 0;
    uint32_t bank = streamed ? w[6] : 0, index = w[5];
    if (bank >= nBanks)
        fail("sound %08X names bank %u of %u", sndId, bank, nBanks);
    int32_t rel = (int32_t)rdbe32(&t[4 * (size_t)bank]);
    if (rel < 0 || (uint32_t)rel > sum)
        fail("sound bank %u is outside the table", bank);
    uint32_t at = kHeader + (uint32_t)rel;
    if (at + kFsbHeader > tail)
        fail("sound bank %u is outside the table", bank);
    Bytes fh = pkg.readRange(*tab, at, kFsbHeader);
    if (std::memcmp(fh.data(), "FSB3", 4) != 0)
        fail("sound bank %u is not an FSB3 bank", bank);
    uint32_t count = rd32(&fh[4]), headers = rd32(&fh[8]), data = rd32(&fh[12]), mode = rd32(&fh[20]);
    uint32_t body = at + kFsbHeader;
    if (count == 0 || count > 4096 || index >= count || headers > (4u << 20) || headers > tail - body ||
        data > tail - body - headers)
        fail("sound bank %u's counts do not fit it", bank);
    Bytes hb = pkg.readRange(*tab, body, headers);
    uint32_t p = 0, dataAt = body + headers, channels = 0, rate = 0;
    uint32_t lenSamples = 0, lenBytes = 0, info = 0, smode = 0;
    for (uint32_t k = 0; k <= index; ++k)
    {
        if (k == 0 || !(mode & 2))
        {
            if (headers - p < kFullHeader)
                fail("sound bank %u sample %u's header does not fit", bank, k);
            const uint8_t* f = &hb[p];
            uint32_t hsize = rd16(f);
            lenSamples = rd32(f + 32);
            lenBytes = rd32(f + 36);
            smode = rd32(f + 48);
            rate = rd32(f + 52);
            channels = rd16(f + 62);
            if (channels == 0 || channels > 2 || hsize < kFullHeader + kDspInfo * channels || hsize > headers - p)
                fail("sound bank %u sample %u's header does not fit", bank, k);
            info = p + kFullHeader;
            p += hsize;
        }
        else
        {
            uint32_t hsize = kBasic + kDspInfo * channels;
            if (headers - p < hsize)
                fail("sound bank %u sample %u's header does not fit", bank, k);
            lenSamples = rd32(&hb[p]);
            lenBytes = rd32(&hb[p + 4]);
            info = p + kBasic;
            p += hsize;
        }
        if (k < index)
            dataAt += lenBytes;
    }
    if (!(smode & 0x02000000) || rate < 1000 || rate > 192000)
        fail("the clip is not GameCube DSP ADPCM (mode %08x, %u Hz)", smode, rate);
    uint32_t block = 8 * channels;
    uint32_t size = lenBytes - lenBytes % block;
    uint32_t most = size / block * 14;
    if ((uint64_t)dataAt + size > (uint64_t)tab->size)
        fail("the clip runs past the sound table");
    clip.format = kClipFormatDsp;
    clip.channels = (int)channels;
    clip.rate = (int)rate;
    clip.dataSize = (int)size;
    clip.dspSamples = (int)(lenSamples < most ? lenSamples : most);
    for (uint32_t c = 0; c < channels; ++c)
    {
        const uint8_t* d = &hb[info + kDspInfo * c];
        for (int i = 0; i < 16; ++i)
            clip.dspCoef[c][i] = (int16_t)rdbe16(d + 2 * i);
        clip.dspHist[c][0] = (int16_t)rdbe16(d + 0x24);
        clip.dspHist[c][1] = (int16_t)rdbe16(d + 0x26);
    }
    clip.data = pkg.readRange(*tab, dataAt, size);
    rep.log("  GameCube sound table (SNDI, %d bytes): %s %u of bank %u (an FSB3 bank of %u sounds)", tab->size,
            streamed ? "stream" : "effect", index, bank, count);
    rep.log("  format DSP ADPCM, %d ch, %d Hz, %d sample frames, %d bytes of data", clip.channels, clip.rate,
            clip.dspSamples, clip.dataSize);
}

// One sound of the PS2 sound table (an SNDI asset, see src/SB/Core/pc/iSndPS2.h): the counts of
// effects and streams, then a 0x30-byte "VAGp" entry per sound. The sound's own asset holds its
// mono PS-ADPCM.
void ps2Clip(const Package& pkg, const Asset& snd, uint32_t sndId, Clip& clip, Report& rep)
{
    constexpr uint32_t kHeader = 8, kEntry = 0x30, kFrame = 16;
    for (const Asset& a : pkg.assets())
    {
        if (std::strcmp(a.type, "SNDI") != 0 || a.size < (int32_t)kHeader)
            continue;
        Bytes d = pkg.read(a);
        uint64_t ne = rd32(&d[0]), n = ne + rd32(&d[4]);
        if (d.size() != kHeader + kEntry * n)
            continue;
        for (uint64_t i = 0; i < n; ++i)
        {
            const uint8_t* e = &d[kHeader + kEntry * i];
            if (std::memcmp(e, "VAGp", 4) != 0 || rd32(e + 8) != sndId)
                continue;
            uint32_t size = rd32(e + 0x0C), rate = rd32(e + 0x10), isize = rd32(e + 0x14), icount = rd32(e + 0x18);
            if (rate < 1000 || rate > 192000)
                fail("sound %08X has a rate out of range (%u Hz)", sndId, rate);
            if (isize != 0 || icount > 1)
                fail("sound %08X is an interleaved stream", sndId);
            size -= size % kFrame;
            if ((int64_t)size > snd.size)
                fail("sound %08X is shorter than its table entry says", sndId);
            clip.format = kClipFormatPs2;
            clip.channels = 1;
            clip.rate = (int)rate;
            clip.data = pkg.readPrefix(snd, size);
            bool effect = i < ne;
            if (effect)
            {
                // An effect ends at its first end-flagged frame, the SPU's rule (iSndPS2Layout); a
                // silent terminator frame (flags 7) is not played.
                for (size_t f = 0; f * kFrame < clip.data.size(); ++f)
                {
                    uint8_t fl = clip.data[f * kFrame + 1];
                    if (fl & 1)
                    {
                        clip.data.resize(((fl & 7) == 7 ? f : f + 1) * kFrame);
                        break;
                    }
                }
            }
            clip.dataSize = (int)clip.data.size();
            if (!clip.dataSize)
                fail("sound %08X has no samples", sndId);
            rep.log("  PS2 sound table (SNDI, %d bytes): %s %u of %u", a.size, effect ? "effect" : "stream",
                    (unsigned)(effect ? i : i - ne), (unsigned)(effect ? ne : n - ne));
            rep.log("  format PS-ADPCM, 1 ch, %d Hz, %d sample frames, %d bytes of data", clip.rate,
                    clip.dataSize / (int)kFrame * 28, clip.dataSize);
            return;
        }
    }
    fail("no PS2 sound table entry for %08X", sndId);
}

// `path` under `game`, as the report shows it.
std::string relPath(const std::string& path, const std::string& game)
{
    std::error_code ec;
    std::filesystem::path r = std::filesystem::relative(path, game, ec);
    return ec ? path : r.string();
}

// The sound `snd` (id `sndId`) of `spkg`, the package that holds it, read the way its release
// stores it: Xbox ADPCM (or PCM) by the Xbox sound table, GameCube DSP ADPCM, or PS2 PS-ADPCM.
void readClip(const std::string& game, Release release, const Package& spkg, const Asset& snd, uint32_t sndId,
              Clip& clip, Report& rep)
{
    if (release == Release::GameCube)
        gcClip(spkg, sndId, clip, rep);
    else if (release == Release::PS2)
        ps2Clip(spkg, snd, sndId, clip, rep);
    else
    {
        bool found = false;
        for (const Asset& a : spkg.assets())
        {
            if (std::strcmp(a.type, "SNDI") != 0)
                continue;
            Bytes d = spkg.read(a);
            if (d.size() < 12)
                continue;
            uint32_t ns = rd32(&d[0]), nst = rd32(&d[4]), nc = rd32(&d[8]);
            uint64_t n = (uint64_t)ns + nst + nc;
            if (d.size() != 12 + 44 * n)
                continue;
            for (uint64_t i = 0; i < n; ++i)
            {
                const uint8_t* f = &d[12 + 44 * i];
                if (rd32(f + 24) == sndId)
                {
                    clip.format = rd16(f);
                    clip.channels = rd16(f + 2);
                    clip.rate = (int)rd32(f + 4);
                    clip.blockAlign = rd16(f + 12);
                    clip.bits = rd16(f + 14);
                    clip.dataSize = (int)rd32(f + 20);
                    found = true;
                }
            }
        }
        if (!found)
            fail("no SNDI entry for %08X", sndId);
        clip.data = spkg.readPrefix(snd, (size_t)clip.dataSize);
        rep.log("  format 0x%X (%s), %d ch, %d Hz, block %d, %d bytes of data", clip.format,
                clip.format == 0x69 ? "Xbox ADPCM" : "PCM", clip.channels, clip.rate, clip.blockAlign, clip.dataSize);
    }
    clip.sound = snd.name;
    char idb[16];
    std::snprintf(idb, sizeof idb, "%08X", sndId);
    clip.soundId = idb;
    clip.package = relPath(spkg.path(), game);
}
}  // namespace

void findMachoClip(const std::string& game, Release release, Clip& clip, Report& rep)
{
    const Endian en = endianOf(release);
    Package mnui(findFile(game, "MN/mnui.HIP"));
    Package mnuc(findFile(game, "MN/mnuc.HIP"));
    Package text(findFile(game, "MN/mnui_US.hip"));
    int pack = 0;
    std::string t;
    for (int n = 1; n < 21; ++n)
    {
        char nm[64];
        std::snprintf(nm, sizeof nm, "EXTRAS DESCRIPTION 02-%02d", n);
        if (textAsset(text, en, nm, t) && lowerStr(t).find("macho") != std::string::npos)
        {
            pack = n;
            break;
        }
    }
    if (!pack)
        fail("no Macho Sound Pack among the Extras texts (MN/mnui_US.hip)");
    char nm[64];
    std::snprintf(nm, sizeof nm, "EXTRAS SOUND %02d-01", pack);
    std::string title;
    textAsset(text, en, nm, title);
    std::vector<uint32_t> packs = groupItems(mnui, en, 0xAC9A6C39u);  // EXTRAS SOUNDS GROUP ALL
    if ((size_t)pack > packs.size())
        fail("the Extras sound groups do not reach pack %d", pack);
    uint32_t sdfxId = groupItems(mnui, en, packs[pack - 1]).at(0);
    auto find = [&](uint32_t id, const Package*& owner) -> const Asset* {
        if (const Asset* a = mnui.byId(id))
        {
            owner = &mnui;
            return a;
        }
        owner = &mnuc;
        return mnuc.byId(id);
    };
    const Package* o;
    const Asset* sdfx = find(sdfxId, o);
    if (!sdfx)
        fail("no sound effect %08X", sdfxId);
    uint32_t sgrpId = en.u32(&o->readPrefix(*sdfx, 12)[8]);
    const Asset* sgrp = find(sgrpId, o);
    if (!sgrp)
        fail("no sound group %08X", sgrpId);
    uint32_t sndId = en.u32(&o->readPrefix(*sgrp, 36)[32]);
    const Package* spkg;
    const Asset* snd = find(sndId, spkg);
    if (!snd)
        fail("no sound %08X", sndId);
    std::string desc;
    std::snprintf(nm, sizeof nm, "EXTRAS DESCRIPTION 02-%02d", pack);
    textAsset(text, en, nm, desc);
    rep.log("sound: Extras > %s pack %d, clip 1 \"%s\"", desc.c_str(), pack, title.c_str());
    rep.log("  SDFX %08X %s -> SGRP %08X %s -> %s %08X %s (%d bytes, %s)", sdfxId, sdfx->name.c_str(), sgrpId,
            sgrp->name.c_str(), snd->type, sndId, snd->name.c_str(), snd->size, relPath(spkg->path(), game).c_str());
    readClip(game, release, *spkg, *snd, sndId, clip, rep);
    clip.title = title;
}

void findMenClip(const std::string& game, Release release, Clip& clip, Report& rep)
{
    const Endian en = endianOf(release);
    Package hip(findFile(game, "TR/tr01.HIP"));
    Package hop(findFile(game, "TR/tr01.HOP"));
    auto find = [&](uint32_t id, const Package*& owner) -> const Asset* {
        if (const Asset* a = hip.byId(id))
        {
            owner = &hip;
            return a;
        }
        owner = &hop;
        return hop.byId(id);
    };
    // The line's own words, from the talk box text that plays it: {sound:<group>;...}<words>.
    std::string line;
    {
        Package text(findFile(game, "TR/tr01_US.hip"));
        std::string t;
        if (textAsset(text, en, "mainchallenge_success_text", t))
        {
            const std::string tag = std::string("{sound:") + kMenSoundGroup;
            size_t at = t.find(tag);
            if (at != std::string::npos && (at = t.find('}', at)) != std::string::npos)
            {
                size_t to = t.find('{', at + 1);
                line = t.substr(at + 1, to == std::string::npos ? std::string::npos : to - at - 1);
                while (!line.empty() && (line.back() == ' ' || line.back() == '\n' || line.back() == '\r'))
                    line.pop_back();
            }
        }
    }
    const Asset* sgrp = hip.byName(lowerStr(kMenSoundGroup));
    const Package* o = &hip;
    if (!sgrp)
    {
        sgrp = hop.byName(lowerStr(kMenSoundGroup));
        o = &hop;
    }
    if (!sgrp || std::strcmp(sgrp->type, "SGRP") != 0)
        fail("no sound group %s in TR/tr01", kMenSoundGroup);
    uint32_t sndId = en.u32(&o->readPrefix(*sgrp, 36)[32]);
    const Package* spkg;
    const Asset* snd = find(sndId, spkg);
    if (!snd)
        fail("no sound %08X", sndId);
    rep.log("sound: SpongeBob, the Trench's challenge won: \"%s\"",
            line.empty() ? "(its text was not found)" : line.c_str());
    rep.log("  SGRP %08X %s -> %s %08X %s (%d bytes, %s)", sgrp->id, sgrp->name.c_str(), snd->type, sndId,
            snd->name.c_str(), snd->size, relPath(spkg->path(), game).c_str());
    readClip(game, release, *spkg, *snd, sndId, clip, rep);
    clip.title = line.empty() ? "We're men!" : line;
}

namespace
{
const int kImaStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55,
                          60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
                          337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
                          1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
                          5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
                          20350, 22385, 24623, 27086, 29794, 32767};
const int kImaIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
}  // namespace

std::vector<std::vector<int16_t>> decodeClip(const Clip& clip)
{
    int channels = clip.channels;
    std::vector<std::vector<int16_t>> out(channels);
    if (clip.format == 0x69)
    {
        int per = clip.blockAlign / channels;
        int fpb = (per - 4) * 2;
        const Bytes& src = clip.data;
        for (size_t off = 0; off + clip.blockAlign <= src.size(); off += clip.blockAlign)
        {
            const uint8_t* blk = &src[off];
            for (int c = 0; c < channels; ++c)
            {
                int pred = rdi16(blk + 4 * c);
                int index = std::min<int>(blk[4 * c + 2], 88);
                auto& o = out[c];
                o.push_back((int16_t)pred);
                for (int k = 0; k < fpb - 1; ++k)
                {
                    int word = (k / 8) * channels + c;
                    int byte = 4 * channels + word * 4 + (k % 8) / 2;
                    int nib = (k & 1) ? (blk[byte] >> 4) : (blk[byte] & 0xF);
                    int step = kImaStep[index];
                    int diff = step >> 3;
                    if (nib & 1)
                        diff += step >> 2;
                    if (nib & 2)
                        diff += step >> 1;
                    if (nib & 4)
                        diff += step;
                    pred = (nib & 8) ? pred - diff : pred + diff;
                    pred = pred < -32768 ? -32768 : (pred > 32767 ? 32767 : pred);
                    index = std::max(0, std::min(88, index + kImaIndex[nib]));
                    o.push_back((int16_t)pred);
                }
            }
        }
    }
    else if (clip.format == kClipFormatDsp)
    {
        // The DSP's own arithmetic (src/SB/Core/pc/iSndDsp.cpp): a frame is 8 bytes, a
        // predictor/scale byte (coefficient pair, power of two) and fourteen 4-bit codes; the two
        // channels of a stereo sound take two bytes in turn.
        const size_t block = 8 * (size_t)channels;
        size_t blocks = clip.data.size() / block;
        int32_t h1[2] = {clip.dspHist[0][0], clip.dspHist[1][0]}, h2[2] = {clip.dspHist[0][1], clip.dspHist[1][1]};
        for (int c = 0; c < channels; ++c)
            out[c].reserve(blocks * 14);
        for (size_t b = 0; b < blocks; ++b)
        {
            const uint8_t* blk = &clip.data[b * block];
            for (int c = 0; c < channels; ++c)
            {
                uint8_t frame[8];
                for (int k = 0; k < 8; ++k)
                    frame[k] = channels == 1 ? blk[k] : blk[(k / 2) * 2 * channels + c * 2 + (k & 1)];
                int32_t scale = 1 << (frame[0] & 0xF);
                int pair = (frame[0] >> 4) & 7;
                int64_t c1 = clip.dspCoef[c][pair * 2], c2 = clip.dspCoef[c][pair * 2 + 1];
                for (int i = 0; i < 14; ++i)
                {
                    uint8_t byte = frame[1 + i / 2];
                    int32_t nib = (i & 1) ? (byte & 0xF) : (byte >> 4);
                    if (nib >= 8)
                        nib -= 16;
                    int64_t v = (int64_t)(nib * scale) * 2048 + 1024 + c1 * h1[c] + c2 * h2[c];
                    int64_t sm = v >> 11;
                    sm = sm < -32768 ? -32768 : (sm > 32767 ? 32767 : sm);
                    out[c].push_back((int16_t)sm);
                    h2[c] = h1[c];
                    h1[c] = (int32_t)sm;
                }
            }
        }
        for (int c = 0; c < channels; ++c)
            if (out[c].size() > (size_t)clip.dspSamples)
                out[c].resize((size_t)clip.dspSamples);
    }
    else if (clip.format == kClipFormatPs2)
    {
        // The SPU's arithmetic (src/SB/Core/pc/iSndPS2.cpp, iSndPS2Decode): a frame is 16 bytes, a
        // shift/filter byte, a flags byte and 28 4-bit codes, low nibble first; mono.
        static const int32_t kFilter[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
        int32_t h1 = 0, h2 = 0;
        size_t frames = clip.data.size() / 16;
        out[0].reserve(frames * 28);
        for (size_t f = 0; f < frames; ++f)
        {
            const uint8_t* fr = &clip.data[f * 16];
            uint32_t shift = fr[0] & 0xF, filter = fr[0] >> 4;
            if (shift > 12)
                shift = 9;
            if (filter > 4)
                filter = 0;
            for (int i = 0; i < 28; ++i)
            {
                uint8_t byte = fr[2 + i / 2];
                int32_t nib = (i & 1) ? (byte >> 4) : (byte & 0xF);
                int32_t v = (int32_t)(int16_t)(uint16_t)(nib << 12) >> shift;
                v += (h1 * kFilter[filter][0] + h2 * kFilter[filter][1] + 32) >> 6;
                v = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
                h2 = h1;
                h1 = v;
                out[0].push_back((int16_t)v);
            }
        }
    }
    else
    {
        size_t n = clip.data.size() / 2;
        for (size_t i = 0; i < n; ++i)
            out[i % channels].push_back(rdi16(&clip.data[2 * i]));
    }
    return out;
}

std::vector<int16_t> fitSound(const std::vector<int16_t>& mono, int rate, Report& rep, SoundFit& fit,
                              bool lastPhrase)
{
    int w = std::max(1, rate * 10 / 1000);
    std::vector<double> env;
    for (size_t i = 0; i < mono.size(); i += (size_t)w)
    {
        size_t e = std::min(mono.size(), i + (size_t)w);
        int64_t s = 0;
        for (size_t k = i; k < e; ++k)
            s += (int64_t)mono[k] * mono[k];
        env.push_back(std::sqrt((double)s / (double)(e - i)));
    }
    double peak = *std::max_element(env.begin(), env.end());
    if (peak == 0.0)
        peak = 1.0;
    double quiet = peak * 0.03;
    size_t first = 0;
    while (first < env.size() && !(env[first] > quiet))
        ++first;
    if (first == env.size())
        fail("the clip is silent");
    int64_t start = std::max<int64_t>(0, (int64_t)first * w - rate / 50);
    size_t last = env.size() - 1;
    while (!(env[last] > quiet))
        --last;
    int64_t end = std::min<int64_t>((int64_t)mono.size(), ((int64_t)last + 1) * w + rate / 10);
    std::string note = "nothing cut but silence";
    if (lastPhrase)
    {
        // The words after the line's last pause (at least a fifth of a second as quiet as the
        // cut below asks), from 20 ms before them.
        int64_t run = 0;
        int64_t from = -1;
        for (int64_t i = (int64_t)last; i > (int64_t)first; --i)
        {
            if (env[(size_t)i] <= quiet * 2)
            {
                ++run;
                if (run * w >= (int64_t)rate / 5)
                {
                    from = i + run;  // the first window of the words after the pause
                    break;
                }
            }
            else
                run = 0;
        }
        if (from < 0)
            fail("the line has no pause before its last words");
        start = std::max<int64_t>(start, from * w - rate / 50);
        char b[96];
        std::snprintf(b, sizeof b, "its last words, from %.2f s of the clip (after a pause)", (double)start / rate);
        note = b;
    }
    int64_t limit = (int64_t)(kSoundLimitSec * rate) - rate / 100;
    bool atLimit = false;
    if (end - start > limit)
    {
        int64_t best = -1;
        int64_t run = 0;
        for (int64_t i = start / w; i < (start + limit) / w; ++i)
        {
            if (env[(size_t)i] <= quiet * 2)
            {
                ++run;
                if (run * w >= (int64_t)rate * 60 / 1000)
                    best = (i - run + 1) * w + (run * w) / 2;
            }
            else
                run = 0;
        }
        char b[96];
        if (best >= 0 && best - start > rate)
        {
            end = best;
            std::snprintf(b, sizeof b, "cut in the pause at %.2f s of the clip", (double)best / rate);
        }
        else
        {
            end = start + limit;
            atLimit = true;
            std::snprintf(b, sizeof b, "cut at the limit, %.2f s of the clip", (double)end / rate);
        }
        note = b;
    }
    double gain = std::pow(10.0, kSoundGainDb / 20.0);
    std::vector<int32_t> out;
    int32_t peakIn = 0;
    for (int64_t i = start; i < end; ++i)
    {
        out.push_back((int32_t)std::nearbyint(mono[(size_t)i] * gain));
        peakIn = std::max<int32_t>(peakIn, std::abs((int32_t)mono[(size_t)i]));
    }
    size_t fade = std::min<size_t>(out.size(), atLimit ? (size_t)rate * 120 / 1000 : (size_t)rate * 30 / 1000);
    for (size_t i = 0; i < fade; ++i)
    {
        size_t k = out.size() - fade + i;
        out[k] = (int32_t)(out[k] * (1.0 - (double)(i + 1) / (double)fade));
    }
    std::vector<int16_t> res(out.size());
    int32_t peakOut = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        res[i] = (int16_t)out[i];
        peakOut = std::max(peakOut, std::abs(out[i]));
    }
    rep.log("  clip %.3f s; kept %.3f s .. %.3f s (%.3f s): %s", (double)mono.size() / rate, (double)start / rate,
            (double)end / rate, (double)out.size() / rate, note.c_str());
    rep.log("  level %+.1f dB: peak %d -> %d of 32767", kSoundGainDb, (int)peakIn, (int)peakOut);
    fit.fullSec = (double)mono.size() / rate;
    fit.startSec = (double)start / rate;
    fit.endSec = (double)end / rate;
    fit.keptSec = (double)out.size() / rate;
    fit.note = note;
    return res;
}

// =============================================================================================
// BCWAV, LZ11, CBMD
// =============================================================================================
Bytes makeBcwav(const std::vector<int16_t>& mono, int rate)
{
    uint32_t n = (uint32_t)mono.size();
    uint32_t dataSize = (0x20 + n * 4 + 31) / 32 * 32;  // the DATA block, its header and padding included
    Bytes b(0xA0 + dataSize, 0);
    uint8_t* p = b.data();
    std::memcpy(p, "CWAV", 4);
    wr16(p + 4, 0xFEFF);
    wr16(p + 6, 0x40);
    wr32(p + 8, 0x02010000);
    wr32(p + 12, (uint32_t)b.size());
    wr16(p + 16, 2);
    wr16(p + 0x14, 0x7000);
    wr32(p + 0x18, 0x40);
    wr32(p + 0x1C, 0x60);
    wr16(p + 0x20, 0x7001);
    wr32(p + 0x24, 0xA0);
    wr32(p + 0x28, dataSize);
    std::memcpy(p + 0x40, "INFO", 4);
    wr32(p + 0x44, 0x60);
    wr8(p + 0x48, 1);  // PCM16
    wr8(p + 0x49, 0);  // not looping
    wr32(p + 0x4C, (uint32_t)rate);
    wr32(p + 0x50, 0);
    wr32(p + 0x54, n);
    wr32(p + 0x58, 0);
    wr32(p + 0x5C, 2);
    wr16(p + 0x60, 0x7100);
    wr32(p + 0x64, 0x14);
    wr16(p + 0x68, 0x7100);
    wr32(p + 0x6C, 0x28);
    for (int c = 0; c < 2; ++c)
    {
        uint8_t* ch = p + 0x70 + 0x14 * c;
        wr16(ch, 0x1F00);
        wr32(ch + 4, 0x18 + (uint32_t)c * n * 2);
        wr16(ch + 8, 0);
        wr32(ch + 12, 0xFFFFFFFFu);
        wr32(ch + 16, 0);
    }
    std::memcpy(p + 0xA0, "DATA", 4);
    wr32(p + 0xA4, dataSize);
    for (int c = 0; c < 2; ++c)
        for (uint32_t i = 0; i < n; ++i)
            wr16(p + 0xC0 + (size_t)c * n * 2 + i * 2, (uint16_t)mono[i]);
    return b;
}

Bytes lz11Compress(const Bytes& in)
{
    Bytes out;
    size_t n = in.size();
    out.push_back(0x11);
    out.push_back((uint8_t)n);
    out.push_back((uint8_t)(n >> 8));
    out.push_back((uint8_t)(n >> 16));
    constexpr int kWindow = 4096, kMaxLen = 0x10110, kHash = 1 << 16, kChain = 1024;
    std::vector<int32_t> head(kHash, -1), prev(kWindow, -1);
    auto hash3 = [&](size_t i) { return ((in[i] << 8) ^ (in[i + 1] << 4) ^ in[i + 2] ^ (in[i + 1] << 11)) & (kHash - 1); };
    auto insert = [&](size_t i) {
        if (i + 2 < n)
        {
            int h = hash3(i);
            prev[i & (kWindow - 1)] = head[h];
            head[h] = (int32_t)i;
        }
    };
    size_t i = 0;
    while (i < n)
    {
        size_t flagPos = out.size();
        out.push_back(0);
        uint8_t flags = 0;
        for (int bit = 7; bit >= 0 && i < n; --bit)
        {
            size_t bestLen = 0, bestDisp = 0;
            if (i + 2 < n)
            {
                int cand = head[hash3(i)];
                int tries = kChain;
                while (cand >= 0 && i - (size_t)cand <= (size_t)kWindow && tries--)
                {
                    size_t l = 0, maxl = std::min<size_t>(n - i, kMaxLen);
                    while (l < maxl && in[(size_t)cand + l] == in[i + l])
                        ++l;
                    if (l > bestLen)
                    {
                        bestLen = l;
                        bestDisp = i - (size_t)cand;
                        if (l == maxl)
                            break;
                    }
                    int nx = prev[(size_t)cand & (kWindow - 1)];
                    if (nx >= cand)
                        break;
                    cand = nx;
                }
            }
            if (bestLen >= 3 && bestDisp >= 1)
            {
                flags |= (uint8_t)(1 << bit);
                size_t d = bestDisp - 1;
                if (bestLen <= 0x10)
                {
                    out.push_back((uint8_t)(((bestLen - 1) << 4) | (d >> 8)));
                    out.push_back((uint8_t)d);
                }
                else if (bestLen <= 0x110)
                {
                    size_t l = bestLen - 0x11;
                    out.push_back((uint8_t)(l >> 4));
                    out.push_back((uint8_t)(((l & 0xF) << 4) | (d >> 8)));
                    out.push_back((uint8_t)d);
                }
                else
                {
                    size_t l = bestLen - 0x111;
                    out.push_back((uint8_t)(0x10 | (l >> 12)));
                    out.push_back((uint8_t)(l >> 4));
                    out.push_back((uint8_t)(((l & 0xF) << 4) | (d >> 8)));
                    out.push_back((uint8_t)d);
                }
                for (size_t k = 0; k < bestLen; ++k)
                    insert(i + k);
                i += bestLen;
            }
            else
            {
                out.push_back(in[i]);
                insert(i);
                ++i;
            }
        }
        out[flagPos] = flags;
    }
    return out;
}

Bytes makeCbmd(const Bytes& cgfx, const Bytes& bcwav)
{
    Bytes z = lz11Compress(cgfx);
    size_t cwavOff = (0x88 + z.size() + 31) / 32 * 32;
    Bytes b(cwavOff, 0);
    std::memcpy(b.data(), "CBMD", 4);
    wr32(&b[8], 0x88);
    wr32(&b[0x84], (uint32_t)cwavOff);
    std::memcpy(&b[0x88], z.data(), z.size());
    b.insert(b.end(), bcwav.begin(), bcwav.end());
    return b;
}

// =============================================================================================
// SMDH
// =============================================================================================
namespace
{
// RGB565 in the 3DS's 8x8 tiles, each tile in Morton order.
void putIcon(uint8_t* dst, const Image& im, int n)
{
    if (im.w != n || im.h != n)
        fail("an icon must be %dx%d", n, n);
    size_t o = 0;
    for (int ty = 0; ty < n / 8; ++ty)
        for (int tx = 0; tx < n / 8; ++tx)
            for (int i = 0; i < 64; ++i)
            {
                int x = (i & 1) | ((i >> 1) & 2) | ((i >> 2) & 4);
                int y = ((i >> 1) & 1) | ((i >> 2) & 2) | ((i >> 3) & 4);
                const uint8_t* px = &im.px[((size_t)(ty * 8 + y) * n + (tx * 8 + x)) * 4];
                uint32_t v = ((uint32_t)(px[0] >> 3) << 11) | ((uint32_t)(px[1] >> 2) << 5) | (uint32_t)(px[2] >> 3);
                wr16(dst + o, v);
                o += 2;
            }
}
void putName(uint8_t* dst, const std::u16string& s, size_t chars, const char* what)
{
    if (s.size() > chars)
        fail("the %s name is longer than %d characters", what, (int)chars);
    for (size_t i = 0; i < s.size(); ++i)
        wr16(dst + 2 * i, s[i]);
}
}  // namespace

Bytes makeSmdh(const SmdhNames& names, const Image& icon48, const Image& icon24, uint32_t flags, uint32_t regionLock)
{
    Bytes b(0x36C0, 0);
    uint8_t* p = b.data();
    std::memcpy(p, "SMDH", 4);
    for (int i = 0; i < 16; ++i)
    {
        uint8_t* t = p + 8 + (size_t)i * 0x200;
        putName(t, names.shortName, 0x40, "short");
        putName(t + 0x80, names.longName, 0x80, "long");
        putName(t + 0x180, names.publisher, 0x40, "publisher");
    }
    wr32(p + 0x2008 + 16, regionLock);
    wr32(p + 0x2008 + 0x20, flags);
    putIcon(p + 0x2040, icon24, 24);
    putIcon(p + 0x24C0, icon48, 48);
    return b;
}

Bytes smdhRenamed(const Bytes& smdh, const SmdhNames& names)
{
    if (smdh.size() != 0x36C0 || std::memcmp(smdh.data(), "SMDH", 4) != 0)
        fail("not an SMDH");
    Bytes b = smdh;
    uint8_t* p = b.data();
    for (int i = 0; i < 16; ++i)
    {
        uint8_t* t = p + 8 + (size_t)i * 0x200;
        std::memset(t, 0, 0x200);
        putName(t, names.shortName, 0x40, "short");
        putName(t + 0x80, names.longName, 0x80, "long");
        putName(t + 0x180, names.publisher, 0x40, "publisher");
    }
    return b;
}

// =============================================================================================
// The icon
// =============================================================================================
std::string findXbe(const std::string& game)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::is_regular_file(game, ec))
        return game;
    for (fs::directory_iterator it(game, ec), end; !ec && it != end; it.increment(ec))
        if (lowerStr(it->path().filename().string()) == "default.xbe")
            return it->path().string();
    return std::string();
}

std::string findSaveIcon(const std::string& game)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(game, ec), end; !ec && it != end; it.increment(ec))
        if (lowerStr(it->path().filename().string()) == "sbgcicon.tpl" && it->is_regular_file(ec))
            return it->path().string();
    return std::string();
}

std::string findBnr(const std::string& game)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(game, ec), end; !ec && it != end; it.increment(ec))
        if (lowerStr(it->path().filename().string()) == "opening.bnr" && it->is_regular_file(ec))
            return it->path().string();
    return std::string();
}

namespace
{
Bytes readRange(std::ifstream& f, uint64_t off, size_t n)
{
    Bytes b(n);
    f.clear();
    f.seekg((std::streamoff)off);
    f.read(reinterpret_cast<char*>(b.data()), (std::streamsize)n);
    b.resize((size_t)f.gcount());
    return b;
}

void unswizzle(const std::vector<uint8_t>& src, int w, int h, std::vector<uint8_t>& dst)
{
    dst.assign((size_t)w * h * 4, 0);
    int xb = 0, yb = 0;
    while ((1 << (xb + 1)) <= w)
        ++xb;
    while ((1 << (yb + 1)) <= h)
        ++yb;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            int i = 0, bit = 0, k = 0;
            while (k < std::max(xb, yb))
            {
                if (k < xb)
                {
                    i |= ((x >> k) & 1) << bit;
                    ++bit;
                }
                if (k < yb)
                {
                    i |= ((y >> k) & 1) << bit;
                    ++bit;
                }
                ++k;
            }
            std::memcpy(&dst[((size_t)y * w + x) * 4], &src[(size_t)i * 4], 4);
        }
}
}  // namespace

void iconFromXbe(const std::string& xbePath, bool save, Image& full, Report& rep)
{
    const char* secName = save ? "$$XSIMAGE" : "$$XTIMAGE";
    const char* what = save ? "the save image (a Krabby Patty)" : "the title image (the movie's logo in a life ring)";
    std::ifstream f(xbePath, std::ios::binary);
    if (!f)
        fail("cannot open %s", xbePath.c_str());
    Bytes head = readRange(f, 0, 0x10000);
    if (head.size() < 0x178 || std::memcmp(head.data(), "XBEH", 4))
        fail("this is not an Xbox program (DEFAULT.XBE): it does not start with XBEH");
    uint32_t base = rd32(&head[0x104]), count = rd32(&head[0x11C]), headers = rd32(&head[0x120]);
    auto at = [&](uint32_t va, size_t size) -> size_t {
        int64_t off = (int64_t)va - base;
        if (off < 0 || (size_t)off + size > head.size())
            fail("DEFAULT.XBE looks damaged (an address points outside the header)");
        return (size_t)off;
    };
    Bytes res;
    for (uint32_t i = 0; i < count && !res.size(); ++i)
    {
        size_t h = at(headers + i * 0x38, 0x38);
        uint32_t rawAddr = rd32(&head[h + 0x0C]), rawSize = rd32(&head[h + 0x10]), nameAddr = rd32(&head[h + 0x14]);
        size_t n = at(nameAddr, 1);
        size_t e = n;
        while (e < head.size() && e < n + 64 && head[e])
            ++e;
        std::string sname(reinterpret_cast<char*>(&head[n]), e - n);
        if (sname == secName)
            res = readRange(f, rawAddr, rawSize);
    }
    if (res.empty())
        fail("DEFAULT.XBE has no %s section; is it this game's?", secName);
    if (res.size() < 32 || std::memcmp(res.data(), "XPR0", 4))
        fail("%s is not in the expected form (no XPR0 resource)", what);
    uint32_t total = rd32(&res[4]), header = rd32(&res[8]);
    uint32_t common = rd32(&res[12]), data = rd32(&res[16]), fmt = rd32(&res[24]), size = rd32(&res[28]);
    if (((common >> 16) & 7) != 4)
        fail("%s holds no texture (resource type %u)", what, (common >> 16) & 7);
    uint32_t kind = (fmt >> 8) & 0xFF;
    int w, h;
    if (size)
    {
        w = (int)(size & 0xFFF) + 1;
        h = (int)((size >> 12) & 0xFFF) + 1;
    }
    else
    {
        w = 1 << ((fmt >> 20) & 15);
        h = 1 << ((fmt >> 24) & 15);
    }
    size_t start = (size_t)header + data;
    size_t endp = std::min<size_t>(total, res.size());
    if (start > endp)
        fail("%s is cut short", what);
    const uint8_t* pix = &res[start];
    size_t plen = endp - start;
    if (kind == 0x06 || kind == 0x12)
    {
        full.w = w;
        full.h = h;
        std::vector<uint8_t> px;
        if (kind == 0x06)
        {
            if (plen < (size_t)w * h * 4)
                fail("%s is cut short", what);
            px.resize((size_t)w * h * 4);
            for (size_t i = 0; i < (size_t)w * h; ++i)
            {
                px[4 * i] = pix[4 * i + 2];
                px[4 * i + 1] = pix[4 * i + 1];
                px[4 * i + 2] = pix[4 * i];
                px[4 * i + 3] = pix[4 * i + 3];
            }
            unswizzle(px, w, h, full.px);
        }
        else
        {
            size_t pitch = std::max<size_t>(((size >> 24) + 1) * 64, (size_t)w * 4);
            if (plen < pitch * (h - 1) + (size_t)w * 4)
                fail("%s is cut short", what);
            full.px.resize((size_t)w * h * 4);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const uint8_t* s = pix + y * pitch + 4 * (size_t)x;
                    uint8_t* d = &full.px[((size_t)y * w + x) * 4];
                    d[0] = s[2];
                    d[1] = s[1];
                    d[2] = s[0];
                    d[3] = s[3];
                }
        }
    }
    else if (kind == 0x0C || kind == 0x0E || kind == 0x0F)
    {
        int k = kind == 0x0C ? 1 : (kind == 0x0E ? 3 : 5);
        size_t need = (size_t)(w / 4) * (h / 4) * (k == 1 ? 8 : 16);
        if (plen < need)
            fail("%s is cut short", what);
        decodeDxt(pix, plen, w, h, k, full);
    }
    else
        fail("%s uses a picture format this program does not read (0x%02X)", what, kind);
    std::string nm = xbePath;
    size_t sl = nm.find_last_of("/\\");
    if (sl != std::string::npos)
        nm = nm.substr(sl + 1);
    rep.log("%s: %s, %dx%d", nm.c_str(), what, w, h);
}

namespace
{
struct Wt
{
    int src;
    double w;
};
std::vector<std::vector<Wt>> areaWeights(int src0, int srcLen, int dstLen)
{
    double scale = (double)srcLen / dstLen;
    std::vector<std::vector<Wt>> out;
    for (int d = 0; d < dstLen; ++d)
    {
        double a = d * scale, b = (d + 1) * scale;
        std::vector<Wt> ws;
        int i = (int)a;
        while (i < b && i < srcLen)
        {
            double cover = std::min(b, (double)(i + 1)) - std::max(a, (double)i);
            if (cover > 1e-9)
                ws.push_back({src0 + i, cover / scale});
            ++i;
        }
        out.push_back(ws);
    }
    return out;
}

void contentBox(const Image& im, int& left, int& top, int& side)
{
    int w = im.w, h = im.h;
    auto px = [&](int x, int y, int k) { return (int)im.px[((size_t)y * w + x) * 4 + k]; };
    for (int i = 0; i < w * h; ++i)
        if (im.px[4 * (size_t)i + 3] < 255)
        {
            left = top = 0;
            side = w;
            return;
        }
    std::vector<std::array<int, 3>> edge;
    for (int x = 0; x < w; ++x)
        edge.push_back({px(x, 0, 0), px(x, 0, 1), px(x, 0, 2)});
    for (int x = 0; x < w; ++x)
        edge.push_back({px(x, h - 1, 0), px(x, h - 1, 1), px(x, h - 1, 2)});
    for (int y = 0; y < h; ++y)
        edge.push_back({px(0, y, 0), px(0, y, 1), px(0, y, 2)});
    for (int y = 0; y < h; ++y)
        edge.push_back({px(w - 1, y, 0), px(w - 1, y, 1), px(w - 1, y, 2)});
    int bg[3];
    for (int k = 0; k < 3; ++k)
    {
        std::vector<int> v;
        for (auto& e : edge)
            v.push_back(e[k]);
        std::sort(v.begin(), v.end());
        bg[k] = v[v.size() / 2];
    }
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            int d = 0;
            for (int k = 0; k < 3; ++k)
                d += std::abs(px(x, y, k) - bg[k]);
            if (d > 96)
            {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
        }
    if (x1 < 0)
    {
        left = top = 0;
        side = std::min(w, h);
        return;
    }
    side = std::max(x1 - x0 + 1, y1 - y0 + 1);
    side = std::min(std::min(w, h), side + 2);
    double cx = (x0 + x1 + 1) / 2.0, cy = (y0 + y1 + 1) / 2.0;
    left = (int)std::nearbyint(std::min(std::max(cx - side / 2.0, 0.0), (double)(w - side)));
    top = (int)std::nearbyint(std::min(std::max(cy - side / 2.0, 0.0), (double)(h - side)));
}
}  // namespace

Image iconScaled(const Image& full, int n, Report* rep, bool whole)
{
    int left, top, side;
    if (whole)
        left = top = 0, side = std::min(full.w, full.h);
    else
        contentBox(full, left, top, side);
    if (rep && n == 48)
    {
        if (side < 48)
            rep->log("  note: the picture is smaller than the icon (%d pixels); it is enlarged", side);
        rep->log("  icon from the square at %d,%d, %d pixels across", left, top, side);
    }
    auto xs = areaWeights(left, side, n), ys = areaWeights(top, side, n);
    Image out;
    out.w = out.h = n;
    out.px.assign((size_t)n * n * 4, 0);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            double r = 0, g = 0, b = 0, a = 0;
            for (const Wt& wy : ys[y])
                for (const Wt& wx : xs[x])
                {
                    const uint8_t* p = &full.px[((size_t)wy.src * full.w + wx.src) * 4];
                    double k = wx.w * wy.w * p[3];
                    r += p[0] * k;
                    g += p[1] * k;
                    b += p[2] * k;
                    a += wx.w * wy.w * p[3];
                }
            uint8_t* d = &out.px[((size_t)y * n + x) * 4];
            if (a <= 0)
                continue;
            d[0] = (uint8_t)(int)(r / a + 0.5);
            d[1] = (uint8_t)(int)(g / a + 0.5);
            d[2] = (uint8_t)(int)(b / a + 0.5);
            d[3] = (uint8_t)std::min(255, (int)(a + 0.5));
        }
    return out;
}

void iconFromBnr(const std::string& bnrPath, Image& full, Report& rep)
{
    std::ifstream f(bnrPath, std::ios::binary);
    if (!f)
        fail("cannot open %s", bnrPath.c_str());
    Bytes b = readRange(f, 0, 0x10000);
    std::string title;
    Image wide;
    readGcBanner(b, wide, title);
    rep.log("icon: the GameCube disc's own banner picture, opening.bnr (%dx%d RGB5A3, \"%s\")", wide.w, wide.h,
            title.c_str());
    // The picture is three times as wide as high and the logo runs edge to edge, so a square
    // cut of it would lose letters. All of it goes into the icon, as wide as the icon, and the
    // bands above and below are its own green: each column's edge colour, smoothed sideways so
    // that no streaks show.
    const int w = wide.w, h = wide.h;
    full.w = w;
    full.h = w;
    full.px.assign((size_t)w * w * 4, 255);
    const int top = (w - h) / 2;
    std::memcpy(&full.px[(size_t)top * w * 4], wide.px.data(), wide.px.size());
    for (int band = 0; band < 2; ++band)
    {
        const int edgeRow = band == 0 ? 0 : h - 1;
        std::vector<double> col(w * 3, 0.0);
        const int radius = 8;
        for (int x = 0; x < w; ++x)
            for (int k = 0; k < 3; ++k)
            {
                double sum = 0;
                int n = 0;
                for (int dx = -radius; dx <= radius; ++dx)
                {
                    int xx = x + dx;
                    if (xx < 0 || xx >= w)
                        continue;
                    // two rows in from the edge, to stay off the picture's own border
                    sum += (wide.px[((size_t)edgeRow * w + xx) * 4 + k] +
                            wide.px[((size_t)(band == 0 ? 1 : h - 2) * w + xx) * 4 + k]) / 2.0;
                    ++n;
                }
                col[(size_t)x * 3 + k] = sum / n;
            }
        const int y0 = band == 0 ? 0 : top + h, y1 = band == 0 ? top : w;
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < w; ++x)
                for (int k = 0; k < 3; ++k)
                    full.px[((size_t)y * w + x) * 4 + k] = (uint8_t)(col[(size_t)x * 3 + k] + 0.5);
    }
    rep.log("  made square: the whole picture at the middle (%d rows), its own green above and below", h);
}

void iconFromTpl(const std::string& tplPath, Image& full, Report& rep)
{
    std::ifstream f(tplPath, std::ios::binary);
    if (!f)
        fail("cannot open %s", tplPath.c_str());
    Bytes b = readRange(f, 0, 0x20000);
    int frames = 0;
    readGcTpl(b, full, frames);
    rep.log("icon: the GameCube disc's save icon, SBGCIcon.tpl (%dx%d, %d picture%s; the first is used)", full.w, full.h,
            frames, frames == 1 ? "" : "s");
}

namespace
{
double lanczos3(double x)
{
    x = std::fabs(x);
    if (x < 1e-9)
        return 1.0;
    if (x >= 3.0)
        return 0.0;
    const double pi = 3.14159265358979323846;
    return 3.0 * std::sin(pi * x) * std::sin(pi * x / 3.0) / (pi * pi * x * x);
}
}  // namespace

Image iconScaledSmooth(const Image& full, int n, Report* rep)
{
    int left, top, side;
    contentBox(full, left, top, side);
    if (rep && n == 48)
        rep->log("  icon from the square at %d,%d, %d pixels across, resampled with Lanczos-3", left, top, side);
    // For each output pixel: source taps and weights along one axis (the same for x and y).
    struct Tap
    {
        int src;
        double w;
    };
    std::vector<std::vector<Tap>> taps(n);
    const double scale = (double)side / n, support = 3.0 * std::max(1.0, scale);
    for (int d = 0; d < n; ++d)
    {
        double c = (d + 0.5) * scale - 0.5;
        double sum = 0;
        for (int i = (int)std::floor(c - support); i <= (int)std::ceil(c + support); ++i)
        {
            double w = lanczos3((i - c) / std::max(1.0, scale));
            if (w == 0.0)
                continue;
            int s = std::min(std::max(i, 0), side - 1);  // the edge pixels repeat
            taps[d].push_back({s, w});
            sum += w;
        }
        for (Tap& t : taps[d])
            t.w /= sum;
    }
    Image out;
    out.w = out.h = n;
    out.px.assign((size_t)n * n * 4, 0);
    std::vector<double> tmp((size_t)n * side * 4);  // columns done: n wide, side high, premultiplied
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < n; ++x)
        {
            double acc[4] = {0, 0, 0, 0};
            for (const Tap& t : taps[x])
            {
                const uint8_t* p = &full.px[((size_t)(top + y) * full.w + left + t.src) * 4];
                double a = p[3] / 255.0;
                acc[0] += t.w * p[0] * a, acc[1] += t.w * p[1] * a, acc[2] += t.w * p[2] * a, acc[3] += t.w * a;
            }
            for (int k = 0; k < 4; ++k)
                tmp[((size_t)y * n + x) * 4 + k] = acc[k];
        }
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            double acc[4] = {0, 0, 0, 0};
            for (const Tap& t : taps[y])
                for (int k = 0; k < 4; ++k)
                    acc[k] += t.w * tmp[((size_t)t.src * n + x) * 4 + k];
            double a = std::min(1.0, std::max(0.0, acc[3]));
            uint8_t* d = &out.px[((size_t)y * n + x) * 4];
            if (a < 1.0 / 512)
                continue;
            for (int k = 0; k < 3; ++k)
                d[k] = (uint8_t)std::min(255.0, std::max(0.0, acc[k] / acc[3] + 0.5));
            d[3] = (uint8_t)(a * 255 + 0.5);
        }
    return out;
}

// =============================================================================================
// PNG
// =============================================================================================
Bytes pngBytes(const Image& im)
{
    static uint32_t table[256];
    static bool init = false;
    if (!init)
    {
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    auto crc = [&](const uint8_t* p, size_t n) {
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < n; ++i)
            c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
        return c ^ 0xFFFFFFFFu;
    };
    auto be32 = [](Bytes& b, uint32_t v) {
        for (int i = 3; i >= 0; --i)
            b.push_back((uint8_t)(v >> (8 * i)));
    };
    auto chunk = [&](Bytes& out, const char* type, const Bytes& d) {
        be32(out, (uint32_t)d.size());
        Bytes t(type, type + 4);
        t.insert(t.end(), d.begin(), d.end());
        out.insert(out.end(), t.begin(), t.end());
        be32(out, crc(t.data(), t.size()));
    };
    Bytes raw;
    for (int y = 0; y < im.h; ++y)
    {
        raw.push_back(0);
        raw.insert(raw.end(), im.px.begin() + (size_t)y * im.w * 4, im.px.begin() + ((size_t)y + 1) * im.w * 4);
    }
    Bytes z = {0x78, 0x01};
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t c : raw)
    {
        s1 = (s1 + c) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    for (size_t o = 0; o < raw.size(); o += 65535)
    {
        size_t n = std::min<size_t>(65535, raw.size() - o);
        z.push_back(o + n >= raw.size() ? 1 : 0);
        z.push_back((uint8_t)n);
        z.push_back((uint8_t)(n >> 8));
        z.push_back((uint8_t)~n);
        z.push_back((uint8_t)(~n >> 8));
        z.insert(z.end(), raw.begin() + o, raw.begin() + o + n);
    }
    be32(z, (s2 << 16) | s1);
    Bytes out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Bytes ihdr;
    be32(ihdr, (uint32_t)im.w);
    be32(ihdr, (uint32_t)im.h);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", Bytes());
    return out;
}
}  // namespace bm
