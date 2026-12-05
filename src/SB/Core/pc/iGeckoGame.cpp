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

void refreshPad(Memory& memory)
{
    for (U32 i = 0; i < 4; ++i)
    {
        const _tagxPad& pad = mPad[i];
        const U16 buttons = padButtons(pad.on);
        U8* image = memory.pad + 12 * i;
        image[0] = U8(buttons >> 8);
        image[1] = U8(buttons);
        image[2] = U8(pad.analog1.x);
        image[3] = U8(pad.analog1.y);
        image[4] = U8(pad.analog2.x);
        image[5] = U8(pad.analog2.y);
        image[6] = buttons & 0x40 ? 255 : 0;
        image[7] = buttons & 0x20 ? 255 : 0;
        image[8] = buttons & 0x100 ? 255 : 0;
        image[9] = buttons & 0x200 ? 255 : 0;
        image[10] = pad.state == ePad_Enabled ? 0 : 255;
    }
}
}
