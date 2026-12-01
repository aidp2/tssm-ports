// RSA-2048 signing with PKCS#1 v1.5 and SHA-256 (what makerom signs the NCCH header with), plain
// C++: Montgomery multiplication on 32-bit limbs, one modular exponentiation (about a third of a
// second on a New 3DS). Not constant-time and not for anything secret: the key is makerom's
// public test key (bmNcchKey.inc).
#pragma once

#include "bmUtil.h"

namespace bm
{
// Signs the 32-byte SHA-256 `digest`: 256 bytes out, big-endian.
void rsaSignSha256(const uint8_t modulus[256], const uint8_t privateExponent[256], const uint8_t digest[32],
                   uint8_t out[256]);
}  // namespace bm
