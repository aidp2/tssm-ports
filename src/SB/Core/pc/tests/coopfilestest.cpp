// tssm_coopfilestest: co-op's check of the game files (iCoopAssets.cpp) writes no
// file but its own cache, and ends early when the game quits. A made-up game
// folder; no game, no data.
//
//   tssm_coopfilestest <scratch folder>

#include "iCoopInternal.h"
#include "iHost.h"

#include <stdio.h>
#include <string.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

static std::string sSaveRoot;

// Stands in for the save folder.
const char* iSaveStoreRoot()
{
    return sSaveRoot.c_str();
}

static int sFailures;

#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
        {                                                                                          \
            printf("FAILED line %d: %s\n", __LINE__, #x);                                          \
            sFailures++;                                                                           \
        }                                                                                          \
    } while (0)

static void Write(const std::string& path, const std::string& bytes)
{
    FILE* fp = fopen(path.c_str(), "wb");
    if (fp == NULL || fwrite(bytes.data(), 1, bytes.size(), fp) != bytes.size())
    {
        printf("FAILED: cannot write %s\n", path.c_str());
        sFailures++;
    }
    if (fp != NULL)
    {
        fclose(fp);
    }
}

static bool Is(const std::string& path, const std::string& bytes)
{
    FILE* fp = fopen(path.c_str(), "rb");
    if (fp == NULL)
    {
        return false;
    }
    std::string got(bytes.size() + 1, '\0');
    got.resize(fread(&got[0], 1, got.size(), fp));
    fclose(fp);
    return got == bytes;
}

static bool Exists(const std::string& path)
{
    iHostFileInfo info;
    return iHostStat(path.c_str(), &info) != 0;
}

static S32 FilesIn(const std::string& folder)
{
    S32 n = 0;
    iHostDir* d = iHostDirOpen(folder.c_str());
    while (d != NULL && iHostDirNext(d) != NULL)
    {
        n++;
    }
    if (d != NULL)
    {
        iHostDirClose(d);
    }
    return n;
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("usage: tssm_coopfilestest <scratch folder>\n");
        return 2;
    }
    const std::string scratch = argv[1], game = scratch + "/game", mods = scratch + "/mods";
    sSaveRoot = scratch + "/save";
    for (const std::string& dir : { scratch, game, game + "/MN", mods, sSaveRoot })
    {
        iHostMakeDir(dir.c_str());
    }
    const std::string boot = "the boot package", menu = "the menu package";
    const std::string bootPath = game + "/boot.HIP", menuPath = game + "/MN/mnui_US.hip";
    const std::string own = sSaveRoot + "/coop_files.cache";
    Write(bootPath, boot);
    Write(menuPath, menu);
    remove(own.c_str());
    const S32 gameFiles = FilesIn(game), menuFiles = FilesIn(game + "/MN");

    iCoopAssetJob job;
    job.assetRoot = game;
    uint8_t first[iNet::kHashSize], hash[iNet::kHashSize];
    char why[160];
    size_t files = 0;

    // Anywhere but its own place: the same hash, and nothing is written there.
    // `stale` is what the path read as once its string was gone: a game file's,
    // written into the memory it had left.
    const std::string stale = menuPath + std::string(1, '\0') + "cache";
    const std::string wrong[] = { menuPath,
                                  stale,
                                  bootPath,
                                  own + std::string(1, '\0') + "x",
                                  game + "/coop_files.cache",
                                  sSaveRoot + "/other.cache",
                                  "" };
    for (const std::string& path : wrong)
    {
        job.cachePath = path;
        CHECK(iCoopHashAssets(job, first, why, sizeof(why), &files));
        CHECK(files == 2);
        CHECK(Is(bootPath, boot));
        CHECK(Is(menuPath, menu));
        CHECK(FilesIn(game) == gameFiles && FilesIn(game + "/MN") == menuFiles);
        CHECK(FilesIn(sSaveRoot) == 0);
        Write(bootPath, boot);
        Write(menuPath, menu);
    }

    // Its own place: written, and used the next time.
    job.cachePath = own;
    CHECK(iCoopHashAssets(job, hash, why, sizeof(why), &files) && memcmp(first, hash, sizeof(hash)) == 0);
    CHECK(Exists(own) && FilesIn(sSaveRoot) == 1);
    CHECK(iCoopHashAssets(job, hash, why, sizeof(why), &files) && memcmp(first, hash, sizeof(hash)) == 0);

    // The game quits during a check: it ends early, and writes nothing. One file,
    // read again for each of 100 spellings of its path: 1.6 GB, some seconds' work.
    remove(own.c_str());
    Write(mods + "/big.bin", std::string(16 << 20, 'x'));
    for (int i = 1; i <= 100; i++)
    {
        job.mods.push_back(mods + std::string(i, '/'));
    }
    bool done = false;
    iCoopHashStop(false);
    const auto start = std::chrono::steady_clock::now();
    std::thread check([&]() { done = iCoopHashAssets(job, hash, why, sizeof(why), &files); });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    const auto quit = std::chrono::steady_clock::now();
    iCoopHashStop(true);
    check.join();
    const auto ended = std::chrono::steady_clock::now();
    printf("stopped after %d ms; ended %d ms later (%s)\n",
           (int)std::chrono::duration_cast<std::chrono::milliseconds>(quit - start).count(),
           (int)std::chrono::duration_cast<std::chrono::milliseconds>(ended - quit).count(), why);
    CHECK(!done);
    CHECK(FilesIn(sSaveRoot) == 0);

    // One that starts once quitting has begun is the same.
    job.mods.clear();
    CHECK(iCoopHashStopped());
    CHECK(!iCoopHashAssets(job, hash, why, sizeof(why), &files));
    CHECK(FilesIn(sSaveRoot) == 0);
    iCoopHashStop(false);
    CHECK(iCoopHashAssets(job, hash, why, sizeof(why), &files) && memcmp(first, hash, sizeof(hash)) == 0);
    CHECK(Exists(own));

    printf("%s\n", sFailures == 0 ? "tssm_coopfilestest: all passed" : "tssm_coopfilestest: FAILED");
    return sFailures == 0 ? 0 : 1;
}
