#include "xHudMeter.h"

#include "xString.h"

namespace xhud
{
    namespace
    {
        F32 tweak_accel = 50.0f;
        F32 tweak_min_ping_time = 0.05f;
        F32 tweak_pitch_scale = 0.01f;
    } // namespace
} // namespace xhud

void xhud::meter_widget::set_value(F32 v)
{
    if (v < value - 0.01f)
    {
        if (res.decrement_time < 0.01f)
        {
            set_value_immediate(v);
        }
        else
        {
            end_value = v;
            inc_value = -1.0f / res.decrement_time;
            inc_accel = -1.0f * tweak_accel;
#ifdef PLATFORM_PC
            play_sound(res.sound.start_decrement, NULL);
#else
            xSndMgrPlay(xSndMgrGetSoundGroup(res.sound.start_decrement), 0, NULL, NULL, NULL, NULL,
                        NULL);
#endif
        }
    }
    else if (v > value + 0.01f)
    {
        if (res.increment_time < 0.01f)
        {
            set_value_immediate(v);
        }
        else
        {
            end_value = v;
            inc_value = 1.0f / res.increment_time;
            inc_accel = tweak_accel;
#ifdef PLATFORM_PC
            play_sound(res.sound.start_increment, NULL);
#else
            xSndMgrPlay(xSndMgrGetSoundGroup(res.sound.start_increment), 0, NULL, NULL, NULL, NULL,
                        NULL);
#endif
        }
    }
    else
    {
        set_value_immediate(v);
    }
}

#ifdef PLATFORM_PC
void xhud::meter_widget::set_value_at_once(F32 v)
{
    if (v < value - 0.01f && res.decrement_time >= 0.01f)
    {
        play_sound(res.sound.start_decrement, NULL);
    }
    else if (v > value + 0.01f && res.increment_time >= 0.01f)
    {
        play_sound(res.sound.start_increment, NULL);
    }
    set_value_immediate(v);
}

iSndHandle xhud::meter_widget::play_sound(U32 id, F32* arg)
{
    if (quiet)
    {
        return (iSndHandle)-1;
    }
    sounds_played++;
    return xSndMgrPlay(xSndMgrGetSoundGroup(id), 0, NULL, NULL, NULL, arg, NULL);
}
#endif

void xhud::meter_widget::set_value_immediate(F32 v)
{
    value = v;
    end_value = v;
    inc_value = 0.0f;
}

// No symbol in the target: inlined into the derived widget constructors.
xhud::meter_widget::meter_widget(const meter_asset& a)
    : widget(a), res((meter_asset&)a), value(a.start_value), min_value(a.min_value),
      max_value(a.max_value), inc_value(0.0f), end_value(a.start_value), ping_delay(10.0f)
{
    static bool registered = false;
    if (!registered)
    {
        registered = true;
    }
}

U32 xhud::meter_widget::type() const
{
    static U32 myid = xStrHash(meter_asset::type_name());
    return myid;
}

bool xhud::meter_widget::is(U32 id) const
{
    return id == meter_widget::type() || widget::is(id);
}

void xhud::meter_widget::updater(F32 dt)
{
    F32 old_value;

    widget::updater(dt);

    ping_delay += dt;

    if (inc_value != 0.0f)
    {
        old_value = value;
        value += inc_value * dt;
        inc_value += inc_accel * dt;

        if (inc_value < 0.0f)
        {
            if (value <= end_value)
            {
                value = end_value;
                inc_value = 0.0f;
            }

            if ((S32)value != (S32)old_value && res.sound.decrement != 0 &&
                ping_delay > tweak_min_ping_time)
            {
                F32 pitch = tweak_pitch_scale * -inc_value;
                ping_delay = 0.0f;
#ifdef PLATFORM_PC
                if (!quiet)
                {
                    pings.push(play_sound(res.sound.decrement, &pitch));
                }
#else
                pings.push(xSndMgrPlay(xSndMgrGetSoundGroup(res.sound.decrement), 0, NULL, NULL,
                                       NULL, &pitch, NULL));
#endif
            }
        }
        else
        {
            if (value >= end_value)
            {
                value = end_value;
                inc_value = 0.0f;
            }

            if ((S32)value != (S32)old_value && res.sound.increment != 0 &&
                ping_delay > tweak_min_ping_time)
            {
                F32 pitch = tweak_pitch_scale * inc_value;
                ping_delay = 0.0f;
#ifdef PLATFORM_PC
                if (!quiet)
                {
                    pings.push(play_sound(res.sound.increment, &pitch));
                }
#else
                pings.push(xSndMgrPlay(xSndMgrGetSoundGroup(res.sound.increment), 0, NULL, NULL,
                                       NULL, &pitch, NULL));
#endif
            }
        }
    }
}
