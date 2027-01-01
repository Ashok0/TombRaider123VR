#pragma once
#include <cstdint>
namespace tr {
// The source of the shot GetTargetOnLOS is about to evaluate (GAME_VECTOR
// x/y/z). Used to recover the exact wall point from the ricochet position.
void BulletDecalShotSource(int32_t x,int32_t y,int32_t z);
// Composite bullet holes into both eyes; also binds/unbinds the hook.
void BulletDecalsPresent(bool videoOnScreen);
void BulletDecalsShutdown();
// A body has come to rest here; a pool spreads under it if it bled recently.
void BloodPoolUnderBody(int32_t x,int32_t y,int32_t z,int16_t room);
// The game has just written the level's state into a save (`size` bytes), or has
// just read it back (`available`: the bytes from there to the buffer's end).
// Both the blood and the bullet holes are kept with it.
void BloodStainsSaved(const uint8_t* data,int size);
void BloodStainsLoaded(const uint8_t* data,int available);
}
