#ifndef ISCREENS3DS_H
#define ISCREENS3DS_H

#include <types.h>

// Two-Screen Comfort is two settings, each off by default: off is the game as it was.
inline constexpr char k3DSScreensName[] = "Two-Screen Comfort";
inline constexpr char k3DSBigHUDKey[] = "enh.3ds_big_hud";
inline constexpr char k3DSBigHUDName[] = "Bigger HUD and text";
inline constexpr char k3DSBigHUDDescription[] =
    "Makes the HUD, the bosses' health bar and the talk and text boxes bigger on the top "
    "screen. Off is the game as it was.";
inline constexpr char k3DSTwoScreenMenusKey[] = "enh.3ds_two_screen_menus";
inline constexpr char k3DSTwoScreenMenusName[] = "Two-screen menus";
inline constexpr char k3DSTwoScreenMenusDescription[] =
    "Spreads the upgrades menu and the level select over both screens: tap the bottom screen "
    "or use the buttons. The HUD moves aside while either is open. Buying and warping work as "
    "in the game. Off is the game as it was.";
inline constexpr F32 k3DSHUDScale = 1.20f;

// A transform in the game's normalized 4:3 UI coordinates, after applying
// its HUD anchor. Both RenderWare Im2D and HUD models use the same transform.
struct i3DSUIScale
{
    F32 scale = 1.0f;
    F32 x = 0.0f;
    F32 y = 0.0f;

    // The split menus can move the HUD aside at its normal size.
    bool Active() const { return scale != 1.0f || x != 0.0f || y != 0.0f; }
};

#ifdef RW_C3D
bool i3DSBigHUDEnabled();
bool i3DSTwoScreenMenusEnabled();
extern i3DSUIScale g3DSUIScale;
// enlarge runs from 0 (normal size) to 1 (k3DSHUDScale).
void i3DSScreensScaleHUD(S32 sideX, S32 sideY, F32 splitShare, F32 enlarge);

void i3DSScreensScaleText(F32 x, F32 y, F32 w, F32 h);

template <class Rect> struct i3DSTextBoxScale
{
    i3DSUIScale previous;

    explicit i3DSTextBoxScale(const Rect& bounds) : previous(g3DSUIScale)
    {
        if (i3DSBigHUDEnabled())
        {
            i3DSScreensScaleText(bounds.x, bounds.y, bounds.w, bounds.h);
        }
    }

    ~i3DSTextBoxScale() { g3DSUIScale = previous; }
};

struct zUI;
void i3DSScreensSignal(zUI& widget, U32 event);

// zUIMgr supplies the native input and draws the top half over its pause art.
U32 i3DSScreensTouchButtons();
bool i3DSScreensTouch(F32 x, F32 y);
bool i3DSScreensRenderTop();
void i3DSScreensRenderBottom();
bool i3DSScreensBottomDrawn();
bool i3DSScreensMenuActive();
bool i3DSScreensPauseHUD();

#else
// The headless 3DS build compiles the same game units without citro3d.
inline i3DSUIScale g3DSUIScale;
inline bool i3DSBigHUDEnabled() { return false; }
inline bool i3DSTwoScreenMenusEnabled() { return false; }
inline void i3DSScreensScaleHUD(S32, S32, F32, F32) {}
template <class Rect> struct i3DSTextBoxScale
{
    explicit i3DSTextBoxScale(const Rect&) {}
};
inline U32 i3DSScreensTouchButtons() { return 0; }
inline bool i3DSScreensTouch(F32, F32) { return false; }
inline bool i3DSScreensRenderTop() { return false; }
inline void i3DSScreensRenderBottom() {}
inline bool i3DSScreensBottomDrawn() { return false; }
inline bool i3DSScreensMenuActive() { return false; }
inline bool i3DSScreensPauseHUD() { return false; }
#endif

#endif
