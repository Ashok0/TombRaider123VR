#pragma once
#include <cstdint>
namespace tr {
// The source of the shot GetTargetOnLOS is about to evaluate (GAME_VECTOR
// x/y/z). Used to recover the exact wall point from the ricochet position.
void BulletDecalShotSource(int32_t x,int32_t y,int32_t z);
// The scene camera's w2v_matrix (int32[12]) right after phd_GenerateW2V built
// it. Later callers (muzzle flash, shadows) reuse that global during the frame.
void BulletDecalSceneCamera(const int32_t* w2v);
// Composite bullet holes into both eyes; also binds/unbinds the hook.
void BulletDecalsPresent(bool videoOnScreen);
void BulletDecalsShutdown();
}
