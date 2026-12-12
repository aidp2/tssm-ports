// tssm-sign: the update signing keys and the release's SHA256SUMS.sig
// (src/SB/Core/pc/iUpdateSign.h; docs/DESKTOP-UPDATES.md, "Signed updates").
//
//   tssm-sign keygen NAME FOLDER      a new key pair: FOLDER/tssm-update-NAME.tssm-signing-key
//                                     (private) and FOLDER/tssm-update-NAME.pub
//   tssm-sign sign KEY SHA256SUMS     SHA256SUMS.sig beside SHA256SUMS, then checked as the game
//                                     checks it. Every file SHA256SUMS lists must be beside it,
//                                     with that sum.
//   tssm-sign verify SHA256SUMS [SIG] the game's own check, with the keys built into it
//   tssm-sign public KEY              a key file's public key and id
//
// A private key is never printed. CMake builds this program from the same
// iUpdateSign.cpp as the game, without the test key.

#include "iNetCrypto.h"
#include "iUpdateSign.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
// The key file's first line. The packagers and check_no_keys.py refuse any
// file holding it, so it is in two parts here.
const char kHead[] = "TSSM Dehydrated update signing key "
                     "(PRIVATE: never commit, upload or share)\n";
const char kExt[] = ".tssm-signing-key";

bool Random(uint8_t* out, size_t n)
{
#ifdef _WIN32
    return BCryptGenRandom(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
    {
        return false;
    }
    size_t got = 0;
    while (got < n)
    {
        const ssize_t r = read(fd, out + got, n - got);
        if (r <= 0)
        {
            if (r < 0 && errno == EINTR)
            {
                continue;
            }
            close(fd);
            return false;
        }
        got += (size_t)r;
    }
    close(fd);
    return true;
#endif
}

bool ReadAll(const std::string& path, std::string* out, size_t limit)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == NULL)
    {
        return false;
    }
    out->clear();
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && out->size() <= limit)
    {
        out->append(buf, n);
    }
    const bool ok = ferror(f) == 0 && out->size() <= limit;
    fclose(f);
    return ok;
}

// A new file only: an existing key is never written over.
bool WriteNew(const std::string& path, const std::string& data, bool secret)
{
#ifdef _WIN32
    (void)secret;
    FILE* f = fopen(path.c_str(), "wbx");
#else
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, secret ? 0600 : 0644);
    FILE* f = fd < 0 ? NULL : fdopen(fd, "wb");
#endif
    if (f == NULL)
    {
        return false;
    }
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    return fclose(f) == 0 && ok;
}

bool WriteOver(const std::string& path, const std::string& data)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (f == NULL)
    {
        return false;
    }
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    return fclose(f) == 0 && ok;
}

std::string Hex(const uint8_t* bytes, size_t n)
{
    static const char kDigits[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++)
    {
        s += kDigits[bytes[i] >> 4];
        s += kDigits[bytes[i] & 15];
    }
    return s;
}

bool Unhex(const std::string& text, uint8_t* out, size_t n)
{
    if (text.size() != 2 * n)
    {
        return false;
    }
    for (size_t i = 0; i < 2 * n; i++)
    {
        const char c = text[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0)
        {
            return false;
        }
        out[i / 2] = (uint8_t)(i % 2 == 0 ? v << 4 : (out[i / 2] | v));
    }
    return true;
}

bool NameOk(const std::string& name)
{
    if (name.empty() || name.size() > 32)
    {
        return false;
    }
    for (char c : name)
    {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
        {
            return false;
        }
    }
    return true;
}

struct Key
{
    std::string name;
    uint8_t secret[64]; // the seed, then the public key (Monocypher's layout)
    uint8_t pub[32];
};

void Wipe(Key* k) { crypto_wipe(k->secret, sizeof(k->secret)); }

// Exactly the four lines keygen writes; the public line must be the seed's.
bool LoadKey(const std::string& path, Key* key)
{
    std::string text;
    if (!ReadAll(path, &text, 1024))
    {
        fprintf(stderr, "tssm-sign: cannot read %s\n", path.c_str());
        return false;
    }
    bool ok = text.compare(0, sizeof(kHead) - 1, kHead) == 0;
    size_t at = sizeof(kHead) - 1;
    auto field = [&](const char* word, std::string* value) {
        const size_t n = strlen(word);
        const size_t end = text.find('\n', at);
        if (!ok || end == std::string::npos || text.compare(at, n, word) != 0)
        {
            ok = false;
            return;
        }
        *value = text.substr(at + n, end - at - n);
        at = end + 1;
    };
    std::string name, seedHex, pubHex;
    field("name ", &name);
    field("seed ", &seedHex);
    field("public ", &pubHex);
    uint8_t seed[32];
    uint8_t claimed[32];
    ok = ok && at == text.size() && NameOk(name) && Unhex(seedHex, seed, 32) && Unhex(pubHex, claimed, 32);
    crypto_wipe(&seedHex[0], seedHex.size());
    crypto_wipe(&text[0], text.size());
    if (!ok)
    {
        crypto_wipe(seed, sizeof(seed));
        fprintf(stderr, "tssm-sign: %s is not a signing key file\n", path.c_str());
        return false;
    }
    crypto_ed25519_key_pair(key->secret, key->pub, seed); // wipes `seed`
    if (memcmp(key->pub, claimed, 32) != 0)
    {
        Wipe(key);
        fprintf(stderr, "tssm-sign: %s is damaged: its public key is not its seed's\n", path.c_str());
        return false;
    }
    key->name = name;
    return true;
}

std::string SigText(const uint8_t pub[32], const uint8_t signature[64])
{
    return "tssm-update-signature 1\nkey " + Hex(pub, 8) + "\ned25519 " + Hex(signature, 64) + "\n";
}

// sha256sum's lines and nothing else, so that nothing but a checksum list is
// ever signed (a package by mistake, say).
bool LooksLikeSums(const std::string& sums)
{
    if (sums.empty() || sums.size() > 64 * 1024 || sums.back() != '\n')
    {
        return false;
    }
    for (size_t at = 0; at < sums.size();)
    {
        const size_t end = sums.find('\n', at);
        const std::string line = sums.substr(at, end - at);
        at = end + 1;
        if (line.size() < 67 || (line[65] != ' ' && line[65] != '*') || line[64] != ' ')
        {
            return false;
        }
        uint8_t digest[32];
        std::string hex = line.substr(0, 64);
        for (char& c : hex)
        {
            c = (c >= 'A' && c <= 'F') ? (char)(c - 'A' + 'a') : c;
        }
        if (!Unhex(hex, digest, 32))
        {
            return false;
        }
        for (char c : line.substr(66))
        {
            if ((unsigned char)c < 0x20 || c == 0x7f)
            {
                return false;
            }
        }
    }
    return true;
}

std::string Base(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// A signature can never be withdrawn, so only the packages really being
// released are signed: a SHA256SUMS copied out alone, or one left over from
// an earlier build of the packages, is refused.
bool FilesMatch(const std::string& sumsPath, const std::string& sums)
{
    const size_t slash = sumsPath.find_last_of("/\\");
    const std::string folder = slash == std::string::npos ? "" : sumsPath.substr(0, slash + 1);
    bool ok = true;
    for (size_t at = 0; at < sums.size();)
    {
        const size_t end = sums.find('\n', at);
        const std::string line = sums.substr(at, end - at);
        at = end + 1;
        const std::string name = line.substr(66);
        if (name.find_first_of("/\\:") != std::string::npos || name == "." || name == "..")
        {
            fprintf(stderr, "tssm-sign: SHA256SUMS lists \"%s\", which is not a file name\n", name.c_str());
            ok = false;
            continue;
        }
        FILE* f = fopen((folder + name).c_str(), "rb");
        if (f == NULL)
        {
            fprintf(stderr, "tssm-sign: %s is in SHA256SUMS but not beside it\n", name.c_str());
            ok = false;
            continue;
        }
        iNet::Sha256 sha;
        iNet::sha256_init(&sha);
        char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        {
            iNet::sha256_update(&sha, buf, n);
        }
        const bool readOk = ferror(f) == 0;
        fclose(f);
        uint8_t digest[32];
        iNet::sha256_final(&sha, digest);
        std::string want = line.substr(0, 64);
        for (char& c : want)
        {
            c = (c >= 'A' && c <= 'F') ? (char)(c - 'A' + 'a') : c;
        }
        if (!readOk || Hex(digest, 32) != want)
        {
            fprintf(stderr, "tssm-sign: %s does not match its line in SHA256SUMS\n", name.c_str());
            ok = false;
        }
    }
    return ok;
}

int Verify(const std::string& sumsPath, const std::string& sigPath)
{
    std::string sums, sig;
    if (!ReadAll(sumsPath, &sums, 64 * 1024))
    {
        fprintf(stderr, "tssm-sign: cannot read %s (or it is over 64 KB)\n", sumsPath.c_str());
        return 1;
    }
    if (!ReadAll(sigPath, &sig, IUPDATE_SIG_MAX))
    {
        fprintf(stderr, "tssm-sign: cannot read %s (or it is over %d bytes)\n", sigPath.c_str(), IUPDATE_SIG_MAX);
        return 1;
    }
    size_t count;
    const iUpdateKey* keys = iUpdateTrustedKeys(&count);
    const iUpdateKey* by;
    const iUpdateSigResult r = iUpdateCheckSignature(sums.data(), sums.size(), sig.data(), sig.size(), keys, count, &by);
    if (r != IUPDATE_SIG_OK)
    {
        printf("REFUSED: %s: %s\n", Base(sigPath).c_str(), iUpdateSigResultName(r));
        return 1;
    }
    char id[17];
    iUpdateKeyId(by->key, id);
    printf("OK: %s is signed by the %s key (%s)\n", Base(sumsPath).c_str(), by->name, id);
    return 0;
}

int Keygen(const std::string& name, const std::string& folder)
{
    if (!NameOk(name))
    {
        fprintf(stderr, "tssm-sign: a key's name is a-z, 0-9 and '-'\n");
        return 2;
    }
    uint8_t seed[32];
    if (!Random(seed, sizeof(seed)))
    {
        fprintf(stderr, "tssm-sign: the system's random source failed\n");
        return 1;
    }
    Key key;
    const std::string seedHex = Hex(seed, 32);
    crypto_ed25519_key_pair(key.secret, key.pub, seed);
    // Proof that the pair works before anything is written.
    static const uint8_t kProbe[] = "tssm-sign keygen";
    uint8_t probe[64];
    crypto_ed25519_sign(probe, key.secret, kProbe, sizeof(kProbe));
    const bool works = crypto_ed25519_check(probe, key.pub, kProbe, sizeof(kProbe)) == 0;
    Wipe(&key);
    std::string text = std::string(kHead) + "name " + name + "\nseed " + seedHex + "\npublic " + Hex(key.pub, 32) + "\n";
    crypto_wipe((void*)seedHex.data(), seedHex.size());
    const std::string base = folder + "/tssm-update-" + name;
    char id[17];
    iUpdateKeyId(key.pub, id);
    const std::string pub = "TSSM Dehydrated update signing public key\nname " + name + "\nkey " + id +
                            "\npublic " + Hex(key.pub, 32) + "\n";
    const bool wrote = works && WriteNew(base + kExt, text, true);
    crypto_wipe(&text[0], text.size());
    if (!wrote)
    {
        fprintf(stderr, "tssm-sign: could not write %s%s (it must not exist yet)\n", base.c_str(), kExt);
        return 1;
    }
    if (!WriteNew(base + ".pub", pub, false))
    {
        fprintf(stderr, "tssm-sign: could not write %s.pub\n", base.c_str());
        return 1;
    }
    printf("%s key: id %s, public key %s\n", name.c_str(), id, Hex(key.pub, 32).c_str());
    printf("private key: %s%s (never commit, upload or share it)\n", base.c_str(), kExt);
    return 0;
}

int Sign(const std::string& keyPath, const std::string& sumsPath)
{
    std::string sums;
    if (Base(sumsPath) != "SHA256SUMS" || !ReadAll(sumsPath, &sums, 64 * 1024) || !LooksLikeSums(sums))
    {
        fprintf(stderr, "tssm-sign: %s is not a release's SHA256SUMS (sha256sum's lines, at most 64 KB)\n",
                sumsPath.c_str());
        return 1;
    }
    if (!FilesMatch(sumsPath, sums))
    {
        fprintf(stderr, "tssm-sign: nothing was signed\n");
        return 1;
    }
    Key key;
    if (!LoadKey(keyPath, &key))
    {
        return 1;
    }
    uint8_t signature[64];
    crypto_ed25519_sign(signature, key.secret, (const uint8_t*)sums.data(), sums.size());
    Wipe(&key);
    const std::string sigPath = sumsPath + ".sig";
    if (!WriteOver(sigPath, SigText(key.pub, signature)))
    {
        fprintf(stderr, "tssm-sign: could not write %s\n", sigPath.c_str());
        return 1;
    }
    printf("wrote %s with the %s key\n", sigPath.c_str(), key.name.c_str());
    return Verify(sumsPath, sigPath);
}

int Public(const std::string& keyPath)
{
    Key key;
    if (!LoadKey(keyPath, &key))
    {
        return 1;
    }
    Wipe(&key);
    char id[17];
    iUpdateKeyId(key.pub, id);
    printf("%s key: id %s, public key %s\n", key.name.c_str(), id, Hex(key.pub, 32).c_str());
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "keygen" && argc == 4)
    {
        return Keygen(argv[2], argv[3]);
    }
    if (cmd == "sign" && argc == 4)
    {
        return Sign(argv[2], argv[3]);
    }
    if (cmd == "verify" && (argc == 3 || argc == 4))
    {
        return Verify(argv[2], argc == 4 ? argv[3] : std::string(argv[2]) + ".sig");
    }
    if (cmd == "public" && argc == 3)
    {
        return Public(argv[2]);
    }
    fprintf(stderr, "usage: tssm-sign keygen NAME FOLDER\n"
                    "       tssm-sign sign KEY-FILE SHA256SUMS\n"
                    "       tssm-sign verify SHA256SUMS [SHA256SUMS.sig]\n"
                    "       tssm-sign public KEY-FILE\n");
    return 2;
}
