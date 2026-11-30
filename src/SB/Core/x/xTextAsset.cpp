#include "xTextAsset.h"
#include "xString.h"
#include "xstransvc.h"

#ifdef PLATFORM_PC
#include "iSaveText.h"
#endif

char* xTextFindString(U32 key, U32* len)
{
    U32 size;
    xTextAsset* asset;

    if (key == 0)
    {
        return NULL;
    }

    asset = (xTextAsset*)xSTFindAsset(key, &size);
    if (asset == NULL)
    {
#ifdef PLATFORM_PC
        // PLATFORM_PC: a text one disc lacks (iSaveText.h).
        return iSaveTextFind(key, len);
#else
        return NULL;
#endif
    }

    if (len != NULL)
    {
        *len = asset->len;
    }

    return xTextAssetGetText(asset);
}

char* xTextFindString(const char* key, U32* len)
{
    return xTextFindString(xStrHash(key), len);
}
