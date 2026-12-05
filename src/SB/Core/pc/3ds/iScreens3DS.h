#ifndef ISCREENS3DS_H
#define ISCREENS3DS_H

#include <types.h>

inline constexpr char k3DSScreensKey[] = "enh.3ds_screens";
inline constexpr char k3DSScreensDescription[] =
    "Enlarges the HUD and dialogue and puts upgrade and level choices on the touch screen.";

bool i3DSScreensEnabled();

// A transform in the game's normalized 4:3 UI coordinates, after applying
// its HUD anchor. Both RenderWare Im2D and HUD models use the same transform.
struct i3DSUIScale
{
    F32 scale = 1.0f;
    F32 x = 0.0f;
    F32 y = 0.0f;

    F32 mapX(F32 value) const { return x + scale * value; }
    F32 mapY(F32 value) const { return y + scale * value; }
};

extern i3DSUIScale g3DSUIScale;
void i3DSScreensScaleHUD(S32 sideX, S32 sideY);

void i3DSScreensScaleText(F32 x, F32 y, F32 w, F32 h);

template <class Rect> struct i3DSTextBoxScale
{
    i3DSUIScale previous;

    explicit i3DSTextBoxScale(const Rect& bounds) : previous(g3DSUIScale)
    {
        if (i3DSScreensEnabled())
        {
            i3DSScreensScaleText(bounds.x, bounds.y, bounds.w, bounds.h);
        }
    }

    ~i3DSTextBoxScale() { g3DSUIScale = previous; }

};

// zUIMgr supplies the native input and draws the top half over its pause art.
U32 i3DSScreensTouchButtons();
bool i3DSScreensTouch(F32 x, F32 y);
bool i3DSScreensRenderTop();
void i3DSScreensRenderBottom();
bool i3DSScreensBottomDrawn();

#endif
