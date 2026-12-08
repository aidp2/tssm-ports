// tssm_fmvtest: the movie decoder (iFMVDecoder.h, the FFmpeg backend) on the
// discs' own movies, without the game, a window or an audio device.
//
//     tssm_fmvtest <scratch folder> <FMV folder>...
//
// Each FMV folder is a disc's FMV/ (the Xbox's, the GameCube's); every .bik in
// it is played the way iFMV.cpp pulls it -- the sound first, 8192 samples
// at a time and as far ahead as the player's audio queue, then a picture --
// to the end. What it checks:
//
//   * every movie opens with a believable size and frame rate, and decodes to
//     its end: pictures with times that never go back, and its sound;
//   * the sound and the pictures end together: the sound's length is within
//     50 ms of the last picture's end;
//   * after the end, more asking gives nothing, and stays that way;
//   * a missing file, an empty one and one of garbage do not open; a movie cut
//     short opens or not, and if it opens it ends early and cleanly;
//   * a movie closed part-way (a skip) and opened again plays in full, the
//     same as the first time; two movies open at once do not disturb each
//     other.
//
// Exit code 0 when every check passed; 0 with a line saying so when there is
// no FMV folder to read.

#include "iFMVDecoder.h"

extern "C"
{
#include <libavutil/log.h>
}

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

// iFMVDecoder.h asks iFMV.cpp, which this test does not link, which byte red goes in: the
// answer off OpenGL (IRASTERFILL_RED), as the decoder used before it asked.
S32 iFMVRasterRed()
{
    return 2;
}

static int sChecks;
static int sFailures;

#define CHECK(cond, ...)                                                                           \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(cond))                                                                               \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("FAIL %s:%d: %s -- ", __FILE__, __LINE__, #cond);                               \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

// What playing a movie to its end (or for `maxFrames` pictures) gave.
struct Played
{
    bool opened;
    iFMVDecoderInfo info;
    int frames;
    bool ordered;   // picture times never went back
    F32 firstPts;
    F32 lastPts;
    double audio;   // seconds of sound read
    bool endStays;  // after the end, more asking gave nothing
    unsigned hash;  // of a few pixels of every picture
};

static Played Play(const std::string& path, int maxFrames = -1)
{
    Played p;
    memset(&p, 0, sizeof(p));
    p.ordered = true;
    p.firstPts = -1.0f;
    p.lastPts = -1.0f;
    p.hash = 2166136261u;

    iFMVDecoder* d = iFMVDecoderOpen(path.c_str(), &p.info);
    p.opened = d != NULL;
    if (d == NULL)
    {
        return p;
    }

    // iFMV.cpp reads the sound 8192 samples at a time, before each picture,
    // for as long as the device takes it: the device queue (160 ms,
    // iFMVAudioSDL.cpp's kQueueMs) ahead of the picture clock, plus the read
    // it is still holding.
    const U32 kChunk = 8192;
    const double kQueue = 0.160;
    std::vector<S16> buf(kChunk * (p.info.channels != 0 ? p.info.channels : 2));
    U64 samples = 0;
    const void* pixels = NULL;
    U32 pitch = 0;
    F32 pts = 0.0f;
    // A cap on the loop, in case a damaged file never says it has ended.
    const int kMostFrames = 200000;
    while (p.frames < kMostFrames && (maxFrames < 0 || p.frames < maxFrames))
    {
        // The sound first, as the player keeps it ahead of the picture.
        if (p.info.sample_rate != 0)
        {
            double clock = p.frames * (double)p.info.frame_time;
            while ((double)samples / p.info.sample_rate < clock + kQueue)
            {
                U32 got = iFMVDecoderReadAudio(d, &buf[0], kChunk);
                if (got == 0)
                {
                    break;
                }
                samples += got;
            }
        }
        if (!iFMVDecoderNextFrame(d, &pixels, &pitch, &pts))
        {
            break;
        }
        if (p.frames == 0)
        {
            p.firstPts = pts;
        }
        p.ordered = p.ordered && (pts < 0.0f || pts >= p.lastPts);
        p.lastPts = pts;
        p.frames++;
        if (pixels != NULL && pitch >= p.info.width * 4)
        {
            const U8* px = (const U8*)pixels;
            U32 rows[3] = { 0, p.info.height / 2, p.info.height - 1 };
            for (int r = 0; r < 3; r++)
            {
                for (U32 x = 0; x < p.info.width * 4; x += 97)
                {
                    p.hash = (p.hash ^ px[(size_t)rows[r] * pitch + x]) * 16777619u;
                }
            }
        }
    }

    if (maxFrames < 0)
    {
        // The rest of the sound, which the player leaves once the picture
        // has ended: read here only to measure the sound's length. Then
        // nothing more of either.
        if (p.info.sample_rate != 0)
        {
            for (;;)
            {
                U32 got = iFMVDecoderReadAudio(d, &buf[0], kChunk);
                if (got == 0)
                {
                    break;
                }
                samples += got;
            }
        }
        p.endStays = true;
        for (int i = 0; i < 3; i++)
        {
            p.endStays = p.endStays && !iFMVDecoderNextFrame(d, &pixels, &pitch, &pts) &&
                         iFMVDecoderReadAudio(d, &buf[0], 1024) == 0;
        }
    }
    p.audio = p.info.sample_rate != 0 ? (double)samples / p.info.sample_rate : 0.0;
    iFMVDecoderClose(d);
    return p;
}

static std::vector<std::string> MoviesIn(const std::string& folder)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end;
         it.increment(ec))
    {
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".bik" && it->is_regular_file(ec))
        {
            out.push_back(it->path().generic_string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

static std::vector<U8> ReadAll(const std::string& path)
{
    std::vector<U8> out;
    FILE* fp = fopen(path.c_str(), "rb");
    if (fp == NULL)
    {
        return out;
    }
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len > 0)
    {
        out.resize((size_t)len);
        if (fread(&out[0], 1, out.size(), fp) != out.size())
        {
            out.clear();
        }
    }
    fclose(fp);
    return out;
}

static bool WriteFile(const std::string& path, const U8* data, size_t len)
{
    FILE* fp = fopen(path.c_str(), "wb");
    if (fp == NULL)
    {
        return false;
    }
    bool ok = len == 0 || fwrite(data, 1, len, fp) == len;
    return fclose(fp) == 0 && ok;
}

static void TestFolder(const std::string& folder)
{
    std::vector<std::string> movies = MoviesIn(folder);
    printf("-- %s: %d movies\n", folder.c_str(), (int)movies.size());
    CHECK(!movies.empty(), "no .bik in %s", folder.c_str());

    double worst = 0.0;
    std::string worstName;
    int frames = 0;
    for (size_t i = 0; i < movies.size(); i++)
    {
        const std::string& m = movies[i];
        std::string name = std::filesystem::path(m).filename().string();
        Played p = Play(m);
        CHECK(p.opened, "%s does not open", name.c_str());
        if (!p.opened)
        {
            continue;
        }
        CHECK(p.info.width >= 64 && p.info.width <= 1920 && p.info.height >= 64 &&
                  p.info.height <= 1080,
              "%s: %ux%u", name.c_str(), p.info.width, p.info.height);
        CHECK(p.info.frame_time > 1.0f / 121.0f && p.info.frame_time < 1.0f,
              "%s: frame time %f", name.c_str(), p.info.frame_time);
        CHECK(p.frames > 0, "%s: no pictures", name.c_str());
        CHECK(p.ordered, "%s: picture times go back", name.c_str());
        CHECK(p.endStays, "%s: more came after the end", name.c_str());
        frames += p.frames;
        if (p.info.sample_rate != 0)
        {
            CHECK(p.info.channels >= 1 && p.info.channels <= 8, "%s: %u channels", name.c_str(),
                  p.info.channels);
            double end = p.lastPts + p.info.frame_time;
            double diff = fabs(p.audio - end);
            CHECK(diff <= 0.050, "%s: %.3f s of sound, pictures end at %.3f s", name.c_str(),
                  p.audio, end);
            if (diff > worst)
            {
                worst = diff;
                worstName = name;
            }
        }
    }
    printf("   %d pictures; sound and pictures end at most %.0f ms apart (%s)\n", frames,
           worst * 1000.0, worstName.c_str());

    if (movies.empty())
    {
        return;
    }

    // A skip: closed part-way, then the same movie again and another one.
    std::string first = movies[0];
    std::string second = movies.size() > 1 ? movies[1] : movies[0];
    Played full = Play(first);
    Played part = Play(first, 10);
    CHECK(part.opened && part.frames == 10, "part-way: %d pictures", part.frames);
    Played again = Play(first);
    CHECK(again.frames == full.frames && again.hash == full.hash &&
              fabs(again.audio - full.audio) < 1e-6,
          "after a skip: %d pictures (%d the first time)", again.frames, full.frames);
    Played next = Play(second);
    CHECK(next.opened && next.frames > 0, "the next movie after a skip");

    // Two open at once, pulled in turns: each the same as on its own.
    Played alone = Play(second);
    iFMVDecoderInfo ia, ib;
    iFMVDecoder* a = iFMVDecoderOpen(first.c_str(), &ia);
    iFMVDecoder* b = iFMVDecoderOpen(second.c_str(), &ib);
    CHECK(a != NULL && b != NULL, "two at once");
    if (a != NULL && b != NULL)
    {
        int na = 0;
        int nb = 0;
        bool moreA = true;
        bool moreB = true;
        const void* px;
        U32 pitch;
        F32 pts;
        while (moreA || moreB)
        {
            if (moreA && (moreA = iFMVDecoderNextFrame(a, &px, &pitch, &pts) != 0))
            {
                na++;
            }
            if (moreB && (moreB = iFMVDecoderNextFrame(b, &px, &pitch, &pts) != 0))
            {
                nb++;
            }
        }
        CHECK(na == full.frames && nb == alone.frames, "two at once: %d and %d (%d and %d)", na,
              nb, full.frames, alone.frames);
    }
    iFMVDecoderClose(a);
    iFMVDecoderClose(b);
}

static void TestDamaged(const std::string& scratch, const std::string& movie)
{
    printf("-- missing and damaged files\n");
    iFMVDecoderInfo info;
    CHECK(iFMVDecoderOpen((scratch + "/no such movie.bik").c_str(), &info) == NULL, "missing");
    CHECK(iFMVDecoderOpen(NULL, &info) == NULL, "no path");
    CHECK(iFMVDecoderNextFrame(NULL, NULL, NULL, NULL) == FALSE, "no decoder");
    S16 s[16];
    CHECK(iFMVDecoderReadAudio(NULL, s, 4) == 0, "no decoder's sound");
    iFMVDecoderClose(NULL);

    std::string empty = scratch + "/empty.bik";
    WriteFile(empty, NULL, 0);
    CHECK(iFMVDecoderOpen(empty.c_str(), &info) == NULL, "empty file");

    std::vector<U8> junk(65536);
    unsigned x = 12345;
    for (size_t i = 0; i < junk.size(); i++)
    {
        x = x * 1103515245u + 12345u;
        junk[i] = (U8)(x >> 16);
    }
    std::string garbage = scratch + "/garbage.bik";
    WriteFile(garbage, &junk[0], junk.size());
    Played g = Play(garbage);
    CHECK(!g.opened || g.frames == 0, "garbage: %d pictures", g.frames);

    if (movie.empty())
    {
        return;
    }
    std::vector<U8> bytes = ReadAll(movie);
    CHECK(bytes.size() > 4096, "%s", movie.c_str());
    if (bytes.size() <= 4096)
    {
        return;
    }
    Played full = Play(movie);

    // The same movie, its header kept and its body garbage.
    std::vector<U8> scrambled = bytes;
    for (size_t i = 1024; i < scrambled.size(); i++)
    {
        scrambled[i] = junk[i % junk.size()];
    }
    std::string bad = scratch + "/scrambled.bik";
    WriteFile(bad, &scrambled[0], scrambled.size());
    Played sc = Play(bad);
    CHECK(!sc.opened || sc.endStays, "scrambled body: ends cleanly");

    // Cut short at a few points: what opens ends early, cleanly.
    const double cuts[] = { 0.01, 0.3, 0.7 };
    for (int i = 0; i < 3; i++)
    {
        size_t n = (size_t)(bytes.size() * cuts[i]);
        std::string cut = scratch + "/cut.bik";
        WriteFile(cut, &bytes[0], n);
        Played c = Play(cut);
        CHECK(!c.opened || (c.frames < full.frames && c.endStays), "cut at %.0f%%: %d of %d",
              cuts[i] * 100.0, c.frames, full.frames);
        printf("   cut at %.0f%%: %s, %d of %d pictures\n", cuts[i] * 100.0,
               c.opened ? "opens" : "does not open", c.frames, full.frames);
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("usage: tssm_fmvtest <scratch folder> <FMV folder>...\n");
        return 2;
    }
    std::string scratch = argv[1];
    std::error_code ec;
    std::filesystem::create_directories(scratch, ec);
    // FFmpeg's own notes (a slow colour conversion, the damaged files' corrupt
    // packets) would bury the results.
    av_log_set_level(AV_LOG_QUIET);
    printf("decoder: %s\n", iFMVDecoderName());

    std::string firstMovie;
    int folders = 0;
    for (int i = 2; i < argc; i++)
    {
        std::vector<std::string> movies = MoviesIn(argv[i]);
        if (movies.empty())
        {
            printf("no movies in %s: skipped\n", argv[i]);
            continue;
        }
        folders++;
        TestFolder(argv[i]);
        if (firstMovie.empty())
        {
            // The first story movie: long, with sound.
            for (size_t m = 0; m < movies.size(); m++)
            {
                if (movies[m].find("Story1.") != std::string::npos)
                {
                    firstMovie = movies[m];
                }
            }
            if (firstMovie.empty())
            {
                firstMovie = movies[0];
            }
        }
    }
    TestDamaged(scratch, firstMovie);
    if (folders == 0)
    {
        printf("no FMV folder: only the missing-file checks ran\n");
    }

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
