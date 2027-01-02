#include "WaterEffects.h"
#include "WaterShader.h"
#include "Config.h"
#include "Engine.h"
#include "FirstPerson.h"
#include "GameDll.h"
#include "GL.h"
#include "Log.h"
#include "SceneCamera.h"
#include "StereoRenderer.h"
#include "VRSystem.h"
#include "WaterSplash.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tr {
namespace {
using namespace water;

bool Wanted() { const Config& c = Cfg(); return c.enabled && c.waterEffects; }

uint64_t g_frame = 1;
double g_seconds = 0.0;
uint64_t g_lastCounter = 0;

// --- the plane: the water level nearest the camera among last frame's surfaces
float g_levels[8]{};
int g_levelCount = 0;
float g_planeY = 0.0f;
uint64_t g_planeFrame = 0;
float g_loggedPlane = 1e30f;

void (APIENTRY* BindSampler)(GLuint, GLuint) = nullptr;

struct TargetState {
    GLint read = 0, draw = 0, viewport[4]{}, scissor[4]{};
    GLboolean scissorOn = false;
    void Save() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_VIEWPORT, viewport); glGetIntegerv(GL_SCISSOR_BOX, scissor);
        scissorOn = glIsEnabled(GL_SCISSOR_TEST);
    }
    void Restore() const {
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER, read); gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        if (scissorOn) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    }
};

GLint ColorFormat() { return Cfg().vrBrighterColors ? GL_SRGB8_ALPHA8 : GL_RGBA8; }
void Texture(GLuint& name, int w, int h, GLint format, GLenum external, GLenum type, GLint filter) {
    glGenTextures(1, &name); glBindTexture(GL_TEXTURE_2D, name);
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, external, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
bool DrawingToStereo() {
    if (!Stereo().valid()) return false;
    GLint fbo = 0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    return GLuint(fbo) == Stereo().fbo();
}

// --- the copy of the eye image the surface refracts ----------------------------
GLuint copyFbo = 0, copyColor = 0, copyDepth = 0;
int copyW = 0, copyH = 0;
GLint copyFormat = 0;
bool copyFailed = false;
uint64_t copiedFrame = 0;
unsigned g_copies = 0;

void DeleteCopy() {
    if (copyFbo) gl::DeleteFramebuffers(1, &copyFbo);
    if (copyColor) glDeleteTextures(1, &copyColor);
    if (copyDepth) glDeleteTextures(1, &copyDepth);
    copyFbo = copyColor = copyDepth = 0; copyW = copyH = 0;
}
bool EnsureCopy() {
    const int w = int(Stereo().eyeWidth()) * 2, h = int(Stereo().eyeHeight());
    if (copyFbo && copyW == w && copyH == h && copyFormat == ColorFormat()) return true;
    if (copyFailed || w <= 0 || h <= 0 || !gl::BlitFramebuffer) return false;
    DeleteCopy();
    GLint oldTexture = 0, oldDraw = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
    copyW = w; copyH = h; copyFormat = ColorFormat();
    Texture(copyColor, w, h, copyFormat, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    // Matches the stereo target's depth renderbuffer, as a depth blit requires.
    Texture(copyDepth, w, h, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_NEAREST);
    gl::GenFramebuffers(1, &copyFbo); gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, copyFbo);
    gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copyColor, 0);
    gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, copyDepth, 0);
    const bool ok = gl::CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(oldDraw)); glBindTexture(GL_TEXTURE_2D, GLuint(oldTexture));
    if (!ok) { DeleteCopy(); copyFailed = true; Log("water: scene copy target incomplete; refraction off"); return false; }
    LogF("water: %dx%d scene copy ready for refraction", w, h);
    return true;
}

// --- the mirrored view ------------------------------------------------------------
GLuint reflFbo = 0, reflColor = 0, reflDepth = 0;
int reflW = 0, reflH = 0;
GLint reflFormat = 0;
bool reflFailed = false;
bool checked = false, enabled = false, capturing = false, cleared = false;
unsigned captured = 0, g_capturedTotal = 0;
float g_activePlane = 0.0f;
// One mirrored view per eye, side by side in a double-wide target.
Affine g_delta[2]{}, g_skyDelta[2]{};
mat4 g_proj[2]{}, g_reflClip[2]{};
int g_capEye = 0, g_reflEyeW = 0;
float g_clip[4]{};
GLint g_savedFront = GL_CCW;
TargetState g_target;

void DeleteReflection() {
    if (reflFbo) gl::DeleteFramebuffers(1, &reflFbo);
    if (reflDepth) gl::DeleteRenderbuffers(1, &reflDepth);
    if (reflColor) glDeleteTextures(1, &reflColor);
    reflFbo = reflDepth = reflColor = 0; reflW = reflH = 0;
}
bool EnsureReflection(int w, int h) {
    if (reflFbo && reflW == w && reflH == h && reflFormat == ColorFormat()) return true;
    if (reflFailed || w <= 0 || h <= 0) return false;
    DeleteReflection();
    GLint oldTexture = 0, oldRenderbuffer = 0, oldDraw = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
    glGetIntegerv(0x8CA7, &oldRenderbuffer); // GL_RENDERBUFFER_BINDING
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
    reflW = w; reflH = h; reflFormat = ColorFormat();
    Texture(reflColor, w, h, reflFormat, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    gl::GenRenderbuffers(1, &reflDepth); gl::BindRenderbuffer(GL_RENDERBUFFER, reflDepth);
    gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    gl::GenFramebuffers(1, &reflFbo); gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, reflFbo);
    gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, reflColor, 0);
    gl::FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, reflDepth);
    const bool ok = gl::CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(oldDraw));
    gl::BindRenderbuffer(GL_RENDERBUFFER, GLuint(oldRenderbuffer)); glBindTexture(GL_TEXTURE_2D, GLuint(oldTexture));
    if (!ok) { DeleteReflection(); reflFailed = true; Log("water: reflection target incomplete; reflections off"); return false; }
    LogF("water: %dx%d reflection target ready", w, h);
    return true;
}

void NearFar(const mat4& projection, float& zn, float& zf) {
    zn = 16.0f; zf = 32768.0f; ExtractNearFar(projection, zn, zf);
    if (Cfg().nearClip > 0.0f) zn = Cfg().nearClip;
    if (Cfg().farClip > 0.0f) zf = Cfg().farClip;
}

bool Prepare() {
    if (checked) return enabled;
    checked = true;
    if (!Wanted() || !Cfg().waterReflections || reflFailed) return false;
    if (!g_planeFrame || g_frame - g_planeFrame > 2) return false;
    if (!VR().active() || !VR().poseValid() || !Stereo().valid()) return false;
    Affine world{};
    if (!SceneCameraView(world)) return false;
    const float h = g_planeY;
    const float cameraY = InvertRigid(world).r[1][3];
    const bool above = cameraY < h;   // TR is Y-down

    // Each eye reflected in the plane y = h: the same chain the eye passes use
    // (eye projection * eye view * game view), with the game view mirrored.
    // Per eye, so the reflection has real stereo depth and stays put in the
    // world as the head moves.
    Affine mirror = Affine::Identity();
    mirror.r[1][1] = -1.0f; mirror.r[1][3] = 2.0f * h;
    const Affine mirrored = Mul(world, mirror);
    const Affine invWorld = InvertRigid(world);
    const bool headTranslation = !FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    float zn = 16.0f, zf = 32768.0f; NearFar(Proj()[1], zn, zf);
    float aspect = 1.0f;
    for (int eye = 0; eye < 2; ++eye) {
        const Eye e = eye ? Eye::Right : Eye::Left;
        const Affine reflView = Mul(VR().EyeView(e, headTranslation), mirrored);
        g_delta[eye] = Mul(reflView, invWorld);
        g_skyDelta[eye] = g_delta[eye];
        g_skyDelta[eye].r[0][3] = g_skyDelta[eye].r[1][3] = g_skyDelta[eye].r[2][3] = 0.0f;
        // The eye's own frustum, a little wider for the ripple distortion.
        mat4 p{}; VR().EyeProjection(e, zn, zf, p);
        const float ys = std::fabs(p.m[5]);
        if (std::fabs(p.m[0]) < 1e-6f || ys < 1e-6f) return false;
        float l = (p.m[8] - 1.0f) / p.m[0], r = (p.m[8] + 1.0f) / p.m[0];
        float t = (p.m[9] - 1.0f) / ys,     b = (p.m[9] + 1.0f) / ys;
        const float mx = (r - l) * 0.04f, my = (b - t) * 0.04f;
        l -= mx; r += mx; t -= my; b += my;
        BuildEyeProjection(g_proj[eye], l, r, t, b, zn, zf, Cfg().flipProjectionY);
        g_reflClip[eye] = Mul4(g_proj[eye], AffineToMat4(reflView));
        if (eye == 0) aspect = (r - l) / (b - t);
    }

    // Keep only what is on the camera's side of the water (a little below the
    // line too, so shorelines meet their reflections): a per-vertex clip
    // distance, sign * worldY + offset, set on every patched program.
    constexpr float kBias = 8.0f;
    g_clip[0] = above ? -1.0f : 1.0f;
    g_clip[1] = above ? h + kBias : -(h - kBias);
    g_activePlane = h;

    const float scale = std::clamp(Cfg().waterReflectionScale, 0.2f, 1.0f);
    const int rh = std::clamp(int(float(Stereo().eyeHeight()) * scale), 128, 4096);
    const int rw = std::clamp(int(float(rh) * aspect), 128, 4096);
    g_reflEyeW = rw;
    enabled = EnsureReflection(rw * 2, rh);
    return enabled;
}

// --- rings around Lara --------------------------------------------------------------
struct Ring { float x = 0, z = 0, age = 0, amp = 0; };
Ring g_rings[kRipples];
int g_nextRing = 0;
int g_prevStatus = -1;
float g_prevPos[3]{}, g_speed = 0.0f, g_ringTimer = 0.0f;
bool g_havePos = false;
float g_prevHand[2][3]{}, g_handCooldown[2]{};
bool g_haveHand[2]{};

void Spawn(float x, float z, float amp) {
    g_rings[g_nextRing] = { x, z, 0.0f, amp };
    g_nextRing = (g_nextRing + 1) % kRipples;
}

void UpdateRings(float dt, bool paused) {
    if (paused) return;
    for (auto& ring : g_rings) {
        ring.age += dt;
        if (ring.age > 3.2f) ring.amp = 0.0f;
    }
    const GameDllLayout* dll = GameDllBound();
    const uint64_t base = GameDllBase();
    if (!Wanted() || !Cfg().waterRipples || !dll || !base || !dll->laraItem || dt <= 0.0f || InTitle()) {
        g_havePos = false; g_prevStatus = -1; return;
    }
    auto* item = *reinterpret_cast<uint8_t**>(base + dll->laraItem);
    if (!item) { g_havePos = false; g_prevStatus = -1; return; }
    const int32_t* p = reinterpret_cast<const int32_t*>(item + 88);   // ITEM_INFO::pos
    const float pos[3] = { float(p[0]), float(p[1]), float(p[2]) };
    // The simulation moves her at its own tick rate: smooth the speed.
    if (g_havePos) {
        const float dx = pos[0] - g_prevPos[0], dz = pos[2] - g_prevPos[2];
        const float moved = std::sqrt(dx * dx + dz * dz);
        if (moved < 1500.0f) g_speed = g_speed * 0.85f + (moved / dt) * 0.15f;
    }
    std::memcpy(g_prevPos, pos, sizeof(pos)); g_havePos = true;

    const int status = LaraWaterStatus();   // 0 above, 1 under, 2 surface, 4 wade
    const bool wet = status == 1 || status == 2 || status == 4;
    const bool surface = status == 2 || status == 4;
    if (g_prevStatus == 0 && wet) { Spawn(pos[0], pos[2], 16.0f * WaterSplashTakeSpread()); g_ringTimer = 0.25f; }
    if ((g_prevStatus == 2 || g_prevStatus == 4) && status == 0) Spawn(pos[0], pos[2], 6.0f);
    if (surface) {
        g_ringTimer -= dt;
        if (g_ringTimer <= 0.0f) {
            const bool moving = g_speed > 60.0f;
            Spawn(pos[0], pos[2], moving ? 3.0f + 6.0f * std::min(g_speed / 800.0f, 1.0f) : 2.0f);
            g_ringTimer = moving ? 0.16f : 0.85f;
        }
    }
    g_prevStatus = status;

    // Tracked hands breaking the surface.
    const bool planeLive = g_planeFrame && g_frame - g_planeFrame <= 2;
    for (int hand = 0; hand < 2; ++hand) {
        g_handCooldown[hand] = std::max(0.0f, g_handCooldown[hand] - dt);
        float at[3]{};
        if (!FirstPersonActive() || !FirstPersonTrackedHandWorld(hand, at)) { g_haveHand[hand] = false; continue; }
        if (g_haveHand[hand] && planeLive && std::fabs(at[1] - g_planeY) < 45.0f && g_handCooldown[hand] <= 0.0f) {
            const float dx = at[0] - g_prevHand[hand][0], dy = at[1] - g_prevHand[hand][1], dz = at[2] - g_prevHand[hand][2];
            const float speed = std::sqrt(dx * dx + dy * dy + dz * dz) / dt;
            if (speed > 350.0f) {
                Spawn(at[0], at[2], 2.0f + 4.0f * std::min(speed / 1500.0f, 1.0f));
                g_handCooldown[hand] = 0.09f;
            }
        }
        std::memcpy(g_prevHand[hand], at, sizeof(at)); g_haveHand[hand] = true;
    }
}

// --- per-program uniforms -----------------------------------------------------------
enum Kind { kUnknown = -1, kNone = 0, kSurface = 1, kCaustic = 2 };
struct Program {
    int kind = kUnknown;
    GLint params = -1, info = -1, view = -1, refl = -1, rings = -1, scene = -1, depth = -1, reflect = -1;
    GLint caustics = -1, clip = -1;
    bool lara = false;
    uint64_t frame = 0;
};
constexpr uint32_t kMaxProgram = 4096;
Program g_programs[kMaxProgram];
bool g_loggedSurface = false, g_loggedCaustics = false;

void Lookup(Program& p, GLuint id) {
    p.params = gl::GetUniformLocation(id, "uWaterParams");
    p.caustics = gl::GetUniformLocation(id, "uWaterCaustics");
    p.clip = gl::GetUniformLocation(id, "uWaterClip");
    if (p.params >= 0) {
        p.kind = kSurface;
        p.info = gl::GetUniformLocation(id, "uWaterInfo");
        p.view = gl::GetUniformLocation(id, "uWaterView");
        p.refl = gl::GetUniformLocation(id, "uWaterReflMatrix");
        p.rings = gl::GetUniformLocation(id, "uWaterRipples");
        p.scene = gl::GetUniformLocation(id, "uWaterScene");
        p.depth = gl::GetUniformLocation(id, "uWaterDepth");
        p.reflect = gl::GetUniformLocation(id, "uWaterReflect");
    } else {
        p.kind = p.caustics >= 0 ? kCaustic : kNone;
    }
}

void BindUnit(int unit, GLuint texture) {
    gl::ActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
    if (BindSampler) BindSampler(GLuint(unit), 0);
}

void NoteLevel(const RenderState& state) {
    if (!state.model) return;
    const float level = state.model->m[13];   // vid_setWaterLevel's slot
    if (level == 0.0f) return;
    for (int i = 0; i < g_levelCount; ++i) if (g_levels[i] == level) return;
    if (g_levelCount < 8) g_levels[g_levelCount++] = level;
}

void UploadSurface(const Program& p, const RenderState& state) {
    const bool live = Wanted() && copiedFrame == g_frame && copyFbo && !capturing && state.proj && DrawingToStereo();
    const float off[4] = { 0, 0, 0, 0 };
    if (!live) { gl::Uniform4fv(p.params, 1, off); return; }
    const Config& c = Cfg();
    const float params[4] = { std::clamp(c.waterRefraction, 0.0f, 3.0f), std::clamp(c.waterWaves, 0.0f, 3.0f),
                              std::clamp(c.waterReflectionStrength, 0.0f, 3.0f), 1.0f };
    const bool reflLive = enabled && captured > 0 && reflColor;
    const float info[4] = { g_activePlane, reflLive ? 1.0f : 0.0f, float(std::fmod(g_seconds, 2048.0)),
                            float(Stereo().eyeWidth()) };
    float zn = 16.0f, zf = 32768.0f; NearFar(*state.proj, zn, zf);
    const float view[4] = { 1.0f / float(copyW), 1.0f / float(copyH), zn, zf };
    float rings[kRipples * 4]{};
    for (int i = 0; i < kRipples; ++i) {
        const Ring& ring = g_rings[i];
        rings[i * 4 + 0] = ring.x; rings[i * 4 + 1] = ring.z; rings[i * 4 + 2] = ring.age;
        rings[i * 4 + 3] = c.waterRipples ? ring.amp : 0.0f;
    }
    gl::Uniform4fv(p.params, 1, params);
    if (p.info >= 0) gl::Uniform4fv(p.info, 1, info);
    if (p.view >= 0) gl::Uniform4fv(p.view, 1, view);
    if (p.refl >= 0) {
        float both[32];
        std::memcpy(both, g_reflClip[0].m, sizeof(float) * 16);
        std::memcpy(both + 16, g_reflClip[1].m, sizeof(float) * 16);
        gl::UniformMatrix4fv(p.refl, 2, GL_FALSE, both);
    }
    if (p.rings >= 0) gl::Uniform4fv(p.rings, kRipples, rings);
    if (p.scene >= 0) gl::Uniform1i(p.scene, kSceneUnit);
    if (p.depth >= 0) gl::Uniform1i(p.depth, kDepthUnit);
    if (p.reflect >= 0) gl::Uniform1i(p.reflect, kReflectUnit);
    GLint active = 0; glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    BindUnit(kSceneUnit, copyColor);
    BindUnit(kDepthUnit, copyDepth);
    BindUnit(kReflectUnit, reflLive ? reflColor : copyColor);
    gl::ActiveTexture(GLenum(active));
    if (!g_loggedSurface) {
        g_loggedSurface = true;
        LogF("water: first live surface draw (plane %.0f, reflection %s)", g_activePlane, reflLive ? "live" : "not yet");
    }
}
} // namespace

bool WaterPatchShaders(const char* vertex, std::string& fragment) {
    if (!Wanted() || !vertex) return false;
    return water::Patch(vertex, fragment);
}

bool WaterPatchVertex(std::string& vertex) {
    if (!Wanted() || !Cfg().waterReflections) return false;
    return water::PatchClip(vertex);
}

void WaterInvalidateProgram(uint32_t program) {
    if (program < kMaxProgram) g_programs[program] = Program{};
}

void WaterBeforeDraw() {
    if (!Wanted() || VidState().shader != kSurfaceShader || copiedFrame == g_frame) return;
    if (!DrawingToStereo() || !EnsureCopy()) return;
    TargetState saved; saved.Save();
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(saved.draw));
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, copyFbo);
    glDisable(GL_SCISSOR_TEST);   // the scissor test clips blits too
    gl::BlitFramebuffer(0, 0, copyW, copyH, 0, 0, copyW, copyH, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    saved.Restore();
    copiedFrame = g_frame;
    if (++g_copies == 1) Log("water: first scene copy for refraction");
}

void WaterAfterValidate() {
    if (!gl::GetUniformLocation || !gl::Uniform4fv) return;
    const RenderState& state = VidState();
    if (state.shader < 0 || state.shader >= kShaderCount) return;
    const uint32_t id = Shaders()[state.shader].id;
    if (!id || id >= kMaxProgram) return;
    Program& p = g_programs[id];
    if (p.kind == kUnknown) Lookup(p, id);
    if (capturing) {
        // The mirror's water-plane clip, only where the shader writes it.
        if (p.clip >= 0) {
            gl::Uniform4fv(p.clip, 1, g_clip);
            glEnable(0x3000);
        } else {
            glDisable(0x3000);
        }
    }
    if (p.kind == kCaustic) {
        // Lara's curved body catches the full net as hot white bands; give her
        // a gentle shimmer instead (the program is shared, so set it per draw).
        const bool lara = FirstPersonDrawingLara();
        if (p.frame == g_frame && p.lara == lara) return;
        p.frame = g_frame;
        p.lara = lara;
        const float v[4] = { Wanted() ? std::clamp(Cfg().waterCaustics, 0.0f, 3.0f) * (lara ? 0.25f : 1.0f) : 0.0f,
                             float(std::fmod(g_seconds, 2048.0)), 0.0f, 0.0f };
        gl::Uniform4fv(p.caustics, 1, v);
        if (!g_loggedCaustics && v[0] > 0.0f) { g_loggedCaustics = true; Log("water: caustics live"); }
        return;
    }
    if (p.kind != kSurface) return;
    if (state.shader == kSurfaceShader && !capturing) NoteLevel(state);
    UploadSurface(p, state);
}

bool WaterReflectionCapturing() { return capturing; }
void WaterReflectionCaptureViewport() {
    const int x = g_capEye * g_reflEyeW;
    glViewport(x, 0, g_reflEyeW, reflH); glScissor(x, 0, g_reflEyeW, reflH); glEnable(GL_SCISSOR_TEST);
}
bool WaterReflectionBeginCapture(int eye) {
    // Lara herself is left out of the mirror.
    if (capturing || FirstPersonDrawingTrackedArms() || FirstPersonDrawingLara() || FirstPersonShadowPass()) return false;
    const int shader = VidState().shader;
    if (shader == kSurfaceShader || shader == kTintShader || shader == kFogShader) return false;
    if (!Prepare()) return false;
    g_target.Save();
    glGetIntegerv(GL_FRONT_FACE, &g_savedFront);
    gl::BindFramebuffer(GL_FRAMEBUFFER, reflFbo);
    g_capEye = eye ? 1 : 0;
    WaterReflectionCaptureViewport();
    if (!cleared) {
        // Both halves at once: the scissor would limit the clear to one eye.
        glDisable(GL_SCISSOR_TEST);
        GLfloat color[4]{}; GLdouble clearDepth = 1; GLboolean mask[4]{}, write = false;
        glGetFloatv(GL_COLOR_CLEAR_VALUE, color); glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
        glGetBooleanv(GL_COLOR_WRITEMASK, mask); glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthMask(GL_TRUE);
        glClearColor(0, 0, 0, 0); glClearDepth(1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glColorMask(mask[0], mask[1], mask[2], mask[3]); glDepthMask(write);
        glClearColor(color[0], color[1], color[2], color[3]); glClearDepth(clearDepth);
        glEnable(GL_SCISSOR_TEST);
        cleared = true;
    }
    // The mirror reverses every triangle's winding. The engine sets the front
    // face once, at startup, so flipping it here and back is invisible to it.
    glFrontFace(g_savedFront == GL_CCW ? GL_CW : GL_CCW);
    glDisable(0x3000);
    capturing = true; ++captured;
    if (++g_capturedTotal == 1) LogF("water: first reflection draw (plane %.0f)", g_activePlane);
    return true;
}
void WaterReflectionEndCapture() {
    capturing = false;
    glDisable(0x3000);
    glFrontFace(GLenum(g_savedFront));
    g_target.Restore();
    VidState().consts |= kProj | kView;   // the next eye must not inherit mirror uniforms
}
bool WaterReflectionCullPlane(float& planeY) {
    if (!Wanted() || !Cfg().waterReflections || reflFailed) return false;
    if (!g_planeFrame || g_frame - g_planeFrame > 2) return false;
    planeY = g_planeY;
    return true;
}
void WaterReflectionProjection(mat4& projection, bool sky) {
    projection = Mul4(g_proj[g_capEye], AffineToMat4(sky ? g_skyDelta[g_capEye] : g_delta[g_capEye]));
}

void WaterPresent(bool paused) {
    LARGE_INTEGER counter{}, frequency{};
    QueryPerformanceCounter(&counter); QueryPerformanceFrequency(&frequency);
    const float dt = g_lastCounter
        ? std::clamp(float(double(counter.QuadPart - g_lastCounter) / double(frequency.QuadPart)), 0.0f, 0.1f) : 0.0f;
    g_lastCounter = counter.QuadPart;
    if (!paused) g_seconds += dt;
    if (!BindSampler) BindSampler = reinterpret_cast<void (APIENTRY*)(GLuint, GLuint)>(wglGetProcAddress("glBindSampler"));

    // Next frame's plane: the level nearest the camera, above or below it.
    if (g_levelCount) {
        Affine world{};
        if (SceneCameraView(world)) {
            const float cameraY = InvertRigid(world).r[1][3];
            float best = g_levels[0];
            for (int i = 1; i < g_levelCount; ++i)
                if (std::fabs(g_levels[i] - cameraY) < std::fabs(best - cameraY)) best = g_levels[i];
            g_planeY = best; g_planeFrame = g_frame;
            if (best != g_loggedPlane) {
                g_loggedPlane = best;
                LogF("water: reflecting in plane y=%.0f (camera y=%.0f, %d level%s in view)",
                     best, cameraY, g_levelCount, g_levelCount == 1 ? "" : "s");
            }
        }
    }
    g_levelCount = 0;

    // Once, a few seconds into the first reflection: what the mirror held.
    UpdateRings(dt, paused);
    checked = enabled = cleared = capturing = false;
    captured = 0;
    ++g_frame;
}

bool WaterNearestLevel(float& levelY) {
    if (!g_planeFrame || g_frame - g_planeFrame > 30) return false;
    levelY = g_planeY;
    return true;
}

void WaterShutdown() {
    if (wglGetCurrentContext() && gl::Loaded()) { DeleteCopy(); DeleteReflection(); }
    copyFailed = reflFailed = false;
    checked = enabled = cleared = capturing = false;
    captured = 0; copiedFrame = 0; g_planeFrame = 0; g_levelCount = 0;
    for (auto& p : g_programs) p = Program{};
    for (auto& ring : g_rings) ring = Ring{};
    g_prevStatus = -1; g_havePos = false;
}
} // namespace tr
