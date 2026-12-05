#include "iGeckoMemory.h"
#include "xPad.h"

#include <algorithm>

void GeckoRegister_xCamera(Gecko::Memory& memory);
void GeckoRegister_xWad4(Gecko::Memory& memory);
void GeckoRegister_xWad5(Gecko::Memory& memory);
void GeckoRegister_zMain(Gecko::Memory& memory);
void GeckoRegister_zWad1(Gecko::Memory& memory);
void GeckoRegister_zWad2(Gecko::Memory& memory);
void GeckoRegister_zWadEnt(Gecko::Memory& memory);
void GeckoRegister_zWadNME(Gecko::Memory& memory);
std::vector<Gecko::Field> geckoCameraFields(bool checking);

namespace Gecko
{
void registerGame(Memory& memory)
{
    GeckoRegister_xCamera(memory);
    GeckoRegister_xWad4(memory);
    GeckoRegister_xWad5(memory);
    GeckoRegister_zMain(memory);
    GeckoRegister_zWad1(memory);
    GeckoRegister_zWad2(memory);
    GeckoRegister_zWadEnt(memory);
    GeckoRegister_zWadNME(memory);
    memory.cameraFields = geckoCameraFields;
    std::sort(memory.fields.begin(), memory.fields.end(), [](const Field& a, const Field& b) {
        return a.address < b.address;
    });
}

// The port's stick axes are the game's own analog values: +-127, y positive down
// (gc/iPad.cpp negates PADStatus's y). A GameCube pad's PADStatus, after PADClamp
// (dolphin/src/pad/Padclamp.c ClampRegion), reaches +-72 on the main stick and +-59 on
// the C stick, y positive up. Scale and flip back to that.
static U8 padAxis(S8 analog, bool flip, S32 reach)
{
    S32 value = analog < -127 ? -127 : analog;
    if (flip)
        value = -value;
    const S32 scaled = (value * reach + (value < 0 ? -63 : 63)) / 127;
    return U8(S8(scaled));
}

void refreshPad(Memory& memory)
{
    for (U32 i = 0; i < 4; ++i)
    {
        const _tagxPad& pad = mPad[i];
        const U16 buttons = padButtons(pad.on);
        U8* image = memory.pad + 12 * i;
        image[0] = U8(buttons >> 8);
        image[1] = U8(buttons);
        image[2] = padAxis(pad.analog1.x, false, 72);
        image[3] = padAxis(pad.analog1.y, true, 72);
        image[4] = padAxis(pad.analog2.x, false, 59);
        image[5] = padAxis(pad.analog2.y, true, 59);
        image[6] = buttons & 0x40 ? 255 : 0;
        image[7] = buttons & 0x20 ? 255 : 0;
        image[8] = buttons & 0x100 ? 255 : 0;
        image[9] = buttons & 0x200 ? 255 : 0;
        image[10] = pad.state == ePad_Enabled ? 0 : 255;
    }
}
}
