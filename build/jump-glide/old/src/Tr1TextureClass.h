#pragma once
// Tr1TextureClass.h -- the material class of every HD texture TR1's rooms use
// (1\TEX\<id>.DDS), picked by hand by looking at each one. Parallax uses it in
// place of its own guess (ParallaxShader.h, the depth map generator).
//
// The table is from tr1-remastered-remastered (src/rock_tex.h), used under its
// MIT licence:
//
//   MIT License
//
//   Copyright (c) 2026 linerec
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy
//   of this software and associated documentation files (the "Software"), to deal
//   in the Software without restriction, including without limitation the rights
//   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all
//   copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
//   SOFTWARE.
//
// Its original notes: index = texture id, '-' = not used by any room.
//   N none (water, lava, fire, sky, paintings)   R natural rock     G ground (soil, gravel, grass)
//   S snow and sand                               M masonry, bricks, old plaster (Lara's own plaster is an O)
//   O carvings, wood, metal, gold, tiles, paint   P plants           F Atlantis flesh
// Textures above 739 that the remastered rooms use are listed as ranges; any
// other above 739 is an O. Here '-' means "not known": parallax keeps its own guess.

#include <string>

namespace tr::tr1tex {

constexpr int kTextureCount = 740;
constexpr const char* kTextureClass =
    "OPNONNNNNNNNNOOOOOOOMOMOOONNNNOOONONOOOOOOOOOOOOOOOOOOOOOOOOPPOOSRRRRRRRRRMSSSSSRGMOMSPPPPPPRMRRRRRM"
    "MMMMMMGMMOPOOMMMPMMMMMOOOOMOOMMRRRGRMGOPPPPPPOOOMMOOOMMMOONNNNGMGMOOOOOOOMOOOOOMROOMOOOOOOMOOMMRRRRG"
    "GGNNNNGGRRMMMRPPPPPRRROOOOOOOOOGGRRRRRGGGRRRGGGGOOOOOONNOOO--SMMMMMMMMMMMOMMOGOMMMOOMOOOOOMOMOOOMOOO"
    "OMMMOOOOOOOOOOOOMMMMMMOOMGGGMMORRRRRMOOOOOOGOMOOOGPPMOOOOOOOOMMOOOMMMMMMMMMOMMMMMMMMMMMMMMOMGMMMOOOO"
    "OMMMMOMMMMOMMMRRGMMMOOMORRRRRRRSMOOOOOOSSSSSSRRSRMOMMONOOMSMMOOMOOOMOOROOPPOOOOOOOOOOOOOOOOMMOOOOOPP"
    "OOOMROOOM---SOOOMSSSRRRRRRRGOOGNOOGGNOOONOOOONNNNNNNNNNNNNNNNOMMMOOOOOONOMOMMMMMMMOGMOMMOO--O--OOMOO"
    "OOOFOFFOFFFNNNNNNNNNOOOFFOOFROFFFFOFRROOFRFRFGGNNOMNNNN-RNONOOMONRMNOONOSSRNOONPOOOOOORNOOOOOOONOOOR"
    "OOORRSMOOMOORRROOOOOOOOOOOOMOOMSOOMOOFFO"
    ;

struct TextureRange { unsigned short from, to; char cls; };
constexpr TextureRange kMoreTextures[] = {
    {800, 800, 'N'}, {803, 803, 'N'}, {804, 804, 'P'}, {807, 811, 'P'}, {813, 814, 'P'}, {816, 816, 'P'},
    {817, 828, 'N'}, {829, 829, 'P'}, {833, 833, 'P'}, {835, 835, 'P'}, {839, 839, 'N'}, {842, 853, 'N'},
    {861, 861, 'N'}, {862, 862, 'R'}, {863, 865, 'N'}, {866, 867, 'P'}, {870, 870, 'F'}, {971, 982, 'N'},
    {990, 990, 'N'}, {991, 992, 'M'}, {993, 993, 'P'}, {994, 995, 'N'}, {997, 999, 'N'}, {1000, 1002, 'S'},
    {1003, 1003, 'R'}, {1004, 1005, 'S'}, {1006, 1006, 'N'}, {1008, 1008, 'F'}, {1100, 1100, 'M'}, {1102, 1102, 'M'},
    {1104, 1105, 'M'}, {1106, 1106, 'P'}, {1109, 1112, 'M'}, {1115, 1116, 'N'}, {1118, 1118, 'N'}, {1119, 1120, 'M'},
    {1133, 1133, 'M'}, {1135, 1135, 'M'}, {1137, 1137, 'M'}, {1138, 1138, 'N'}, {1140, 1141, 'P'}, {1147, 1147, 'N'},
    {1149, 1149, 'N'}, {1151, 1151, 'P'}, {1159, 1187, 'N'}, {1188, 1188, 'S'}, {1189, 1190, 'R'}, {1191, 1194, 'N'},
    {1195, 1198, 'M'}, {1202, 1202, 'M'}, {1207, 1210, 'R'}, {1211, 1212, 'P'}, {1215, 1215, 'P'}, {2000, 2048, 'N'},
    {2049, 2052, 'F'}, {2053, 2053, 'N'}, {3021, 3021, 'P'}, {3023, 3023, 'P'}, {3026, 3026, 'M'}, {3028, 3028, 'M'},
    {3030, 3031, 'M'}, {3032, 3032, 'P'}, {3033, 3034, 'M'}, {3037, 3037, 'M'}, {3040, 3041, 'P'}, {3044, 3044, 'M'},
    {3046, 3047, 'P'}, {3048, 3048, 'M'},
    {6100, 6102, 'M'}, {6108, 6108, 'M'},
    {7039, 7039, 'P'}, {7065, 7066, 'N'}, {7068, 7068, 'N'}, {7508, 7510, 'P'}, {7513, 7514, 'R'},
};

// The class letter of texture `id`, or '-' when not known.
inline char ClassOf(int id) {
    if (id < 0) return '-';
    if (id < kTextureCount) return kTextureClass[id];
    for (const auto& r : kMoreTextures) if (id >= r.from && id <= r.to) return r.cls;
    return 'O';
}

// The id of a TR1 room texture from the path the game loads, "...\1\TEX\<id>.DDS"
// (any case, either slash), or -1.
inline int IdFromPath(const char* path) {
    if (!path) return -1;
    std::string name(path);
    for (char& ch : name) { if (ch == '\\') ch = '/'; if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A'; }
    const auto slash = name.rfind('/');
    if (slash == std::string::npos) return -1;
    const bool inTex = (slash >= 6 && name.compare(slash - 6, 6, "/1/tex") == 0) ||
                       (slash == 5 && name.compare(0, 5, "1/tex") == 0);
    if (!inTex) return -1;
    const std::string file = name.substr(slash + 1);
    if (file.size() < 5 || file.compare(file.size() - 4, 4, ".dds") != 0) return -1;
    int id = 0;
    for (size_t i = 0; i + 4 < file.size(); ++i) {
        if (file[i] < '0' || file[i] > '9') return -1;
        id = id * 10 + (file[i] - '0');
        if (id > 100000) return -1;
    }
    return id;
}

} // namespace tr::tr1tex
