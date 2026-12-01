// RenderWare C API: RwTexture and RwTexDictionary.
//
// Both types are mirrored onto librw's (see include/rwsdk/rwcore.h and
// layout_stream.cpp), so an RwTexture* IS an rw::Texture* and these are casts
// and calls. The dictionary needed no reordering at all -- RenderWare and
// librw already lay it out identically.

#include <rwcore.h>

#include "stream.h" // brings in librw's rw.h, which must not be included twice

// Declared rather than included, for the reason world.cpp gives: librw's
// src/d3d/rwxbox.h has no include guard and redefines InstanceData,
// InstanceDataHeader and ObjPipeline against what rw.h has already pulled in.
namespace rw
{
    namespace xbox
    {
        int32 getLevelSize(Raster* raster, int32 level);
    }
}

#include "iD0Stats.h"

#ifdef RW_C3D
#include "3ds/c3d/rwc3d.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// After librw's headers: types.h has a `null` they cannot be read under.
#include "iLoadFrame.h"

// TSSM-ADAPTED: mods. Set by iModTexture.cpp (the platform layer) when the
// mod system starts; called for every texture RwTexDictionaryStreamRead reads,
// after its raster has been converted, so that a mod's replacement image can
// take the raster's place. NULL -- and so nothing different -- until then.
void (*gRwTextureReplaceHook)(rw::Texture* texture) = NULL;

static inline rw::Texture* asTexture(RwTexture* t)
{
    return reinterpret_cast<rw::Texture*>(t);
}

static inline RwTexture* asRwTexture(rw::Texture* t)
{
    return reinterpret_cast<RwTexture*>(t);
}

static inline rw::TexDictionary* asTexDictionary(const RwTexDictionary* d)
{
    return const_cast<rw::TexDictionary*>(reinterpret_cast<const rw::TexDictionary*>(d));
}

// Whether an Xbox raster really does store one four-byte texel per pixel.
//
// The RW format field describes the colour a texel decodes to, not how it is
// stored, so a DXT block-compressed raster can and does declare C888 at depth
// 32. Level 0 of a 256x256 DXT1 is 32768 bytes; four bytes a pixel would be
// 262144. Asking the raster for its own level size is the only way to tell the
// two apart from here -- everything else in Raster reads the same on both.
static bool xboxRasterIsPacked32(rw::Raster* raster)
{
    return raster->width > 0 && raster->height > 0 &&
           rw::xbox::getLevelSize(raster, 0) == raster->width * raster->height * 4;
}

#ifdef RW_GL3
// **OpenGL: a texture's alpha is what its top level says.**
//
// Whether a texture is opaque, keyed (cut out, alpha-tested) or graded
// (blended) decides how librw draws it, and it is a property of the artwork,
// which is in level 0: a mip chain filters a keyed edge into a graded one. A
// DXT texture uploaded as DXT gets its answer from level 0 (xbox_to_gl3 calls
// classifyDXTAlpha on the top level's blocks). Every other texture goes
// through an Image per level, and librw's GL rasterFromImage records the
// alpha of each level it is given, so the LAST level -- a few texels -- has
// the final say. Without S3TC (every phone without it, and TSSM_GL_NO_S3TC=1)
// that is every DXT texture as well: between the title and BB02, 49 textures,
// all of them DXT, came out graded where their top level is keyed (grass
// edges, plants), and so were blended instead of cut. With S3TC none differed.
//
// So the top level's answer is taken before the conversion and put back
// after it. -1: nothing to put back (not an Xbox raster, or no mip levels for
// the last level to disagree with level 0).
//
// paddedRGB (see convertRasterToPlatform) is opaque by definition: its fourth
// byte is padding, and the fill below makes level 0's opaque only after GL's
// rasterFromImage has already classified the padding as alpha.
static rw::int32 GlLevel0AlphaKind(rw::Raster* raster, bool paddedRGB)
{
    if (rw::platform != rw::PLATFORM_GL3 || raster == NULL || raster->platform != rw::PLATFORM_XBOX)
    {
        return -1;
    }

    if (paddedRGB)
    {
        return rw::ALPHAOPAQUE;
    }

    if (raster->getNumLevels() < 2)
    {
        return -1;
    }

    rw::xbox::XboxRaster* xboxras = GETXBOXRASTEREXT(raster);

    if (xboxras->customFormat)
    {
        rw::int32 dxt = 0;

        switch (xboxras->format)
        {
        case rw::xbox::D3DFMT_DXT1:
            dxt = 1;
            break;
        case rw::xbox::D3DFMT_DXT3:
            dxt = 3;
            break;
        case rw::xbox::D3DFMT_DXT5:
            dxt = 5;
            break;
        }

        if (dxt == 0)
        {
            return -1;
        }

        // DXT1 with the flag clear is opaque by decree, as xbox_to_gl3 and
        // the Xbox rasterToImage (removeMask) both have it.
        if (dxt == 1 && !xboxras->hasAlpha)
        {
            return rw::ALPHAOPAQUE;
        }

        rw::uint8* blocks = raster->lock(0, rw::Raster::LOCKREAD);
        rw::int32 kind =
            blocks != NULL ? rw::classifyDXTAlpha(dxt, blocks, raster->width, raster->height) : -1;
        raster->unlock(0);
        return kind;
    }

    // Uncompressed: the same question the conversion asks of level 0, asked
    // first. toImage reads level 0.
    rw::Image* img = raster->toImage();

    if (img == NULL)
    {
        return -1;
    }

    rw::int32 kind = !img->hasAlpha()     ? rw::ALPHAOPAQUE :
                     img->alphaIsBinary() ? rw::ALPHAKEYED :
                                            rw::ALPHAGRADED;
    img->destroy();
    return kind;
}

static void GlKeepLevel0AlphaKind(rw::Raster* raster, rw::int32 kind)
{
    if (kind < 0 || raster == NULL || raster->platform != rw::PLATFORM_GL3)
    {
        return;
    }

    rw::gl3::Gl3Raster* natras =
        PLUGINOFFSET(rw::gl3::Gl3Raster, raster, rw::gl3::nativeRasterOffset);

    // A raster with no alpha channel at all stays opaque whatever level 0's
    // texels held (the format was picked from level 0 already, so the two
    // agree; this only keeps the two flags from contradicting each other).
    if ((raster->format & 0xF00) == rw::Raster::C888)
    {
        kind = rw::ALPHAOPAQUE;
    }

    if (natras->alphaKind != kind)
    {
        rw::gl3::setRasterAlphaKind(raster, kind);
    }
}
#endif

// Hands each texture's raster to librw's platform conversion and puts back
// whatever comes out. convertTexToCurrentPlatform DESTROYS the old raster when
// it converts and returns the same pointer when no conversion is needed, so the
// result has to be stored rather than assumed either way.
static rw::Texture* convertRasterToPlatform(rw::Texture* texture, void* data)
{
    (void)data;

    if (texture == NULL || texture->raster == NULL)
    {
        return texture;
    }

    // **Xbox stores 24-bit RGB padded to 32, and librw does not expect that.**
    //
    // xbox.cpp:745 picks its working depth from the raster's FORMAT -- C888
    // means 24 -- while natras->bpp comes from the raster's DEPTH, which for
    // these textures is 32. So image->bpp is 3, natras->bpp is 4, and
    // xbox.cpp:792 asserts. It is an upstream bug, not a pin that needs moving:
    // third_party/librw is at the tip of master and there is nothing newer.
    //
    // BFBB's Xbox packs really do contain these: 21 textures convert cleanly
    // out of BOOT.HIP and then a 32x32 C888-at-depth-32 stops the process.
    //
    // The fix is to tell librw what the memory actually is -- four bytes per
    // pixel -- and then put back the one thing that changes: C888 has no alpha,
    // so the padding byte is not a meaningful one and must not be allowed to
    // become transparency. Xbox's X8R8G8B8 leaves it undefined, and a texture
    // whose alpha came out zero would be invisible rather than wrong-looking,
    // which is the hardest kind of bug to see.
    //
    // A DXT raster answers yes to all three of those tests and is not one of
    // these: db05, the only level in the game that ships compressed textures,
    // has 55 that declare C888 at depth 32 and hold DXT1 blocks. Forcing C8888
    // on those gives the d3d raster an alpha channel the blocks do not have,
    // and the fill below then wrote 1024 bytes into each 512-byte row of the
    // locked surface -- 224KB past the end of a 256x256 texture, which took the
    // heap out and crashed the next allocation.
    const bool paddedRGB = (texture->raster->platform == rw::PLATFORM_XBOX) &&
                           ((texture->raster->format & 0xF00) == rw::Raster::C888) &&
                           (texture->raster->depth == 32) &&
                           xboxRasterIsPacked32(texture->raster);

    if (paddedRGB)
    {
        texture->raster->format =
            (texture->raster->format & ~0xF00) | rw::Raster::C8888;
    }

    // TSSM_D0_TEX3DS / TSSM_D0_PICA (iD0Stats.h): the 3DS texture path, timed,
    // and with TSSM_D0_PICA kept in place of the conversion below.
    if (iD0Texture(texture, paddedRGB))
    {
        return texture;
    }

    // The NULL backend (TSSM_RENDER_BACKENDS=NULL: headless, and the first 3DS
    // builds) has no raster of its own to convert to: Raster::create answers
    // NULL and convertTexToCurrentPlatform dereferences it. Nothing is drawn,
    // so the Xbox raster stays as it was read.
    if (rw::platform == rw::PLATFORM_NULL)
    {
        return texture;
    }

#ifdef RW_C3D
    // The 3DS: the Xbox raster decoded and packed the PICA's way, at half size
    // with the font atlases kept whole (3ds/c3d/rwc3d.h). It reads the Xbox
    // raster itself because the half-size texture is the file's own level 1,
    // which an Image of level 0 would not give it. A texture it cannot read
    // stays an Xbox raster, which draws untextured; the padded-RGB fix below
    // is done inside (it would write the texture again from a lock). The PS2
    // files' rasters go the same way.
    if (rw::platform == rw::PLATFORM_C3D)
    {
        const rw::int32 from = texture->raster->platform;
        if (from == rw::PLATFORM_XBOX || from == rw::PLATFORM_PS2)
        {
            rw::Raster* c3d = from == rw::PLATFORM_PS2 ?
                                  rw::c3d::convertPs2Raster(texture->raster) :
                                  rw::c3d::convertXboxRaster(texture->raster, paddedRGB ? 1 : 0);
            if (c3d != NULL)
            {
                texture->raster->destroy();
                texture->raster = c3d;
            }
            else
            {
                printf("tssm: c3d: texture '%s' (format %04x, %dx%d) could not be converted\n",
                       texture->name, (unsigned)texture->raster->format,
                       (int)texture->raster->width, (int)texture->raster->height);
                fflush(stdout);
            }
        }
        return texture;
    }
#endif

    const rw::int32 wasPlatform = texture->raster->platform;
    const rw::int32 wasFormat = texture->raster->format;
    const rw::int32 wasDepth = texture->raster->depth;
    const rw::int32 wasWidth = texture->raster->width;
    const rw::int32 wasHeight = texture->raster->height;
#ifdef RW_GL3
    const rw::int32 level0Alpha = GlLevel0AlphaKind(texture->raster, paddedRGB);
#endif

    const S64 d0Start = iD0Now();
    texture->raster = rw::Raster::convertTexToCurrentPlatform(texture->raster);
    iD0Add(iD0_TEX_CONVERT, d0Start, 0);

#ifdef RW_GL3
    GlKeepLevel0AlphaKind(texture->raster, level0Alpha);
#endif

    // TSSM_TEX: a texture that did not survive the conversion.
    //
    // convertTexToCurrentPlatform returns null for a format it cannot handle,
    // and nothing above checks -- the texture simply renders as nothing, which
    // looks like a missing asset rather than an unsupported pixel format. Which
    // format it was is the whole difference between the two.
    if (texture->raster == NULL && getenv("TSSM_TEX") != NULL)
    {
        printf("tssm: texture '%s' did not convert -- platform %d format %04x depth %d "
               "%dx%d\n",
               texture->name, (int)wasPlatform, (unsigned)wasFormat, (int)wasDepth,
               (int)wasWidth, (int)wasHeight);
        fflush(stdout);
    }

    // TSSM_TEXDUMP=<dir>: the converted raster, read back and written out as a
    // PNG per texture.
    //
    // A texture that arrives on screen as a flat colour cannot be told apart
    // from one that was never bound, and both look like "the image is missing".
    // Reading the raster back through librw's own toImage puts the question the
    // other way round -- what is IN the surface after conversion -- which
    // separates a conversion that produced nothing from a draw that never
    // sampled it. Only rasters at least 128 wide, because the ones worth asking
    // about are backdrops and panels and the game holds six thousand textures.
    if (texture->raster != NULL && getenv("TSSM_TEXDUMP") != NULL &&
        texture->raster->width >= 128)
    {
        static int seq;

        rw::Image* img = texture->raster->toImage();

        if (img != NULL)
        {
            char path[512];
            sprintf(path, "%s/tex_%03d_%dx%d_was%04x.png", getenv("TSSM_TEXDUMP"), seq++,
                    (int)texture->raster->width, (int)texture->raster->height,
                    (unsigned)wasFormat);

            // 24-bit images are exactly the case this was written to look at,
            // and the PNG writer wants 32.
            if (img->depth != 32)
            {
                img->convertTo32();
            }

            rw::writePNG(img, path);
            img->destroy();

            printf("tssm: texdump %s (was platform %d format %04x depth %d, now format %04x "
                   "depth %d)\n",
                   path, (int)wasPlatform, (unsigned)wasFormat, (int)wasDepth,
                   (unsigned)texture->raster->format, (int)texture->raster->depth);
            fflush(stdout);
        }
    }

    // Opaque, because that is what C888 meant.
    //
    // **Only if the raster that came back actually HAS an alpha byte, and only
    // one row's worth at its own stride.** Both halves of that were assumed,
    // and both are false on some backend:
    //
    //   * the format was forced to C8888 above, and the conversion does not
    //     have to honour it. It goes through an Image, and librw drops to 24
    //     bits when every alpha byte it saw was zero -- which is exactly what
    //     a padded RGB texture looks like. D3D9 then stores that 24-bit raster
    //     as X8R8G8B8, four bytes a pixel, so writing a fourth byte per pixel
    //     stayed in bounds by luck. GL3 stores it as GL_RGB8, three bytes a
    //     pixel, and the same loop ran a third of the way past the end of the
    //     buffer -- an access violation inside the first texture dictionary,
    //     before a frame was ever drawn.
    //
    //   * a locked raster is not necessarily packed. librw's D3D9 rasterLock
    //     puts the surface's own pitch in raster->stride (d3d.cpp:622), and a
    //     driver is free to pad a row.
    if (paddedRGB && texture->raster != NULL && texture->raster->depth == 32)
    {
        rw::uint8* pixels = texture->raster->lock(0, rw::Raster::LOCKWRITE);

        if (pixels != NULL)
        {
            const rw::int32 width = texture->raster->width;
            const rw::int32 height = texture->raster->height;
            const rw::int32 stride = texture->raster->stride;

            for (rw::int32 y = 0; y < height; y++)
            {
                rw::uint8* row = pixels + y * stride;

                for (rw::int32 x = 0; x < width; x++)
                {
                    row[x * 4 + 3] = 0xFF;
                }
            }

            texture->raster->unlock(0);
        }
    }

    return texture;
}

RwTexDictionary* RwTexDictionaryStreamRead(RwStream* stream)
{
    // A model, a world or a texture set is in: a chance for the loading
    // screen's next frame, on every way out of here (iLoadFrame.h).
    struct PumpOnExit
    {
        ~PumpOnExit()
        {
            iLoadFramePump(iLOADPUMP_TEXDICT);
        }
    } pumpOnExit;

    if (stream == NULL)
    {
        return NULL;
    }

    // Both sides expect the rwID_TEXDICTIONARY chunk header to have been eaten
    // already -- zAssetTypes.cpp calls RwStreamFindChunk first -- and pick up
    // at the STRUCT chunk inside it.
    rw::TexDictionary* dict = rw::TexDictionary::streamRead(stream);
    if (dict == NULL)
    {
        return NULL;
    }

    // **The conversion librw will not do for you.**
    //
    // A TXD holds NATIVE rasters -- BFBB's are Xbox ones, because these are the
    // Xbox game's assets -- and TexDictionary::streamRead gives back exactly
    // that: a raster whose `platform` is PLATFORM_XBOX, holding swizzled or DXT
    // Xbox pixel data that the D3D9 device cannot bind.
    //
    // librw has the conversion (Raster::convertTexToCurrentPlatform, with real
    // xbox_to_d3d and xbox_to_gl3 paths behind it) and **calls it from nowhere
    // at all**: grep the whole library and the only hits are its definition and
    // its declaration. It is the application's job, and RenderWare's own
    // RwTexDictionaryStreamRead did it as part of reading, because on a console
    // the native format WAS the device's format and no step was visible.
    //
    // Without this every texture in the game reads successfully and stays
    // blank, which is precisely what the asset test reported for a whole day:
    // "read ok, 1 textures; 128x128 8-bit raster=EMPTY". A missing conversion
    // looks exactly like a missing backend.
    // Walked by hand: librw's TexDictionary has no ForAllTextures of its own,
    // only the LinkList. The `next` link is read before the body runs, matching
    // what RwTexDictionaryForAllTextures below does, so that this stays correct
    // if a conversion ever has to replace a texture rather than its raster.
    rw::LinkList& textures = dict->textures;
    for (rw::LLLink* cur = textures.link.next; cur != textures.end();)
    {
        rw::Texture* texture = rw::Texture::fromDict(cur);
        rw::LLLink* next = cur->next;

        convertRasterToPlatform(texture, NULL);

        if (gRwTextureReplaceHook != NULL)
        {
            gRwTextureReplaceHook(texture);
        }

        cur = next;
    }

    return reinterpret_cast<RwTexDictionary*>(dict);
}

RwBool RwTexDictionaryDestroy(RwTexDictionary* dict)
{
    if (dict == NULL)
    {
        return FALSE;
    }

    // Takes the textures with it, as RenderWare's does. RWTX_Read in
    // zAssetTypes.cpp relies on that: it removes the one texture it wants from
    // the dictionary first, precisely so this call does not free it too.
    asTexDictionary(dict)->destroy();
    return TRUE;
}

const RwTexDictionary* RwTexDictionaryForAllTextures(const RwTexDictionary* dict,
                                                     RwTextureCallBack fpCallBack, void* pData)
{
    if (dict == NULL || fpCallBack == NULL)
    {
        return dict;
    }

    rw::TexDictionary* d = asTexDictionary(dict);

    // FORLIST reads each link's successor before handing the entry over, so a
    // callback that removes the texture it was given does not derail the walk.
    FORLIST(link, d->textures)
    {
        if (fpCallBack(asRwTexture(rw::Texture::fromDict(link)), pData) == NULL)
        {
            // RenderWare stops early when the callback returns NULL.
            break;
        }
    }

    return dict;
}

RwTexture* RwTexDictionaryRemoveTexture(RwTexture* texture)
{
    if (texture == NULL)
    {
        return NULL;
    }

    rw::Texture* t = asTexture(texture);
    if (t->dict == NULL)
    {
        // Not in a dictionary, so there is nothing to remove it from. librw's
        // TexDictionary::remove asserts on this rather than tolerating it.
        return NULL;
    }

    t->dict->remove(t);
    return texture;
}

RwTexture* RwTextureCreate(RwRaster* raster)
{
    return asRwTexture(rw::Texture::create(reinterpret_cast<rw::Raster*>(raster)));
}

RwBool RwTextureDestroy(RwTexture* texture)
{
    if (texture == NULL)
    {
        return FALSE;
    }

    // Reference counted on both sides: this drops one reference and only frees
    // the texture, and its raster, when the last one goes. That is why
    // zAssetTypes.cpp can RwTextureAddRef a texture it pulled out of a
    // dictionary and then destroy the dictionary.
    asTexture(texture)->destroy();
    return TRUE;
}

// The three global texture settings RenderWareInit makes, all of which librw
// has an exact counterpart for.

// The hook the asset system installs so that a texture named inside a model's
// material list is resolved out of the game's own asset store rather than off a
// filesystem. iSystem.cpp's TextureRead does exactly that with xSTFindAsset,
// and without this every textured model would come back untextured.
//
// librw declares readCB with the same two arguments in the same order, so the
// callback the game supplies can be stored directly.
RwBool RwTextureSetReadCallBack(RwTextureCallBackRead callBack)
{
    rw::Texture::readCB = reinterpret_cast<rw::Texture* (*)(const char*, const char*)>(callBack);
    return TRUE;
}

RwBool RwTextureSetMipmapping(RwBool enable)
{
    rw::Texture::setMipmapping(enable != FALSE);
    return TRUE;
}

RwBool RwTextureSetAutoMipmapping(RwBool enable)
{
    rw::Texture::setAutoMipmapping(enable != FALSE);
    return TRUE;
}
