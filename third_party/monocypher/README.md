# Monocypher 4.0.3

The updates' signature check (`src/SB/Core/pc/iUpdateSign.cpp`) uses Monocypher's
Ed25519 (RFC 8032), and `tools/update-signing/tssm_sign.cpp` makes the keys and
signatures with it.

From https://monocypher.org/download/monocypher-4.0.3.tar.gz, unchanged:
`src/monocypher.c`, `src/monocypher.h`, `src/optional/monocypher-ed25519.c`,
`src/optional/monocypher-ed25519.h` and `LICENCE.md`. The tarball's SHA-512,
as monocypher.org publishes it beside the file:

    40904ada5c7ee4f7741733e38b69a30a4b0561cbffba5ffe7c2dce16136d540251ec0d9056ff606510d3b5b708fb8a40db7e0870d4a0b2dc17ba2bfb880f8965

(its SHA-256, 8cc9bc341a66249016db9bd70e9142d8d0aef9945973744b1ac05dbc55d8ee66,
is the one GitHub lists for the same file on the 4.0.3 release.)

Licence: BSD 2-Clause or CC0 1.0, whichever you choose (`LICENCE.md`).
