#pragma once
// SceneCamera.h -- the scene camera's world -> view transform, captured when
// phd_GenerateW2V builds it for the scene (FirstPerson's scene-call hook).
//
// w2v_matrix is a shared global: the muzzle flash, shadows and pickup spin
// rebuild it later in the same frame, so anything that needs the camera the
// player is actually looking through (bullet holes, head-relative audio) reads
// this copy instead of the live global.
#include <cstdint>
#include "StereoMath.h"

namespace tr {

void SceneCameraCapture(const int32_t* w2v);

// world -> game view (before the head/eye transform): N * R * (p - c), with R
// the w2v rotation scaled by 1/16384, c its translation slots and
// N = diag(1,1,-1) -- the same space PortalCull builds its frustum in. False
// when no capture is younger than maxAgeMs.
bool SceneCameraView(Affine& out, uint64_t maxAgeMs = 500);

// The same conversion for any int32[12] w2v matrix.
bool SceneViewFromW2V(const int32_t* w2v, Affine& out);

} // namespace tr
