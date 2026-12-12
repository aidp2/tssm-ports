#include "bmRun.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "bmSha256.h"

namespace bm
{
// ---------------------------------------------------------------------------------------------
// The settings file
// ---------------------------------------------------------------------------------------------
namespace
{
std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return s.substr(a, b - a);
}
// A hex SHA-256 only; anything else is dropped, so a hand-edited file cannot say something odd.
std::string hex64(const std::string& s)
{
    if (s.size() != 64)
        return std::string();
    std::string o;
    for (char c : s)
    {
        if (c >= 'A' && c <= 'F')
            c = (char)(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return std::string();
        o += c;
    }
    return o;
}
}  // namespace

bool MakerSettings::read(const std::string& path)
{
    std::ifstream f(path);
    if (!f)
        return false;
    std::string line;
    while (std::getline(f, line))
    {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[')
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "animation" && !v.empty() && v.size() < 80 && v.find('/') == std::string::npos &&
            v.find('\\') == std::string::npos)
            anim = v;
        else if (k == "icon")
            iconSource = v == "xbox" ? 1 : v == "gamecube-save" ? 2 : v == "gamecube-banner" ? 3 : 0;
        else if (k == "name")
            nameKind = v == "full" ? 1 : v == "own" ? 2 : 0;
        else if (k == "sound")
            sound = v == "spongebob" ? 1 : 0;
        else if (k == "name_text")
            nameText = v;
        else if (k == "built_for")
            builtFor = v.substr(0, 24);
        else if (k == "icon_sha256")
            iconSha = hex64(v);
        else if (k == "banner_sha256")
            bannerSha = hex64(v);
        else if (k == "tried_for")
            triedFor = v.substr(0, 24);
    }
    return true;
}

bool MakerSettings::write(const std::string& path, std::string& why) const
{
    const std::string tmp = path + ".new";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f)
        {
            why = "cannot write " + tmp;
            return false;
        }
        const char* icon = iconSource == 1 ? "xbox" : iconSource == 2 ? "gamecube-save" : iconSource == 3 ? "gamecube-banner" : "auto";
        const char* nm = nameKind == 1 ? "full" : nameKind == 2 ? "own" : "short";
        const char* snd = sound == 1 ? "spongebob" : "patrick";
        f << "# The 3DS banner maker's settings (Settings, HOME Menu banner). Made for this console\n"
             "# only: the banner and icon it installs come from your own game files.\n"
             "# animation: a Patty Wagon animation of the car's package\n"
             "# icon:      auto, xbox, gamecube-save or gamecube-banner\n"
             "# name:      short (the build's own name), full (the whole game name) or own (name_text)\n"
             "# sound:     patrick (\"How much of a man do I have to be?\") or spongebob (\"We're meeen!\")\n"
          << "animation=" << anim << "\n"
          << "icon=" << icon << "\n"
          << "name=" << nm << "\n"
          << "name_text=" << nameText << "\n"
          << "sound=" << snd << "\n"
          << "# What the last run recorded; the updater reads these.\n"
          << "built_for=" << builtFor << "\n"
          << "icon_sha256=" << iconSha << "\n"
          << "banner_sha256=" << bannerSha << "\n"
          << "tried_for=" << triedFor << "\n";
        f.flush();
        if (!f)
        {
            why = "cannot write " + tmp;
            return false;
        }
    }
    // The SD card's rename does not replace a file.
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0)
    {
        why = "cannot put " + path + " in place";
        return false;
    }
    return true;
}

std::u16string utf8ToU16(const std::string& s, size_t maxChars)
{
    std::u16string o;
    for (size_t i = 0; i < s.size() && o.size() < maxChars;)
    {
        uint8_t c = (uint8_t)s[i];
        uint32_t cp = '?';
        int extra = 0;
        if (c < 0x80)
            cp = c;
        else if ((c & 0xE0) == 0xC0)
            cp = c & 0x1F, extra = 1;
        else if ((c & 0xF0) == 0xE0)
            cp = c & 0x0F, extra = 2;
        else if ((c & 0xF8) == 0xF0)
            cp = c & 0x07, extra = 3;
        ++i;
        for (int k = 0; k < extra; ++k)
        {
            if (i < s.size() && ((uint8_t)s[i] & 0xC0) == 0x80)
                cp = (cp << 6) | ((uint8_t)s[i] & 0x3F), ++i;
            else
            {
                cp = '?';
                break;
            }
        }
        if (cp < 0x20)
            continue;
        if (cp >= 0x10000)
        {
            if (o.size() + 2 > maxChars)
                break;
            cp -= 0x10000;
            o += (char16_t)(0xD800 + (cp >> 10));
            o += (char16_t)(0xDC00 + (cp & 0x3FF));
        }
        else
            o += (char16_t)cp;
    }
    return o;
}

SmdhNames namesFor(const MakerSettings& s, const std::string& buildName)
{
    SmdhNames n;
    std::u16string name;
    if (s.nameKind == 1)
        name = utf8ToU16("The SpongeBob SquarePants Movie", 63);
    else if (s.nameKind == 2)
        name = utf8ToU16(trim(s.nameText), 48);
    if (name.empty())
        name = utf8ToU16(buildName.empty() ? "TSSM Dehydrated" : buildName, 63);
    n.shortName = name;
    n.longName = name;
    // The HOME Menu's name bubble breaks a long name where the line is full, even inside a
    // word (seen on the console). A long name gets its own line break at the
    // space nearest its middle.
    if (name.size() > 30 && name.find(u'\n') == std::u16string::npos)
    {
        size_t best = std::u16string::npos;
        const size_t mid = name.size() / 2;
        for (size_t i = 1; i + 1 < name.size(); ++i)
            if (name[i] == u' ' && (best == std::u16string::npos || (i > mid ? i - mid : mid - i) < (best > mid ? best - mid : mid - best)))
                best = i;
        if (best != std::u16string::npos)
            n.longName[best] = u'\n';
    }
    n.publisher = u"aidp2";
    return n;
}

// ---------------------------------------------------------------------------------------------
// The file as a source
// ---------------------------------------------------------------------------------------------
FileByteSource::FileByteSource(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    f_ = f;
    if (f && std::fseek(f, 0, SEEK_END) == 0)
    {
        long n = std::ftell(f);
        size_ = n > 0 ? (uint64_t)n : 0;
        pos_ = (uint64_t)-1;
    }
}
FileByteSource::~FileByteSource()
{
    if (f_)
        std::fclose(static_cast<FILE*>(f_));
}
bool FileByteSource::read(uint64_t off, void* dst, size_t n)
{
    FILE* f = static_cast<FILE*>(f_);
    if (!f || off + n > size_)
        return false;
    if (pos_ != off && std::fseek(f, (long)off, SEEK_SET) != 0)
        return false;
    size_t got = std::fread(dst, 1, n, f);
    pos_ = off + got;
    return got == n;
}

// ---------------------------------------------------------------------------------------------
// The run
// ---------------------------------------------------------------------------------------------
std::string pickSourceCia(const std::vector<std::string>& candidates, uint64_t titleId, uint16_t titleVersion,
                          std::string& why)
{
    std::string other;
    for (const std::string& path : candidates)
    {
        FileByteSource src(path);
        if (!src.ok() || src.size() < 0x2020)
            continue;
        try
        {
            CiaRebuild r(src);
            if (r.titleId() != titleId)
                continue;
            if (r.titleVersion() != titleVersion)
            {
                other = path;
                continue;
            }
            return path;
        }
        catch (const std::exception&)
        {
        }
    }
    why = other.empty() ? "The game's own .cia file is needed once, and none was found."
                        : "A .cia of this game was found, but not of this version (the one installed).";
    return std::string();
}

namespace
{
struct Prog
{
    MakerHost* host;
};
void progThunk(void* ctx, const char* what, uint64_t done, uint64_t total)
{
    static_cast<Prog*>(ctx)->host->progress(what, done, total);
}
void lineThunk(void* ctx, const char* line)
{
    static_cast<MakerHost*>(ctx)->say(line);
}

std::string hexOf(const Bytes& b)
{
    uint8_t h[32];
    char hex[65];
    Sha256::hash(b.data(), b.size(), h);
    toHex(h, 32, hex);
    return hex;
}
}  // namespace

MakerResult runMaker(const MakerJob& job, MakerHost& host)
{
    MakerResult res;
    const bool make = job.mode == MakerJob::Make;
    try
    {
        // 1. The game's own .cia: every other part of a new install comes from it.
        host.say("Looking for the game's .cia file");
        std::string why;
        std::string path = pickSourceCia(job.ciaCandidates, job.titleId, job.sourceVersion ? job.sourceVersion : job.titleVersion, why);
        if (path.empty())
        {
            res.message = why +
                          " Copy the .cia you installed the game from to the SD card as 3ds/tssm/game.cia, "
                          "then try again.";
            return res;
        }
        host.say(("Using " + path).c_str());
        res.source = path;
        FileByteSource src(path);
        CiaRebuild rebuild(src);
        Prog prog{&host};
        rebuild.verifySource(progThunk, &prog);
        res.pastCheck = true;

        Bytes icon, banner;  // empty: the .cia's own stay
        if (make)
        {
            if (job.gameFiles.empty())
            {
                res.message = "The game's files were not found, so there is nothing to make the banner from.";
                return res;
            }
            host.say("Making the banner from your game files");
            BannerOptions opt;
            opt.gameFiles = job.gameFiles;
            opt.anim = job.settings.anim;
            opt.iconSource = job.settings.iconSource;
            opt.sound = job.settings.sound;
            opt.names = namesFor(job.settings, job.buildName);
            BannerResult br;
            Report rep;
            rep.echo = false;  // the host shows the lines (the console, a log file)
            rep.hook = lineThunk;
            rep.hookCtx = &host;
            makeBanner(opt, br, rep);
            banner = br.bnr;
            if (!br.icn.empty())
                icon = br.icn;
            else
            {
                // no picture to make an icon from: the .cia's own icon, with the chosen name
                Bytes own;
                if (!rebuild.sourceExeFsFile("icon", own))
                    fail("the .cia has no icon");
                icon = smdhRenamed(own, opt.names);
                host.say("No icon picture in the game files: the standard icon stays");
            }
        }
        else
        {
            // The standard look is the .cia's own, when it is the release's: its icon and banner
            // are the ones this build shipped with (romfs:/update/art.txt).
            const char* parts[2] = {"icon", "banner"};
            for (const char* part : parts)
            {
                uint8_t h[32];
                char hex[65], want[65];
                if (!rebuild.sourceExeFsHash(part, h) || !host.packedArt(part, want))
                {
                    res.message = "Cannot tell whether the game's .cia has the standard icon and banner.";
                    return res;
                }
                toHex(h, 32, hex);
                if (std::string(hex) != want)
                {
                    res.message = "The .cia at 3ds/tssm/game.cia has an icon or banner of its own, not the standard "
                                  "ones. Put the public .cia there and try again.";
                    return res;
                }
            }
        }

        rebuild.setArt(icon, banner);
        // Every run installs a newer version than the installed one: the HOME Menu refreshes a
        // title's cached icon and name only when its version changes, and AM refuses an older
        // version than the installed one (0xD8E08027, seen on the console for the standard
        // look). The updater does the same for a release below a made version.
        {
            const uint16_t base = job.titleVersion > rebuild.titleVersion() ? job.titleVersion : rebuild.titleVersion();
            if (base == 0xFFFF)
                fail("the title's version cannot go any higher");
            rebuild.setTitleVersion((uint16_t)(base + 1));
        }
        rebuild.prepare(progThunk, &prog);
        host.say(rebuild.ncchResigned() ? "The new title is ready" : "The new title is ready (header left as it was)");

        host.say("Installing it over the game");
        std::string iwhy;
        ByteSink* sink = host.beginInstall(iwhy);
        if (!sink)
        {
            res.message = iwhy;
            return res;
        }
        try
        {
            rebuild.emit(*sink, progThunk, &prog);
        }
        catch (...)
        {
            host.cancelInstall(sink);
            throw;
        }
        if (!host.finishInstall(sink, iwhy))
        {
            res.message = iwhy;
            return res;
        }
        // What the HOME Menu shows now, for the updater: the icon and banner as the title has them.
        Bytes nowIcon = icon, nowBanner = banner;
        if (nowIcon.empty())
            rebuild.sourceExeFsFile("icon", nowIcon);
        if (nowBanner.empty())
            rebuild.sourceExeFsFile("banner", nowBanner);
        res.iconSha = hexOf(nowIcon);
        res.bannerSha = hexOf(nowBanner);
        res.ok = true;
        res.message = make ? "Your banner is installed." : "The standard look is back.";
    }
    catch (const std::exception& e)
    {
        res.ok = false;
        res.message = std::string("Stopped: ") + e.what() + ". The game was left as it was.";
    }
    return res;
}
}  // namespace bm
