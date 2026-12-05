#include "3ds/iScreens3DS.h"

#include "iConfig.h"
#include "iScreen.h"
#include "zGame.h"

#include <algorithm>

i3DSUIScale g3DSUIScale;

bool i3DSScreensEnabled()
{
    static U32 frame = ~0u;
    static bool enabled;
    if (frame != gFrameCount)
    {
        frame = gFrameCount;
        enabled = iConfigGetBool(k3DSScreensKey, FALSE);
    }
    return enabled;
}

void i3DSScreensScaleHUD(S32 sideX, S32 sideY)
{
    const F32 scale = 1.20f;
    const F32 pivotX = iScreenAnchorX(0.5f + 0.5f * sideX);
    const F32 pivotY = iScreenAnchorY(0.5f + 0.5f * sideY);
    g3DSUIScale = { scale, (1.0f - scale) * pivotX, (1.0f - scale) * pivotY };
}

void i3DSScreensScaleText(F32 x, F32 y, F32 w, F32 h)
{
    if (w <= 0.0f || h <= 0.0f || h >= 0.98f)
    {
        return;
    }

    // Keep the game's existing line breaks and dialogue page boundaries. There
    // is room to extend into the widescreen margins with the same proportions.
    const F32 left = (4.0f - iScreenUIOriginXF()) / iScreenUIWidthF();
    const F32 right = 1.0f - left;
    const F32 scale = std::min({ 1.24f, (right - left) / w, 0.98f / h });
    if (scale <= 1.0f)
    {
        return;
    }

    const F32 newX = std::clamp(x - 0.5f * (scale - 1.0f) * w, left, right - scale * w);
    const F32 newY = std::clamp(y - (scale - 1.0f) * h * (y + 0.5f * h),
                                 0.01f, 0.99f - scale * h);
    g3DSUIScale = { scale, newX - scale * x, newY - scale * y };
}
