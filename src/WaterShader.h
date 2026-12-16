#pragma once
// WaterShader.h -- source patches behind the TR1-3 water rework (see
// WaterEffects.h for the runtime that feeds them).
//
// Two families, both recognised by exact native source text so an unknown
// shader is never touched:
//
//  * the water surface: shaders[56], ogl_WATER_WAVES. Natively it adds the
//    room's ambient light cube, Fresnel-weighted, with alpha 0 under blend
//    mode 1 (premultiplied ONE, ONE_MINUS_SRC_ALPHA) -- so a fragment with
//    alpha 1 REPLACES what is behind the water, and that is what the new main
//    does: refraction of a copy of the eye image, a real-time planar
//    reflection, swell from the engine's noise volume and rings around Lara.
//    With uWaterParams.w == 0 the untouched native main runs instead.
//
//  * every native fragment shader with shadeUW (25 of them: rooms, meshes,
//    creatures). Its noise shimmer under the surface becomes a sharp moving
//    caustic net that fades with depth and is brightest on floors. With
//    uWaterCaustics.x == 0 the native shimmer runs instead.
//
// Coordinates, as the native sources use them: vPos is the fragment relative to
// the camera in world axes, uViewMatrix[i].w is the camera's world position,
// TR world space is Y-down (so a surface facing up has normal (0,-1,0)),
// uModelMatrix[3].y is the water level and uModelMatrix[3].x is time.
#include <string>

namespace tr {
namespace water {

constexpr int kSurfaceShader = 56;   // WATER_WAVES
constexpr int kTintShader = 57;      // WATER_TINT, multiplied, camera under water
constexpr int kFogShader = 58;       // WATER_FOG
constexpr int kRipples = 16;
// Texture units well above the engine's (it uses 0..5 and tracks those only).
constexpr int kSceneUnit = 13, kDepthUnit = 14, kReflectUnit = 15;

inline bool ReplaceOnce(std::string& s, const char* from, const std::string& to) {
    const auto at = s.find(from);
    if (at == std::string::npos || s.find(from, at + 1) != std::string::npos) return false;
    s.replace(at, std::char_traits<char>::length(from), to);
    return true;
}

// --- the surface ------------------------------------------------------------

inline bool IsSurface(const std::string& vertex, const std::string& fragment) {
    return vertex.find("vTexCoord = aTexCoord.xy * 0.125;") != std::string::npos &&
           fragment.find("float t = uModelMatrix[3].x * 0.1;") != std::string::npos &&
           fragment.find("vec4 color = vec4(ref * Fd * 2.0, 0.0);") != std::string::npos &&
           fragment.find("in vec3 vrgb5;") != std::string::npos &&
           fragment.find("uniform sampler3D sNoise;") != std::string::npos &&
           fragment.find("uWaterParams") == std::string::npos;
}

inline const char* SurfaceSource() {
    return R"GLSL(
uniform sampler2D uWaterScene;     // this frame's eye image, before any water
uniform sampler2D uWaterDepth;     // ...and its depth
uniform sampler2D uWaterReflect;   // the mirrored view, shared by both eyes
uniform mat4 uWaterReflMatrix[2];  // world -> each eye's mirrored clip space
uniform vec4 uWaterInfo;           // plane y, reflection live, seconds, eye width px
uniform vec4 uWaterView;           // 1/target width, 1/target height, near, far
uniform vec4 uWaterParams;         // refraction, swell, reflection, live
uniform vec4 uWaterRipples[16];    // world x, world z, age s, amplitude (0 = free)

vec3 waterAmbient(vec3 r) {
    vec3 sqr = r * r;
    vec3 p = step(vec3(0.0, 0.0, 0.0), r);
    return sqr.x * mix(vrgb1, vrgb0, p.x) +
           sqr.y * mix(vrgb3, vrgb2, p.y) +
           sqr.z * mix(vrgb5, vrgb4, p.z);
}
float waterLinearDepth(float d) {
    float n = uWaterView.z, f = uWaterView.w;
    return 2.0 * n * f / (f + n - (d * 2.0 - 1.0) * (f - n));
}
// Slope (d height / d x, d height / d z; height measured UP) of a slow swell
// and a finer chop, both drawn from the engine's own noise volume.
vec2 waterSwell(vec2 xz, float t) {
    const float step1 = 1.0 / 128.0;
    vec3 a = vec3(xz / 3072.0 + vec2(t * 0.011, t * 0.007), t * 0.035);
    float a0 = texture(sNoise, a).x;
    vec2 g = vec2(texture(sNoise, a + vec3(step1, 0.0, 0.0)).x - a0,
                  texture(sNoise, a + vec3(0.0, step1, 0.0)).x - a0) * (36.0 / (3072.0 * step1));
    vec3 b = vec3(xz / 900.0 - vec2(t * 0.021, -t * 0.015), t * 0.08 + 0.5);
    float b0 = texture(sNoise, b).x;
    g += vec2(texture(sNoise, b + vec3(step1, 0.0, 0.0)).x - b0,
              texture(sNoise, b + vec3(0.0, step1, 0.0)).x - b0) * (9.0 / (900.0 * step1));
    return g;
}
// Expanding rings: each one a short wave train riding outward on a Gaussian
// envelope, losing height with age and spread.
vec2 waterRings(vec2 xz) {
    vec2 g = vec2(0.0);
    const float k = 6.2831853 / 96.0;
    for (int i = 0; i < 16; ++i) {
        vec4 r = uWaterRipples[i];
        if (r.w <= 0.0) continue;
        vec2 d = xz - r.xy;
        float dist = length(d);
        float x = dist - (30.0 + r.z * 560.0);
        float width = 90.0 + r.z * 110.0;
        float env = exp(-(x * x) / (width * width));
        if (env < 0.003) continue;
        float height = r.w * exp(-r.z * 1.3) / (1.0 + dist / 450.0);
        float slope = height * env * (-k * sin(k * x) - cos(k * x) * 2.0 * x / (width * width));
        g += slope * d / max(dist, 1.0);
    }
    return g;
}

void main() {
    if (uWaterParams.w < 0.5) { waterNative(); return; }
    vec3 cam = vec3(uViewMatrix[0].w, uViewMatrix[1].w, uViewMatrix[2].w);
    vec3 world = vPos + cam;
    bool below = cam.y > world.y;
    vec2 g = waterSwell(world.xz, uWaterInfo.z) * uWaterParams.y + waterRings(world.xz);
    vec3 level = vec3(0.0, below ? 1.0 : -1.0, 0.0);
    vec3 n = normalize(vec3(-g.x, -1.0, -g.y));
    if (below) n = -n;
    vec3 toEye = normalize(-vPos);
    float NdotV = clamp(dot(n, toEye), 0.0, 1.0);

    // How much water lies behind this fragment: soft shorelines, and no
    // bending right at a contact line.
    vec2 uv = gl_FragCoord.xy * uWaterView.xy;
    float surface = waterLinearDepth(gl_FragCoord.z);
    float thickness = max(waterLinearDepth(texture(uWaterDepth, uv).r) - surface, 0.0);
    float shore = clamp(thickness / 80.0, 0.0, 1.0);
    float falloff = clamp(2000.0 / max(length(vPos), 1.0), 0.2, 1.0);

    // The slope only, turned into screen axes: a flat surface bends nothing.
    vec3 dn = n - level;
    vec2 bend = vec2(dot(uViewMatrix[0].xyz, dn), -dot(uViewMatrix[1].xyz, dn));

    // Refraction. Clamp to this eye's half of the double-wide image, and never
    // pull in anything that stands in front of the water.
    float eyeLeft = gl_FragCoord.x < uWaterInfo.w ? 0.0 : uWaterInfo.w;
    float lo = (eyeLeft + 1.5) * uWaterView.x, hi = (eyeLeft + uWaterInfo.w - 1.5) * uWaterView.x;
    vec2 offset = bend * (0.05 * uWaterParams.x * falloff * shore * (below ? 1.8 : 1.0));
    vec2 uvR = vec2(clamp(uv.x + offset.x, lo, hi), clamp(uv.y + offset.y, 0.0, 1.0));
    if (texture(uWaterDepth, uvR).r < gl_FragCoord.z) uvR = uv;
    vec3 refracted = texture(uWaterScene, uvR).rgb;

    // Reflection: the mirrored view where it covers this surface, otherwise the
    // room's ambient light (above) or the deep water colour (below).
    vec3 reflected = below ? vec3(0.0036, 0.0169, 0.0231) : waterAmbient(reflect(-toEye, n));
    if (uWaterInfo.y > 0.5 && abs(world.y - uWaterInfo.x) < 64.0) {
        // This eye's mirror: the left or right half of the reflection target.
        int eye = gl_FragCoord.x < uWaterInfo.w ? 0 : 1;
        vec4 c = uWaterReflMatrix[eye] * vec4(world, 1.0);
        if (c.w > 1.0) {
            vec2 ruv = c.xy / c.w * 0.5 + 0.5 + bend * (0.035 * falloff);
            vec2 eyeUv = vec2((clamp(ruv.x, 0.002, 0.998) + float(eye)) * 0.5, clamp(ruv.y, 0.001, 0.999));
            vec4 mirror = texture(uWaterReflect, eyeUv);
            float edge = smoothstep(0.0, 0.05, min(min(ruv.x, 1.0 - ruv.x), min(ruv.y, 1.0 - ruv.y)));
            // The target clears to transparent black; room geometry does not
            // always write alpha, so anything lit counts as covered.
            float covered = max(clamp(mirror.a, 0.0, 1.0),
                                smoothstep(0.0, 0.004, max(mirror.r, max(mirror.g, mirror.b))));
            reflected = mix(reflected, mirror.rgb, covered * edge);
        }
    }

    float F;
    if (below) {
        // Outside Snell's window (about 49 degrees) the surface is a mirror.
        F = max(1.0 - smoothstep(0.6, 0.72, NdotV), 0.03);
    } else {
        // A touch above real water (0.02), so surroundings read from above.
        float F0 = 0.04 + 0.10 * uWaterParams.z;
        F = clamp((F0 + (1.0 - F0) * pow(1.0 - NdotV, 4.0)) * (0.5 + 0.5 * uWaterParams.z), 0.0, 1.0);
    }
    vec3 colour = mix(refracted, reflected, F);
    fragColor = vec4(colour * shore, shore);
}
)GLSL";
}

inline bool PatchSurface(const std::string& vertex, std::string& fragment) {
    if (!IsSurface(vertex, fragment)) return false;
    std::string f = fragment;
    if (!ReplaceOnce(f, "out vec4 fragColor; void main() {", "out vec4 fragColor; void waterNative() {"))
        return false;
    f += SurfaceSource();
    fragment = std::move(f);
    return true;
}

// --- caustics under the surface ------------------------------------------------

constexpr const char* kShimmer = "d.xyz *= 0.25 + k * 2.0;";

inline bool HasShimmer(const std::string& fragment) {
    return fragment.find(kShimmer) != std::string::npos &&
           fragment.find("vec4 shadeUW(vec4 d, vec3 p, vec3 wp)") != std::string::npos &&
           fragment.find("in vec3 vWorldPos;") != std::string::npos &&
           fragment.find("uWaterCaustics") == std::string::npos;
}

inline const char* CausticSource() {
    return R"GLSL(
uniform vec4 uWaterCaustics;   // strength (0 = native shimmer), seconds
vec3 gWaterNormal = vec3(0.0, -1.0, 0.0);
// A tileable net of light: the classic iterated-trig caustic, sharpened.
float waterCausticNet(vec2 uv, float time) {
    vec2 p = mod(uv * 6.2831853, 6.2831853) - 250.0;
    vec2 i = p;
    float c = 1.0;
    for (int n = 0; n < 4; n++) {
        float t = time * (1.0 - (3.5 / float(n + 1)));
        i = p + vec2(cos(t - i.x) + sin(t + i.y), sin(t - i.y) + cos(t + i.x));
        c += 1.0 / length(vec2(p.x / (sin(i.x + t) / 0.005), p.y / (cos(i.y + t) / 0.005)));
    }
    c /= 4.0;
    c = 1.17 - pow(c, 1.4);
    return clamp(pow(abs(c), 7.0), 0.0, 1.0);
}
float waterCausticShade(vec3 wp, float h, float k) {
    if (uWaterCaustics.x <= 0.0) return 0.25 + k * 2.0;
    float len = length(gWaterNormal);
    float up = len > 1e-6 ? abs(gWaterNormal.y) / len : 1.0;
    float depthFade = exp(-max(h, 0.0) / 5120.0);
    // Light bends at the surface, so the net drifts sideways with depth.
    vec2 uv = wp.xz / 1400.0 + vec2(0.11, 0.07) * (max(h, 0.0) / 1400.0);
    float net = waterCausticNet(uv, uWaterCaustics.y * 0.55);
    return 0.62 + k * 0.6 + net * uWaterCaustics.x * 2.6 * depthFade * mix(0.2, 1.0, up);
}
)GLSL";
}

inline bool PatchCaustics(std::string& fragment) {
    if (!HasShimmer(fragment)) return false;
    std::string f = fragment;
    const auto at = f.find("vec4 shadeUW(vec4 d, vec3 p, vec3 wp)");
    f.insert(at, CausticSource());
    if (!ReplaceOnce(f, kShimmer, "d.xyz *= waterCausticShade(wp, h, k);")) return false;
    // The geometric normal, taken in uniform control flow at the top of main
    // (shadeUW itself runs inside a per-fragment branch).
    if (!ReplaceOnce(f, "void main() {",
                     "void main() {\n    gWaterNormal = cross(dFdx(vWorldPos), dFdy(vWorldPos));"))
        return false;
    fragment = std::move(f);
    return true;
}

// Both families; returns true when the fragment source changed.
inline bool Patch(const std::string& vertex, std::string& fragment) {
    if (PatchSurface(vertex, fragment)) return true;
    return PatchCaustics(fragment);
}

// The reflection's water-plane clip. An oblique near plane tilts the far plane
// too, and looking along the water that tilt cut the whole skyline away; a user
// clip distance removes exactly what lies beyond the water and nothing else.
// `p` is the camera-relative world position (vWorldPos = p.xyz + camera), so
// world Y is p.y + uViewMatrix[1].w. uWaterClip = (sign, offset): the distance
// is sign * worldY + offset. GL_CLIP_DISTANCE0 is enabled only while the
// mirrored view draws a program that has the uniform.
inline const char* ClipAnchor() {
    return "gl_Position = ((uProjMatrix) * (vec4(dot(uViewMatrix[0].xyz, (p).xyz), "
           "dot(uViewMatrix[1].xyz, (p).xyz), dot(uViewMatrix[2].xyz, (p).xyz), (p).w)));";
}
inline bool PatchClip(std::string& vertex) {
    if (vertex.find("uWaterClip") != std::string::npos) return false;
    const std::string anchor = ClipAnchor();
    const size_t at = vertex.find(anchor);
    if (at == std::string::npos || vertex.find(anchor, at + 1) != std::string::npos) return false;
    const size_t main = vertex.find("void main");
    if (main == std::string::npos || main > at) return false;
    std::string v = vertex;
    v.insert(at + anchor.size(),
             "\n    gl_ClipDistance[0] = uWaterClip.x * (p.y / p.w + uViewMatrix[1].w) + uWaterClip.y;");
    v.insert(main, "uniform vec4 uWaterClip;\n");
    vertex = std::move(v);
    return true;
}

} // namespace water
} // namespace tr
