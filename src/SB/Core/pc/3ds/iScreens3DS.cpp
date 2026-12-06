#include "3ds/iScreens3DS.h"
#include "3ds/c3d/rwc3d.h"
#include "gui/iGui.h"
#include "iConfig.h"
#include "iScreen.h"
#include "xDebug.h"
#include "xEvent.h"
#include "xLinkAsset.h"
#include "xTextAsset.h"
#include "zBase.h"
#include "zDispatcher.h"
#include "zGame.h"
#include "zGlobals.h"
#include "zRenderState.h"
#include "zScene.h"
#include "zUIBox.h"
#include "zUIText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

i3DSUIScale g3DSUIScale;

namespace
{
    // Read once a frame, so every piece of a frame's HUD agrees.
    bool ConfigThisFrame(const char* key, U32& frame, bool& enabled)
    {
        if (frame != gFrameCount)
        {
            frame = gFrameCount;
            enabled = iConfigGetBool(key, FALSE);
        }
        return enabled;
    }
}

bool i3DSBigHUDEnabled()
{
    static U32 frame = ~0u;
    static bool enabled;
    return ConfigThisFrame(k3DSBigHUDKey, frame, enabled);
}

bool i3DSTwoScreenMenusEnabled()
{
    static U32 frame = ~0u;
    static bool enabled;
    return ConfigThisFrame(k3DSTwoScreenMenusKey, frame, enabled);
}

void i3DSScreensScaleHUD(S32 sideX, S32 sideY, F32 splitShare, F32 enlarge)
{
    const F32 scale = 1.0f + (k3DSHUDScale - 1.0f) * enlarge;
    const F32 pivotX = iScreenAnchorX(0.5f + 0.5f * sideX);
    const F32 pivotY = iScreenAnchorY(0.5f + 0.5f * sideY);
    // The split menu can use the widescreen gutters in either HUD mode.
    // Use the same safe reach as the native screen-edge anchor.
    const F32 reach = std::max(0.0f, iScreenUIMarginXF() -
                                      iScreenGetUISafeMargin() / iScreenUIFracXF());
    const F32 pauseX = splitShare * (sideX * reach - iScreenAnchorX(0.0f));
    const F32 pauseY = splitShare * (sideY > 0 ? 0.10f : sideY < 0 ? -0.035f : 0.0f);
    g3DSUIScale = { scale, (1.0f - scale) * pivotX + pauseX,
                   (1.0f - scale) * pivotY + pauseY };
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

    const F32 newX = std::clamp(x - 0.5f * (scale - 1.0f) * w, left, std::max(left, right - scale * w));
    const F32 newY = std::clamp(y - (scale - 1.0f) * h * (y + 0.5f * h),
                                 0.01f, std::max(0.01f, 0.99f - scale * h));
    g3DSUIScale = { scale, newX - scale * x, newY - scale * y };
}

namespace
{
    enum class Page { None, Upgrades, Levels };
    enum class TaskArt { Gold, Grey, Locked, Hidden };
    constexpr S32 kTaskCount = 6; // TASK UIF 01–06 in the game's pause package.
    constexpr S32 kUpgradeCount = 10;
    constexpr iColor_tag kYellow = { 255, 223, 91, 255 };
    constexpr iColor_tag kWhite = { 255, 255, 255, 255 };
    constexpr iColor_tag kMuted = { 179, 184, 184, 255 };
    constexpr iColor_tag kShadow = { 12, 10, 10, 255 };
    constexpr iColor_tag kSelected = { 45, 93, 109, 255 };
    constexpr basic_rect<F32> kFull = { 0, 0, 640, 480 };

    struct Upgrade
    {
        const char* widget;
        S32 power;
        S32 max;
    };
    constexpr Upgrade kUpgrades[kUpgradeCount] = {
        { "POWERUP 05 HS UIF", 8, 3 }, { "POWERUP 01 KS UIF", 0, 2 },
        { "POWERUP 02 BA UIF", 1, 2 }, { "POWERUP 03 SB UIF", 2, 2 },
        { "POWERUP 04 SW UIF", 3, 2 }, { "POWERUP 10 HP UIF", 9, 3 },
        { "POWERUP 06 BB UIF", 4, 2 }, { "POWERUP 07 CW UIF", 5, 2 },
        { "POWERUP 08 BF UIF", 6, 2 }, { "POWERUP 09 TH UIF", 7, 2 },
    };

    struct Tap
    {
        Page page = Page::None;
        F32 x;
        F32 y;
    };
    Tap sTap;
    U32 sTopFrame = ~0u;
    U32 sBottomFrame = ~0u;
    bool sBottomNeedsClear;
    bool sTriedBottomTarget;

    zUI* Widget(const char* name, U8 type)
    {
        xBase* base = zSceneFindObject(xStrHash(name));
        return base && base->baseType == type ? static_cast<zUI*>(base) : NULL;
    }

    zUIText* TextWidget(const char* name)
    {
        return static_cast<zUIText*>(Widget(name, eBaseTypeUIText));
    }

    const char* WidgetText(const zUIText* widget)
    {
        if (!widget)
        {
            return NULL;
        }
        return widget->text ? widget->text : xTextFindString(widget->GetAsset()->textID, NULL);
    }

    const char* WidgetText(const char* name)
    {
        return WidgetText(TextWidget(name));
    }

    const char* VisibleWidgetText(const char* name)
    {
        const zUIText* widget = TextWidget(name);
        return widget && widget->visible && widget->current.color.a ? WidgetText(widget) : NULL;
    }

    bool Focused(const char* name)
    {
        const zUIText* widget = TextWidget(name);
        return widget && widget->focus;
    }

    Page ActivePage()
    {
        if (!i3DSTwoScreenMenusEnabled() || zGameModeGet() != eGameMode_Pause ||
            !globals.sceneCur || globals.sceneCur->pendingPortal)
        {
            return Page::None;
        }
        if (Focused("_POWERUP MGR") || Focused("_POWERUP DESCRIPTION MGR") ||
            Focused("_UIM_POWERUP MGR"))
        {
            return Page::Upgrades;
        }
        if (Focused("_WARP MGR") || Focused("_WARP CONFIRM MGR"))
        {
            return Page::Levels;
        }
        return Page::None;
    }

    zUIText* Task(S32 index)
    {
        char widget[24];
        snprintf(widget, sizeof(widget), "TASK UIF %02d", index + 1);
        return TextWidget(widget);
    }

    S32 SelectedTask()
    {
        for (S32 i = 0; i < kTaskCount; ++i)
        {
            const zUIText* task = Task(i);
            if (task && task->selected)
            {
                return i;
            }
        }
        return 0;
    }

    S32 SelectedUpgrade()
    {
        for (S32 i = 0; i < kUpgradeCount; ++i)
        {
            if (Focused(kUpgrades[i].widget))
            {
                return i;
            }
            char name[48];
            snprintf(name, sizeof(name), "%s CONFIRM", kUpgrades[i].widget);
            if (Focused(name))
            {
                return i;
            }
            snprintf(name, sizeof(name), "%s DESCRIPTION", kUpgrades[i].widget);
            if (Focused(name))
            {
                return i;
            }
        }
        return 0;
    }

    const char* UpgradeDescription(S32 index)
    {
        char name[48];
        snprintf(name, sizeof(name), "%s DESCRIPTION", kUpgrades[index].widget);
        const zUIText* description = TextWidget(name);
        const U32 target = xStrHash("POWERUP DESCRIPTION UIF");
        if (description)
        {
            for (U32 i = 0; i < description->linkCount; ++i)
            {
                const xLinkAsset& link = description->link[i];
                if (link.srcEvent == eEventUIFocusOn_Select && link.dstEvent == eEventSetText &&
                    link.dstAssetID == target)
                {
                    return xTextFindString(link.paramWidgetAssetID, NULL);
                }
            }
        }
        return NULL;
    }

    const char* TaskName(S32 index)
    {
        const char* text = WidgetText(Task(index));
        if (text && *text)
        {
            return text;
        }
        char name[36];
        snprintf(name, sizeof(name), "TASK DESCRIPTION TXT %d-%d",
                 zDispatcher_GetCurrentWorld() + 1, index + 1);
        return xTextFindString(name, NULL);
    }

    basic_rect<F32> Normalized(const basic_rect<F32>& r)
    {
        return { r.x / 640.0f, r.y / 480.0f, r.w / 640.0f, r.h / 480.0f };
    }

    void Fill(const basic_rect<F32>& r, iColor_tag color)
    {
        render_fill_rect(Normalized(r), color);
    }

    void Art(const char* name, U8 type, const basic_rect<F32>& r)
    {
        zUI* widget = Widget(name, type);
        if (!widget)
        {
            return;
        }
        const State saved = widget->current;
        widget->current = { r.x, r.y, r.w, r.h, kWhite, 255, {} };
        widget->DoRender();
        widget->current = saved;
    }

    void Panel(const basic_rect<F32>& r)
    {
        Art("WARP UIB", eBaseTypeUIBox, r);
    }

    void Label(const char* text, const basic_rect<F32>& r, F32 height, iColor_tag color,
               bool centered = true)
    {
        if (!text || !*text)
        {
            return;
        }
        const zUIText* style = TextWidget("TRESURE CHEST COUNT UIF");
        if (!style)
        {
            return;
        }
        const basic_rect<F32> bounds = Normalized(r);
        xfont font = xfont::create(style->GetAsset()->font, height / 640.0f, height / 480.0f,
                                  0.0f, color, bounds, kShadow, 0.003f, 0.004f);
        xtextbox box = xtextbox::create(font, bounds, centered ? 0xA : 0x8, 0.0f, 0.0f, 0.0f, 0.0f);
        box.set_text(text);
        // Keep the full localized text visible, including inline button pictures.
        for (S32 i = 0; i < 8; ++i)
        {
            xtextbox::layout& layout = box.temp_layout(false);
            F32 width = 0.0f;
            for (U32 j = 0; j < layout._lines_size; ++j)
            {
                width = std::max(width, layout._lines[j].bounds.w);
            }
            if (box.yextent(layout, 0, -1) <= bounds.h && width <= bounds.w)
            {
                box.render(layout, 0, -1);
                return;
            }
            box.font.width *= 0.86f;
            box.font.height *= 0.86f;
        }
        box.render(false);
    }

    TaskArt VisibleTaskArt(S32 index)
    {
        char name[28];
        const char* const kinds[] = { "GGT GOLD", "GGT GREY", "QUESTION" };
        for (S32 i = 0; i < 3; ++i)
        {
            snprintf(name, sizeof(name), "UIMODEL %s %02d", kinds[i], index + 1);
            const zUI* icon = Widget(name, eBaseTypeUIModel);
            if (icon && icon->visible)
            {
                return static_cast<TaskArt>(i);
            }
        }
        return TaskArt::Hidden;
    }

    void TokenFace(const char* name, const basic_rect<F32>& r)
    {
        RwTexture* texture = static_cast<RwTexture*>(xSTFindAsset(xStrHash(name), NULL));
        if (!texture || !RwTextureGetRaster(texture))
        {
            return;
        }
        const basic_rect<F32> bounds = Normalized(r);
        const F32 l = bounds.x * iScreenWidthF();
        const F32 t = bounds.y * iScreenHeightF();
        const F32 w = bounds.w * iScreenWidthF();
        const F32 h = bounds.h * iScreenHeightF();
        // The stock token meshes hide the square corners and the edge strip
        // of these atlases. Sample the same face in a disc on the touch screen.
        constexpr S32 sides = 24;
        static const auto rim = [] {
            std::array<RwV2d, sides + 1> points;
            for (S32 i = 0; i <= sides; ++i)
            {
                const F32 angle = 6.2831853f * i / sides;
                points[i] = { std::cos(angle), std::sin(angle) };
            }
            return points;
        }();
        RwIm2DVertex vertices[sides + 2] = {};
        xfont::set_render_state(RwTextureGetRaster(texture));
        for (S32 i = 0; i < sides + 2; ++i)
        {
            const RwV2d point = i == 0 ? RwV2d{ 0.0f, 0.0f } : rim[i - 1];
            RwIm2DVertexSetScreenX(&vertices[i], l + (0.5f + 0.5f * point.x) * w);
            RwIm2DVertexSetScreenY(&vertices[i], t + (0.5f + 0.5f * point.y) * h);
            RwIm2DVertexSetScreenZ(&vertices[i], RwIm2DGetNearScreenZ());
            RwIm2DVertexSetRecipCameraZ(&vertices[i], 1.0f);
            RwIm2DVertexSetU(&vertices[i], 0.48f + 0.445f * point.x, 1.0f);
            RwIm2DVertexSetV(&vertices[i], 0.48f + 0.445f * point.y, 1.0f);
            RwIm2DVertexSetIntRGBA(&vertices[i], 255, 255, 255, 255);
        }
        RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, vertices, sides + 2);
        xfont::restore_render_state();
    }

    void UpgradeTop()
    {
        const S32 index = SelectedUpgrade();
        const Upgrade& upgrade = kUpgrades[index];
        const U32 available = globals.player.CurrentUnusedSkillPoints;
        const U32 level = globals.player.g.PowerUp[upgrade.power];
        const char* info = NULL;
        if (!Focused("_POWERUP DESCRIPTION MGR"))
        {
            // The game's player event refuses an unowned move or a maxed row.
            // The panel may have stale text while its native widgets animate.
            if (!level && upgrade.power < 8)
            {
                info = xTextFindString("POWERUP_TXT_UNAVAILABLE_TXT", NULL);
            }
            else if (level >= (U32)upgrade.max)
            {
                info = xTextFindString("POWERUP_TXT_MAXED_OUT_TXT", NULL);
            }
            else if (!available)
            {
                info = xTextFindString("POWERUP_TXT_NO_POINTS_TXT", NULL);
            }
            else
            {
                info = VisibleWidgetText("POWERUP INFO UIF");
                if (!info || !*info)
                {
                    info = xTextFindString(Focused(upgrade.widget) ? "POWERUP_TXT_INFO" :
                                                                   "POWERUP_TXT_CONFIRM", NULL);
                }
            }
        }
        Panel({ 68, 143, 504, 243 });
        Panel({ 105, 91, 430, 63 });
        Label(WidgetText(upgrade.widget), { 116, 96, 408, 53 }, 34, kYellow);
        Label(WidgetText("POWERUP POINTS AVAIL UIF"), { 85, 155, 384, 40 }, 25, kWhite);
        char points[16];
        snprintf(points, sizeof(points), "%u", (unsigned)available);
        Label(points, { 462, 155, 71, 40 }, 28, kYellow);
        Label(UpgradeDescription(index), { 94, 191, 452, 130 }, 28, kYellow);
        Label(info, { 91, 332, 458, 42 }, 24, kWhite);
    }

    constexpr F32 kFooterBounds[] = { 0, 232, 438, 640 };
    constexpr U32 kFooterButtons[] = { XPAD_BUTTON_X, XPAD_BUTTON_O, XPAD_BUTTON_TRIANGLE };

    const char* FooterLabel(Page page, S32 slot)
    {
        static const char* const upgrades[] = {
            "PAD_CHOOSE X UIF", "PAD_DESCRIPTION O UIF", "PAD_RETURN TRI UIF"
        };
        static const char* const levels[] = {
            "PAUSE MAIN TRANSPORT UIF", "PAUSE MAIN OPTIONS UIF", "PAUSE MAIN RETURN TO GAME UIF"
        };
        if (page == Page::Levels && slot == 1 && Focused("_WARP CONFIRM MGR"))
        {
            return NULL;
        }
        return VisibleWidgetText((page == Page::Upgrades ? upgrades : levels)[slot]);
    }

    void DrawFooter(Page page)
    {
        for (S32 i = 0; i < 3; ++i)
        {
            Label(FooterLabel(page, i),
                  { kFooterBounds[i] + 6, 427, kFooterBounds[i + 1] - kFooterBounds[i] - 12, 42 },
                  23, kYellow);
        }
    }

    void LevelsTop()
    {
        const S32 world = zDispatcher_GetCurrentWorld();
        char name[24];
        snprintf(name, sizeof(name), "WORLD UIF %02d", world + 1);
        Panel({ 74, 153, 492, 230 });
        Panel({ 111, 102, 418, 90 });
        Art("WARP_ARROW UII 01", eBaseTypeUIImage, { 300, 65, 40, 34 });
        Art("WARP_ARROW UII 02", eBaseTypeUIImage, { 300, 194, 40, 34 });
        Label(WidgetText(name), { 122, 107, 396, 80 }, 32, kYellow);
        const bool confirm = Focused("_WARP CONFIRM MGR");
        const char* message = WidgetText(confirm ? "WARP CONFIRM UIF" : "TRESURE CHEST COUNT UIF");
        if (confirm && (!message || !*message) && VisibleTaskArt(SelectedTask()) == TaskArt::Locked)
        {
            message = xTextFindString("WARP_DISABLED_TXT", NULL);
        }
        Label(message, { 100, 291, 440, 66 }, 28, kYellow);
    }

    void UpgradeBottom()
    {
        Panel({ 20, 24, 600, 392 });
        const S32 selected = SelectedUpgrade();
        for (S32 column = 0; column < 2; ++column)
        {
            const F32 x = 36.0f + column * 289.0f;
            const basic_rect<F32> portrait = { x + 12, 37, 82, 82 };
            Art(column ? "UI_PAT_HEAD UII" : "UI_SB_HEAD UII", eBaseTypeUIImage, portrait);
            Art(column ? "UI_PORTHOLE_PAT UII" : "UI_PORTHOLE_SB UII", eBaseTypeUIImage, portrait);
            Label(WidgetText(column ? "POWERUP PATRICK UIF" : "POWERUP SPONGEBOB UIF"),
                  { x + 99, 43, 173, 72 }, 29, kYellow, false);
            for (S32 row = 0; row < 5; ++row)
            {
                const S32 index = column * 5 + row;
                const Upgrade& upgrade = kUpgrades[index];
                const F32 y = 122.0f + row * 54.0f;
                if (index == selected)
                {
                    Fill({ x, y, 278, 49 }, kSelected);
                }
                const U32 level = globals.player.g.PowerUp[upgrade.power];
                Label(WidgetText(upgrade.widget), { x + 8, y, 189, 49 },
                      24, index == selected || level || row == 0 ? kYellow : kMuted, false);
                for (S32 bar = 0; bar < upgrade.max; ++bar)
                {
                    Art((U32)bar < level ? "PU 05 HS 01 ON UII" : "PU 05 HS 01 OFF UII",
                        eBaseTypeUIImage, { x + 201.0f + bar * 20.0f, y + 8.0f, 21, 33 });
                }
            }
        }
        DrawFooter(Page::Upgrades);
    }

    void LevelsBottom()
    {
        Panel({ 62, 20, 560, 394 });
        Art("WARP_ARROW UII 01", eBaseTypeUIImage, { 13, 77, 38, 38 });
        Art("WARP_ARROW UII 02", eBaseTypeUIImage, { 13, 217, 38, 38 });
        const S32 selected = SelectedTask();
        for (S32 index = 0; index < kTaskCount; ++index)
        {
            const TaskArt kind = VisibleTaskArt(index);
            if (kind == TaskArt::Hidden)
            {
                continue;
            }
            const F32 x = 76.0f + (index % 3) * 166.0f;
            const F32 y = 45.0f + (index / 3) * 135.0f;
            if (index == selected)
            {
                Fill({ x - 6, y - 4, 145, 125 }, kSelected);
            }
            if (kind == TaskArt::Locked)
            {
                Art("WARP_PORTHOLE UII 01", eBaseTypeUIImage, { x + 13, y + 7, 98, 98 });
                Label("?", { x + 13, y + 7, 98, 98 }, 53, kMuted);
            }
            else
            {
                TokenFace(kind == TaskArt::Gold ? "goofy_goober_token_gold.RW3" :
                                                  "goofy_goober_token_grey.RW3",
                        { x + 14, y + 5, 96, 96 });
            }
        }

        Label(TaskName(selected), { 60, 320, 520, 80 }, 28, kYellow);
        DrawFooter(Page::Levels);
    }
}

bool i3DSScreensRenderTop()
{
    if (zGameModeGet() != eGameMode_Pause)
    {
        sTriedBottomTarget = false;
        return false;
    }
    const Page page = ActivePage();
    if (page == Page::None)
    {
        return false;
    }
    if (!rw::c3d::overlayIsOpen())
    {
        if (sTriedBottomTarget)
        {
            return false;
        }
        sTriedBottomTarget = true;
        if (!rw::c3d::overlayOpen(0))
        {
            return false;
        }
    }

    sTopFrame = gFrameCount;
    zRenderState(SDRS_UI);
    // The background's native cover mapping fills the wider top screen.
    if (zUI* background = Widget("BKG_INITIAL_PAUSE UII", eBaseTypeUIImage))
    {
        background->Render();
    }
    iScreenScreenSpace screen;
    if (page == Page::Upgrades)
    {
        UpgradeTop();
    }
    else
    {
        LevelsTop();
    }
    return true;
}

void i3DSScreensRenderBottom()
{
    const Page page = ActivePage();
    if (iGuiIsOpen() || (page == Page::None && !sBottomNeedsClear))
    {
        return;
    }
    if ((page != Page::None && !i3DSScreensMenuActive()) || !rw::c3d::gameBottomBegin())
    {
        return;
    }

    {
        iScreenScreenSpace screen;
        zRenderState(SDRS_UI);
        Fill(kFull, page == Page::None ? g_BLACK : kShadow);
        if (page != Page::None)
        {
            Art("BKG_INITIAL_PAUSE UII", eBaseTypeUIImage, kFull);
            if (page == Page::Upgrades)
            {
                UpgradeBottom();
            }
            else
            {
                LevelsBottom();
            }
            sBottomFrame = gFrameCount;
        }
    }

    rw::c3d::gameBottomEnd();
    sBottomNeedsClear = page != Page::None;
}

bool i3DSScreensPauseHUD()
{
    return ActivePage() != Page::None && rw::c3d::overlayIsOpen();
}

bool i3DSScreensMenuActive()
{
    return sTopFrame == gFrameCount;
}

bool i3DSScreensBottomDrawn()
{
    return sBottomFrame == gFrameCount;
}

bool i3DSScreensTouch(F32 x, F32 y)
{
    const Page page = ActivePage();
    if (page == Page::None || iGuiIsOpen() || (sBottomFrame != gFrameCount && sBottomFrame + 1 != gFrameCount))
    {
        return false;
    }
    sTap = { page, x * 640.0f, y * 480.0f };
    return true;
}

U32 i3DSScreensTouchButtons()
{
    if (sTap.page == Page::None)
    {
        return 0;
    }
    const Tap tap = sTap;
    sTap.page = Page::None;
    if (tap.page != ActivePage() || iGuiIsOpen() || !zUI::bAllowInput)
    {
        return 0;
    }

    if (tap.y >= 416.0f)
    {
        const S32 slot = tap.x < kFooterBounds[1] ? 0 : tap.x < kFooterBounds[2] ? 1 : 2;
        const char* label = FooterLabel(tap.page, slot);
        return label && *label ? kFooterButtons[slot] : 0;
    }

    if (tap.page == Page::Upgrades && tap.x >= 36.0f && tap.x < 603.0f &&
        tap.y >= 122.0f && tap.y < 392.0f)
    {
        const S32 target = (tap.x >= 325.0f ? 5 : 0) + (S32)((tap.y - 122.0f) / 54.0f);
        // Walk the actual D-pad links, including the native focus/sounds.
        for (S32 i = 0; i < 5; ++i)
        {
            const S32 current = SelectedUpgrade();
            zUIText* row = TextWidget(kUpgrades[current].widget);
            if (current == target || !row || !row->focus)
            {
                break;
            }
            U32 direction;
            if (current / 5 != target / 5)
            {
                direction = current < 5 ? eEventPadPressRight : eEventPadPressLeft;
            }
            else
            {
                direction = current < target ? eEventPadPressDown : eEventPadPressUp;
            }
            i3DSScreensSignal(*row, direction);
        }
    }
    else if (tap.page == Page::Levels && tap.x < 60.0f && tap.y >= 40.0f && tap.y < 310.0f)
    {
        return tap.y < 175.0f ? XPAD_BUTTON_UP : XPAD_BUTTON_DOWN;
    }
    else if (tap.page == Page::Levels && tap.x >= 60.0f && tap.x < 558.0f &&
             tap.y >= 41.0f && tap.y < 310.0f)
    {
        const S32 target = (S32)((tap.x - 60.0f) / 166.0f) + 3 * (tap.y >= 176.0f);
        if (VisibleTaskArt(target) != TaskArt::Hidden)
        {
            for (S32 i = 0; i < kTaskCount; ++i)
            {
                const S32 current = SelectedTask();
                zUIText* task = Task(current);
                if (current == target || !task || !task->focus)
                {
                    break;
                }
                i3DSScreensSignal(*task, current < target ? eEventPadPressRight : eEventPadPressLeft);
            }
        }
    }
    return 0;
}
