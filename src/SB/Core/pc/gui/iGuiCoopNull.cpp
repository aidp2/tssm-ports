// A build without co-op (TSSM_COOP=OFF; iCoopNull.cpp): no Co-op tab
// (gui/iGuiTabs.cpp) and no co-op HUD layer.

#include "gui/iGui.h"
#include "gui/iGuiInternal.h"

void iGui::DrawCoop()
{
}

void iGui::CoopFrame()
{
}

void iGui::DrawCoopHud()
{
}

void iGuiCoopTest(const char*)
{
}
