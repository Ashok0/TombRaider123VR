// WristHudMath.h -- the wrist panel's frame and its 2D-to-panel mapping, kept
// free of engine state so tests/wrist_hud_test.cpp can check orientation and
// winding without a headset. See WristHud.h for how they are used.
#pragma once

#include "StereoMath.h"
#include <cmath>

namespace tr::wristhud {

// Rotation about one axis (0 = x, 1 = y, 2 = z), right-handed.
inline Affine RotAxis(int axis, float degrees) {
    const float a = degrees * 3.14159265358979f / 180.0f, c = std::cos(a), s = std::sin(a);
    Affine o = Affine::Identity();
    const int i = (axis + 1) % 3, j = (axis + 2) % 3;
    o.r[i][i] = c; o.r[i][j] = -s;
    o.r[j][i] = s; o.r[j][j] = c;
    return o;
}

// The panel's frame relative to the LEFT controller (OpenVR convention,
// metres). Default axes, written in controller coordinates:
//   +x  along the bar, toward the fingers            controller -z
//   +y  down the face of the bar, toward the thumb   controller +y
//   +z  into the wrist                               controller +x
// so someone looking at the back of the left hand reads +x to the right and +y
// downward, as on a screen. pitch/yaw/roll then turn the panel about its own
// x/y/z, and the offset is in controller coordinates.
inline Affine PanelFromController(float ox, float oy, float oz,
                                  float pitch, float yaw, float roll) {
    Affine local{};
    local.r[0][2] = 1;
    local.r[1][1] = 1;
    local.r[2][0] = -1;
    local = Mul(local, Mul(RotAxis(0, pitch), Mul(RotAxis(1, yaw), RotAxis(2, roll))));
    local.r[0][3] = ox;
    local.r[1][3] = oy;
    local.r[2][3] = oz;
    return local;
}

// The mirror image of a controller-relative panel frame for the other hand:
// reflect the controller's x (left <-> right) and the panel's x (so the text
// still reads left to right, and the frame stays right-handed). That is
// S * M * S with S = diag(-1, 1, 1), translation reflected by the outer S.
// On the right hand the panel therefore runs from the fingers toward the
// elbow, which is left to right when that hand is raised in front of you.
inline Affine MirrorX(const Affine& m) {
    Affine out = m;
    out.r[0][1] = -m.r[0][1];
    out.r[0][2] = -m.r[0][2];
    out.r[1][0] = -m.r[1][0];
    out.r[2][0] = -m.r[2][0];
    out.r[0][3] = -m.r[0][3];
    return out;
}

// Cosine of the angle between the face's outward normal (panel -z) and the
// direction from the panel to `eye` (tracking space).
inline float FacingCosine(const Affine& panel, const float eye[3]) {
    const float n[3] = { -panel.r[0][2], -panel.r[1][2], -panel.r[2][2] };
    const float d[3] = { eye[0] - panel.r[0][3], eye[1] - panel.r[1][3], eye[2] - panel.r[2][3] };
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(len > 1e-4f)) return -1.0f;
    return (n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) / len;
}

// Maps the 2D layer's NDC rectangle centred (cx, cy) with half-extents (hx, hy)
// onto a panel of half-size (halfW, halfH) in the ENGINE-space panel frame that
// VRSystem::AnchoredEyeView produces. That frame is the tracking-space one
// conjugated by diag(1,-1,1), so its +y is the face's UP edge and screen-up
// (NDC +y) maps to it with yUp = +1. ortho z is dropped, as on the flat panel.
inline mat4 PanelFromNdc(float cx, float cy, float hx, float hy,
                         float halfW, float halfH, float yUp) {
    mat4 L{};
    L.m[0] = halfW / hx;
    L.m[12] = -halfW * cx / hx;
    L.m[5] = yUp * halfH / hy;
    L.m[13] = -yUp * halfH * cy / hy;
    L.m[15] = 1.0f;
    return L;
}

} // namespace tr::wristhud
