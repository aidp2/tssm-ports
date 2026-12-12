#ifndef IUPDATESIGN_H
#define IUPDATESIGN_H

// The release's signature: SHA256SUMS.sig beside SHA256SUMS, an Ed25519
// signature (RFC 8032) of SHA256SUMS's exact bytes by one of the keys built in
// here. The updater checks it before it trusts any checksum in SHA256SUMS
// (iUpdate.cpp), so a release that someone could upload without the signing
// key installs nowhere. docs/DESKTOP-UPDATES.md, "Signed updates", is the
// release's side; tools/update-signing/tssm_sign.cpp makes the keys and
// signatures.
//
// Like iUpdate.cpp, the same on every branch that has updates, and what a copy
// reads can never change for that copy: every later release keeps this format.
//
// SHA256SUMS.sig is exactly these three lines, each ending in "\n", with
// lower-case hex digits (182 bytes):
//
//   tssm-update-signature 1
//   key <16 hex digits: the first 8 bytes of the signing key's public key>
//   ed25519 <128 hex digits: the signature>
//
// Anything else is refused.

#include <stddef.h>
#include <stdint.h>

static const char kUpdateSigName[] = "SHA256SUMS.sig";

enum
{
    IUPDATE_SIG_SIZE = 182,
    // What is read into memory at most; a larger file is refused unread.
    IUPDATE_SIG_MAX = 4096
};

struct iUpdateKey
{
    const char* name;
    uint8_t key[32]; // the Ed25519 public key
};

enum iUpdateSigResult
{
    IUPDATE_SIG_OK,
    IUPDATE_SIG_MALFORMED,   // not the three lines above
    IUPDATE_SIG_VERSION,     // a format version other than 1
    IUPDATE_SIG_UNKNOWN_KEY, // signed by a key not among `keys`
    IUPDATE_SIG_MISMATCH     // that key's, but not a signature of these bytes
};

const char* iUpdateSigResultName(iUpdateSigResult r);

// Whether `sig` is a signature of `sums` by one of `keys`; *by gets the key
// when it is.
iUpdateSigResult iUpdateCheckSignature(const void* sums, size_t sumsLen, const void* sig, size_t sigLen,
                                       const iUpdateKey* keys, size_t keyCount, const iUpdateKey** by);

// The keys this build trusts: the release key ("primary") and the one kept
// offline in case it is lost or leaked ("backup"). A test build
// (TSSM_UPDATE_TEST_KEY) also trusts tools/desktop/update_server.py's.
const iUpdateKey* iUpdateTrustedKeys(size_t* count);

// A key's id as the signature names it: 16 hex digits and a NUL.
void iUpdateKeyId(const uint8_t key[32], char out[17]);

#endif
