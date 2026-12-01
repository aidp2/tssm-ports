#include "bmRsa.h"

namespace bm
{
namespace
{
const int L = 64;  // limbs of 32 bits: 2048 bits

typedef uint32_t Big[L];

void fromBytes(Big r, const uint8_t* b)
{
    for (int i = 0; i < L; ++i)
        r[i] = rdbe32(b + 256 - 4 * (i + 1));
}
void toBytes(const Big a, uint8_t* b)
{
    for (int i = 0; i < L; ++i)
    {
        uint32_t v = a[i];
        uint8_t* p = b + 256 - 4 * (i + 1);
        p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
    }
}
int cmp(const Big a, const Big b)
{
    for (int i = L - 1; i >= 0; --i)
        if (a[i] != b[i])
            return a[i] > b[i] ? 1 : -1;
    return 0;
}
uint32_t subIn(Big a, const Big b)  // a -= b, returns borrow
{
    int64_t borrow = 0;
    for (int i = 0; i < L; ++i)
    {
        int64_t t = (int64_t)a[i] - b[i] + borrow;
        a[i] = (uint32_t)t;
        borrow = t >> 32;
    }
    return (uint32_t)(-borrow);
}

struct Mont
{
    Big n;
    uint32_t n0inv;  // -n^-1 mod 2^32
    Big rr;          // R^2 mod n, R = 2^2048

    void init(const uint8_t* mod)
    {
        fromBytes(n, mod);
        uint32_t x = 1;  // Newton: x = n0^-1 mod 2^32
        for (int i = 0; i < 5; ++i)
            x *= 2 - n[0] * x;
        n0inv = (uint32_t)(0u - x);
        // R mod n by doubling 1 (2048 times), then R^2 mod n by doubling 2048 more
        Big t;
        for (int i = 0; i < L; ++i)
            t[i] = 0;
        t[0] = 1;
        for (int k = 0; k < 4096; ++k)
        {
            uint32_t carry = 0;
            for (int i = 0; i < L; ++i)
            {
                uint32_t v = t[i];
                t[i] = (v << 1) | carry;
                carry = v >> 31;
            }
            if (carry || cmp(t, n) >= 0)
                subIn(t, n);
        }
        for (int i = 0; i < L; ++i)
            rr[i] = t[i];
    }
    // r = a * b * R^-1 mod n (CIOS)
    void mul(Big r, const Big a, const Big b) const
    {
        uint32_t t[L + 2] = {0};
        for (int i = 0; i < L; ++i)
        {
            uint64_t c = 0;
            for (int j = 0; j < L; ++j)
            {
                uint64_t v = (uint64_t)t[j] + (uint64_t)a[j] * b[i] + c;
                t[j] = (uint32_t)v;
                c = v >> 32;
            }
            uint64_t v = (uint64_t)t[L] + c;
            t[L] = (uint32_t)v;
            t[L + 1] = (uint32_t)(v >> 32);
            uint32_t m = t[0] * n0inv;
            v = (uint64_t)t[0] + (uint64_t)m * n[0];
            c = v >> 32;
            for (int j = 1; j < L; ++j)
            {
                v = (uint64_t)t[j] + (uint64_t)m * n[j] + c;
                t[j - 1] = (uint32_t)v;
                c = v >> 32;
            }
            v = (uint64_t)t[L] + c;
            t[L - 1] = (uint32_t)v;
            t[L] = t[L + 1] + (uint32_t)(v >> 32);
        }
        for (int i = 0; i < L; ++i)
            r[i] = t[i];
        if (t[L] || cmp(r, n) >= 0)
            subIn(r, n);
    }
};
}  // namespace

void rsaSignSha256(const uint8_t modulus[256], const uint8_t privateExponent[256], const uint8_t digest[32],
                   uint8_t out[256])
{
    static const uint8_t prefix[19] = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
                                       0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    uint8_t em[256];
    std::memset(em, 0xFF, sizeof em);
    em[0] = 0, em[1] = 1;
    em[256 - 32 - 19 - 1] = 0;
    std::memcpy(em + 256 - 32 - 19, prefix, 19);
    std::memcpy(em + 256 - 32, digest, 32);

    Mont mt;
    mt.init(modulus);
    Big m, x, d, one, acc;
    fromBytes(m, em);
    fromBytes(d, privateExponent);
    for (int i = 0; i < L; ++i)
        one[i] = 0;
    one[0] = 1;
    mt.mul(x, m, mt.rr);    // m in Montgomery form
    mt.mul(acc, one, mt.rr);  // 1 in Montgomery form
    for (int bit = 2047; bit >= 0; --bit)
    {
        mt.mul(acc, acc, acc);
        if ((d[bit / 32] >> (bit % 32)) & 1)
            mt.mul(acc, acc, x);
    }
    Big res;
    mt.mul(res, acc, one);  // out of Montgomery form
    toBytes(res, out);
}
}  // namespace bm
