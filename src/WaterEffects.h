#pragma once
// WaterEffects.h -- TR1-3 water: real-time reflections, refraction and
// distortion, rings around Lara, and a caustic net under the surface.
//
// Render-only. The shader side is WaterShader.h; this feeds it:
//
//  * Refraction. The first water-surface draw of a frame (shaders[56], which
//    DrawWaterList issues for every water room at the start of the
//    transparent pass, after all opaque rooms and objects) copies the
//    double-wide eye image and its depth. The surface samples that copy,
//    displaced by its slope.
//
//  * Reflection. One extra view shared by both eyes, rendered the way the MP5
//    scope's lens is: after both eyes, each world draw is issued once more,
//    here into a mirrored camera (the head, reflected in the water plane) with
//    an oblique near plane that removes everything on the far side of the
//    water. The plane is the water level nearest the camera among the surfaces
//    drawn in the previous frame, so a frame without water costs nothing.
//
//  * Rings around Lara at the surface or wading, bigger when she enters the
//    water, and from tracked hands breaking the surface; the swell itself
//    comes from the engine's noise volume.
//
//  * Caustics: a per-frame strength and clock for every patched room/mesh
//    shader.
#include "StereoMath.h"
#include <cstdint>
#include <string>

namespace tr {
// shader_init: true when the fragment source was patched (compile-checked by
// the caller).
bool WaterPatchShaders(const char* vertex, std::string& fragment);
// Adds the reflection's water-plane clip distance to a world vertex shader.
bool WaterPatchVertex(std::string& vertex);
void WaterInvalidateProgram(uint32_t program);

// ogl_draw, on the per-eye path, before the eye loop.
void WaterBeforeDraw();
// validate_draw, after the original has bound the program and uploaded its
// uniforms.
void WaterAfterValidate();

// The mirrored third view, mirroring RifleScope's interface.
// eye: 0 left, 1 right -- each eye has its own mirrored view.
bool WaterReflectionBeginCapture(int eye);
// The plane this frame's reflection will mirror in, for the room traversal
// (PortalCull) to add what only the reflection can see. False when none.
bool WaterReflectionCullPlane(float& planeY);
// The water level nearest the camera among recent surface draws (for wet
// glints near the waterline). False when no water was drawn lately.
bool WaterNearestLevel(float& levelY);
void WaterReflectionEndCapture();
bool WaterReflectionCapturing();
void WaterReflectionProjection(mat4& projection, bool sky);
void WaterReflectionCaptureViewport();

// Once per frame, after the last draw: chooses the next frame's plane,
// advances the rings, resets the per-frame state.
void WaterPresent(bool paused);
void WaterShutdown();
} // namespace tr
