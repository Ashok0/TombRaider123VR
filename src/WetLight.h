#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// How strongly the water on Lara shows in the light that reaches her: 1 in
// daylight, falling to 0 in the dark. Same measure as wetLit in
// WetSkinShader.h, so the falling drips and the sheen on her fade together.
namespace tr::wetlight {
template<class T> T Read(const uint8_t* p,size_t at) { T v{};std::memcpy(&v,p+at,sizeof(v));return v; }

inline float Fade(float light) {
    if(!std::isfinite(light)) return 1.f;
    const float lit=std::clamp(light/.35f,0.f,1.f);
    return lit*(.5f+.5f*lit);
}

// The lighting the game keeps on her item, in world space: float cube[6][4],
// followed by LIGHT_HD[count] (40 bytes: +8 position, +20 point, +24 colour).
inline float Hd(const uint8_t* cube,const uint8_t* lights,int count,const float at[3]) {
    float sum=0;
    for(int side=0;side<6;++side) for(int c=0;c<3;++c) sum+=Read<float>(cube,size_t(side*16+c*4))/6.f;
    for(int i=0;i<count;++i) {
        const uint8_t* l=lights+i*40;
        const float point=i ? 1.f : Read<float>(l,20);
        float away=0;
        for(int c=0;c<3;++c) { const float d=Read<float>(l,size_t(8+c*4))-at[c];away+=d*d; }
        const float reach=1.f+point*(std::clamp((1024.f/6.f)*(1024.f/6.f)/std::max(away,1.f),0.f,2.f)-1.f);
        for(int c=0;c<3;++c) sum+=std::max(Read<float>(l,size_t(24+c*4)),0.f)*reach*.5f;
    }
    return sum/3.f;
}

// TR1-3 Classic graphics leave the above untouched and light her from her room:
// ROOM_INFO +64 darkness (0 bright .. 0x1fff black), +70 and +24 its lamps
// (LIGHT_INFO, 36 bytes). 0x1000 shows a texture as painted; half of that
// scale puts a normally lit Classic room at full strength.
inline float Classic(const uint8_t* room,bool tr3,const float at[3]) {
    const float ambient=float(0x1fff-std::clamp<int>(Read<int16_t>(room,64),0,0x1fff));
    const uint8_t* lamps=Read<const uint8_t*>(room,24);
    const int count=lamps ? std::clamp<int>(Read<int16_t>(room,70),0,256) : 0;
    float best=0;
    for(int i=0;i<count;++i) {
        const uint8_t* l=lamps+i*36;
        float away=0;
        for(int c=0;c<3;++c) { const float d=float(Read<int32_t>(l,size_t(c*4)))-at[c];away+=d*d; }
        float lamp=0;
        if(!tr3) { // intensity +12, falloff +16
            const float reach=float(Read<int32_t>(l,16));
            if(reach!=0) lamp=float(Read<int16_t>(l,12))*reach*reach/(away+reach*reach);
        } else if(Read<uint8_t>(l,27)) lamp=float(0x1000); // the sun
        else { // intensity +28, range +32 in quarter units
            const float range=float(Read<int32_t>(l,32))*4.f,d=std::sqrt(away);
            if(range>0 && d<range) lamp=float(Read<int32_t>(l,28))*(1.f-d/range);
        }
        best=std::max(best,lamp);
    }
    return (ambient+best*.5f)/float(0x1000)*.5f;
}
}
