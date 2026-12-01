// PC-only: a package's platform, from its PLAT chunk. See iGCPackage.h.
#include "iGCPackage.h"

#include <string.h>

static void iGCPutString(char* out, U32 outsize, const U8* s, U32 n)
{
    if (out == NULL || outsize == 0)
    {
        return;
    }
    U32 len = 0;
    while (len < n && s[len] != '\0' && len + 1 < outsize)
    {
        len++;
    }
    memcpy(out, s, len);
    out[len] = '\0';
}

iGCPlatform iGCPackagePlatform(const void* headv, U32 got, char* id, U32 idsize, char* name,
                               U32 namesize)
{
    const U8* head = (const U8*)headv;
    iGCPutString(id, idsize, (const U8*)"", 0);
    iGCPutString(name, namesize, (const U8*)"", 0);

    if (head == NULL)
    {
        return IGCPLAT_NONE;
    }
    if (got < 16 || memcmp(head, "HIPA", 4) != 0)
    {
        return IGCPLAT_NOTPACKAGE;
    }

    // HIPA's own payload is the rest of the file, so step into it and walk the
    // top-level chunks; PACK's children are walked the same way.
    U32 o = 8;
    U32 end = got;

    for (int depth = 0; depth < 2; depth++)
    {
        bool descended = false;

        while (o <= end && end - o >= 8)
        {
            const U8* c = head + o;
            U32 size = ((U32)c[4] << 24) | ((U32)c[5] << 16) | ((U32)c[6] << 8) | c[7];
            U32 body = o + 8;
            U32 stop = (size < end - body) ? body + size : end;

            if (memcmp(c, "PACK", 4) == 0)
            {
                o = body;
                end = stop;
                descended = true;
                break;
            }

            if (memcmp(c, "PLAT", 4) == 0)
            {
                U32 n = 0;
                while (body + n < stop && head[body + n] != '\0')
                {
                    n++;
                }
                if (n == 0)
                {
                    return IGCPLAT_NONE;
                }
                iGCPutString(id, idsize, head + body, n);

                // The string after it.
                U32 s = body + n;
                while (s < stop && head[s] == '\0')
                {
                    s++;
                }
                iGCPutString(name, namesize, head + s, stop - s);

                if (n == 2 && (memcmp(head + body, "BX", 2) == 0 || memcmp(head + body, "XB", 2) == 0))
                {
                    return IGCPLAT_XBOX;
                }
                if (n == 2 && memcmp(head + body, "GC", 2) == 0)
                {
                    return IGCPLAT_GAMECUBE;
                }
                if (n == 3 && memcmp(head + body, "PS2", 3) == 0)
                {
                    return IGCPLAT_PS2;
                }
                return IGCPLAT_OTHER;
            }

            if (size == 0 || size >= end - body)
            {
                break;
            }
            o = body + size;
        }

        if (!descended)
        {
            break;
        }
    }

    return IGCPLAT_NONE;
}

// RenderWare chunk headers are little-endian on both consoles: type, size, version.
static U32 iGCLe32(const U8* p)
{
    return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
}

enum
{
    kRwStruct = 0x01,
    kRwTextureNative = 0x15,
    kRwTexDictionary = 0x16,
    kGCNameOffset = 0x18,
    kGCNameSize = 32
};

// The name a texture of the asset gets: the asset's, less ".RW3" or the part
// of it a 31-character ADBG name kept. Its length, 0 for none.
static U32 iGCTextureName(const char* assetName, char name[kGCNameSize])
{
    U32 len = 0;
    if (assetName == NULL)
    {
        name[0] = '\0';
        return 0;
    }
    while (assetName[len] != '\0' && len < kGCNameSize - 1)
    {
        name[len] = assetName[len];
        len++;
    }
    name[len] = '\0';
    static const char kSuffix[] = ".RW3";
    for (U32 n = 4; n >= 1; n--)
    {
        if (len >= n)
        {
            bool match = true;
            for (U32 i = 0; i < n; i++)
            {
                char c = name[len - n + i];
                if (c >= 'a' && c <= 'z')
                {
                    c = (char)(c - 'a' + 'A');
                }
                if (c != kSuffix[i])
                {
                    match = false;
                    break;
                }
            }
            if (match)
            {
                len -= n;
                name[len] = '\0';
                break;
            }
        }
    }
    return len;
}

U32 iGCPackageRestoreTextureNames(void* datav, U32 size, const char* assetName)
{
    U8* data = (U8*)datav;
    if (data == NULL || assetName == NULL || assetName[0] == '\0' || size < 12)
    {
        return 0;
    }

    char name[kGCNameSize];
    U32 len = iGCTextureName(assetName, name);
    if (len == 0)
    {
        return 0;
    }

    U32 type = iGCLe32(data);
    U32 dictSize = iGCLe32(data + 4);
    if (type != kRwTexDictionary || dictSize > size - 12)
    {
        return 0;
    }

    U32 written = 0;
    U32 o = 12;
    U32 end = 12 + dictSize;
    while (o <= end && end - o >= 12)
    {
        U32 ctype = iGCLe32(data + o);
        U32 csize = iGCLe32(data + o + 4);
        U32 body = o + 12;
        if (csize > end - body)
        {
            break;
        }
        if (ctype == kRwTextureNative && csize >= 12)
        {
            // Its first child is the native struct.
            U32 stype = iGCLe32(data + body);
            U32 ssize = iGCLe32(data + body + 4);
            U32 sbody = body + 12;
            if (stype == kRwStruct && ssize <= csize - 12 && ssize >= kGCNameOffset + kGCNameSize &&
                data[sbody] == 0 && data[sbody + 1] == 0 && data[sbody + 2] == 0 && data[sbody + 3] == 6)
            {
                char* native = (char*)data + sbody + kGCNameOffset;
                if (native[0] == '\0' || memcmp(native, "temp", 5) == 0)
                {
                    memset(native, 0, kGCNameSize);
                    memcpy(native, name, len);
                    written++;
                }
            }
        }
        o = body + csize;
    }
    return written;
}

enum
{
    kRwString = 0x02
};

static void iGCPut32(U8* p, U32 v)
{
    p[0] = (U8)v;
    p[1] = (U8)(v >> 8);
    p[2] = (U8)(v >> 16);
    p[3] = (U8)(v >> 24);
}

// A PS2 texture's name STRING at `o` (the texture chunk) whose name is empty:
// its offset in *n and its body's size in *nsize.
static bool iPS2EmptyName(const U8* data, U32 o, U32 csize, U32* n, U32* nsize)
{
    const U32 cbody = o + 12;
    if (iGCLe32(data + o) != kRwTextureNative || csize < 24 + 4)
    {
        return false;
    }
    U32 stype = iGCLe32(data + cbody);
    U32 ssize = iGCLe32(data + cbody + 4);
    if (stype != kRwStruct || ssize < 4 || ssize > csize - 24 ||
        memcmp(data + cbody + 12, "PS2", 4) != 0)
    {
        return false;
    }
    *n = cbody + 12 + ssize;
    if (iGCLe32(data + *n) != kRwString)
    {
        return false;
    }
    *nsize = iGCLe32(data + *n + 4);
    return *nsize <= csize - 24 - ssize && (*nsize == 0 || data[*n + 12] == '\0');
}

U32 iPS2PackageRestoreTextureNames(const void* datav, U32 size, const char* assetName, void* outv,
                                   U32 outCap, U32* outSize)
{
    const U8* data = (const U8*)datav;
    U8* out = (U8*)outv;
    if (outSize == NULL)
    {
        return 0;
    }
    *outSize = 0;
    if (data == NULL || size < 12)
    {
        return 0;
    }

    char name[kGCNameSize];
    const U32 len = iGCTextureName(assetName, name);
    if (len == 0)
    {
        return 0;
    }
    // The STRING chunk's new body: the name and its NUL, to a multiple of 4.
    const U32 body = (len + 1 + 3) & ~3u;

    U32 type = iGCLe32(data);
    U32 dictSize = iGCLe32(data + 4);
    if (type != kRwTexDictionary || dictSize > size - 12)
    {
        return 0;
    }
    const U32 end = 12 + dictSize;

    // First pass: which textures have an empty name.
    U32 named = 0;
    U32 grow = 0;
    U32 o = 12;
    while (end - o >= 12)
    {
        U32 csize = iGCLe32(data + o + 4);
        if (csize > end - (o + 12))
        {
            return 0;
        }
        U32 n, nsize;
        if (iPS2EmptyName(data, o, csize, &n, &nsize))
        {
            grow += body > nsize ? body - nsize : 0; // at most 32 a texture
            named++;
        }
        o += 12 + csize;
    }
    if (named == 0 || grow > 0xFFFFFFFFu - size || grow > 0x7FFFFFFFu - dictSize)
    {
        return 0;
    }

    const U32 total = size + grow;
    *outSize = total;
    if (out == NULL)
    {
        return named;
    }
    if (outCap < total)
    {
        *outSize = 0;
        return 0;
    }

    // Second pass: the copy, each such texture's STRING replaced and its
    // chunk's size and the dictionary's grown to match. Names only grow (an
    // empty STRING is 0 or 4 bytes); a larger one keeps its size.
    memcpy(out, data, 12);
    iGCPut32(out + 4, dictSize + grow);
    U32 w = 12;
    o = 12;
    while (end - o >= 12)
    {
        U32 csize = iGCLe32(data + o + 4);
        U32 n, nsize;
        if (iPS2EmptyName(data, o, csize, &n, &nsize))
        {
            U32 nbody = body > nsize ? body : nsize;
            U32 after = n + 12 + nsize; // the mask's STRING onwards
            U32 rest = o + 12 + csize - after;
            memcpy(out + w, data + o, 12);
            iGCPut32(out + w + 4, csize + (nbody - nsize));
            w += 12;
            memcpy(out + w, data + o + 12, n + 12 - (o + 12)); // the struct, the STRING's header
            iGCPut32(out + w + (n - (o + 12)) + 4, nbody);
            w += n + 12 - (o + 12);
            memset(out + w, 0, nbody);
            memcpy(out + w, name, len);
            w += nbody;
            memcpy(out + w, data + after, rest);
            w += rest;
        }
        else
        {
            memcpy(out + w, data + o, 12 + csize);
            w += 12 + csize;
        }
        o += 12 + csize;
    }
    // Whatever follows (a partial header, the asset's padding).
    memcpy(out + w, data + o, size - o);
    w += size - o;
    if (w != total)
    {
        *outSize = 0;
        return 0;
    }
    return named;
}

enum
{
    kRwClump = 0x10,
    kRwAtomic = 0x14
};

bool iGCPackageModelFits(const void* datav, U32 size)
{
    const U8* data = (const U8*)datav;
    if (data == NULL)
    {
        return false;
    }

    // As RwStreamFindChunk walks: skip whole chunks until the clump.
    U32 o = 0;
    while (size - o >= 12)
    {
        U32 type = iGCLe32(data + o);
        U32 csize = iGCLe32(data + o + 4);
        U32 body = o + 12;
        if (csize > size - body)
        {
            return false;
        }
        if (type != kRwClump)
        {
            o = body + csize;
            continue;
        }

        U32 end = body + csize;
        U32 atomics = 0;
        S32 wanted = -1;
        U32 c = body;
        while (end - c >= 12)
        {
            U32 ctype = iGCLe32(data + c);
            U32 cn = iGCLe32(data + c + 4);
            if (cn > end - c - 12)
            {
                return false;
            }
            if (c == body)
            {
                if (ctype != kRwStruct || cn < 4)
                {
                    return false;
                }
                wanted = (S32)iGCLe32(data + c + 12);
            }
            else if (ctype == kRwAtomic)
            {
                atomics++;
            }
            c += 12 + cn;
        }
        return c == end && wanted >= 1 && (U32)wanted == atomics;
    }
    return false;
}
