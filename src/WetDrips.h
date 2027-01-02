#pragma once
// Lara stays wet after leaving the water and drips from where she was wet.
//
// TR1-3 keep no per-joint wetness, so it is tracked here: every joint is wet
// while she swims, and her hips and legs while she wades. After she leaves
// the water each joint dries over WetDripSeconds, dripping as it goes. The
// drops are real 3D streaks in each eye, depth-tested against the scene,
// falling under gravity to the floor. In first person, hand drips follow the
// tracked controllers.
namespace tr {
// Advance and draw; call once per frame from ogl_present.
void WetDripsPresent(bool videoOnScreen);
void WetDripsShutdown();
// A save was loaded: whatever wet her before it has not happened.
void WetDripsReset();
// Wet sheen strength per Lara mesh (15, in her mesh order) for the body
// shader; false when she is dry or WetSkin is 0.
bool WetSkinLevels(float out[15]);
} // namespace tr
