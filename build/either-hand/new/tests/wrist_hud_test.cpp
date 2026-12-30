// wrist_hud_test.cpp -- the wrist panel must read the right way round.
//
// Both the flat HUD panel (Hooks.cpp) and the wrist panel (WristHud.cpp) take
// the same 2D vertices through the engine's ortho matrix and the per-eye
// projection. The flat panel is known to display correctly, so the wrist chain
// is checked against it: the bar's right end must land to the right, its
// bottom edge below, and its triangles must keep the same winding (a reversed
// winding is what makes backface culling delete the whole HUD).
//
// The poses are built the way VRSystem does: tracking space is OpenVR's (Y up,
// metres), EyeView/AnchoredEyeView conjugate into engine space with
// ToEngineSpace, and the projection is BuildEyeProjection with FlipProjectionY.
#include "WristHudMath.h"

#include <cstdio>
#include <cmath>

using namespace tr;

static int g_failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

namespace {

constexpr float kScreenW = 1920, kScreenH = 1080;
// The TR1 health bar's corners in 2D-layer pixels (right-aligned, near the top).
constexpr float kBar[4] = { 1704, 6, 1810, 18 };

// The engine's 2D projection: pixels, Y down -> GL NDC, Y up.
mat4 Ortho() {
    mat4 o{};
    o.m[0] = 2.0f / kScreenW;  o.m[12] = -1.0f;
    o.m[5] = -2.0f / kScreenH; o.m[13] = 1.0f;
    o.m[10] = -1.0f;           o.m[15] = 1.0f;
    return o;
}

mat4 Projection() {
    mat4 p{};
    BuildEyeProjection(p, -1.0f, 1.0f, -1.0f, 1.0f, 0.01f, 100.0f, true);
    return p;
}

struct Ndc { float x, y, w; };
Ndc Apply(const mat4& q, float px, float py) {
    const float v[4] = { px, py, 0.0f, 1.0f };
    float o[4] = {};
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) o[r] += q.m[k * 4 + r] * v[k];
    return { o[0] / o[3], o[1] / o[3], o[3] };
}

float Area(const Ndc& a, const Ndc& b, const Ndc& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

// Hooks.cpp's world-locked flat panel, with the head looking straight ahead.
mat4 FlatChain() {
    const float Z = 4.0f, W = Z * std::tan(55.0f * 0.5f * 3.14159265f / 180.0f);
    const float H = W / (kScreenW / kScreenH);
    mat4 L{};
    L.m[0] = W; L.m[5] = -H; L.m[14] = -Z; L.m[15] = 1.0f;   // HudFlipY = 1
    const mat4 E = AffineToMat4(ToEngineSpace(Affine::Identity(), 1.0f, true));
    return Mul4(Projection(), Mul4(E, Mul4(L, Ortho())));
}

// Rotation whose columns are the given axes.
Affine Basis(const float x[3], const float y[3], const float z[3], const float t[3]) {
    Affine a{};
    for (int i = 0; i < 3; ++i) {
        a.r[i][0] = x[i]; a.r[i][1] = y[i]; a.r[i][2] = z[i]; a.r[i][3] = t[i];
    }
    return a;
}

// A head at `eye` looking at `target`, OpenVR convention (looks down -z).
Affine LookAt(const float eye[3], const float target[3]) {
    float f[3] = { target[0] - eye[0], target[1] - eye[1], target[2] - eye[2] };
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (float& c : f) c /= fl;
    const float up[3] = { 0, 1, 0 };
    float x[3] = { f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0] };
    const float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    for (float& c : x) c /= xl;
    const float y[3] = { x[1] * f[2] - x[2] * f[1], x[2] * f[0] - x[0] * f[2], x[0] * f[1] - x[1] * f[0] };
    const float z[3] = { -f[0], -f[1], -f[2] };
    return Basis(x, y, z, eye);
}

// WristHud.cpp's chain: AnchoredEyeView (eye-from-head identity) of the panel.
mat4 WristChain(const Affine& head, const Affine& panel, float halfW) {
    const mat4 o = Ortho();
    const auto ndc = [&](float x, float y, float& nx, float& ny) {
        nx = o.m[0] * x + o.m[4] * y + o.m[12];
        ny = o.m[1] * x + o.m[5] * y + o.m[13];
    };
    float ax, ay, bx, by;
    ndc(kBar[0], kBar[1], ax, ay);
    ndc(kBar[2], kBar[3], bx, by);
    const float halfH = halfW * (kBar[3] - kBar[1]) / (kBar[2] - kBar[0]);
    const mat4 L = wristhud::PanelFromNdc(0.5f * (ax + bx), 0.5f * (ay + by),
        0.5f * std::fabs(bx - ax), 0.5f * std::fabs(by - ay), halfW, halfH, 1.0f);
    const Affine eyeFromPanel = ToEngineSpace(Mul(InvertRigid(head), panel), 1.0f, true);
    return Mul4(Projection(), Mul4(AffineToMat4(eyeFromPanel), Mul4(L, o)));
}

void CompareWithFlat(const char* name, const mat4& wrist) {
    const mat4 flat = FlatChain();
    const Ndc f0 = Apply(flat, kBar[0], kBar[1]), f1 = Apply(flat, kBar[2], kBar[1]),
              f2 = Apply(flat, kBar[0], kBar[3]);
    const Ndc w0 = Apply(wrist, kBar[0], kBar[1]), w1 = Apply(wrist, kBar[2], kBar[1]),
              w2 = Apply(wrist, kBar[0], kBar[3]);
    CHECK(w0.w > 0 && w1.w > 0 && w2.w > 0, "%s: bar behind the eye", name);
    CHECK(std::fabs(w0.x) < 1 && std::fabs(w0.y) < 1 && std::fabs(w1.x) < 1,
          "%s: bar off screen (%.2f,%.2f)-(%.2f,%.2f)", name, w0.x, w0.y, w1.x, w1.y);
    CHECK(f1.x > f0.x, "flat: right end not to the right");
    CHECK(w1.x > w0.x, "%s: right end not to the right (%.3f vs %.3f)", name, w1.x, w0.x);
    CHECK((f2.y - f0.y) * (w2.y - w0.y) > 0, "%s: bar upside down relative to the flat HUD", name);
    CHECK(Area(f0, f1, f2) * Area(w0, w1, w2) > 0, "%s: winding reversed relative to the flat HUD", name);
    std::printf("  %-28s bar NDC (%.3f,%.3f)-(%.3f,%.3f)\n", name, w0.x, w0.y, w1.x, w2.y);
}

} // namespace

int main() {
    // 1. A panel hung straight in front of a level head, built directly: face
    //    toward the head, +x right, +y down.
    {
        const float x[3] = { 1, 0, 0 }, y[3] = { 0, -1, 0 }, z[3] = { 0, 0, -1 }, t[3] = { 0, 0, -0.4f };
        CompareWithFlat("panel facing level head", WristChain(Affine::Identity(), Basis(x, y, z, t), 0.04f));
    }

    // 2. The default mapping from a left controller raised to read it: forearm
    //    across the body with the hand to the right, palm down (back of the
    //    hand up), thumb toward the chest, head looking down at the wrist.
    {
        // Controller axes in tracking space: forward (-z) points right, so
        // z = -right; +y (thumb) toward the body; x = y cross z.
        const float cz[3] = { -1, 0, 0 }, cy[3] = { 0, 0, 1 };
        const float cx[3] = { cy[1] * cz[2] - cy[2] * cz[1], cy[2] * cz[0] - cy[0] * cz[2],
                              cy[0] * cz[1] - cy[1] * cz[0] };
        const float hand[3] = { 0.10f, 1.15f, -0.35f };
        const Affine controller = Basis(cx, cy, cz, hand);
        const Affine panel = Mul(controller, wristhud::PanelFromController(
            -0.035f, -0.010f, 0.130f, 0, 0, 0));
        const float eye[3] = { 0, 1.60f, 0 };
        const float cosine = wristhud::FacingCosine(panel, eye);
        CHECK(cosine > std::cos(50.0f * 3.14159265f / 180.0f),
              "raised wrist not detected as facing (cos %.3f)", cosine);
        std::printf("  raised wrist faces the eye at %.1f degrees\n",
                    std::acos(cosine) * 180.0f / 3.14159265f);
        const float target[3] = { panel.r[0][3], panel.r[1][3], panel.r[2][3] };
        CompareWithFlat("raised left wrist", WristChain(LookAt(eye, target), panel, 0.04f));

        // Arm hanging at the side, back of the hand facing outward: not facing.
        const float dz[3] = { 0, 1, 0 }, dy[3] = { 0, 0, -1 };
        const float dx[3] = { dy[1] * dz[2] - dy[2] * dz[1], dy[2] * dz[0] - dy[0] * dz[2],
                              dy[0] * dz[1] - dy[1] * dz[0] };
        const float side[3] = { -0.25f, 0.85f, 0.0f };
        const Affine hanging = Mul(Basis(dx, dy, dz, side), wristhud::PanelFromController(
            -0.035f, -0.010f, 0.130f, 0, 0, 0));
        const float away = wristhud::FacingCosine(hanging, eye);
        CHECK(away < std::cos(50.0f * 3.14159265f / 180.0f),
              "hanging arm wrongly detected as facing (cos %.3f)", away);
    }

    // 3. Pitch/yaw/roll of zero leave the frame orthonormal and right-handed;
    //    non-zero ones keep it that way.
    {
        const Affine p = wristhud::PanelFromController(0, 0, 0, 17, -23, 41);
        float det = 0;
        det += p.r[0][0] * (p.r[1][1] * p.r[2][2] - p.r[1][2] * p.r[2][1]);
        det -= p.r[0][1] * (p.r[1][0] * p.r[2][2] - p.r[1][2] * p.r[2][0]);
        det += p.r[0][2] * (p.r[1][0] * p.r[2][1] - p.r[1][1] * p.r[2][0]);
        CHECK(std::fabs(det - 1.0f) < 1e-4f, "panel frame not a rotation (det %.5f)", det);
        const Affine m = wristhud::MirrorX(p);
        float mdet = 0;
        mdet += m.r[0][0] * (m.r[1][1] * m.r[2][2] - m.r[1][2] * m.r[2][1]);
        mdet -= m.r[0][1] * (m.r[1][0] * m.r[2][2] - m.r[1][2] * m.r[2][0]);
        mdet += m.r[0][2] * (m.r[1][0] * m.r[2][1] - m.r[1][1] * m.r[2][0]);
        CHECK(std::fabs(mdet - 1.0f) < 1e-4f, "mirrored panel frame not a rotation (det %.5f)", mdet);
    }

    // 4. The ammo panel: the mirror image of case 2 on the right hand, raised
    //    across the body with the hand to the LEFT, palm down. It must read
    //    left to right, the right way up, and face the eye.
    {
        const float cz[3] = { 1, 0, 0 }, cy[3] = { 0, 0, 1 };
        const float cx[3] = { cy[1] * cz[2] - cy[2] * cz[1], cy[2] * cz[0] - cy[0] * cz[2],
                              cy[0] * cz[1] - cy[1] * cz[0] };
        const float hand[3] = { -0.10f, 1.15f, -0.35f };
        const Affine controller = Basis(cx, cy, cz, hand);
        // WristHud.cpp PanelPose(kRightHand) with the default AmmoHudOffsetX = +0.035.
        const Affine panel = Mul(controller, wristhud::MirrorX(wristhud::PanelFromController(
            -0.035f, -0.010f, 0.130f, 0, 0, 0)));
        const float eye[3] = { 0, 1.60f, 0 };
        const float cosine = wristhud::FacingCosine(panel, eye);
        CHECK(cosine > std::cos(50.0f * 3.14159265f / 180.0f),
              "raised right hand panel not facing the eye (cos %.3f)", cosine);
        std::printf("  raised right hand faces the eye at %.1f degrees\n",
                    std::acos(cosine) * 180.0f / 3.14159265f);
        CHECK(panel.r[0][3] > hand[0], "ammo panel not on the elbow side (x %.3f)", panel.r[0][3]);
        const float target[3] = { panel.r[0][3], panel.r[1][3], panel.r[2][3] };
        CompareWithFlat("raised right hand", WristChain(LookAt(eye, target), panel, 0.025f));
    }

    if (g_failures) {
        std::printf("%d wrist HUD check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("wrist HUD: all checks passed\n");
    return 0;
}
