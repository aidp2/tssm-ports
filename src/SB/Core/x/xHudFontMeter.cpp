#include "xHudMeter.h" // font_meter_widget is declared here (xHudFontMeter.h is a stale duplicate)

#include "xString.h"

#include <PowerPC_EABI_Support/MSL_C++/MSL_Common/Include/new>
#include <stdio.h>

void xhud::font_meter_widget::load(xBase& data, xDynAsset& asset, size_t)
{
    init_base(data, asset, sizeof(xBase) + sizeof(font_meter_widget));
    font_meter_widget* widget = (font_meter_widget*)(&data + 1);
    new (widget) font_meter_widget((font_meter_asset&)asset);
}

xhud::font_meter_widget::font_meter_widget(const font_meter_asset& a)
    : meter_widget(a), font(a.font), start_font(a.font)
{
    last_value = (S32)value - 20;
    xf.id = 0;
    xf.width = font.w;
    xf.height = font.h;
    xf.space = font.space;
    xf.color = font.c;
    xf.clip = screen_bounds;
}

#ifdef PLATFORM_PC
S32 xhud::font_meter_widget::whole_value(F32 value)
{
    const F32 v = 0.5f + value;
    if (v >= 2147483648.0f)
    {
        return 0x7FFFFFFF;
    }
    if (v < -2147483648.0f)
    {
        return (S32)0x80000000;
    }
    return (S32)v;
}

void xhud::font_meter_widget::show_whole_number(U32 v)
{
    sprintf(buffer, "%u", v);
    last_value = whole_value(value);
}
#endif

void xhud::font_meter_widget::destroy()
{
    destruct();
}

U32 xhud::font_meter_widget::type() const
{
    static U32 myid = xStrHash(font_meter_asset::type_name());
    return myid;
}

bool xhud::font_meter_widget::is(U32 id) const
{
    return id == font_meter_widget::type() || meter_widget::is(id);
}

void xhud::font_meter_widget::update(F32 dt)
{
    updater(dt);

    xf.id = font.id;
    xf.space = font.space;
    xf.width = font.w = rc.size.x;
    xf.height = font.h = rc.size.y;

    F32 a = 0.5f + rc.a * start_font.c.a;
    font.c.a = (a <= 0.0f) ? 0 : ((a >= 255.0f) ? 255 : (U8)a);

    a = 0.5f + rc.a * start_font.drop_c.a;
    font.drop_c.a = (a <= 0.0f) ? 0 : ((a >= 255.0f) ? 255 : (U8)a);

#ifdef PLATFORM_PC
    S32 new_value = whole_value(value);
#else
    S32 new_value = 0.5f + value;
#endif
    if (last_value != new_value)
    {
        last_value = new_value;
        sprintf(buffer, "%d", new_value);
    }
}

void xhud::font_meter_widget::render()
{
    if (font.drop_c.a != 0)
    {
        xf.color = font.drop_c;
        xf.render(buffer, rc.loc.x + font.drop_x, rc.loc.y + font.drop_y);
    }

    if (font.c.a != 0)
    {
        xf.color = font.c;
        xf.shadowColor = g_BLACK;
        xf.shadowOffsetX = 2.0f;
        xf.shadowOffsetY = 2.0f;
        xf.render(buffer, rc.loc.x, rc.loc.y);
    }
}
