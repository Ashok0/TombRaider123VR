#include "Parallax.h"
#include "ParallaxShader.h"
#include "Config.h"
#include "Engine.h"
#include "FirstPerson.h"
#include "GL.h"
#include "Log.h"
#include "SceneCamera.h"
#include "StereoRenderer.h"
#include "VRSystem.h"
#include "WaterEffects.h"
#include <windows.h>
#include <algorithm>
#include <bitset>
#include <cstring>

namespace tr {
namespace {

bool Wanted() { const Config& c = Cfg(); return c.enabled && c.parallax; }

struct Program {
    bool looked = false;
    GLint params = -1, eyes = -1, map = -1, heightSampler = -1, materialSampler = -1, mat = -1, item = -1, wet = -1, debug = -1;
    GLint sourceUnit = -2;   // the unit sTex0 samples, read once
};
constexpr uint32_t kMaxProgram = 4096;
Program g_programs[kMaxProgram];

// This frame's eyes, relative to the game camera; recomputed lazily.
bool g_eyesReady = false, g_eyesValid = false;
float g_eyes[8]{};
bool g_loggedLive = false;

void ComputeEyes() {
    g_eyesReady = true;
    g_eyesValid = false;
    if (!VR().active() || !VR().poseValid() || !Stereo().valid()) return;
    Affine world{};
    if (!SceneCameraView(world)) return;
    const Affine camera = InvertRigid(world);
    const bool headTranslation = !FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    for (int eye = 0; eye < 2; ++eye) {
        const Affine eyeWorld = InvertRigid(Mul(VR().EyeView(eye ? Eye::Right : Eye::Left, headTranslation), world));
        for (int i = 0; i < 3; ++i) g_eyes[eye * 4 + i] = eyeWorld.r[i][3] - camera.r[i][3];
        g_eyes[eye * 4 + 3] = 1.5f * LiveWorldUnitsPerMetre();   // full ray depth from here out
    }
    g_eyesValid = true;
}

bool DrawingToStereo() {
    if (!Stereo().valid()) return false;
    GLint fbo = 0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    return GLuint(fbo) == Stereo().fbo();
}

// --- depth maps built once per texture page (ParallaxShader.h generator) -----------
//
// ogl_texUpdate (hooked by EnhancedEffects) marks a page layer dirty when the
// game uploads it. The first draw that samples the page tells us its GL name.
// At the end of the frame each dirty layer is rendered into a quarter-size
// R8 array; once a page has no dirty layers left its shaders read the map.
namespace maps {
constexpr int kSlots = 19, kMaxLayers = 512, kUnit = 12, kMaterialUnit = 11;
constexpr GLenum kArray = 0x8C1A;          // GL_TEXTURE_2D_ARRAY
constexpr GLenum kArrayBinding = 0x8C1D;   // GL_TEXTURE_BINDING_2D_ARRAY
struct Page {
    GLuint source = 0, height = 0, material = 0;
    int w = 0, h = 0, layers = 0;
    std::bitset<kMaxLayers> dirty;
    bool anyDirty = false, ready = false, recreate = false, logged = false;
};
Page g_pages[kSlots];
// Hand-picked class per layer (Tr1TextureClass.h), as an index into kClasses:
// 0 = not known (the generator keeps its own guess).
constexpr const char* kClasses = "-NRGSMOPF";
uint8_t g_class[kSlots][kMaxLayers]{};
GLint g_locClass = -1;
int g_classLogs = 0;
GLuint g_program = 0, g_fbo = 0, g_vao = 0, g_sampler = 0, g_samplerFlat = 0;
// The outline refinement (ParallaxShader.h KeepFragment / BevelFragment): two
// programs and two plain textures of one layer's size.
GLuint g_keepProgram = 0, g_bevelProgram = 0, g_first = 0, g_kept = 0;
// The sign passes (SignSupportFragment / SignFillFragment): the first
// material map and the decal texels that have support.
GLuint g_supportProgram = 0, g_fillProgram = 0, g_mat1 = 0, g_support = 0;
GLint g_locSupMat = -1, g_locSupRef = -1, g_locFillMat = -1, g_locFillSup = -1, g_locFillRef = -1;
GLint g_locKeepFirst = -1, g_locKeepRef = -1, g_locBevelFirst = -1, g_locBevelKept = -1, g_locBevelRef = -1;
int g_tempW = 0, g_tempH = 0;
GLint g_locGen = -1, g_locSource = -1;
bool g_tried = false, g_failed = false;
uint64_t g_built = 0;

void (APIENTRY* TexImage3D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
void (APIENTRY* FramebufferTextureLayer)(GLenum, GLenum, GLuint, GLint, GLint) = nullptr;
void (APIENTRY* GenerateMipmap)(GLenum) = nullptr;
void (APIENTRY* GenSamplers)(GLsizei, GLuint*) = nullptr;
void (APIENTRY* SamplerParameteri)(GLuint, GLenum, GLint) = nullptr;
void (APIENTRY* BindSampler)(GLuint, GLuint) = nullptr;
void (APIENTRY* GetUniformiv)(GLuint, GLint, GLint*) = nullptr;
void (APIENTRY* BindFragDataLocation)(GLuint, GLuint, const char*) = nullptr;
void (APIENTRY* DrawBuffers)(GLsizei, const GLenum*) = nullptr;
template<class T> bool Proc(T& fn, const char* name) {
    if (!fn) fn = reinterpret_cast<T>(wglGetProcAddress(name));
    return fn != nullptr;
}
bool Procs() {
    return Proc(TexImage3D, "glTexImage3D") && Proc(FramebufferTextureLayer, "glFramebufferTextureLayer") &&
           Proc(GenerateMipmap, "glGenerateMipmap") && Proc(GenSamplers, "glGenSamplers") &&
           Proc(SamplerParameteri, "glSamplerParameteri") && Proc(BindSampler, "glBindSampler") &&
           Proc(GetUniformiv, "glGetUniformiv") && Proc(BindFragDataLocation, "glBindFragDataLocation") &&
           Proc(DrawBuffers, "glDrawBuffers");
}

GLuint Compile(GLenum type, const char* source) {
    const GLuint shader = gl::CreateShader(type);
    gl::ShaderSource(shader, 1, &source, nullptr); gl::CompileShader(shader);
    GLint ok = 0; gl::GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char info[1024]{}; gl::GetShaderInfoLog(shader, sizeof(info) - 1, nullptr, info);
        LogF("parallax: depth map shader failed: %s", info);
        gl::DeleteShader(shader); return 0;
    }
    return shader;
}

bool EnsureGenerator() {
    if (g_program) return true;
    if (g_tried) return false;
    g_tried = true;
    gl::Load();
    if (!gl::LoadedShaderApi() || !gl::GenFramebuffers || !gl::GenVertexArrays || !Procs()) {
        g_failed = true; Log("parallax: depth maps unavailable (GL entry points); using the live estimate"); return false;
    }
    const GLuint vs = Compile(GL_VERTEX_SHADER, parallax::GeneratorVertex());
    const GLuint fs = Compile(GL_FRAGMENT_SHADER, parallax::GeneratorFragment());
    if (!vs || !fs) { g_failed = true; return false; }
    g_program = gl::CreateProgram();
    gl::AttachShader(g_program, vs); gl::AttachShader(g_program, fs);
    BindFragDataLocation(g_program, 0, "fragColor");
    BindFragDataLocation(g_program, 1, "fragMaterial");
    gl::LinkProgram(g_program);
    gl::DeleteShader(vs); gl::DeleteShader(fs);
    GLint linked = 0; gl::GetProgramiv(g_program, GL_LINK_STATUS, &linked);
    if (!linked) { gl::DeleteProgram(g_program); g_program = 0; g_failed = true; Log("parallax: depth map program failed to link"); return false; }
    g_locGen = gl::GetUniformLocation(g_program, "uGen");
    g_locSource = gl::GetUniformLocation(g_program, "sSource");
    g_locClass = gl::GetUniformLocation(g_program, "uClass");
    auto single = [&](const char* fragment, GLuint& program) {
        const GLuint v = Compile(GL_VERTEX_SHADER, parallax::GeneratorVertex());
        const GLuint f = Compile(GL_FRAGMENT_SHADER, fragment);
        if (!v || !f) { if (v) gl::DeleteShader(v); if (f) gl::DeleteShader(f); return false; }
        program = gl::CreateProgram();
        gl::AttachShader(program, v); gl::AttachShader(program, f);
        BindFragDataLocation(program, 0, "fragColor");
        gl::LinkProgram(program);
        gl::DeleteShader(v); gl::DeleteShader(f);
        GLint ok = 0; gl::GetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) { gl::DeleteProgram(program); program = 0; }
        return ok != 0;
    };
    if (!single(parallax::KeepFragment(), g_keepProgram) || !single(parallax::BevelFragment(), g_bevelProgram)) {
        g_failed = true; Log("parallax: depth map refinement failed to link; using the live estimate"); return false;
    }
    g_locKeepFirst = gl::GetUniformLocation(g_keepProgram, "sFirst");
    g_locKeepRef = gl::GetUniformLocation(g_keepProgram, "uRef");
    g_locBevelFirst = gl::GetUniformLocation(g_bevelProgram, "sFirst");
    g_locBevelKept = gl::GetUniformLocation(g_bevelProgram, "sKeep");
    g_locBevelRef = gl::GetUniformLocation(g_bevelProgram, "uRef");
    if (!single(parallax::SignSupportFragment(), g_supportProgram) || !single(parallax::SignFillFragment(), g_fillProgram)) {
        g_failed = true; Log("parallax: sign passes failed to link; using the live estimate"); return false;
    }
    g_locSupMat = gl::GetUniformLocation(g_supportProgram, "sMat");
    g_locSupRef = gl::GetUniformLocation(g_supportProgram, "uRef");
    g_locFillMat = gl::GetUniformLocation(g_fillProgram, "sMat");
    g_locFillSup = gl::GetUniformLocation(g_fillProgram, "sSupport");
    g_locFillRef = gl::GetUniformLocation(g_fillProgram, "uRef");
    gl::GenFramebuffers(1, &g_fbo);
    {
        GLint old = 0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &old);
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
        const GLenum both[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1 };
        DrawBuffers(2, both);
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(old));
    }
    gl::GenVertexArrays(1, &g_vao);
    GenSamplers(1, &g_sampler);
    SamplerParameteri(g_sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    SamplerParameteri(g_sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // Clamped: the generator wraps by hand, only along the axes a layer tiles.
    SamplerParameteri(g_sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    SamplerParameteri(g_sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // For pages uploaded without mips: a mip filter would make them incomplete.
    GenSamplers(1, &g_samplerFlat);
    SamplerParameteri(g_samplerFlat, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    SamplerParameteri(g_samplerFlat, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    SamplerParameteri(g_samplerFlat, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    SamplerParameteri(g_samplerFlat, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    Log("parallax: depth map generator ready");
    return true;
}

// Everything the build pass touches, restored afterwards.
struct SavedState {
    GLint program = 0, draw = 0, read = 0, viewport[4]{}, vao = 0, active = 0, unitArray = 0, unitSampler = 0;
    GLint unit2D = 0, material2D = 0;
    GLboolean depth = 0, blend = 0, cull = 0, scissor = 0, stencil = 0, srgb = 0, depthMask = 0, colorMask[4]{};
    void Save() {
        glGetIntegerv(0x8B8D, &program);                 // GL_CURRENT_PROGRAM
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(0x85B5, &vao);                     // GL_VERTEX_ARRAY_BINDING
        glGetIntegerv(0x84E0, &active);                  // GL_ACTIVE_TEXTURE
        gl::ActiveTexture(GL_TEXTURE0 + kUnit);
        glGetIntegerv(kArrayBinding, &unitArray);
        glGetIntegerv(0x8919, &unitSampler);             // GL_SAMPLER_BINDING
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &unit2D);
        gl::ActiveTexture(GL_TEXTURE0 + kMaterialUnit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &material2D);
        depth = glIsEnabled(GL_DEPTH_TEST); blend = glIsEnabled(GL_BLEND); cull = glIsEnabled(GL_CULL_FACE);
        scissor = glIsEnabled(GL_SCISSOR_TEST); stencil = glIsEnabled(GL_STENCIL_TEST);
        srgb = glIsEnabled(0x8DB9);                      // GL_FRAMEBUFFER_SRGB
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask); glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    }
    void Restore() const {
        auto set = [](GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); };
        set(GL_DEPTH_TEST, depth); set(GL_BLEND, blend); set(GL_CULL_FACE, cull);
        set(GL_SCISSOR_TEST, scissor); set(GL_STENCIL_TEST, stencil); set(0x8DB9, srgb);
        glDepthMask(depthMask); glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
        gl::ActiveTexture(GL_TEXTURE0 + kMaterialUnit);
        glBindTexture(GL_TEXTURE_2D, GLuint(material2D));
        gl::ActiveTexture(GL_TEXTURE0 + kUnit);
        glBindTexture(GL_TEXTURE_2D, GLuint(unit2D));
        glBindTexture(kArray, GLuint(unitArray)); BindSampler(kUnit, GLuint(unitSampler));
        gl::ActiveTexture(GLenum(active));
        gl::BindVertexArray(GLuint(vao));
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw)); gl::BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        gl::UseProgram(GLuint(program));
    }
};

void DropHeight(Page& p) {
    if (p.height) glDeleteTextures(1, &p.height);
    if (p.material) glDeleteTextures(1, &p.material);
    p.height = p.material = 0; p.w = p.h = p.layers = 0; p.ready = false;
}

// Renders up to `budget` dirty layers of one page; returns how many it did.
int BuildPage(int slot, Page& p, int budget) {
    gl::ActiveTexture(GL_TEXTURE0 + kUnit);
    glBindTexture(kArray, p.source);
    GLint sw = 0, sh = 0, sd = 0;
    glGetTexLevelParameteriv(kArray, 0, GL_TEXTURE_WIDTH, &sw);
    glGetTexLevelParameteriv(kArray, 0, GL_TEXTURE_HEIGHT, &sh);
    glGetTexLevelParameteriv(kArray, 0, 0x8071, &sd);   // GL_TEXTURE_DEPTH
    if (sw < 8 || sh < 8 || sd < 1) { p.anyDirty = false; p.dirty.reset(); return 0; }
    const int w = std::max(sw >> parallax::kGeneratorScaleLog2, 1), h = std::max(sh >> parallax::kGeneratorScaleLog2, 1);
    const int layers = std::min<int>(sd, kMaxLayers);
    if (!p.height || p.w != w || p.h != h || p.layers != layers) {
        DropHeight(p);
        for (GLuint* name : { &p.height, &p.material }) {
            glGenTextures(1, name);
            glBindTexture(kArray, *name);
            TexImage3D(kArray, 0, GL_RGBA8, w, h, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(kArray, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(kArray, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(kArray, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(kArray, GL_TEXTURE_WRAP_T, GL_REPEAT);
        }
        p.w = w; p.h = h; p.layers = layers;
        for (int i = 0; i < layers; ++i) p.dirty.set(i);   // a new map needs every layer
        p.anyDirty = true;
        glBindTexture(kArray, p.source);
    }
    GLint mipW = 0;
    glGetTexLevelParameteriv(kArray, 5, GL_TEXTURE_WIDTH, &mipW);
    const bool mips = mipW > 0;
    BindSampler(kUnit, mips ? g_sampler : g_samplerFlat);
    // The two layer-sized textures the refinement reads.
    if (g_tempW != w || g_tempH != h) {
        for (GLuint* t : { &g_first, &g_kept, &g_mat1, &g_support }) {
            if (!*t) glGenTextures(1, t);
            glBindTexture(GL_TEXTURE_2D, *t);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, 0x813D, 0);   // GL_TEXTURE_MAX_LEVEL
        }
        g_tempW = w; g_tempH = h;
    }
    const float scale = float(w) / 128.0f;
    const float keepRef[4] = { float(w), float(h), parallax::kKeepRun128 * scale, 0.0f };
    const float bevelRef[4] = { float(w), float(h), std::min(parallax::kBevelReach128 * scale, 16.0f), 0.0f };
    const float supportRef[4] = { float(w), float(h), std::max(float(w) / 64.0f, 1.0f), 0.0f };
    const float fillRef[4] = { float(w), float(h), std::min(parallax::kSignReach64 * float(w) / 64.0f, 64.0f), 0.0f };
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
    glViewport(0, 0, w, h);
    const float gen[4] = { 0.0f, mips ? float(parallax::kGeneratorScaleLog2) : 0.0f, 1.0f / float(w), 1.0f / float(h) };
    int done = 0;
    for (int layer = 0; layer < layers && done < budget; ++layer) {
        if (!p.dirty.test(layer)) continue;
        // 1: the generator -> the first depth and material maps (plain textures).
        gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_first, 0);
        gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, GL_TEXTURE_2D, g_mat1, 0);
        if (done == 0 && gl::CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            Log("parallax: depth map target incomplete; using the live estimate");
            g_failed = true; return 0;
        }
        gl::UseProgram(g_program);
        float g[4] = { float(layer), gen[1], gen[2], gen[3] };
        gl::Uniform4fv(g_locGen, 1, g);
        if (g_locClass >= 0) { const float cls[4] = { float(g_class[slot][layer]), 0.0f, 0.0f, 0.0f }; gl::Uniform4fv(g_locClass, 1, cls); }
        glDrawArrays(GL_TRIANGLES, 0, 3);
        // 2: the long lines of its outline.
        gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, GL_TEXTURE_2D, 0, 0);
        gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_kept, 0);
        gl::ActiveTexture(GL_TEXTURE0 + kMaterialUnit);
        glBindTexture(GL_TEXTURE_2D, g_kept);
        gl::ActiveTexture(GL_TEXTURE0 + kUnit);
        glBindTexture(GL_TEXTURE_2D, g_first);
        gl::UseProgram(g_keepProgram);
        gl::Uniform1i(g_locKeepFirst, kUnit);
        gl::Uniform4fv(g_locKeepRef, 1, keepRef);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        // 3: the bevelled depth map layer.
        FramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p.height, 0, layer);
        gl::UseProgram(g_bevelProgram);
        gl::Uniform1i(g_locBevelFirst, kUnit);
        gl::Uniform1i(g_locBevelKept, kMaterialUnit);
        gl::Uniform4fv(g_locBevelRef, 1, bevelRef);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        // 4: decal texels with support.
        gl::FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_support, 0);
        gl::ActiveTexture(GL_TEXTURE0 + kMaterialUnit);
        glBindTexture(GL_TEXTURE_2D, g_support);
        gl::ActiveTexture(GL_TEXTURE0 + kUnit);
        glBindTexture(GL_TEXTURE_2D, g_mat1);
        gl::UseProgram(g_supportProgram);
        gl::Uniform1i(g_locSupMat, kUnit);
        gl::Uniform4fv(g_locSupRef, 1, supportRef);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        // 5: the material layer, with whole signs.
        FramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p.material, 0, layer);
        gl::UseProgram(g_fillProgram);
        gl::Uniform1i(g_locFillMat, kUnit);
        gl::Uniform1i(g_locFillSup, kMaterialUnit);
        gl::Uniform4fv(g_locFillRef, 1, fillRef);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        p.dirty.reset(layer);
        ++done;
    }
    FramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0, 0, 0);
    FramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, 0, 0, 0);
    for (int layer = layers; layer < kMaxLayers; ++layer) p.dirty.reset(layer);
    if (p.dirty.none()) {
        glBindTexture(kArray, p.height);
        GenerateMipmap(kArray);
        glBindTexture(kArray, p.material);
        GenerateMipmap(kArray);
        p.anyDirty = false;
        p.ready = true;
        ++g_built;
        // Which layers the hand-picked TR1 classes covered.
        int counts[9]{};
        for (int i = 0; i < layers; ++i) ++counts[g_class[slot][i] < 9 ? g_class[slot][i] : 0];
        if (counts[0] < layers && g_classLogs < 12) {
            ++g_classLogs;
            LogF("parallax: slot %d hand-picked classes: none %d rock %d ground %d snow/sand %d masonry %d worked %d plants %d flesh %d (guessed %d)",
                 slot, counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7], counts[8], counts[0]);
        }
        if (!p.logged) {
            p.logged = true;
            LogF("parallax: depth map built for texture slot %d (%dx%d, %d layers%s)", slot, w, h, layers,
                 mips ? "" : ", source without mips");
        }
    }
    return done;
}

void Build() {
    if (g_failed || !Cfg().parallaxMaps || !wglGetCurrentContext()) return;
    bool any = false;
    for (auto& p : g_pages) {
        if (p.recreate) { DropHeight(p); p.recreate = false; }
        any |= p.anyDirty && p.source;
    }
    if (!any || !EnsureGenerator()) return;
    SavedState saved; saved.Save();
    gl::UseProgram(g_program);
    gl::Uniform1i(g_locSource, kUnit);
    gl::BindVertexArray(g_vao);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(0x8DB9);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    int budget = 192;   // layers per frame, so a level load does not stall a frame
    for (int slot = 0; slot < kSlots && budget > 0 && !g_failed; ++slot) {
        Page& p = g_pages[slot];
        if (p.anyDirty && p.source) budget -= BuildPage(slot, p, budget);
    }
    saved.Restore();
}

// The page a draw samples through sTex0: learn its GL name, then bind its map.
void Bind(Program& p, GLuint program, float out[4]) {
    out[0] = out[1] = 0.0f;   // z, w (the two depth fractions) are the caller's
    const int slot = VidState().tex[0];
    if (!Cfg().parallaxMaps || g_failed || slot < 0 || slot >= kSlots) return;
    Page& page = g_pages[slot];
    if (!page.source) {
        if (p.sourceUnit == -2) {
            p.sourceUnit = -1;
            const GLint loc = gl::GetUniformLocation(program, "sTex0");
            if (loc >= 0 && Procs()) GetUniformiv(program, loc, &p.sourceUnit);
        }
        if (p.sourceUnit < 0) return;
        GLint active = 0, name = 0;
        glGetIntegerv(0x84E0, &active);
        gl::ActiveTexture(GL_TEXTURE0 + p.sourceUnit);
        glGetIntegerv(kArrayBinding, &name);
        gl::ActiveTexture(GLenum(active));
        page.source = GLuint(name);
    }
    if (!page.ready || !page.height || !page.material) return;
    GLint active = 0; glGetIntegerv(0x84E0, &active);
    gl::ActiveTexture(GL_TEXTURE0 + kUnit);
    glBindTexture(kArray, page.height);
    BindSampler(kUnit, 0);
    gl::ActiveTexture(GL_TEXTURE0 + kMaterialUnit);
    glBindTexture(kArray, page.material);
    BindSampler(kMaterialUnit, 0);
    gl::ActiveTexture(GLenum(active));
    if (p.heightSampler >= 0) gl::Uniform1i(p.heightSampler, kUnit);
    if (p.materialSampler >= 0) gl::Uniform1i(p.materialSampler, kMaterialUnit);
    out[0] = 1.0f;
    out[1] = float(parallax::kGeneratorScaleLog2);
}
} // namespace maps

// Object draws (DrawCreatureHD): -1 outside one, else whether it may use parallax.
int g_itemDraw = -1;
int g_loggedItems = 0;

} // namespace

int ParallaxBeginItemDraw(bool allow, int objectNumber, int hitPoints) {
    const int previous = g_itemDraw;
    g_itemDraw = allow ? 1 : 0;
    if (g_loggedItems < 12 && Wanted() && Cfg().parallaxObjects) {
        static int seen[64]; static int count = 0;
        bool known = false;
        for (int i = 0; i < count; ++i) known |= seen[i] == objectNumber;
        if (!known && count < 64) {
            seen[count++] = objectNumber; ++g_loggedItems;
            LogF("parallax: object %d (hit points %d) %s", objectNumber, hitPoints, allow ? "gets parallax" : "stays flat");
        }
    }
    return previous;
}
void ParallaxEndItemDraw(int previous) { g_itemDraw = previous; }

void ParallaxNoteTextureClass(int slot, int layer, char cls) {
    if (slot < 0 || slot >= maps::kSlots || layer < 0 || layer >= maps::kMaxLayers) return;
    const char* at = cls != '-' ? std::strchr(maps::kClasses, cls) : nullptr;
    maps::g_class[slot][layer] = uint8_t(at && *at ? at - maps::kClasses : 0);
}

void ParallaxNoteTextureCreate(int slot) {
    if (slot < 0 || slot >= maps::kSlots) return;
    for (auto& c : maps::g_class[slot]) c = 0;
    auto& p = maps::g_pages[slot];
    p.source = 0; p.ready = false; p.recreate = true; p.dirty.reset(); p.anyDirty = false;
}

void ParallaxNoteTextureUpload(int slot, int layer, int mip) {
    if (mip != 0 || slot < 0 || slot >= maps::kSlots || layer < 0 || layer >= maps::kMaxLayers) return;
    auto& p = maps::g_pages[slot];
    p.dirty.set(layer); p.anyDirty = true; p.ready = false;
}

bool ParallaxPatchShader(std::string& fragment) {
    if (!Wanted()) return false;
    if (parallax::Patch(fragment)) return true;
    if (Cfg().parallaxObjects && parallax::PatchItem(fragment)) {
        static bool logged = false;
        if (!logged) { logged = true; Log("parallax: added to object shaders (doors, crates, blocks, statues)"); }
        return true;
    }
    return false;
}

void ParallaxInvalidateProgram(uint32_t program) {
    if (program < kMaxProgram) g_programs[program] = Program{};
}

void ParallaxAfterValidate() {
    if (!gl::GetUniformLocation || !gl::Uniform4fv) return;
    const RenderState& state = VidState();
    if (state.shader < 0 || state.shader >= kShaderCount) return;
    const uint32_t id = Shaders()[state.shader].id;
    if (!id || id >= kMaxProgram) return;
    Program& p = g_programs[id];
    if (!p.looked) {
        p.looked = true;
        p.params = gl::GetUniformLocation(id, "uParallax");
        p.eyes = gl::GetUniformLocation(id, "uParallaxEye");
        p.map = gl::GetUniformLocation(id, "uParallaxMap");
        p.heightSampler = gl::GetUniformLocation(id, "sParallaxHeight");
        p.materialSampler = gl::GetUniformLocation(id, "sParallaxMaterial");
        p.mat = gl::GetUniformLocation(id, "uParallaxMat");
        p.item = gl::GetUniformLocation(id, "uParallaxItem");
        p.wet = gl::GetUniformLocation(id, "uParallaxWet");
        p.debug = gl::GetUniformLocation(id, "uParallaxDebug");
    }
    if (p.params < 0) return;
    // Retried while invalid: behind the inventory ring the scene camera is only
    // captured when the paused world starts drawing, after the first draws.
    if (!g_eyesReady || !g_eyesValid) ComputeEyes();
    const Config& c = Cfg();
    // Off in the mirrored reflection and any target but the two eyes: the eye
    // positions and the left/right split only hold there.
    bool live = Wanted() && g_eyesValid && !WaterReflectionCapturing() && DrawingToStereo();
    if (p.item >= 0) {
        // Object shaders also draw Lara, her hair, the tracked arms and
        // creatures: parallax only for scenery objects (and statics, drawn
        // outside any object scope).
        const bool allowed = g_itemDraw >= 0 ? g_itemDraw == 1
            : !FirstPersonDrawingLara() && !FirstPersonDrawingTrackedArms() && !FirstPersonShadowPass();
        const float itemOn[4] = { live && allowed && Cfg().parallaxObjects ? 1.0f : 0.0f, 0, 0, 0 };
        gl::Uniform4fv(p.item, 1, itemOn);
        if (itemOn[0] == 0.0f) return;
    }
    // VR Options: Parallax Strength scales the detail inside bricks and
    // planks, Parallax Outlines the dark grid around them; 0% strength turns
    // the effect off. The shader marches the deeper of the two.
    const float inner = std::clamp(c.parallaxStrength, 0.0f, 200.0f) / 100.0f;
    const float outline = inner > 0.0f ? std::clamp(c.parallaxOutline, 0.0f, 200.0f) / 100.0f : 0.0f;
    // Surface-type offsets in percentage points of the inner strength.
    const float brickOff = inner > 0.0f ? std::clamp(c.parallaxBrickOffset, -200.0f, 200.0f) / 100.0f : 0.0f;
    const float rockOff = inner > 0.0f ? std::clamp(c.parallaxRockOffset, -200.0f, 200.0f) / 100.0f : 0.0f;
    const float smoothOff = inner > 0.0f ? std::clamp(c.parallaxSmoothOffset, -200.0f, 200.0f) / 100.0f : 0.0f;
    const float peak = std::max({ inner, inner + std::max(rockOff, 0.0f), inner + std::max(brickOff, 0.0f),
                                  inner + std::max(smoothOff, 0.0f), outline });
    const float params[4] = {
        live ? std::clamp(c.parallaxDepth, 0.0f, 64.0f) * peak : 0.0f,
        float(Stereo().eyeWidth()),
        std::max(c.parallaxDistance, 512.0f),
        std::clamp(c.parallaxShade * peak, 0.0f, 1.0f) };
    gl::Uniform4fv(p.params, 1, params);
    if (live && p.eyes >= 0) gl::Uniform4fv(p.eyes, 2, g_eyes);
    if (p.debug >= 0) {
        const float debug[4] = { live ? std::clamp(c.parallaxDebug, 0.0f, 2.0f) : 0.0f, 0, 0, 0 };
        gl::Uniform4fv(p.debug, 1, debug);
    }
    if (p.wet >= 0) {
        // x-z unused (the old wet glints); w: write the sunken depth, room
        // shaders only (object shaders never declare it).
        const float wet[4] = { 0.0f, 0.0f, 0.0f, live && c.parallaxDepthWrite && p.item < 0 ? 1.0f : 0.0f };
        gl::Uniform4fv(p.wet, 1, wet);
    }
    if (p.mat >= 0 && peak > 0.0f) {
        const float mat[4] = { brickOff / peak, rockOff / peak, smoothOff / peak, std::clamp(c.parallaxDecals, 0.0f, 1.0f) };
        gl::Uniform4fv(p.mat, 1, mat);
    }
    if (p.map >= 0) {
        float map[4] = { 0.0f, 0.0f, peak > 0.0f ? inner / peak : 0.0f, peak > 0.0f ? outline / peak : 0.0f };
        if (live) maps::Bind(p, id, map);
        gl::Uniform4fv(p.map, 1, map);
    }
    if (live && !g_loggedLive && params[0] > 0.0f) {
        g_loggedLive = true;
        LogF("parallax: live (depth %.0f, fade %.0f, eyes L[%.1f %.1f %.1f] R[%.1f %.1f %.1f])",
             params[0], params[2], g_eyes[0], g_eyes[1], g_eyes[2], g_eyes[4], g_eyes[5], g_eyes[6]);
    }
}

void ParallaxPresent() {
    g_eyesReady = false;
    if (Wanted()) maps::Build();
}

} // namespace tr
