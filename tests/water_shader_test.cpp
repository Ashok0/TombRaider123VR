// Compiles the water patches against the real shader sources inside each given
// game executable, on the installed driver, in a hidden GL context.
#include <windows.h>
#include "../src/GL.h"
#include "../src/WaterShader.h"
#include "../src/ParallaxShader.h"
// Shared with the TR4-5 mod, which has no shader-side texture effects.
#if __has_include("../src/EnhancedEffects.h")
#include "../src/EnhancedEffects.h"
constexpr bool kHaveEffects = true;
#else
namespace tr::effects { inline bool Patch(std::string&, std::string&) { return false; } }
constexpr bool kHaveEffects = false;
#endif
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>
#include <algorithm>
#include <string>

using namespace tr;

static int g_failures = 0;
static void Require(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++g_failures;
}

static std::string g_log;
static bool Links(const std::string& vertex, const std::string& fragment) {
    const GLuint vs = gl::CreateShader(GL_VERTEX_SHADER), fs = gl::CreateShader(GL_FRAGMENT_SHADER);
    const GLuint program = gl::CreateProgram();
    const char* v = vertex.c_str(); const char* f = fragment.c_str();
    gl::ShaderSource(vs, 1, &v, nullptr); gl::CompileShader(vs);
    gl::ShaderSource(fs, 1, &f, nullptr); gl::CompileShader(fs);
    GLint cv = 0, cf = 0, linked = 0;
    gl::GetShaderiv(vs, GL_COMPILE_STATUS, &cv); gl::GetShaderiv(fs, GL_COMPILE_STATUS, &cf);
    char info[4096]{};
    if (!cf) { gl::GetShaderInfoLog(fs, sizeof(info) - 1, nullptr, info); g_log = info; }
    if (cv && cf) {
        gl::AttachShader(program, vs); gl::AttachShader(program, fs);
        gl::LinkProgram(program); gl::GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) { gl::GetProgramInfoLog(program, sizeof(info) - 1, nullptr, info); g_log = info; }
    }
    gl::DeleteProgram(program); gl::DeleteShader(vs); gl::DeleteShader(fs);
    return cv && cf && linked;
}

// Runs the depth-map generator on synthetic 256x256 surfaces and reads back
// both outputs: bricks with pores, mortar, a faint inner groove and painted
// shading; planks; smooth plaster; rough rock; a painted, many-coloured sign.
static void TestGenerator() {
    using TexImage3D_t = void (APIENTRY*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    using Layer_t = void (APIENTRY*)(GLenum, GLenum, GLuint, GLint, GLint);
    using Mip_t = void (APIENTRY*)(GLenum);
    using Loc_t = void (APIENTRY*)(GLuint, GLuint, const char*);
    using Bufs_t = void (APIENTRY*)(GLsizei, const GLenum*);
    using Read_t = void (APIENTRY*)(GLenum);
    auto texImage3D = reinterpret_cast<TexImage3D_t>(wglGetProcAddress("glTexImage3D"));
    auto layerAttach = reinterpret_cast<Layer_t>(wglGetProcAddress("glFramebufferTextureLayer"));
    auto genMip = reinterpret_cast<Mip_t>(wglGetProcAddress("glGenerateMipmap"));
    auto fragLoc = reinterpret_cast<Loc_t>(wglGetProcAddress("glBindFragDataLocation"));
    auto drawBufs = reinterpret_cast<Bufs_t>(wglGetProcAddress("glDrawBuffers"));
    Require(texImage3D && layerAttach && genMip && fragLoc && drawBufs && gl::GenVertexArrays, "generator GL entry points");
    if (!texImage3D || !layerAttach || !genMip || !fragLoc || !drawBufs) return;
    const int N = 256, L = 6;
    auto face = [](int x, int y) {   // bricks 64x32, mortar 4 px, staggered rows
        const int row = y / 32, yy = y % 32, xx = (x + (row & 1) * 32) % 64;
        return !(yy < 4 || xx < 4);
    };
    auto crack = [](int x, int y) {  // a faint 4 px groove across the middle of each brick
        const int row = y / 32, xx = (x + (row & 1) * 32) % 64;
        return xx >= 32 && xx < 36;
    };
    auto hash = [](int x, int y) { unsigned h = unsigned(x) * 374761393u + unsigned(y) * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return float(h & 1023) / 1023.0f; };
    auto noise = [&](float x, float y) {   // smooth value noise
        const int xi = int(std::floor(x)), yi = int(std::floor(y));
        const float fx = x - xi, fy = y - yi, sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
        const float a = hash(xi, yi), b = hash(xi + 1, yi), c = hash(xi, yi + 1), d = hash(xi + 1, yi + 1);
        return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
    };
    std::vector<unsigned char> px(size_t(N) * N * 4 * L);
    auto put = [&](int layer, int x, int y, float r, float g, float b) {
        unsigned char* p = &px[((size_t(layer) * N + y) * N + x) * 4];
        p[0] = (unsigned char)(std::clamp(r, 0.f, 1.f) * 255); p[1] = (unsigned char)(std::clamp(g, 0.f, 1.f) * 255);
        p[2] = (unsigned char)(std::clamp(b, 0.f, 1.f) * 255); p[3] = 255;
    };
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        float l = face(x, y) ? 0.62f : 0.12f;
        if (face(x, y) && ((x * 7 + y * 13) % 29 == 0)) l = 0.35f;   // pores
        if (face(x, y) && crack(x, y)) l = 0.48f;                    // faint inner groove
        l *= 0.75f + 0.25f * float(x) / N;                           // painted shading
        put(0, x, y, l, l, l);
        const float wood = (y % 40 < 4) ? 0.10f : 0.40f + 0.05f * float((x / 9 + y) % 3);   // planks
        put(1, x, y, wood * 1.2f, wood * 0.88f, wood * 0.56f);
        const float plaster = 0.6f + 0.01f * noise(x / 16.f, y / 16.f);                     // smooth
        put(2, x, y, plaster, plaster * 0.97f, plaster * 0.92f);
        const float rock = 0.15f + 0.6f * (0.6f * noise(x / 7.f, y / 7.f) + 0.4f * noise(x / 3.f + 50, y / 3.f));   // rough rock
        put(3, x, y, rock, rock * 0.95f, rock * 0.9f);
        const int band = (x / 12 + y / 12) % 4;                                              // painted sign
        const float sr[4] = { 0.8f, 0.1f, 0.2f, 0.9f }, sg[4] = { 0.2f, 0.6f, 0.2f, 0.8f }, sb[4] = { 0.1f, 0.2f, 0.8f, 0.1f };
        put(4, x, y, sr[band], sg[band], sb[band]);
        // Real-world bricks: red-brown, varied per brick, with grey mortar.
        {
            const int row = y / 32, col = (x + (row & 1) * 32) / 64;
            const float v = 0.85f + 0.3f * hash(col, row);
            if (face(x, y)) put(5, x, y, 0.62f * v, 0.30f * v, 0.20f * v);
            else put(5, x, y, 0.22f, 0.22f, 0.21f);
        }
    }
    GLuint src = 0, dst = 0, mat = 0, fbo = 0, vao = 0;
    glGenTextures(1, &src); glBindTexture(0x8C1A, src);
    texImage3D(0x8C1A, 0, GL_RGBA8, N, N, L, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    genMip(0x8C1A);
    glTexParameteri(0x8C1A, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    const int M = N >> parallax::kGeneratorScaleLog2;
    for (GLuint* t : { &dst, &mat }) {
        glGenTextures(1, t); glBindTexture(0x8C1A, *t);
        texImage3D(0x8C1A, 0, GL_RGBA8, M, M, L, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    glBindTexture(0x8C1A, src);
    const GLuint vs = gl::CreateShader(GL_VERTEX_SHADER), fs = gl::CreateShader(GL_FRAGMENT_SHADER);
    const char* v = parallax::GeneratorVertex(); const char* f = parallax::GeneratorFragment();
    gl::ShaderSource(vs, 1, &v, nullptr); gl::CompileShader(vs);
    gl::ShaderSource(fs, 1, &f, nullptr); gl::CompileShader(fs);
    const GLuint prog = gl::CreateProgram();
    gl::AttachShader(prog, vs); gl::AttachShader(prog, fs);
    fragLoc(prog, 0, "fragColor"); fragLoc(prog, 1, "fragMaterial");
    gl::LinkProgram(prog);
    GLint linked = 0; gl::GetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) { char info[2048]{}; gl::GetShaderInfoLog(fs, 2047, nullptr, info); std::fprintf(stderr, "%s\n", info);
                   gl::GetProgramInfoLog(prog, 2047, nullptr, info); std::fprintf(stderr, "%s\n", info); }
    Require(linked != 0, "depth map generator links");
    if (!linked) return;
    gl::GenFramebuffers(1, &fbo); gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    const GLenum both[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1 };
    drawBufs(2, both);
    gl::GenVertexArrays(1, &vao); gl::BindVertexArray(vao);
    gl::UseProgram(prog);
    gl::ActiveTexture(GL_TEXTURE0);
    gl::Uniform1i(gl::GetUniformLocation(prog, "sSource"), 0);
    glViewport(0, 0, M, M);
    std::vector<unsigned char> hgt[L], mtl[L];
    auto readBuffer = reinterpret_cast<Read_t>(glReadBuffer);
    for (int layer = 0; layer < L; ++layer) {
        layerAttach(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, dst, 0, layer);
        layerAttach(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, mat, 0, layer);
        const float gen[4] = { float(layer), float(parallax::kGeneratorScaleLog2), 1.0f / M, 1.0f / M };
        gl::Uniform4fv(gl::GetUniformLocation(prog, "uGen"), 1, gen);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        hgt[layer].resize(size_t(M) * M * 4); mtl[layer].resize(size_t(M) * M * 4);
        readBuffer(GL_COLOR_ATTACHMENT0); glReadPixels(0, 0, M, M, GL_RGBA, GL_UNSIGNED_BYTE, hgt[layer].data());
        readBuffer(GL_COLOR_ATTACHMENT0 + 1); glReadPixels(0, 0, M, M, GL_RGBA, GL_UNSIGNED_BYTE, mtl[layer].data());
    }
    auto at = [&](std::vector<unsigned char>* img, int layer, int x, int y, int c) { return img[layer][(size_t(y) * M + x) * 4 + c] / 255.0; };
    auto average = [&](std::vector<unsigned char>* img, int layer, int c) {
        double sum = 0; int n = 0;
        for (int y = 8; y < M - 8; ++y) for (int x = 8; x < M - 8; ++x) { sum += at(img, layer, x, y, c); ++n; }
        return sum / n;
    };
    // Bricks: classify output texels by the 4x4 source block they cover.
    double faceSum = 0, faceCavity = 0, brickFlag = 0, mortarSum = 0, mortarOut = 0, mortarCavity = 0, crackSum = 0, crackOut = 0;
    int faceN = 0, mortarN = 0, crackN = 0;
    for (int y = 0; y < M; ++y) for (int x = 0; x < M; ++x) {
        int faces = 0, cracks = 0;
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            faces += face(x * 4 + i, y * 4 + j);
            cracks += face(x * 4 + i, y * 4 + j) && crack(x * 4 + i, y * 4 + j);
        }
        if (cracks == 16) {
            bool clear = true;
            for (int j = -6; j < 10 && clear; ++j) clear = face(x * 4 + 2, std::clamp(y * 4 + j, 0, N - 1));
            if (clear) { crackSum += at(hgt, 0, x, y, 0); crackOut += at(hgt, 0, x, y, 1); ++crackN; }
            continue;
        }
        if (faces == 16) {
            bool inner = true, nearCrack = false;
            for (int j = -6; j < 10 && inner; ++j) for (int i = -6; i < 10 && inner; ++i)
                inner = face(std::clamp(x * 4 + i, 0, N - 1), std::clamp(y * 4 + j, 0, N - 1));
            for (int j = -8; j < 12; ++j) for (int i = -8; i < 12; ++i)
                nearCrack |= crack(std::clamp(x * 4 + i, 0, N - 1), std::clamp(y * 4 + j, 0, N - 1));
            if (inner && !nearCrack) {
                faceSum += at(hgt, 0, x, y, 0); faceCavity += at(hgt, 0, x, y, 2); brickFlag += at(mtl, 0, x, y, 0); ++faceN;
            }
        } else if (faces == 0) {
            mortarSum += at(hgt, 0, x, y, 0); mortarOut += at(hgt, 0, x, y, 1); mortarCavity += at(hgt, 0, x, y, 2); ++mortarN;
        }
    }
    faceN = std::max(faceN, 1); mortarN = std::max(mortarN, 1); crackN = std::max(crackN, 1);
    std::printf("depth map bricks: faces %.2f (cavity %.2f, brick %.2f, %d), mortar %.2f outline %.2f cavity %.2f (%d), groove %.2f outline %.2f (%d)\n",
                faceSum / faceN, faceCavity / faceN, brickFlag / faceN, faceN, mortarSum / mortarN, mortarOut / mortarN,
                mortarCavity / mortarN, mortarN, crackSum / crackN, crackOut / crackN, crackN);
    Require(faceSum / faceN < 0.12, "brick faces stay flat (pores and painted shading ignored)");
    Require(mortarSum / mortarN > 0.6 && mortarOut / mortarN > 0.6, "mortar sinks and is the outline grid");
    Require(crackSum / crackN > 0.2 && crackOut / crackN < 0.2, "a faint groove inside a brick is inner detail, not outline");
    Require(faceCavity / faceN < 0.1 && mortarCavity / mortarN > 0.5, "the cavity darkens grooves, not faces");
    Require(brickFlag / faceN > 0.8, "brick faces are marked as bricks");
    // Planks: middles are not bricks, gaps are outlines.
    double plankFlag = 0, plankGap = 0; int plankN = 0, gapN = 0;
    for (int y = 0; y < M; ++y) for (int x = 0; x < M; ++x) {
        const int yy = (y * 4) % 40;
        if (yy >= 12 && yy < 32) { plankFlag += at(mtl, 1, x, y, 0); ++plankN; }
        if (yy == 0) { plankGap += at(hgt, 1, x, y, 1); ++gapN; }
    }
    std::printf("depth map planks: brick %.2f, gap outline %.2f, rock %.2f, decal %.2f\n",
                plankFlag / plankN, plankGap / gapN, average(mtl, 1, 1), average(mtl, 1, 3));
    Require(plankFlag / plankN < 0.2 && plankGap / gapN > 0.5, "planks are not bricks; their gaps are outlines");
    Require(average(mtl, 1, 1) < 0.3 && average(mtl, 1, 3) < 0.3, "planks are neither rock nor decal");
    std::printf("depth map plaster: smooth %.2f rock %.2f depth %.2f | rock: rock %.2f smooth %.2f brick %.2f | sign: decal %.2f brick %.2f\n",
                average(mtl, 2, 2), average(mtl, 2, 1), average(hgt, 2, 0), average(mtl, 3, 1), average(mtl, 3, 2),
                average(mtl, 3, 0), average(mtl, 4, 3), average(mtl, 4, 0));
    Require(average(mtl, 2, 2) > 0.7 && average(mtl, 2, 1) < 0.2 && average(hgt, 2, 0) < 0.1, "plaster is smooth and flat");
    Require(average(mtl, 3, 1) > 0.5 && average(mtl, 3, 2) < 0.2, "rough rock is recognised");
    Require(average(mtl, 0, 3) < 0.2 && average(mtl, 3, 3) < 0.2, "stone and rock are not decals");
    Require(average(mtl, 4, 3) > 0.6, "a many-coloured painted sign is a decal");
    double redFace = 0, redDecal = 0, redMortar = 0; int redN = 0, redMortarN = 0;
    for (int y = 0; y < M; ++y) for (int x = 0; x < M; ++x) {
        int faces = 0;
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) faces += face(x * 4 + i, y * 4 + j);
        if (faces == 16) { redFace += at(mtl, 5, x, y, 0); redDecal += at(mtl, 5, x, y, 3); ++redN; }
        else if (faces == 0) { redMortar += at(hgt, 5, x, y, 1); ++redMortarN; }
    }
    std::printf("depth map red bricks: brick %.2f decal %.2f mortar outline %.2f\n", redFace / redN, redDecal / redN, redMortar / redMortarN);
    Require(redDecal / redN < 0.1 && redFace / redN > 0.6 && redMortar / redMortarN > 0.6,
            "red bricks with grey mortar are bricks with an outline, not a flat decal");
}

int main(int argc, char** argv) {
    // Pure source checks first.
    std::string unrelated = "#version 150\nout vec4 fragColor; void main() { fragColor = vec4(1.0); }";
    const std::string before = unrelated;
    Require(!water::Patch("", unrelated) && unrelated == before, "unrelated shaders are untouched");

    HWND window = CreateWindowExW(0, L"STATIC", L"TR water shader test", WS_POPUP, 0, 0, 8, 8,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 24;
    const int format = ChoosePixelFormat(dc, &pfd);
    SetPixelFormat(dc, format, &pfd);
    HGLRC context = wglCreateContext(dc);
    const bool glOk = context && wglMakeCurrent(dc, context) && gl::Load() && gl::LoadedShaderApi();
    Require(glOk, "hidden OpenGL context with the shader API");
    if (!glOk) return 1;

    TestGenerator();

    for (int arg = 1; arg < argc; ++arg) {
        std::ifstream input(argv[arg], std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(input)), {});
        std::printf("== %s (%zu bytes)\n", argv[arg], data.size());
        Require(!data.empty(), "read the game executable");
        std::set<std::string> vertices, fragments;
        for (size_t at = 0; (at = data.find("#version", at)) != std::string::npos; ++at) {
            const size_t end = data.find('\0', at);
            if (end == std::string::npos) continue;
            const std::string src = data.substr(at, end - at);
            if (src.find("void main()") == std::string::npos) continue;
            (src.find("gl_Position") != std::string::npos ? vertices : fragments).insert(src);
        }
        int surfaces = 0, caustics = 0, causticFragments = 0;
        for (const auto& f : fragments) {
            const bool shimmer = water::HasShimmer(f);
            causticFragments += shimmer;
            bool surfaceFragment = false;
            for (const auto& v : vertices) surfaceFragment |= water::IsSurface(v, f);
            if (!shimmer && !surfaceFragment) continue;
            for (const auto& v : vertices) {
                if (surfaceFragment && !water::IsSurface(v, f)) continue;
                if (!Links(v, f)) continue;
                std::string patched = f;
                if (!water::Patch(v, patched)) break;
                const bool ok = Links(v, patched);
                if (!ok) std::fprintf(stderr, "%s\n", g_log.c_str());
                Require(ok, water::IsSurface(v, f) ? "patched water surface links with its native vertex shader"
                                                   : "caustic patch links with a native vertex shader");
                (water::IsSurface(v, f) ? surfaces : caustics) += ok;
                break;
            }
        }
        std::printf("surface pairs %d, caustic fragments %d of %d\n", surfaces, caustics, causticFragments);
        Require(surfaces == 1, "exactly the one native water surface shader is patched");
        Require(caustics == causticFragments && caustics >= 12, "every native underwater shimmer becomes caustics");

        // The reflection clip: every world vertex shader that links natively
        // with some fragment still links once it writes gl_ClipDistance.
        int clipCandidates = 0, clipLinked = 0;
        for (const auto& v : vertices) {
            std::string patched = v;
            if (!water::PatchClip(patched)) continue;
            ++clipCandidates;
            for (const auto& f : fragments) {
                if (!Links(v, f)) continue;
                const bool ok = Links(patched, f);
                if (!ok) std::fprintf(stderr, "%s\n", g_log.c_str());
                clipLinked += ok;
                break;
            }
        }
        std::printf("clip-patched vertex shaders %d linked of %d\n", clipLinked, clipCandidates);
        Require(clipCandidates >= 20 && clipLinked == clipCandidates, "every clip-patched vertex shader links");

        // Parallax: every plain room fragment shader links once patched, both
        // on the native source and after EnhancedEffects.h (as in game:
        // effects, then parallax, then caustics).
        int pxCandidates = 0, pxLinked = 0, pxEffects = 0, pxLights = 0, pxLoops = 0, pxDepth = 0, pxGlint = 0;
        for (const auto& f : fragments) {
            for (const auto& v : vertices) {
                if (!Links(v, f)) continue;
                for (int withEffects = 0; withEffects < 2; ++withEffects) {
                    std::string vs = v, fs = f;
                    if (withEffects && !effects::Patch(vs, fs)) continue;
                    const bool hasLoop = fs.find("        light += uLightCol[i].xyz * GetLight(i, pos, normal);") != std::string::npos;
                    if (!parallax::Patch(fs)) continue;
                    pxLoops += hasLoop;
                    ++pxCandidates; pxEffects += withEffects;
                    pxLights += fs.find("(i == trPxLight ? trPxLightShadow : 1.0)") != std::string::npos;
                    pxDepth += fs.find("gl_FragDepth = trPxFragDepth();") != std::string::npos;
                    pxGlint += fs.find("d.xyz += trPxGlint") != std::string::npos;
                    water::Patch(vs, fs);
                    const bool ok = Links(vs, fs);
                    if (!ok) std::fprintf(stderr, "%s\n", g_log.c_str());
                    pxLinked += ok;
                }
                break;
            }
        }
        // Object shaders (doors, crates, blocks, statues): every candidate links,
        // natively and after enhanced effects, then caustics.
        int itemCandidates = 0, itemLinked = 0, itemEffects = 0;
        for (const auto& f : fragments) {
            for (int withEffects = 0; withEffects < 2; ++withEffects) {
                for (const auto& v : vertices) {
                    if (!Links(v, f)) continue;
                    std::string vs = v, fs = f;
                    if (withEffects && !effects::Patch(vs, fs)) continue;
                    if (parallax::Patch(fs) || !parallax::PatchItem(fs)) break;
                    ++itemCandidates; itemEffects += withEffects;
                    water::Patch(vs, fs);
                    const bool ok = Links(vs, fs);
                    if (!ok) std::fprintf(stderr, "%s\n", g_log.c_str());
                    itemLinked += ok;
                    break;
                }
            }
        }
        std::printf("parallax: object shaders %d linked of %d (%d after enhanced effects)\n", itemLinked, itemCandidates, itemEffects);
        Require(itemCandidates >= 10 && (!kHaveEffects || itemEffects >= 5) && itemLinked == itemCandidates, "every parallax-patched object shader links");
        std::printf("parallax: %d of them after enhanced effects\n", pxEffects);
        std::printf("parallax: %d with flare/torch shadows in the light loop (of %d with a dynamic light loop)\n", pxLights, pxLoops);
        Require(pxLights == pxLoops && pxLights >= 7, "dynamic lights see the parallax normal and shadows");
        std::printf("parallax: %d write the sunken depth, %d carry wet glints\n", pxDepth, pxGlint);
        Require(pxDepth == pxCandidates && pxGlint == pxCandidates, "every room shader writes depth and can glint");
        std::printf("parallax-patched room shaders %d linked of %d\n", pxLinked, pxCandidates);
        Require((!kHaveEffects || pxEffects >= 6) && pxCandidates >= 10 && pxLinked == pxCandidates, "every parallax-patched room shader links");
    }
    wglMakeCurrent(nullptr, nullptr); wglDeleteContext(context);
    ReleaseDC(window, dc); DestroyWindow(window);
    std::printf(g_failures ? "%d FAILED\n" : "ALL PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
