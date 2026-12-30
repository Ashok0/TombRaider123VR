// Test-only link stubs for features the focused fixtures never exercise.
#include "VRSystem.h"
namespace tr {
void VRSystem::PumpReminderHaptic(int) {}
float VRSystem::FirstPersonNeckDrop() const { return 0; }
int ParallaxBeginItemDraw(bool,int,int) { return 0; }
void ParallaxEndItemDraw(int) {}
bool WetSkinLevels(float* const) { return false; }
}
extern "C" void ClassicItemMatrixBridge() {}
