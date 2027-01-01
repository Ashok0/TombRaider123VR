#pragma once

namespace tr {
// Keeps defeated enemies where they fell instead of letting the game remove
// them, and leaves a pool of blood under the ones that bled. Once per frame.
void EnemyBodiesUpdate();
void EnemyBodiesShutdown();
}
