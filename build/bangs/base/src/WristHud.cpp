#include "WristHud.h"
#include "Config.h"
#include "GameDll.h"
#include "InlineHook.h"
#include "Log.h"
#include "StereoMath.h"
#include "VRSystem.h"
#include "WristHudMath.h"

#include <windows.h>
#include <algorithm>
#include <climits>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace tr {
namespace {

// Hooked functions, in the order of the generated table's columns.
enum Fn { kDrawHealthBar, kCmdBegin, kAddRect, kDrawThisText, kAddQuad, kFnCount };
enum Data { kHealthBarTimer, kAmmoText, kDataCount };
constexpr size_t kSig = 12;
struct WristHudDll {
    uint32_t timestamp;
    // S_DrawHealthBar(int percent), S_CmdBegin(int shader, const int32* matrix3x4),
    // S_AddRect(x0,y0,x1,y1,c0,c1), T_DrawThisText(TEXTSTRING*),
    // void* S_AddQuad(...) returning the quad's four 0x28-byte vertices.
    uint32_t fn[kFnCount];
    uint32_t data[kDataCount];   // int32 health_bar_timer, TEXTSTRING* ammotext
    uint8_t  stolen[kFnCount];   // whole RIP-free instructions, >= 5 bytes
    uint8_t  sig[kFnCount][kSig];
};
#include "WristHudAddresses.inl"
constexpr const char* kFnName[kFnCount] = {
    "S_DrawHealthBar", "S_CmdBegin", "S_AddRect", "T_DrawThisText", "S_AddQuad"};

// Identity in the engine's 1/16384 fixed point, with a z translation of a few
// units. Big enough to survive the float conversion unambiguously, far too small
// to move anything: a few 1/16384 of a pixel along an axis both 2D paths drop.
// One tag per hand, so the draw can tell which panel it belongs to.
enum Panel { kLeftWrist, kRightHand, kPanelCount };
constexpr int32_t kTagUnits[kPanelCount] = {3, 5};
constexpr int32_t kTagMatrix[kPanelCount][12] = {
    {16384, 0, 0, 0, 0, 16384, 0, 0, 0, 0, 16384, kTagUnits[kLeftWrist]},
    {16384, 0, 0, 0, 0, 16384, 0, 0, 0, 0, 16384, kTagUnits[kRightHand]},
};

using Fn_DrawHealthBar = void (*)(int);
using Fn_CmdBegin = void (*)(int, const int32_t*);
using Fn_AddRect = void (*)(int, int, int, int, uint32_t, uint32_t);
// Forward every integer register: only the first is known to be used.
using Fn_DrawThisText = void (*)(void*, void*, void*, void*);
using Fn_AddQuad = float* (*)(uint32_t, uint32_t, uint32_t);

hook::InlineHook g_hook[kFnCount];
const GameDllLayout* g_boundDll = nullptr;
uint64_t g_boundBase = 0, g_failedBase = 0;
const WristHudDll* g_row = nullptr;

// Which panel the 2D drawing in progress belongs to, or -1.
int g_capturing = -1;
// Each panel's most recent rectangle, in the 2D layer's own coordinates.
struct Rect {
    bool have = false;
    float r[4] = {};   // x0, y0, x1, y1 (exclusive)
};
Rect g_rect[kPanelCount];
float g_x0, g_y0, g_x1, g_y1;   // the bounds being gathered
bool g_logged[kPanelCount] = {};
bool g_drewTagged = false;       // the draw in flight was sent to a hand

// The ammo string's quads; S_AddQuad hands back vertices its caller fills in
// afterwards, so they are read once T_DrawThisText has returned.
constexpr int kMaxQuads = 64;
constexpr size_t kVertexStride = 0x28;
float* g_quads[kMaxQuads];
int g_quadCount = 0;

void ResetBounds() {
    g_x0 = g_y0 = FLT_MAX;
    g_x1 = g_y1 = -FLT_MAX;
}

void Grow(float x, float y) {
    g_x0 = std::min(g_x0, x);
    g_y0 = std::min(g_y0, y);
    g_x1 = std::max(g_x1, x);
    g_y1 = std::max(g_y1, y);
}

void StoreBounds(int panel) {
    if (g_x1 > g_x0 && g_y1 > g_y0) {
        g_rect[panel] = {true, {g_x0, g_y0, g_x1, g_y1}};
    }
}

void Detour_DrawHealthBar(int percent) {
    g_capturing = kLeftWrist;
    ResetBounds();
    g_hook[kDrawHealthBar].Original<Fn_DrawHealthBar>()(percent);
    g_capturing = -1;
    StoreBounds(kLeftWrist);
}

void Detour_DrawThisText(void* text, void* a2, void* a3, void* a4) {
    const auto ammo = *reinterpret_cast<void* const*>(g_boundBase + g_row->data[kAmmoText]);
    if (!text || text != ammo) {
        g_hook[kDrawThisText].Original<Fn_DrawThisText>()(text, a2, a3, a4);
        return;
    }
    g_capturing = kRightHand;
    g_quadCount = 0;
    g_hook[kDrawThisText].Original<Fn_DrawThisText>()(text, a2, a3, a4);
    g_capturing = -1;
    ResetBounds();
    for (int q = 0; q < g_quadCount; ++q) {
        for (int v = 0; v < 4; ++v) {
            const float* p = reinterpret_cast<const float*>(
                reinterpret_cast<const uint8_t*>(g_quads[q]) + v * kVertexStride);
            if (std::isfinite(p[0]) && std::isfinite(p[1])) Grow(p[0], p[1]);
        }
    }
    StoreBounds(kRightHand);
}

void Detour_CmdBegin(int shader, const int32_t* matrix) {
    if (g_capturing >= 0 && !matrix && Cfg().wristHud) matrix = kTagMatrix[g_capturing];
    g_hook[kCmdBegin].Original<Fn_CmdBegin>()(shader, matrix);
}

void Detour_AddRect(int x0, int y0, int x1, int y1, uint32_t c0, uint32_t c1) {
    if (g_capturing == kLeftWrist) {
        // S_AddRect fills min..max inclusive, so the far edge is max + 1.
        Grow(float(std::min(x0, x1)), float(std::min(y0, y1)));
        Grow(float(std::max(x0, x1) + 1), float(std::max(y0, y1) + 1));
    }
    g_hook[kAddRect].Original<Fn_AddRect>()(x0, y0, x1, y1, c0, c1);
}

float* Detour_AddQuad(uint32_t a, uint32_t b, uint32_t c) {
    float* quad = g_hook[kAddQuad].Original<Fn_AddQuad>()(a, b, c);
    if (g_capturing == kRightHand && quad && g_quadCount < kMaxQuads) g_quads[g_quadCount++] = quad;
    return quad;
}

void* const kDetour[kFnCount] = {
    reinterpret_cast<void*>(&Detour_DrawHealthBar), reinterpret_cast<void*>(&Detour_CmdBegin),
    reinterpret_cast<void*>(&Detour_AddRect), reinterpret_cast<void*>(&Detour_DrawThisText),
    reinterpret_cast<void*>(&Detour_AddQuad)};

void Remove(bool mapped) {
    for (auto& h : g_hook) {
        if (mapped) h.Remove(); else h.Abandon();
    }
    g_boundDll = nullptr;
    g_boundBase = 0;
    g_row = nullptr;
    g_capturing = -1;
    for (auto& r : g_rect) r.have = false;
}

bool Install(const GameDllLayout& d, uint64_t base) {
    g_row = nullptr;
    for (const auto& r : kWristHudDlls) {
        if (r.timestamp == d.timestamp) { g_row = &r; break; }
    }
    if (!g_row) return false;
    const auto at = [base](uint32_t rva) { return reinterpret_cast<void*>(base + rva); };
    // InlineHook only accepts an expected-byte window as long as the bytes it
    // steals, so each full signature is compared here first, before anything is
    // patched, and the installer re-checks the bytes it overwrites.
    for (int f = 0; f < kFnCount; ++f) {
        if (std::memcmp(at(g_row->fn[f]), g_row->sig[f], kSig) != 0) {
            LogF("wristhud: %s prologue does not match the expected %zu bytes", kFnName[f], kSig);
            return false;
        }
    }
    for (int f = 0; f < kFnCount; ++f) {
        if (!g_hook[f].Install(at(g_row->fn[f]), kDetour[f], g_row->stolen[f],
                               g_row->sig[f], g_row->stolen[f], kFnName[f])) return false;
    }
    return true;
}

// --- the panel -----------------------------------------------------------------

Affine FromHmd34(const vr::HmdMatrix34_t& m) {
    Affine a{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) a.r[r][c] = m.m[r][c];
    return a;
}

vr::HmdMatrix34_t ToHmd34(const Affine& a) {
    vr::HmdMatrix34_t m{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) m.m[r][c] = a.r[r][c];
    return m;
}

// A panel's pose in tracking space (OpenVR convention, metres). The right
// hand's is the left wrist's frame mirrored across the controller's x axis, so
// the same pitch/yaw/roll keys mean the same thing on both hands.
bool PanelPose(int panel, Affine& out) {
    vr::HmdMatrix34_t hand{};
    if (!VR().ControllerPose(panel == kLeftWrist ? 0 : 1, hand)) return false;
    const auto& c = Cfg();
    if (panel == kLeftWrist) {
        out = Mul(FromHmd34(hand), wristhud::PanelFromController(
            c.wristHudOffsetX, c.wristHudOffsetY, c.wristHudOffsetZ,
            c.wristHudPitch, c.wristHudYaw, c.wristHudRoll));
    } else {
        out = Mul(FromHmd34(hand), wristhud::MirrorX(wristhud::PanelFromController(
            -c.ammoHudOffsetX, c.ammoHudOffsetY, c.ammoHudOffsetZ,
            c.wristHudPitch, c.wristHudYaw, c.wristHudRoll)));
    }
    return true;
}

bool FacingCosine(float& cosine) {
    Affine panel;
    vr::HmdMatrix34_t head{};
    if (!PanelPose(kLeftWrist, panel) || !VR().HeadPose(head)) return false;
    const float eye[3] = { head.m[0][3], head.m[1][3], head.m[2][3] };
    cosine = wristhud::FacingCosine(panel, eye);
    return std::isfinite(cosine);
}

// The panel whose tag the draw in flight carries, or -1.
int TaggedPanel() {
    const mat4* model = VidState().model;
    if (!model) return -1;
    const float* m = model->m;
    if (!(std::fabs(m[0] - 1.0f) < 1e-4f && std::fabs(m[5] - 1.0f) < 1e-4f
          && std::fabs(m[10] - 1.0f) < 1e-4f
          && std::fabs(m[3]) < 1e-4f && std::fabs(m[7]) < 1e-4f)) return -1;
    for (int p = 0; p < kPanelCount; ++p) {
        const float z = kTagUnits[p] / 16384.0f;
        if (std::fabs(m[11] - z) < 0.5f / 16384.0f) return p;
    }
    return -1;
}

} // namespace

void WristHudUpdate() {
    const GameDllLayout* d = GameDllBound();
    const uint64_t base = GameDllBase();
    const bool want = Cfg().enabled && Cfg().wristHud && d && base;

    if (g_boundDll && (!want || d != g_boundDll || base != g_boundBase)) {
        const bool mapped = reinterpret_cast<uint64_t>(GetModuleHandleW(g_boundDll->module))
                            == g_boundBase;
        LogF("wristhud: unhooking %S", g_boundDll->module);
        Remove(mapped);
    }
    if (!want) return;

    if (!g_boundDll) {
        if (base == g_failedBase) return;
        g_boundDll = d;
        g_boundBase = base;
        if (!Install(*d, base)) {
            LogF("wristhud: %S (PE 0x%08X) could not be hooked -- health and ammo "
                 "stay on the flat HUD. Re-run tools\\gen_wrist_hud_addresses.py "
                 "after a game update.", d->module, d->timestamp);
            Remove(true);
            g_failedBase = base;
            return;
        }
        LogF("wristhud: hooked %S (%s) -- health bar goes to the left wrist, ammo to the "
             "right hand", d->module, d->name);
    }

    // Turning the watch toward the eyes shows the bar. DrawHealthBar draws while
    // health_bar_timer > 0 and counts it down itself, so topping it up each
    // frame keeps the bar up for exactly as long as the wrist is raised.
    const float show = Cfg().wristHudShowDegrees;
    float cosine = -1;
    if (show > 0 && g_row && VR().poseValid() && !InInventory() && !InTitle() &&
        !InCutscene() && FacingCosine(cosine) &&
        cosine >= std::cos(std::min(show, 89.0f) * 3.14159265358979f / 180.0f)) {
        auto* timer = reinterpret_cast<int32_t*>(g_boundBase + g_row->data[kHealthBarTimer]);
        if (*timer < 2) *timer = 2;
    }
}

bool WristHudProjection(int eye, const mat4& ortho, mat4& out) {
    if (!g_boundDll || !Cfg().wristHud) return false;
    const int p = TaggedPanel();
    if (p < 0 || !g_rect[p].have) return false;
    Affine panel;
    if (!PanelPose(p, panel)) return false;
    const float* rc = g_rect[p].r;

    // The rectangle in the 2D layer's NDC. Ortho output has w == 1.
    const auto ndc = [&](float x, float y, float& nx, float& ny) {
        nx = ortho.m[0] * x + ortho.m[4] * y + ortho.m[12];
        ny = ortho.m[1] * x + ortho.m[5] * y + ortho.m[13];
    };
    float ax, ay, bx, by;
    ndc(rc[0], rc[1], ax, ay);
    ndc(rc[2], rc[3], bx, by);
    const float cx = 0.5f * (ax + bx), cy = 0.5f * (ay + by);
    const float hx = 0.5f * std::fabs(bx - ax), hy = 0.5f * std::fabs(by - ay);
    const float pw = rc[2] - rc[0], ph = rc[3] - rc[1];
    if (!(hx > 1e-5f) || !(hy > 1e-5f) || !(pw > 0) || !(ph > 0)) return false;

    // NDC rectangle -> panel. HudFlipY/FlipViewY flip it for the same reason
    // they flip the flat HUD's panel; both default on, giving yUp = +1.
    const float scale = LiveWorldUnitsPerMetre();
    const float width = p == kLeftWrist ? Cfg().wristHudWidthMetres : Cfg().ammoHudWidthMetres;
    const float W = 0.5f * std::max(width, 0.005f) * scale;
    const float H = W * ph / pw;
    const float yUp = (Cfg().hudFlipY ? 1.0f : -1.0f) * (Cfg().flipViewY ? 1.0f : -1.0f);
    const mat4 L = wristhud::PanelFromNdc(cx, cy, hx, hy, W, H, yUp);

    const Eye e = eye == 0 ? Eye::Left : Eye::Right;
    const Affine eyeFromPanel = VR().AnchoredEyeView(e, ToHmd34(panel));
    mat4 P{};
    VR().EyeProjection(e, 0.01f * scale, 64.0f * scale, P);
    out = Mul4(P, Mul4(AffineToMat4(eyeFromPanel), Mul4(L, ortho)));
    g_drewTagged = true;

    if (!g_logged[p]) {
        g_logged[p] = true;
        LogF("wristhud: first %s draw -- rect (%.0f,%.0f)-(%.0f,%.0f) px, "
             "NDC (%.3f,%.3f)-(%.3f,%.3f), panel %.0f x %.1f mm",
             p == kLeftWrist ? "health bar" : "ammo counter",
             rc[0], rc[1], rc[2], rc[3], ax, ay, bx, by,
             2.0f * W / scale * 1000.0f, 2.0f * H / scale * 1000.0f);
    }
    return true;
}

void WristHudEndDraw() {
    if (!g_drewTagged) return;
    g_drewTagged = false;
    if (mat4* model = VidState().model; model && TaggedPanel() >= 0) model->m[11] = 0.0f;
}

void WristHudShutdown() {
    if (g_boundDll) {
        const bool mapped = reinterpret_cast<uint64_t>(GetModuleHandleW(g_boundDll->module))
                            == g_boundBase;
        Remove(mapped);
    }
    g_failedBase = 0;
    for (auto& l : g_logged) l = false;
}

} // namespace tr
