#pragma once
#include <cstdlib>
#include <string>

namespace tr::handskin {
// Match the TR4/5 tracked-hand repair: skin the whole visible seam rigidly
// with the wrist, then trim the forearm side by its original hand weight.
// Shadow draws keep both arms in one pass: only the hand side becomes rigid,
// including HD helper bones. Visibility always uses the original weights.
inline bool Patch(std::string& vertex, std::string& fragment) {
    const std::string anchor="vec4 w = aColor;";
    const std::string main="void main()";
    const auto at=vertex.find(anchor);
    const auto fm=fragment.find(main);
    if (at==std::string::npos || vertex.find(main)==std::string::npos ||
        fm==std::string::npos || vertex.find("vec4 j = aLight;")==std::string::npos ||
        vertex.find("p.z += dot(uJoints[index[2] + 2], coord) * weight;")==std::string::npos ||
        vertex.find("index[3]")!=std::string::npos ||
        vertex.find("uTrackedHand")!=std::string::npos) return false;
    const auto brace=fragment.find('{',fm);
    if (brace==std::string::npos) return false;
    vertex.insert(at+anchor.size(),
        "\n    ivec3 handIndex = ivec3(j.xyz);\n"
        "    uint bodyBits = uint(uVisibleBody.x) | (uint(uVisibleBody.y) << 16u);\n"
        "    vVisibleBodyWeight = 0.0;\n"
        "    vBodyWristWeight = 0.0;\n"
        "    uint seamBits = uint(uBodyWristSeams.x) | (uint(uBodyWristSeams.y) << 16u);\n"
        "    for (int b = 0; b < 3; ++b) {\n"
        "        if (handIndex[b] >= 0 && handIndex[b] < 32 &&\n"
        "            (bodyBits & (1u << uint(handIndex[b]))) != 0u)\n"
        "            vVisibleBodyWeight += w[b];\n"
        "        if (handIndex[b] >= 0 && handIndex[b] < 32 &&\n"
        "            (seamBits & (1u << uint(handIndex[b]))) != 0u)\n"
        "            vBodyWristWeight += w[b];\n"
        "    }\n"
        "    if (uTrackedShadow.w > 0.5) {\n"
        "        uint wristBits = uint(uTrackedShadow.x) | (uint(uTrackedShadow.y) << 16u);\n"
        "        float wristWeight = 0.0;\n"
        "        float strongest = -1.0;\n"
        "        int wrist = 0;\n"
        "        for (int b = 0; b < 3; ++b) {\n"
        "            if (handIndex[b] >= 0 && handIndex[b] < 32 &&\n"
        "                (wristBits & (1u << uint(handIndex[b]))) != 0u) {\n"
        "                wristWeight += w[b];\n"
        "                if (w[b] > strongest) { strongest = w[b]; wrist = handIndex[b]; }\n"
        "            }\n"
        "        }\n"
        "        if (wristWeight >= 0.5) { j.xyz = vec3(float(wrist)); w.xyz = vec3(1.0, 0.0, 0.0); }\n"
        "    }\n"
        "    int handJoint = int(uTrackedHand.x);\n"
        "    vTrackedHandWeight = (handIndex.x == handJoint ? w.x : 0.0)\n"
        "                       + (handIndex.y == handJoint ? w.y : 0.0)\n"
        "                       + (handIndex.z == handJoint ? w.z : 0.0);\n"
        "    if (uTrackedHand.w > 0.5) {\n"
        "        j.xyz = vec3(float(handJoint));\n"
        "        w.xyz = vec3(1.0, 0.0, 0.0);\n"
        "    }\n");
    vertex.insert(vertex.find(main),
        "uniform vec4 uTrackedHand;\nout float vTrackedHandWeight;\n"
        "uniform vec4 uTrackedShadow;\n"
        "uniform vec4 uVisibleBody;\nout float vVisibleBodyWeight;\n"
        "uniform vec4 uBodyWristSeams;\nout float vBodyWristWeight;\n"
        "uniform vec4 uShotgunSlide;\nuniform vec4 uShotgunSlideRange[8];\n"
        "out float vShotgunSlideGlow;\n");
    // Shotgun pump slide: up to 16 vertex ranges (two per vec4) of the
    // right-hand gun mesh move in bind/model space before skinning. Off
    // (w=0) for every other draw. gl_VertexID needs GLSL 1.30+.
    const char* coordLine="vec4 coord = vec4(aCoord, 1.0);";
    const auto coordAt=vertex.find(coordLine);
    const auto versionAt=vertex.find("#version");
    const int version=versionAt==std::string::npos ? 0 : std::atoi(vertex.c_str()+versionAt+8);
    // uShotgunSlide.w = 1 + flash strength: the excess tints the slide yellow.
    if (version>=130 && coordAt!=std::string::npos && vertex.find(coordLine,coordAt+1)==std::string::npos)
        vertex.insert(coordAt+std::char_traits<char>::length(coordLine),
            "\n    vShotgunSlideGlow = 0.0;\n"
            "    if (uShotgunSlide.w > 0.5) {\n"
            "        for (int r = 0; r < 8; ++r) {\n"
            "            vec4 g = uShotgunSlideRange[r];\n"
            "            if ((gl_VertexID >= int(g.x) && gl_VertexID <= int(g.y)) ||\n"
            "                (gl_VertexID >= int(g.z) && gl_VertexID <= int(g.w))) {\n"
            "                coord.xyz += uShotgunSlide.xyz;\n"
            "                vShotgunSlideGlow = uShotgunSlide.w - 1.0;\n"
            "                break;\n"
            "            }\n"
            "        }\n"
            "    }\n");
    else
        vertex.insert(vertex.find(anchor)+anchor.size(),"\n    vShotgunSlideGlow = 0.0;\n");
    // Lara's fragment shader ends with "fragColor = d;" (see WetSkinShader.h).
    // Without exactly one such line the flash is skipped; the slide still works.
    const std::string finish="fragColor = d;";
    const auto finishAt=fragment.find(finish);
    if (finishAt!=std::string::npos && finishAt==fragment.rfind(finish) &&
        fragment.find("vec4 d =")!=std::string::npos)
        fragment.insert(finishAt,
            "if (vShotgunSlideGlow > 0.001) d.rgb = mix(d.rgb, vec3(1.0, 0.82, 0.08), clamp(vShotgunSlideGlow, 0.0, 1.0));\n    ");
    fragment.insert(brace+1,
        "\n    if (uTrackedHand.w > 0.5 && vTrackedHandWeight < 0.5) discard;\n"
        "    if (uVisibleBody.w > 0.5 && vVisibleBodyWeight < 0.5 && !(vBodyWristWeight > 0.0 && vVisibleBodyWeight > 0.0)) discard;\n");
    fragment.insert(fm,"uniform vec4 uTrackedHand;\nin float vTrackedHandWeight;\n"
        "uniform vec4 uVisibleBody;\nin float vVisibleBodyWeight;\nin float vBodyWristWeight;\n"
        "in float vShotgunSlideGlow;\n");
    return true;
}
} // namespace tr::handskin
