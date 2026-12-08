#ifndef ICUTSCENELAYOUT_H
#define ICUTSCENELAYOUT_H

#include <types.h>

// PC-only: the two layouts of a cutscene header (xCutsceneInfo, xCutscene.h).
//
// A cutscene header is 48 bytes of counts, then 32 audio tracks (one per
// language slot: the left and right sound ids, then the two sound file names),
// then NumData xCutsceneDatas (16 bytes each), NumTime + 1 time chunk offsets,
// VisSize visibility words and BreakCount xCutsceneBreaks (8 bytes each).
// HeaderSize is exactly that sum on every disc.
//
// The US discs and the English European discs have 64-byte tracks (28-byte
// names). The discs with their own voice dub -- German, French/Dutch, Spanish
// and Italian, on Xbox, PS2 and GameCube -- have 128-byte tracks (60-byte
// names), so everything after the tracks starts 2048 bytes later. The ids sit
// at the start of a track in both. HeaderSize tells the two apart: it fits
// exactly one of them on every disc we have (checked on all 28 cutscenes of
// each US, English European and dubbed set).
//
// Only <types.h>, so a test can compile it on its own.

#define ICS_INFO_COUNTS 0x30 // the 48 bytes of counts before the tracks
#define ICS_TRACKS 32
#define ICS_TRACK_US 64
#define ICS_TRACK_DUB 128

// Bytes per audio track for a header with these counts: ICS_TRACK_US,
// ICS_TRACK_DUB, or 0 when HeaderSize fits neither layout (a damaged header).
// Works on the numbers only, in 64 bits, so no count can wrap around.
static inline U32 iCSTrackSize(U32 headerSize, U32 numData, U32 numTime, U32 visSize,
                               U32 breakCount)
{
    U64 tail = (U64)numData * 16 + ((U64)numTime + 1) * 4 + (U64)visSize * 4 +
               (U64)breakCount * 8;

    if ((U64)headerSize == ICS_INFO_COUNTS + (U64)ICS_TRACKS * ICS_TRACK_US + tail)
    {
        return ICS_TRACK_US;
    }
    if ((U64)headerSize == ICS_INFO_COUNTS + (U64)ICS_TRACKS * ICS_TRACK_DUB + tail)
    {
        return ICS_TRACK_DUB;
    }
    return 0;
}

static inline U32 iCSReadLE32(const U8* p)
{
    return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
}

// The same for a little-endian header at `p` with `avail` bytes readable from
// there: 0 when the counts are cut short or HeaderSize runs past `avail`. Reads
// only the 48 bytes of counts, and only when they are all there.
static inline U32 iCSHeaderTrackSize(const U8* p, U32 avail)
{
    if (p == NULL || avail < ICS_INFO_COUNTS)
    {
        return 0;
    }

    U32 headerSize = iCSReadLE32(p + 0x1C);
    if (headerSize > avail)
    {
        return 0;
    }
    return iCSTrackSize(headerSize, iCSReadLE32(p + 0x8), iCSReadLE32(p + 0xC),
                        iCSReadLE32(p + 0x24), iCSReadLE32(p + 0x28));
}

// Bytes before the first xCutsceneData for a track size (0 for 0).
static inline U32 iCSInfoSize(U32 trackSize)
{
    return trackSize == 0 ? 0 : ICS_INFO_COUNTS + ICS_TRACKS * trackSize;
}

// 1 the first time `id` is passed in, 0 after that: the ids seen so far are
// kept in `seen` (room for `max`, `*count` in use). A disc has 28 cutscenes,
// so a list of 64 holds them all; once it is full, every id not in it counts
// as new, so the answer is never a wrong 0.
static inline int iCSFirstSeen(U32* seen, U32* count, U32 max, U32 id)
{
    for (U32 i = 0; i < *count; i++)
    {
        if (seen[i] == id)
        {
            return 0;
        }
    }
    if (*count < max)
    {
        seen[(*count)++] = id;
    }
    return 1;
}

#endif
