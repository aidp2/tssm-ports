#include "iUpdateSign.h"

#include "monocypher-ed25519.h"

#include <string.h>

namespace
{
    // The public keys. Their private halves never enter the repository
    // (docs/DESKTOP-UPDATES.md, "Signed updates").
    const iUpdateKey kKeys[] = {
        { "primary",
          { 0xdd, 0xf7, 0x69, 0x42, 0x56, 0xd4, 0x25, 0x95, 0x18, 0x58, 0xd1, 0xa6, 0xe3, 0x7b, 0xf4, 0x64,
            0x52, 0xe1, 0xed, 0x59, 0x10, 0xa8, 0x77, 0x9e, 0x69, 0xfe, 0x05, 0x35, 0x9f, 0x7f, 0x4c, 0x4f } },
        { "backup",
          { 0x61, 0x6e, 0x4b, 0x42, 0x5b, 0x94, 0xd5, 0xc4, 0xc4, 0xdd, 0x98, 0x0e, 0xcb, 0xb7, 0x22, 0xac,
            0xc9, 0x6b, 0x37, 0x33, 0xae, 0x1d, 0x12, 0x64, 0xdf, 0x24, 0x52, 0x6c, 0x2b, 0x67, 0x77, 0x5c } },
#ifdef TSSM_UPDATE_TEST_KEY
        // tools/desktop/update_server.py's key, whose private half is public:
        // test builds only. The packagers refuse a program that holds it.
        { "test",
          { 0x70, 0x51, 0xd8, 0x08, 0x49, 0xb1, 0xf3, 0x68, 0xee, 0x5c, 0x3f, 0x17, 0x7d, 0x00, 0x9e, 0x4a,
            0x57, 0xfd, 0xd9, 0x16, 0xa7, 0x25, 0x02, 0x1f, 0xe9, 0x3a, 0x05, 0x07, 0x53, 0xb4, 0xf5, 0x64 } },
#endif
    };

    const char kFirst[] = "tssm-update-signature ";
    const char kKey[] = "key ";
    const char kSig[] = "ed25519 ";
    static_assert(sizeof(kFirst) + 1 + sizeof(kKey) + 16 + sizeof(kSig) + 128 == IUPDATE_SIG_SIZE,
                  "the three lines' length");

    // Lower-case hex only: one spelling per signature.
    bool Hex(const char* text, size_t digits, uint8_t* out)
    {
        for (size_t i = 0; i < digits; i++)
        {
            const char c = text[i];
            int v;
            if (c >= '0' && c <= '9')
            {
                v = c - '0';
            }
            else if (c >= 'a' && c <= 'f')
            {
                v = c - 'a' + 10;
            }
            else
            {
                return false;
            }
            if (i % 2 == 0)
            {
                out[i / 2] = (uint8_t)(v << 4);
            }
            else
            {
                out[i / 2] |= (uint8_t)v;
            }
        }
        return true;
    }

    // `text` at `at` is `word`, `digits` hex digits into `out`, then "\n";
    // `at` moves past the line.
    bool Line(const char* text, size_t len, size_t* at, const char* word, size_t digits, uint8_t* out)
    {
        const size_t n = strlen(word);
        if (len - *at < n + digits + 1 || memcmp(text + *at, word, n) != 0 ||
            !Hex(text + *at + n, digits, out) || text[*at + n + digits] != '\n')
        {
            return false;
        }
        *at += n + digits + 1;
        return true;
    }
} // namespace

const char* iUpdateSigResultName(iUpdateSigResult r)
{
    switch (r)
    {
    case IUPDATE_SIG_OK:
        return "signed";
    case IUPDATE_SIG_MALFORMED:
        return "not a signature file";
    case IUPDATE_SIG_VERSION:
        return "a signature format this updater does not read";
    case IUPDATE_SIG_UNKNOWN_KEY:
        return "signed by a key this updater does not know";
    default:
        return "the signature does not match";
    }
}

void iUpdateKeyId(const uint8_t key[32], char out[17])
{
    static const char kDigits[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++)
    {
        out[2 * i] = kDigits[key[i] >> 4];
        out[2 * i + 1] = kDigits[key[i] & 15];
    }
    out[16] = '\0';
}

iUpdateSigResult iUpdateCheckSignature(const void* sums, size_t sumsLen, const void* sig, size_t sigLen,
                                       const iUpdateKey* keys, size_t keyCount, const iUpdateKey** by)
{
    if (by != NULL)
    {
        *by = NULL;
    }
    const char* text = (const char*)sig;
    const size_t first = sizeof(kFirst) - 1;
    if (sig == NULL || sigLen < first || memcmp(text, kFirst, first) != 0)
    {
        return IUPDATE_SIG_MALFORMED;
    }
    // The version: a number, then the line's end. Only 1 is read.
    size_t at = first;
    while (at < sigLen && at - first < 9 && text[at] >= '0' && text[at] <= '9')
    {
        at++;
    }
    if (at == first || at >= sigLen || text[at] != '\n')
    {
        return IUPDATE_SIG_MALFORMED;
    }
    if (at - first != 1 || text[first] != '1')
    {
        return IUPDATE_SIG_VERSION;
    }
    at++;

    uint8_t id[8];
    uint8_t signature[64];
    if (!Line(text, sigLen, &at, kKey, 16, id) || !Line(text, sigLen, &at, kSig, 128, signature) ||
        at != sigLen)
    {
        return IUPDATE_SIG_MALFORMED;
    }

    bool known = false;
    for (size_t i = 0; i < keyCount; i++)
    {
        if (memcmp(keys[i].key, id, sizeof(id)) != 0)
        {
            continue;
        }
        known = true;
        if (crypto_ed25519_check(signature, keys[i].key, (const uint8_t*)sums, sumsLen) == 0)
        {
            if (by != NULL)
            {
                *by = &keys[i];
            }
            return IUPDATE_SIG_OK;
        }
    }
    return known ? IUPDATE_SIG_MISMATCH : IUPDATE_SIG_UNKNOWN_KEY;
}

const iUpdateKey* iUpdateTrustedKeys(size_t* count)
{
    *count = sizeof(kKeys) / sizeof(kKeys[0]);
    return kKeys;
}
