#pragma once
// ParallaxShader.h -- parallax occlusion on TR1-3 room surfaces, with depth
// taken from the colour texture itself (the games ship no height maps).
//
// Height: a texel darker than its neighbourhood (a heavily blurred mip of
// the same texture), read slightly blurred so pores stay on the face, sinks in -- mortar, cracks, gaps between tiles -- and a
// texel as bright or brighter stays on the surface. Measuring against the
// local average keeps whole surfaces from sliding when a texture is dark.
//
// View: from each eye's own position (uParallaxEye, picked by which half of
// the double-wide target the fragment lies in), so the depth is stereo-true.
// The tangent frame comes from screen derivatives, which room geometry
// (flat, unwelded quads) suits well.
//
// Only the plain room/static-mesh texture fetch is patched: the one statement
// "d = texture(sTex0, vec3(uv.xy, vLayer));" (or its EnhancedEffects.h
// rename) directly after "vec3 viewVec = normalize(-pos);" in main. Water, lava, animated and
// interior-mapped shaders sample differently and are left alone.
#include <string>

namespace tr::parallax {

constexpr const char* kViewLine = "    vec3 viewVec = normalize(-pos);\n";
// The native fetch, or the same fetch after EnhancedEffects.h renamed it
// (that stage runs first and only changes a few special tile layers).
constexpr const char* kFetchNative = "        d = texture(sTex0, vec3(uv.xy, vLayer));";
constexpr const char* kFetchEffects = "        d = enhancedEffectTexture(sTex0, vec3(uv.xy, vLayer));";

// Position of the fetch statement (just after kViewLine), or npos.
inline size_t FindFetch(const std::string& fragment, bool& effects) {
    for (int k = 0; k < 2; ++k) {
        const std::string anchor = std::string(kViewLine) + (k ? kFetchEffects : kFetchNative);
        const auto at = fragment.find(anchor);
        if (at == std::string::npos) continue;
        if (fragment.find(anchor, at + 1) != std::string::npos) return std::string::npos;
        effects = k == 1;
        return at + std::string(kViewLine).size();
    }
    return std::string::npos;
}

inline bool Eligible(const std::string& fragment) {
    bool effects = false;
    const auto fetch = FindFetch(fragment, effects);
    const auto main = fragment.find("void main()");
    const auto pos = fragment.find("in vec3 vPos;");
    return fetch != std::string::npos && main != std::string::npos && main < fetch &&
           pos != std::string::npos && pos < main &&
           fragment.find("vec2 uv = vTexCoord;") != std::string::npos &&
           fragment.find("in float vLayer;") != std::string::npos &&
           fragment.find("uniform sampler2DArray sTex0;") != std::string::npos &&
           fragment.find("uParallax") == std::string::npos &&
           fragment.find("uWaterParams") == std::string::npos;
}

inline const char* HelperSource() {
    return R"GLSL(
uniform vec4 uParallax;       // depth (world units, 0 = off), left-eye width (px), fade distance, crevice shade
uniform vec4 uParallaxEye[2]; // each eye relative to the game camera (vPos space); [0].w full-depth
                              // distance, [1].w how much less inner depth bricks get (fraction of full)
uniform vec4 uParallaxMap;    // x: 1 when this page's depth map is built, y: its mip offset (log2 of the size ratio),
                              // z, w: inner detail and outline depth, as fractions of the full depth (uParallax.x)
uniform sampler2DArray sParallaxHeight;   // r inner detail, g outline grid, b cavity (how enclosed)
uniform sampler2DArray sParallaxMaterial; // r brick/block, g rough rock, b smooth, a painted decal
uniform vec4 uParallaxMat;    // inner-depth offsets for brick, rock, smooth (fractions of full depth);
                              // w: how much depth painted decals keep (0 = flat)
uniform vec4 uParallaxItem;   // x: 1 when this object draw may use parallax (object shaders only)
uniform vec4 uParallaxDebug;  // x: 0 off, 1 surface types, 2 depth map (VR Options "Parallax Debug")
uniform vec4 uParallaxWet;    // x water level (world y, down), y wet band height above it, z glint strength (0 off),
                              // w: 1 = write the sunken depth (rooms), so decals and refraction follow the grooves
// This fragment's two depth strengths, after its surface type (set by trParallax).
float trPxInnerK = 0.0, trPxOutlineK = 0.0;
float trPxLuma(vec4 t) {
    // Cut-out texels count as surface, so fences and foliage do not warp.
    return t.a < 0.5 ? 1e3 : dot(t.rgb, vec3(0.299, 0.587, 0.114));
}
// Depth 0 (surface) .. 1 (deepest) at uv, against the neighbourhood average.
// Read a little blurred (lod >= 1.5 texels) so pores inside a brick stay on
// its face and only mortar, gaps and cracks -- the large dark shapes -- sink.
float trPxDepth(vec2 uv, float layer, float lod, float base) {
    // Built at load (GeneratorFragment below): thin dark lines only, flat faces.
    // Two depths: the detail inside a brick or plank (r) and the dark outline
    // grid around it (g), each with its own strength.
    if (uParallaxMap.x > 0.5) {
        vec2 m = textureLod(sParallaxHeight, vec3(uv, layer), max(lod - uParallaxMap.y, 0.0)).rg;
        return max(m.r * trPxInnerK, m.g * trPxOutlineK);
    }
    // Until it is built: the live estimate.
    // Relative to the average, not absolute: dark, low-contrast textures (wood
    // grain, planks) sink as much as bright stone with the same proportions.
    // Mid-tones (blotches, faint grain) stay on the surface: each eye would
    // see a different one at the bottom and they would not fuse. Only
    // clearly darker shapes -- mortar, gaps, cracks -- sink.
    float rel = (base - trPxLuma(textureLod(sTex0, vec3(uv, layer), lod))) / max(base, 0.06);
    return max(smoothstep(0.06, 0.5, rel) * trPxInnerK, smoothstep(0.45, 0.75, rel) * trPxOutlineK);
}
// What the last trParallax call found, for the lighting after the fetch.
bool trPxLive = false;
vec3 trPxN = vec3(0.0);       // geometric normal, facing the viewer
vec3 trPxBump = vec3(0.0);    // tilt of the normal by the height field's slope
vec3 trPxGu = vec3(0.0), trPxGv = vec3(0.0);
vec2 trPxHit = vec2(0.0);
float trPxLayer = 0.0, trPxLod = 0.0, trPxBase = 0.0, trPxH0 = 0.0, trPxShadowDepth = 0.0;
float trPxCavity = 0.0;       // 0 open .. 1 enclosed (groove corners), for the soft darkening
float trPxWet = 0.0, trPxGlint = 0.0;   // wetness near the waterline, and its glint
vec3 trPxDebug = vec3(-1.0);  // the debug view's colour here, or negative
vec3 trPxView = vec3(0.0), trPxNormal = vec3(0.0);
float trPxSunk = 0.0;         // how far the hit lies below the surface along the view ray (world units)
// The depth buffer value for the hit: the surface's own depth, pushed back by
// the change in projected depth between the surface and the sunken hit.
float trPxClipZ(vec3 p) {
    vec4 c = uProjMatrix * vec4(dot(uViewMatrix[0].xyz, p), dot(uViewMatrix[1].xyz, p), dot(uViewMatrix[2].xyz, p), 1.0);
    return c.z / c.w;
}
float trPxFragDepth() {
    if (!trPxLive || trPxSunk <= 0.01 || uParallaxWet.w < 0.5) return gl_FragCoord.z;
    vec3 sunk = vPos - trPxView * trPxSunk;
    return clamp(gl_FragCoord.z + 0.5 * (trPxClipZ(sunk) - trPxClipZ(vPos)), gl_FragCoord.z, 1.0);
}
// A small highlight from one light on the wet, bevelled surface.
float trPxWetSpec(vec3 Lw) {
    vec3 H = normalize(Lw + trPxView);
    return pow(max(dot(trPxNormal, H), 0.0), 40.0);
}
// 1 = lit .. 0 = the light toward Lw (world, unit) is blocked by the height
// field between the hit and the surface: bricks throw soft shadows into the
// mortar on their far side.
float trPxShadow(vec3 Lw) {
    if (!trPxLive || trPxH0 <= 0.02) return 1.0;
    float nl = dot(trPxN, Lw);
    if (nl <= 0.05) return 1.0;
    // uv shift per unit of normalized depth climbed toward the light, flattened
    // for low lights so the walk stays local.
    vec2 climb = vec2(dot(trPxGu, Lw), dot(trPxGv, Lw)) / max(nl, 0.2) * trPxShadowDepth;
    float occl = 0.0;
    for (int i = 1; i <= 8; i++) {
        float t = float(i) / 8.0;
        float ray = trPxH0 * (1.0 - t);
        float field = trPxDepth(trPxHit + climb * (trPxH0 * t), trPxLayer, trPxLod, trPxBase);
        // Softer the further the blocker is from the hit.
        occl = max(occl, (ray - field) * (1.0 - 0.6 * t) * 5.0);
    }
    return 1.0 - clamp(occl, 0.0, 1.0);
}
// The dynamic light (flare, gun flash, torch, explosion) that dominates here,
// or -1; only its shadow is traced.
int trPxStrongestLight(vec3 pos) {
    int best = -1;
    float bestW = 1e-6;
    for (int i = 1; i < uLightPos.length(); i++) {   // TR1-3 declare 4 lights, TR4-5 8
        vec3 lv = uLightPos[i].xyz - pos;
        float w = dot(max(uLightCol[i].xyz, vec3(0.0)), vec3(0.333)) / max(dot(lv, lv), 1.0);
        if (w > bestW) { bestW = w; best = i; }
    }
    return best;
}
vec2 trParallax(vec2 uv, float layer, vec2 gx, vec2 gy, vec3 dpx, vec3 dpy,
                out float sink, out float shade) {
    sink = 0.0; shade = 1.0;
    trPxLive = false;
    trPxSunk = 0.0; trPxWet = 0.0; trPxGlint = 0.0; trPxDebug = vec3(-1.0);
    if (uParallax.x <= 0.0) return uv;
    vec3 V = uParallaxEye[gl_FragCoord.x < uParallax.y ? 0 : 1].xyz - vPos;
    float dist = length(V);
    float fade = 1.0 - smoothstep(uParallax.z * 0.5, uParallax.z, dist);
    vec3 N = cross(dpx, dpy);
    float area = length(N);
    if (fade <= 0.0 || area < 1e-8 || dist < 1e-3) return uv;
    N /= area;
    vec3 v = V / dist;
    float nv = dot(N, v);
    if (nv < 0.0) { N = -N; nv = -nv; }
    if (nv < 0.06) return uv;
    // Gradients of u and v along the surface, per world unit.
    vec3 p2 = cross(dpy, N), p1 = cross(N, dpx);
    float det = dot(dpx, p2);
    if (abs(det) < 1e-12) return uv;
    vec3 gu = (p2 * gx.x + p1 * gy.x) / det;
    vec3 gv = (p2 * gx.y + p1 * gy.y) / det;
    float depthWorld = uParallax.x * fade;
    // Stereo comfort: grooves seen from very close separate the two eyes'
    // images more than they can fuse, so the ray depth eases off inside
    // uParallaxEye[0].w (world units, about 1.5 m). Bevel shading keeps its
    // full strength: it has no stereo cost.
    float bevelDepth = depthWorld;
    depthWorld *= pow(clamp(dist / max(uParallaxEye[0].w, 1.0), 0.0, 1.0), 1.5);
    // Where the ray from the eye lands at full depth, in uv; flattened at
    // grazing angles so the shift stays inside the texture's own tile.
    vec2 total = -vec2(dot(gu, v), dot(gv, v)) / max(nv, 0.3) * depthWorld;
    // Mip levels in texels of the page, not of the screen, so the shapes that
    // sink do not change with distance.
    vec2 size = vec2(textureSize(sTex0, 0).xy);
    float natural = log2(max(max(length(gx * size), length(gy * size)), 1e-6));
    float lod = max(natural, 2.0);
    float base = dot(textureLod(sTex0, vec3(uv, layer), max(natural, 5.0)).rgb, vec3(0.299, 0.587, 0.114));
    // Surface type, read once at the entry point (it changes slowly): offsets
    // the inner depth per type; painted decals keep only uParallaxMat.w of both.
    trPxInnerK = uParallaxMap.z; trPxOutlineK = uParallaxMap.w;
    float decalKeep = 1.0;
    vec4 mat = vec4(0.0);
    if (uParallaxMap.x > 0.5) {
        mat = textureLod(sParallaxMaterial, vec3(uv, layer), max(lod - uParallaxMap.y, 0.0) + 1.0);
        decalKeep = 1.0 - mat.a * (1.0 - uParallaxMat.w);
        trPxInnerK = clamp(uParallaxMap.z + dot(mat.rgb, uParallaxMat.xyz), 0.0, 1.0) * decalKeep;
        trPxOutlineK = uParallaxMap.w * decalKeep;
    }
    // Debug view: surface types (red brick, green rock, blue smooth, yellow
    // decal, grey anything else such as wood) or the depth map (red inner
    // detail, green outline, blue cavity). Magenta: no map built yet.
    if (uParallaxDebug.x > 0.5) {
        if (uParallaxMap.x < 0.5) trPxDebug = vec3(1.0, 0.0, 1.0);
        else if (uParallaxDebug.x < 1.5) {
            float other = max(1.0 - mat.r - mat.g - mat.b - mat.a, 0.0);
            trPxDebug = mat.r * vec3(1.0, 0.15, 0.1) + mat.g * vec3(0.1, 0.9, 0.2) + mat.b * vec3(0.2, 0.4, 1.0)
                      + other * vec3(0.55);
            // Yellow only where a decal is actually being flattened.
            trPxDebug = mix(trPxDebug, vec3(1.0, 0.9, 0.1), mat.a * (1.0 - uParallaxMat.w));
        } else {
            trPxDebug = textureLod(sParallaxHeight, vec3(uv, layer), max(lod - uParallaxMap.y, 0.0)).rgb;
        }
    }
    // Layers by how far the ray travels across the height field (in texels of
    // the mip it is read at): too few and edges repeat as stacked copies.
    float travel = length(total * size) / exp2(lod);
    int steps = int(clamp(travel * 1.5 + 4.0, 6.0, 32.0));
    float stepDepth = 1.0 / float(steps);
    vec2 stepUv = total * stepDepth;
    vec2 p = uv;
    float cur = 0.0;
    float h = trPxDepth(p, layer, lod, base);
    float prevH = h, prevCur = 0.0;
    for (int i = 0; i < 32; i++) {
        if (i >= steps || cur >= h) break;
        prevH = h; prevCur = cur;
        p += stepUv; cur += stepDepth;
        h = trPxDepth(p, layer, lod, base);
    }
    vec2 hit = p;
    if (cur > 0.0 && depthWorld > 0.01) {
        // The crossing lies between the last two layers: halve the bracket a
        // few times, then interpolate inside what is left, so no layer edge
        // survives as a band.
        float lo = prevCur, hi = cur, hLo = prevH, hHi = h;
        vec2 pLo = p - stepUv, pHi = p;
        for (int j = 0; j < 5; j++) {
            float mid = 0.5 * (lo + hi);
            vec2 pMid = 0.5 * (pLo + pHi);
            float hMid = trPxDepth(pMid, layer, lod, base);
            if (mid >= hMid) { hi = mid; pHi = pMid; hHi = hMid; }
            else             { lo = mid; pLo = pMid; hLo = hMid; }
        }
        float after = hHi - hi, before = hLo - lo;
        float w = clamp(after / min(after - before, -1e-5), 0.0, 1.0);
        sink = mix(hi, lo, w) * fade;
        hit = mix(pHi, pLo, w);
        trPxSunk = mix(hi, lo, w) * depthWorld / max(nv, 0.3);
    }
    // Bevels: the slope of the height field tilts the normal, lit from a
    // fixed high light, so brick edges facing up catch light and edges facing
    // down fall into shade -- the cue that makes each brick read as a block.
    vec2 e = exp2(lod) / size;
    float sx = trPxDepth(hit + vec2(e.x, 0.0), layer, lod, base) - trPxDepth(hit - vec2(e.x, 0.0), layer, lod, base);
    float sy = trPxDepth(hit + vec2(0.0, e.y), layer, lod, base) - trPxDepth(hit - vec2(0.0, e.y), layer, lod, base);
    vec3 grad = gu * (sx / (2.0 * e.x)) + gv * (sy / (2.0 * e.y));
    vec3 n = normalize(N + grad * bevelDepth);
    vec3 L = normalize(vec3(0.35, -0.85, 0.4));   // y is down
    shade = clamp(1.0 + uParallax.w * 2.5 * (dot(n, L) - dot(N, L)), 0.5, 1.5);
    // For the scene's own lights after the fetch.
    trPxLive = true;
    trPxN = N; trPxBump = grad * bevelDepth;
    trPxGu = gu; trPxGv = gv; trPxHit = hit;
    trPxLayer = layer; trPxLod = lod; trPxBase = base;
    trPxH0 = trPxDepth(hit, layer, lod, base);
    trPxShadowDepth = bevelDepth;
    // Soft darkening: how enclosed the hit is (built at load), else its depth.
    trPxCavity = (uParallaxMap.x > 0.5
        ? textureLod(sParallaxHeight, vec3(hit, layer), max(lod - uParallaxMap.y, 0.0)).b * max(trPxInnerK, trPxOutlineK)
        : sink) * fade;
    // The same high light throws soft shadows into the grooves, so the baked
    // room lighting gets them too.
    shade *= 1.0 - 0.55 * min(uParallax.w * 2.0, 1.0) * (1.0 - trPxShadow(L));
    trPxView = v; trPxNormal = n;
    // Wet near the waterline: a band above the nearest water level (y is
    // down), patchy, nothing under water. Darker, with glints that favour the
    // bevelled brick edges.
    if (uParallaxWet.z > 0.0) {
        vec3 wp = vPos + vec3(uViewMatrix[0].w, uViewMatrix[1].w, uViewMatrix[2].w);
        float above = uParallaxWet.x - wp.y;
        float patchy = 0.75 + 0.25 * sin(wp.x * 0.011 + sin(wp.z * 0.007) * 2.0) * sin(wp.z * 0.013);
        trPxWet = above < -8.0 ? 0.0 : (1.0 - smoothstep(uParallaxWet.y * 0.35, uParallaxWet.y, above)) * patchy * fade;
        if (trPxWet > 0.0) {
            float edge = clamp(length(grad * bevelDepth) * 2.0, 0.0, 1.0);
            float fresnel = pow(1.0 - max(dot(n, v), 0.0), 5.0);
            trPxGlint = trPxWet * uParallaxWet.z * (trPxWetSpec(L) * mix(0.25, 1.0, edge) * 0.9 + fresnel * 0.08);
        }
    }
    return hit;
}
)GLSL";
}

// --- the depth map built once per texture page ---------------------------------
//
// One pass per layer, at a quarter of the page's resolution (the parallax
// never reads finer than its mip 2). A texel is deep when, along some
// direction, both sides within a few texels are brighter -- a black top-hat
// per direction, so thin dark lines (mortar, plank gaps, cracks) sink and
// brick faces, painted shading and large dark areas stay flat. Lines beat
// blobs: the depth is the strongest direction minus half the weakest, so a
// pore (dark in every direction) gets half what a line does.
constexpr int kGeneratorScaleLog2 = 2;

inline const char* GeneratorVertex() {
    return R"GLSL(#version 150
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
}

// Two targets: fragColor (detail, outline, cavity) and fragMaterial (brick,
// rock, smooth, decal), bound to outputs 0 and 1 before linking.
inline const char* GeneratorFragment() {
    return R"GLSL(#version 150
uniform sampler2DArray sSource;
uniform vec4 uGen;   // layer, source mip read, 1/width, 1/height (of the output)
out vec4 fragColor;
out vec4 fragMaterial;
const vec3 kLuma = vec3(0.299, 0.587, 0.114);
float lumaAt(vec2 uv) {
    vec4 t = textureLod(sSource, vec3(uv, uGen.x), uGen.y);
    return t.a < 0.5 ? -1.0 : dot(t.rgb, kLuma);   // cut-outs never count as bright
}
vec3 colourAt(vec2 uv, float lod) { return textureLod(sSource, vec3(uv, uGen.x), uGen.y + lod).rgb; }
void main() {
    vec2 texel = uGen.zw;
    vec2 uv = gl_FragCoord.xy * texel;
    vec4 c = textureLod(sSource, vec3(uv, uGen.x), uGen.y);
    if (c.a < 0.5) { fragColor = vec4(0.0); fragMaterial = vec4(0.0); return; }
    float l = dot(c.rgb, kLuma);
    vec3 meanRgb = colourAt(uv, 3.0);
    float mean = max(dot(meanRgb, kLuma), 0.06);

    // Depth: per direction, brighter on both sides within reach = a valley.
    const vec2 dirs[4] = vec2[4](vec2(1.0, 0.0), vec2(0.0, 1.0), vec2(0.7071, 0.7071), vec2(0.7071, -0.7071));
    float strongest = 0.0, weakest = 1e3;
    for (int k = 0; k < 4; k++) {
        float a = l, b = l;
        for (int r = 1; r <= 5; r++) {
            a = max(a, lumaAt(uv + dirs[k] * texel * float(r)));
            b = max(b, lumaAt(uv - dirs[k] * texel * float(r)));
        }
        float v = max(min(a, b) - l, 0.0);
        strongest = max(strongest, v);
        weakest = min(weakest, v);
    }
    float valley = (strongest - 0.5 * weakest) / mean;
    // A little of the broad darkness too, so wide cracks and holes keep some depth.
    float dark = (mean - l) / mean;
    float broad = smoothstep(0.2, 0.7, dark);
    float detail = max(smoothstep(0.04, 0.32, valley), 0.3 * broad);
    // The outline grid: lines that are both clearly valleys and much darker
    // than the surface around them -- mortar, gaps between planks.
    // Mortar is not always near-black: grey mortar beside red brick counts.
    float outline = smoothstep(0.25, 0.5, valley) * smoothstep(0.18, 0.42, dark);

    // Cavity: how much of a ring around this texel stands brighter (higher),
    // so groove corners and narrow cracks darken softly and faces stay clear.
    float ring = 0.0;
    for (int k = 0; k < 12; k++) {
        float ang = float(k) * 0.5235988;
        vec2 o = vec2(cos(ang), sin(ang));
        float near = lumaAt(uv + o * texel * 2.0), far = lumaAt(uv + o * texel * 5.0);
        ring += max(near - l, 0.0) * 0.6 + max(far - l, 0.0) * 0.4;
    }
    float cavity = smoothstep(0.04, 0.35, ring / 12.0 / mean);

    // Bricks and stone blocks: an outline-dark texel within reach in all four
    // directions. Planks and beams run on past the reach along their length.
    float brick = 1.0;
    const vec2 axes[4] = vec2[4](vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0));
    for (int k = 0; k < 4; k++) {
        float found = 0.0;
        for (int r = 1; r <= 24; r++) {
            float n = lumaAt(uv + axes[k] * texel * float(r));
            if (n >= 0.0 && n < mean * 0.72) { found = 1.0; break; }
        }
        brick = min(brick, found);
    }

    // Texture character over a 5x5 neighbourhood: gradient
    // energy (busy vs smooth), coherence (one grain direction, as wood has, vs
    // none, as rock has) and colour variety (several hues = something painted).
    // Decals: colour that does not follow brightness. Brick and mortar, wood
    // grain and rock change hue with light and dark; a painted sign has
    // different hues at similar brightness. Fit chroma = a + b * luma over the
    // neighbourhood and keep what the fit cannot explain.
    float jxx = 0.0, jyy = 0.0, jxy = 0.0;
    float sl = 0.0, sll = 0.0;
    vec3 sc = vec3(0.0), scc = vec3(0.0), scl = vec3(0.0);
    for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) {
        vec2 q = uv + vec2(float(i), float(j)) * texel * 2.0;
        float gx = dot(colourAt(q + vec2(texel.x, 0.0), 0.0) - colourAt(q - vec2(texel.x, 0.0), 0.0), kLuma);
        float gy = dot(colourAt(q + vec2(0.0, texel.y), 0.0) - colourAt(q - vec2(0.0, texel.y), 0.0), kLuma);
        jxx += gx * gx; jyy += gy * gy; jxy += gx * gy;
        vec3 qc = colourAt(q, 0.0);
        float ql = dot(qc, kLuma);
        vec3 ch = qc - ql;
        sl += ql; sll += ql * ql; sc += ch; scc += ch * ch; scl += ch * ql;
    }
    float energy = (jxx + jyy) / 25.0 / (mean * mean);
    float coherence = sqrt((jxx - jyy) * (jxx - jyy) + 4.0 * jxy * jxy) / max(jxx + jyy, 1e-6);
    float varL = max(sll / 25.0 - (sl / 25.0) * (sl / 25.0), 1e-5);
    vec3 varC = max(scc / 25.0 - (sc / 25.0) * (sc / 25.0), vec3(0.0));
    vec3 covCL = scl / 25.0 - (sc / 25.0) * (sl / 25.0);
    vec3 unexplained = max(varC - covCL * covCL / varL, vec3(0.0));
    // Strict: only strong, bright, clearly painted colour (dark textures must
    // not count just because their mean is small).
    float decal = smoothstep(0.22, 0.38, sqrt(unexplained.r + unexplained.g + unexplained.b) / max(mean, 0.25));
    float smoothness = (1.0 - smoothstep(0.004, 0.02, energy)) * (1.0 - brick);
    float rock = smoothstep(0.02, 0.07, energy) * (1.0 - smoothstep(0.35, 0.65, coherence)) * (1.0 - brick) * (1.0 - decal);

    fragColor = vec4(detail, outline, cavity, 1.0);
    fragMaterial = vec4(brick, rock, smoothness, decal);
}
)GLSL";
}

inline bool Patch(std::string& fragment) {
    if (!Eligible(fragment)) return false;
    std::string f = fragment;
    bool effects = false;
    const auto fetch = FindFetch(f, effects);
    const std::string old = effects ? kFetchEffects : kFetchNative;
    std::string code =
        "        vec2 trPxGx = dFdx(uv), trPxGy = dFdy(uv);\n"
        "        vec3 trPxDx = dFdx(vPos), trPxDy = dFdy(vPos);\n"
        "        float trPxSink = 0.0, trPxShade = 1.0;\n";
    if (effects) {
        // Special effect layers (fire, glowing strips, bubbles) stay flat and
        // keep their own fetch.
        code +=
        "        if (vEnhancedEffect == 0) {\n"
        "            uv = trParallax(uv, vLayer, trPxGx, trPxGy, trPxDx, trPxDy, trPxSink, trPxShade);\n"
        "            d = textureGrad(sTex0, vec3(uv.xy, vLayer), trPxGx, trPxGy);\n"
        "        } else {\n"
        "            d = enhancedEffectTexture(sTex0, vec3(uv.xy, vLayer));\n"
        "        }\n";
    } else {
        code +=
        "        uv = trParallax(uv, vLayer, trPxGx, trPxGy, trPxDx, trPxDy, trPxSink, trPxShade);\n"
        "        d = textureGrad(sTex0, vec3(uv.xy, vLayer), trPxGx, trPxGy);\n";
    }
    code +=
        "        d.xyz *= (1.0 - min(uParallax.w * 1.5 * trPxCavity, 0.6)) * trPxShade * (1.0 - 0.18 * trPxWet);\n"
        // Dynamic lights (GetLight) see the tilted normal, so bricks catch a
        // flare on the side facing it; the strongest one also casts shadows.
        "        int trPxLight = -1;\n"
        "        float trPxLightShadow = 1.0;\n"
        "        if (trPxLive) {\n"
        "            normal = normalize(normal + trPxBump * sign(dot(normal, trPxN)));\n"
        "            trPxLight = trPxStrongestLight(vPos);\n"
        "            if (trPxLight > 0) {\n"
        "                trPxLightShadow = mix(1.0, trPxShadow(normalize(uLightPos[trPxLight].xyz - vPos)),\n"
        "                                      min(uParallax.w * 2.5, 1.0));\n"
        "                if (trPxWet > 0.0)\n"
        "                    trPxGlint += trPxWet * uParallaxWet.z * trPxLightShadow *\n"
        "                        trPxWetSpec(normalize(uLightPos[trPxLight].xyz - vPos)) * 1.5;\n"
        "            }\n"
        "        }\n"
        "        gl_FragDepth = trPxFragDepth();";
    f.replace(fetch, old.size(), code);
    // The glint rides on the final lighting, so it is as bright as the spot.
    // The final lighting line: TR1-3's brightness curve, or TR4-5's.
    std::string lit = "    d.xyz *= (pow(max((light), vec3(0.0, 0.0, 0.0)), uBrightness.xxx) + (light) * (1.0 - uBrightness.x) * 2.0) * 2.0; ";
    if (f.find(lit) == std::string::npos) lit = "    d.xyz *= light * 2.0;";
    const auto litAt = f.find(lit);
    if (litAt != std::string::npos && f.find(lit, litAt + 1) == std::string::npos)
        f.insert(litAt + lit.size(), "\n    d.xyz += trPxGlint * clamp(dot(light, vec3(0.333)) * 2.0 + 0.15, 0.0, 1.5);"
                                     "\n    if (trPxDebug.x >= 0.0) d.xyz = mix(d.xyz, trPxDebug * 0.55, 0.8);");
    // Conservative depth keeps early depth testing where the driver has it:
    // the hit only ever moves away from the eye.
    const auto firstLine = f.find('\n');
    if (f.compare(0, 8, "#version") == 0 && firstLine != std::string::npos)
        f.insert(firstLine + 1, "#extension GL_ARB_conservative_depth : enable\n");
    // Optional: shaders without dynamic lights only get the static shadows.
    const std::string loop = "        light += uLightCol[i].xyz * GetLight(i, pos, normal);";
    const auto at = f.find(loop);
    if (at != std::string::npos && f.find(loop, at + 1) == std::string::npos)
        f.replace(at, loop.size(),
            "        light += uLightCol[i].xyz * GetLight(i, pos, normal) * (i == trPxLight ? trPxLightShadow : 1.0);");
    f.insert(f.find("void main()"), std::string(
        "\n#ifdef GL_ARB_conservative_depth\n"
        "layout(depth_greater) out float gl_FragDepth;\n"
        "#endif\n") + HelperSource());
    fragment = std::move(f);
    return true;
}

// --- objects: doors, crates, push-blocks, statues ---------------------------------
//
// The HD model shaders draw Lara and creatures too, so their parallax is
// switched per draw (uParallaxItem.x); off, the native fetch runs unchanged.
constexpr const char* kItemFetchNative = "    vec4 d = texture(sTex0, vec3(vTexCoord.xy.xy, vLayer));";
constexpr const char* kItemFetchEffects = "    vec4 d = enhancedEffectTexture(sTex0, vec3(vTexCoord.xy.xy, vLayer));";
// TR4-5: d is declared first ("    vec4 d;"), then assigned.
constexpr const char* kItemFetchAssign = "        d = texture(sTex0, vec3(vTexCoord.xy.xy, vLayer));";
constexpr const char* kItemNormal = "    vec3 normal = normalize(vNormal);";
constexpr const char* kItemLoop = "        l += uLightCol[i].xyz * GetLight(i, pos, normal);";

inline bool PatchItem(std::string& fragment) {
    if (fragment.find("uParallax") != std::string::npos || fragment.find("in vec3 vPos;") == std::string::npos ||
        fragment.find("in float vLayer;") == std::string::npos ||
        fragment.find("uniform sampler2DArray sTex0;") == std::string::npos ||
        fragment.find("uniform vec4 uLightPos[") == std::string::npos) return false;
    bool effects = false, declared = false;
    size_t fetch = std::string::npos;
    std::string old;
    for (int k = 0; k < 3 && fetch == std::string::npos; ++k) {
        const char* anchor = k == 0 ? kItemFetchNative : k == 1 ? kItemFetchEffects : kItemFetchAssign;
        const auto at = fragment.find(anchor);
        if (at != std::string::npos && fragment.find(anchor, at + 1) == std::string::npos) {
            fetch = at; effects = k == 1; declared = k == 2; old = anchor;
        }
    }
    if (declared && fragment.find("    vec4 d;\n" + old) == std::string::npos) return false;
    const auto main = fragment.find("void main()");
    if (fetch == std::string::npos || main == std::string::npos || main > fetch) return false;
    const auto normal = fragment.find(kItemNormal, fetch);
    if (normal == std::string::npos || fragment.find(kItemNormal, normal + 1) != std::string::npos) return false;
    std::string f = fragment;
    // The normal first (it comes later in the source, so earlier offsets hold).
    f.insert(normal + std::string(kItemNormal).size(),
        "\n    int trPxLight = -1;\n"
        "    float trPxLightShadow = 1.0;\n"
        "    if (trPxLive) {\n"
        "        normal = normalize(normal + trPxBump * sign(dot(normal, trPxN)));\n"
        "        trPxLight = trPxStrongestLight(vPos);\n"
        "        if (trPxLight > 0)\n"
        "            trPxLightShadow = mix(1.0, trPxShadow(normalize(uLightPos[trPxLight].xyz - vPos)),\n"
        "                                  min(uParallax.w * 2.5, 1.0));\n"
        "    }");
    std::string code =
        "    vec2 trPxUv = vTexCoord.xy;\n"
        "    vec2 trPxGx = dFdx(trPxUv), trPxGy = dFdy(trPxUv);\n"
        "    vec3 trPxDx = dFdx(vPos), trPxDy = dFdy(vPos);\n"
        "    float trPxSink = 0.0, trPxShade = 1.0;\n";
    if (!declared) code += "    vec4 d;\n";
    code += effects ? "    if (uParallaxItem.x > 0.5 && vEnhancedEffect == 0) {\n" : "    if (uParallaxItem.x > 0.5) {\n";
    code +=
        "        trPxUv = trParallax(trPxUv, vLayer, trPxGx, trPxGy, trPxDx, trPxDy, trPxSink, trPxShade);\n"
        "        d = textureGrad(sTex0, vec3(trPxUv, vLayer), trPxGx, trPxGy);\n"
        "        d.xyz *= (1.0 - min(uParallax.w * 1.5 * trPxCavity, 0.6)) * trPxShade * (1.0 - 0.18 * trPxWet);\n"
        "        if (trPxDebug.x >= 0.0) d.xyz = mix(d.xyz, trPxDebug * 0.8, 0.8);\n"
        "    } else {\n"
        "        d = " + std::string(effects ? "enhancedEffectTexture" : "texture") + "(sTex0, vec3(vTexCoord.xy.xy, vLayer));\n"
        "    }";
    f.replace(fetch, old.size(), code);
    const auto loop = f.find(kItemLoop);
    if (loop != std::string::npos && f.find(kItemLoop, loop + 1) == std::string::npos)
        f.replace(loop, std::string(kItemLoop).size(),
            "        l += uLightCol[i].xyz * GetLight(i, pos, normal) * (i == trPxLight ? trPxLightShadow : 1.0);");
    f.insert(f.find("void main()"), HelperSource());
    fragment = std::move(f);
    return true;
}

} // namespace tr::parallax
