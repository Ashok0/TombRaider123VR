#pragma once
#include <cstdlib>
#include <string>

namespace tr::wetskin {
// Wet look for Lara's body after she leaves the water. uWetSkin holds a
// wetness per HD palette slot (36 slots, 4 per vec4), so only the parts that
// were in the water shine. All zero leaves every other draw unchanged.
// The fragment part is appended just before the final write, after the
// native lighting and fog. TR1-3 shaders carry 4 scene lights (TR4/5: 8);
// the count is read from the shader's own uLightPos declaration.
inline bool Patch(std::string& vertex,std::string& fragment) {
    const std::string finish="fragColor = d;";
    const std::string lights="uniform vec4 uLightPos[";
    if(vertex.find("uWetSkin")!=std::string::npos || fragment.find("uWetSkin")!=std::string::npos ||
       vertex.find("vec4 j = aLight;")==std::string::npos || vertex.find("index[3]")!=std::string::npos ||
       fragment.find("vec3 normal = normalize(vNormal);")==std::string::npos ||
       fragment.find("vec3 pos = vPos;")==std::string::npos ||
       fragment.find("in float vFog;")==std::string::npos ||
       fragment.find("vec3 getAmbient(vec3 n)")==std::string::npos ||
       fragment.find("uLightCol[")==std::string::npos ||
       fragment.find(finish)==std::string::npos || fragment.find(finish)!=fragment.rfind(finish)) return false;
    const auto declared=fragment.find(lights);
    if(declared==std::string::npos) return false;
    const int count=std::atoi(fragment.c_str()+declared+lights.size());
    if(count<1 || count>16) return false;
    const auto projection=vertex.find("gl_Position ="),vm=vertex.find("void main()"),fm=fragment.find("void main()");
    if(projection==std::string::npos || vm==std::string::npos || fm==std::string::npos) return false;
    vertex.insert(projection,
        "vWetSkin = 0.0;\n"
        "    for (int k=0;k<3;++k) {\n"
        "        int wetJoint=int(aLight[k]);\n"
        "        if (wetJoint>=0 && wetJoint<36) vWetSkin += aColor[k]*uWetSkin[wetJoint/4][wetJoint%4];\n"
        "    }\n    ");
    vertex.insert(vm,"uniform vec4 uWetSkin[9];\nout float vWetSkin;\n");
    fragment.insert(fragment.find(finish),std::string(R"GLSL(
    if (vWetSkin > 0.001) {
        float wet = clamp(vWetSkin, 0.0, 2.0) * vFog;
        vec3 wetN = normalize(vNormal);
        vec3 wetV = normalize(-vPos);
        if (dot(wetN, wetV) < 0.0) wetN = -wetN;
        float wetNV = max(dot(wetN, wetV), 0.0);
        // Soaked skin and cloth are darker and slightly more saturated.
        float wetLuma = dot(d.rgb, vec3(0.299, 0.587, 0.114));
        vec3 wetBase = max(mix(vec3(wetLuma), d.rgb, 1.15), vec3(0.0)) * 0.72;
        d.rgb = mix(d.rgb, wetBase, min(wet, 1.0));
        // A thin water film: tight highlights from the scene lights. TR1-3
        // lights fall off steeply, so keep a floor under the attenuation.
        vec3 wetSpec = vec3(0.0);
        // The light that really reaches her, without the floors below and from
        // every side, so it is even over the whole body.
        vec3 wetLight = (uAmbient[0].xyz + uAmbient[1].xyz + uAmbient[2].xyz +
                         uAmbient[3].xyz + uAmbient[4].xyz + uAmbient[5].xyz) / 6.0;
        for (int i = 0; i < )GLSL")+std::to_string(count)+R"GLSL(; i++) {
            float point = i == 0 ? uLightPos[0].w : 1.0;
            vec3 lv = uLightPos[i].xyz - vPos * point;
            float att = mix(1.0, clamp(((1024.0 / 6.0) * (1024.0 / 6.0)) / max(dot(lv, lv), 1.0), 0.35, 2.0), point);
            float reach = mix(1.0, clamp(((1024.0 / 6.0) * (1024.0 / 6.0)) / max(dot(lv, lv), 1.0), 0.0, 2.0), point);
            wetLight += max(uLightCol[i].xyz, vec3(0.0)) * reach * 0.5;
            lv = normalize(lv);
            vec3 h = normalize(lv + wetV);
            wetSpec += uLightCol[i].xyz * att * max(dot(wetN, lv), 0.0) * pow(max(dot(wetN, h), 0.0), 48.0);
        }
        // Overhead sky/ambient glint (y is down), so she shines in dim rooms too.
        vec3 wetAmb = getAmbient(wetN);
        float wetAmbL = max(dot(wetAmb, vec3(0.333)), 0.15);
        vec3 wetH = normalize(vec3(0.0, -1.0, 0.0) + wetV);
        float wetTop = pow(max(dot(wetN, wetH), 0.0), 32.0) * wetAmbL;
        // ...and a Fresnel sheen of the surroundings at grazing angles.
        float wetF = 0.02 + 0.3 * pow(1.0 - wetNV, 5.0);
        // TR1-3 ambient is often strongly tinted (blue rooms): reflect it half
        // desaturated so wet cloth does not take on a coloured glow.
        vec3 wetEnv = getAmbient(reflect(-wetV, wetN));
        wetEnv = mix(vec3(dot(wetEnv, vec3(0.333))), wetEnv, 0.5) * wetF;
        // A subtle film with a knee: up to 0.12 passes untouched and
        // only the excess is compressed (never past 0.24), so the occasional
        // hot spot under a bright or coloured light cannot wash cloth to white.
        // The film is mostly the colour of water, not of the light: keep only
        // a hint of the light/room tint, otherwise blue lights and rooms put a
        // blue glow on pale cloth (the training outfit). The knee works on the
        // film's brightness, so it cannot let one channel run away either.
        vec3 wetAdd = (wetSpec * 1.1 + vec3(wetTop) * 0.38 + wetEnv * 0.45) * wet;
        // Average and peak, not perceived luminance: luminance weighs blue at
        // only 0.114, so a strong blue light slipped under the knee and glowed.
        float wetAddA = dot(wetAdd, vec3(1.0 / 3.0));
        wetAdd = mix(vec3(wetAddA), wetAdd, 0.2);
        float wetAddM = max(wetAdd.r, max(wetAdd.g, wetAdd.b));
        float wetOver = max(wetAddM - 0.12, 0.0);
        float wetKnee = min(wetAddM, 0.12) + wetOver / (1.0 + wetOver / 0.12);
        // All of the above is tuned for a well lit Lara and has fixed floors. In
        // the dark the same film would outshine the skin under it and look like
        // plastic, so below that level it fades a little faster than the light.
        float wetLit = clamp(dot(wetLight, vec3(1.0 / 3.0)) / 0.35, 0.0, 1.0);
        wetLit *= 0.5 + 0.5 * wetLit;
        d.rgb += wetAdd * (wetKnee / max(wetAddM, 1e-4)) * wetLit;
    }
)GLSL");
    fragment.insert(fm,"in float vWetSkin;\n");
    return true;
}
} // namespace tr::wetskin
