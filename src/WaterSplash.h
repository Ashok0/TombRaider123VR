#pragma once
namespace tr {
// A long fall into water throws up a splash to match. Once per frame.
void WaterSplashUpdate();
void WaterSplashShutdown();
// How much wider than usual Lara's latest splash was (1 = usual), for the rings.
// Reading it resets it.
float WaterSplashTakeSpread();
} // namespace tr
