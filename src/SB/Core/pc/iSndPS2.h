#ifndef ISNDPS2_H
#define ISNDPS2_H

#include <types.h>

// PC-only: the PlayStation 2 release's sound table and PS-ADPCM, as bytes.
// Like iSndGC.h it knows nothing of the game, so the sound test
// (tests/ps2sndtest.cpp) runs exactly the code the game does.
//
// A PS2 SNDI asset (PS2 DWARF SndInfo), all little-endian but the tag:
//
//   0x00  num_effects, num_streams (u32)
//   0x08  one 0x30-byte VAGheader per sound, the effects first: "VAGp",
//         version, assetID, data_size, frequency, streamInterleaveSize,
//         streamInterleaveCount, a reserved word, a 16-byte 8.3 name
//
// The streams include the cutscene tracks: CSSS assets with no bytes, their
// samples being in the cutscenes' SOUND records. Each sound is one SND, SNDS
// or CSSS asset of mono PS-ADPCM (no VAG file header).
//
// Measured on the disc (USA, SLUS_209.04): 64 tables, 1,666 effects at
// 11,025-32,000 Hz, 1,657 streams at 22,050 or 44,100 Hz and 36 cutscene
// tracks at 44,100 or 48,000 Hz. Every interleave field is zero: the music is
// mono, one track per stream. An effect loops by its frames' flags (the SPU's
// rule): the 368 that do end on a loop-end frame and start their loop at
// frame 1. A stream's frames carry no flags; the game loops one whose asset
// name has "_loop" in it (iSndLoadFasterer, the same rule in the demo and the
// retail ELF), or when the caller asks.

#define ISNDPS2_FRAME_BYTES 16
#define ISNDPS2_FRAME_SAMPLES 28
#define ISNDPS2_HEADER 8
#define ISNDPS2_ENTRY 0x30

// One sound of a table, as iSnd plays it.
struct iSndPS2Sound
{
    U32 assetID;
    U32 rate; // Hz
    U32 bytes; // of PS-ADPCM: data_size in whole frames; 0 when it cannot play
    U32 samples; // to play: an effect's up to its end frame (iSndPS2Layout)
    U32 loopStart; // in samples, when it loops
    U8 flags; // iSndFileInfo's: 0x2 streamed, 0x1 looping
    U8 pad[3];
};

struct iSndPS2Table
{
    U32 numEffects;
    U32 numStreams;
    U32 numSounds;
    U32 numSkipped; // sounds the port cannot play (silent, timed)
    iSndPS2Sound* sounds; // in the table's order
};

// Whether an SNDI asset of `size` bytes is a PS2 table by its first bytes
// (`head` holds min(size, 12)): its counts describe exactly `size` bytes and
// the first entry, if any, is tagged "VAGp".
bool iSndPS2LooksLikeTable(const void* head, U32 headBytes, U32 size);

// Reads the PS2 SNDI asset (all `size` bytes at `sndi`). False, with the
// reason in `why`, when it is not one: counts against the bytes, every tag.
// A sound with a rate out of range or an interleave the port does not play is
// kept with bytes 0 and counted in numSkipped; the first such reason is left
// in `why`. Effects get samples from their data_size alone, until
// iSndPS2Layout reads their flags.
bool iSndPS2ReadTable(const void* sndi, U32 size, iSndPS2Table* out, char* why, U32 whySize);
void iSndPS2FreeTable(iSndPS2Table* t);

// The PS2's stream loop rule (xStristr(name, "_loop")); NULL is no loop.
bool iSndPS2NameLoops(const char* name);

// An effect's shape from its frames' flags (bit 0 end, bit 1 repeat, bit 2
// loop start), as the SPU plays it: up to and including the first end frame,
// then a loop back to the last loop-start frame before it when that frame
// repeats. A frame flagged 7 that is both is the VAG terminator and is not
// played. No end frame: every frame, once.
struct iSndPS2Shape
{
    U32 samples;
    U32 loopStart;
    bool loops;
};
void iSndPS2Layout(const U8* data, U32 bytes, iSndPS2Shape* out);

// The decoder's history, carried from one call to the next.
struct iSndPS2State
{
    S32 hist1;
    S32 hist2;
};

// Decodes `frames` whole frames of `src` into 28 samples each at `out`.
// Returns the samples written. Flags are not looked at. A filter past the
// fifth decodes as none and a shift past 12 as 9 (neither is on the disc).
U32 iSndPS2Decode(const U8* src, U32 frames, iSndPS2State* st, S16* out);

// Decodes a sound's first s->samples samples (s->bytes of PS-ADPCM at `data`,
// of which `bytes` are there) into 16-bit mono PCM in a block from malloc.
// A looping sound (flags 0x1, loopStart in whole frames) is followed by its
// loop decoded once more with the history the first pass left: the voice
// loops over that copy, from sample s->samples to the end. NULL when the bytes
// are short or the sound has none. *outBytes gets the PCM's length.
void* iSndPS2DecodeSound(const iSndPS2Sound* s, const void* data, U32 bytes, U32* outBytes);

// The PS2's mix of one voice (its iSndCalcVol, the same in the demo and the
// retail ELF), as gains 0..1 for the left and right speakers (the SPU's
// 0..0x3FFF):
//
//  - A voice that is not placed in the world (no flag 0x8000: music, speech,
//    menus, cutscene tracks) plays at vol * sqrt(2)/2 on both sides, about
//    3 dB below a sound panned fully to one side.
//  - A placed voice (0x8000) is panned by its angle from the listener's
//    forward axis in the ground plane (x and z only): with that angle a in
//    0..pi, the gains are |sin| and |cos| of a/2 - pi/4 (or -a/2 - pi/4 on the
//    left), so ahead and behind are sqrt(2)/2 on each side and a sound at the
//    side is 1 on its side and 0 on the other. The PS2 works these out with
//    its own polynomials for acos and for one of sin or cos on each side, and
//    so does this. It fades linearly from 1 at innerRadius to 0 at
//    outerRadius, and is silent beyond.
//  - Mono mode: every voice at sqrt(2)/2, the placed ones faded.
//  - Then the category's damped level, flags 0x20 (left off) and 0x10 (right
//    off), and a clamp to 1.
//
// Dolby Pro Logic II mode keeps the sign of the rear channel (a phase flip
// for a decoder); the port mixes it as stereo, as it does for the Xbox's.
struct iSndPS2MixIn
{
    U32 flags; // xSndVoiceInfo's
    F32 vol; // the voice's level
    F32 damped; // xSndMgrGetDampedVolume(category)
    F32 dx, dz; // playPos - the listener's position, x and z
    F32 dist; // distToListener
    F32 innerRadius, outerRadius;
    F32 atX, atZ; // the listener's at and right vectors, x and z
    F32 rightX, rightZ; // (RenderWare's "right" points to the viewer's left)
    bool mono; // xSndMode_Mono
};
void iSndPS2Mix(const iSndPS2MixIn* in, F32* left, F32* right);

#endif
