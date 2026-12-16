// Compiles the water patches against the real shader sources inside each given
// game executable, on the installed driver, in a hidden GL context.
#include <windows.h>
#include "../src/GL.h"
#include "../src/WaterShader.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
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
    }
    wglMakeCurrent(nullptr, nullptr); wglDeleteContext(context);
    ReleaseDC(window, dc); DestroyWindow(window);
    std::printf(g_failures ? "%d FAILED\n" : "ALL PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
