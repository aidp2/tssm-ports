// Each enemy's health, "3/5", over its head. Display only: it reads the game's
// own counts and changes nothing.
//
#include "iEnemyHealth.h"

#include "xFont.h"
#include "zGame.h"
#include "zGlobals.h"
#include "zNMECommon.h"
#include "zNMETypeStandard.h"
#include "zNMETypeTurBarrel.h"

#ifdef PLATFORM_PC
#include "iConfig.h"
#include "iScreen.h"

// zNMECommon.cpp
zMODEnemy* zNMEEnemyModule();
#else
// The retail program's own pointer, a static of zNMECommon.cpp.
extern zMODEnemy* g_mod_enemy;
#endif

namespace
{
    // Writes a positive number's digits and returns the end.
    char* AppendNumber(char* out, S32 value)
    {
        S32 place = 1;
        while (value / place >= 10)
        {
            place *= 10;
        }
        while (place > 0)
        {
            *out++ = (char)('0' + value / place % 10);
            place /= 10;
        }
        return out;
    }

    // The standard enemies and the barrel turrets. The bosses have health bars of
    // their own.
    S32 ReadHealth(zNMECommon* npc, S32& current, S32& most)
    {
        S32 type = npc->SelfType();

        if (type >= NME_TYPE_STANDARD && type <= NME_TYPE_MERVYN_V3)
        {
            current = ((zNMEStandard*)npc)->pts_health;
            F32 ratio = npc->HealthRatio();
            if (current <= 0 || ratio <= 0.0f)
            {
                return 0;
            }
            most = (S32)((F32)current / ratio + 0.5f);
            return 1;
        }

        if (type >= NME_TYPE_TURBARREL_V1 && type <= NME_TYPE_TURBARREL_V3)
        {
            zNMETurBarrel* barrel = (zNMETurBarrel*)npc;
            if (barrel->cfg_barrel == NULL)
            {
                return 0;
            }
            current = barrel->pts_health;
            most = barrel->cfg_barrel->health.pts_healthMax;
            return current > 0;
        }

        return 0;
    }

    // Where the top of an enemy is on the screen, 0 to 1 each way. False behind
    // the camera, far away or well off the screen.
    S32 HeadOnScreen(zNMECommon* npc, F32& x, F32& y)
    {
        const xBound& bound = npc->bound;
        F32 px;
        F32 py;
        F32 pz;

        if (bound.type == XBOUND_TYPE_SPHERE)
        {
            px = bound.sph.center.x;
            // The sphere is roomier than the model.
            py = bound.sph.center.y + 0.75f * bound.sph.r;
            pz = bound.sph.center.z;
        }
        else if (bound.type == XBOUND_TYPE_BOX)
        {
            px = bound.box.center.x;
            py = bound.box.box.upper.y;
            pz = bound.box.center.z;
        }
        else
        {
            px = npc->model->Mat->pos.x;
            py = npc->model->Mat->pos.y + 2.0f;
            pz = npc->model->Mat->pos.z;
        }
        py += 0.25f;

        const RwMatrix& view = globals.screen->icam->viewMatrix;
        F32 depth = view.right.z * px + view.up.z * py + view.at.z * pz + view.pos.z;
        if (depth < 0.5f || depth > 30.0f)
        {
            return 0;
        }

        F32 scale = 1.0f / depth;
        x = scale * (view.right.x * px + view.up.x * py + view.at.x * pz + view.pos.x);
        y = scale * (view.right.y * px + view.up.y * py + view.at.y * pz + view.pos.y);
        if (x <= 0.0f || x >= 1.0f || y <= -0.5f || y >= 1.0f)
        {
            return 0;
        }
        // A tall enemy close by keeps its number at the top of the screen.
        if (y < 0.05f)
        {
            y = 0.05f;
        }
        return 1;
    }

    // White digits with a black copy behind them, centred on x, ending at y.
    void DrawNumber(const char* text, F32 x, F32 y)
    {
        basic_rect<F32> clip;
        clip.x = -1.0f;
        clip.y = -1.0f;
        clip.w = 3.0f;
        clip.h = 3.0f;

        iColor_tag black;
        black.r = 0;
        black.g = 0;
        black.b = 0;
        black.a = 255;

        iColor_tag white;
        white.r = 255;
        white.g = 255;
        white.b = 255;
        white.a = 255;

        // The loading screen's text size, 19 by 22 of 640 by 480.
        const F32 width = 19.0f / 640.0f;
        const F32 height = 22.0f / 480.0f;
        xfont font = xfont::create(0, width, height, 0.0f, black, clip, black, 0.0f, 0.0f);

        x -= 0.5f * font.bounds(text).w;
        y -= 0.025f; // about half the digits' height
#ifdef PLATFORM_PC
        // x and y are across the whole screen; text is placed in the 4:3 box.
        x = (x - 0.5f) / iScreenUIFracXF() + 0.5f;
        y = (y - 0.5f) / iScreenUIFracYF() + 0.5f;
#endif
        font.render(text, x + 0.003f, y + 0.005f);
        font.color = white;
        font.render(text, x, y);
    }
} // namespace

void iEnemyHealthRender()
{
#ifdef PLATFORM_PC
    if (!iConfigGetBool("cheats.enemy_health", FALSE))
    {
        return;
    }
    zMODEnemy* enemies = zNMEEnemyModule();
#else
    zMODEnemy* enemies = g_mod_enemy;
#endif

    if (enemies == NULL || zGameModeGet() != eGameMode_Game)
    {
        return;
    }

    for (S32 i = 0; i < enemies->nmelist.cnt; i++)
    {
        zNMECommon* npc = (zNMECommon*)enemies->nmelist.list[i];
        S32 current;
        S32 most;
        F32 x;
        F32 y;

        if (!ReadHealth(npc, current, most) || !npc->IsPresent() || !HeadOnScreen(npc, x, y))
        {
            continue;
        }

        char text[24];
        char* end = AppendNumber(text, current);
        *end++ = '/';
        end = AppendNumber(end, most);
        *end = '\0';

        DrawNumber(text, x, y);
    }
}
