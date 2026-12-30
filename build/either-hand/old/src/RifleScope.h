#pragma once
// RifleScope.h -- render-only telescopic sight for the TR3 MP5 (a port of the
// TR4/5 HK scope). While the scope's eyepiece is at an eye, every world draw
// is issued once more into a square lens target from a camera on the muzzle
// looking down the shot ray; at present that image is composited onto the
// eyepiece disc in the aligned eye. Simulation never sees any of it.
#include "StereoMath.h"

namespace tr {
// Per world draw, after both eyes: start/finish the lens pass. Begin is false
// when the scope is not up to an eye this frame (or for Lara's own arms).
bool RifleScopeBeginCapture();
void RifleScopeEndCapture();
bool RifleScopeCapturing();
// Inside a lens draw: the projection to upload and the lens viewport.
void RifleScopeProjection(mat4& projection,bool sky);
void RifleScopeCaptureViewport();
// After this frame's lens capture and before RifleScopePresent: the lens
// target, the scene-view -> lens-view transform and the lens projection, so
// overlays (bullet holes) can be drawn into the lens too.
bool RifleScopeDecalTarget(unsigned& fbo,int& size,Affine& delta,float zNear,float zFar,mat4& projection);
// Composite the lens onto the eyepiece; resets the per-frame state.
void RifleScopePresent();
void RifleScopeShutdown();
} // namespace tr
