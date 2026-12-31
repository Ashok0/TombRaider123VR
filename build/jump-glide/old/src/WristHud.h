// WristHud.h -- the health bar drawn on the back of the left wrist (prototype).
//
// HOW THE BAR IS SINGLED OUT
//
// S_DrawHealthBar does not draw. Like every 2D element it queues primitives:
// S_CmdBegin(shader, matrix) opens a command item, S_AddRect and friends append
// vertices, and S_CmdFlush later replays the items through the APP vtable --
// scissor, shader, vid_setModelMatrix(item matrix), then the draw. A null
// matrix means mIdentity (3x4, 16384 = 1.0), and consecutive items with the
// same shader and matrix merge.
//
// So while S_DrawHealthBar runs, S_CmdBegin is handed a TAGGED identity
// instead of null: identity plus a few fixed-point units of z translation.
// That forces the bar into items of its own (the matrix differs from its
// neighbours'), and at draw time the tag is visible in vid_state.model
// (mModel_packed, row-major 3x4 floats, 1/16384 scale). The HUD's flat-panel
// path already discards ortho z, and so does the wrist panel, so the tag moves
// nothing on screen.
//
// WHERE IT GOES
//
// While the same call runs, S_AddRect's corners give the bar's screen
// rectangle. At draw time that rectangle, through the HUD's own ortho matrix,
// is stretched onto a small panel fixed to the left controller:
//
//   Q = P_eye * EyeFromPanel * L_wrist * P_o
//
// EyeFromPanel is VRSystem::AnchoredEyeView of the panel's tracking-space
// pose: the physical head-to-hand relationship, so the bar stays glued to the
// real wrist whatever the game camera is doing.
#pragma once

#include "Engine.h"

namespace tr {

// Bind or drop the game-DLL hooks to match the DLL now loaded, and force the
// bar visible while the watch face is turned toward the eyes. Call once per
// frame, after GameDllUpdate().
void WristHudUpdate();

// Called from validate_draw's flat 2D path. When the draw about to run is the
// tagged health bar and a wrist pose is available, writes its projection to
// `out` and returns true. `ortho` is the engine's own 2D projection.
bool WristHudProjection(int eye, const mat4& ortho, mat4& out);

// Called after a draw has gone out to every eye. If it was the bar, clears the
// tag from the CPU copy of the model matrix, so a later 2D draw that does not
// set a model matrix of its own cannot be mistaken for the bar. (The draw has
// already uploaded it; the next vid_setModelMatrix rewrites it anyway.)
void WristHudEndDraw();

void WristHudShutdown();

} // namespace tr
