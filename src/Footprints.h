#pragma once
// Lara's shoe prints in snow: when a foot has been put down, and how a print
// fades. Independent of the game so it can be unit tested. World units, Y down.
#include "BulletDecalMath.h"
#include <vector>

namespace tr::bulletdecals {

// The boot, from the game's own foot mesh: the sole is 55 below the ankle and
// reaches from 26 behind it to 94 in front.
constexpr float kBootCentre=34,kBootHalfLength=66,kBootHalfWidth=29;
constexpr float kFootDown=76;   // ankle above the floor: standing 55, running 68

struct FootStep {
    bool have=false,lifted=false,printed=false;
    Vec3 anchor{},last{},lastToe{};
    double since=0,time=0;
    static float Flat(Vec3 a) { return std::sqrt(a.x*a.x+a.z*a.z); }
    // The feet now come from somewhere else (first/third person): wait and see.
    void Interrupt() { have=false; }
    // True when this foot has just been planted somewhere new. `toe` is level
    // and of unit length; `above` is the ankle's height over the floor.
    bool Update(Vec3 ankle,Vec3 toe,float above,double now,float unitsPerMetre) {
        if(!have || now<time || now-time>.5) { have=true;lifted=false;anchor=ankle;since=now; }
        time=now;
        if(above>kFootDown) { lifted=true;anchor=ankle;since=now;return false; }
        if(Flat(ankle-anchor)>.05f*unitsPerMetre) { anchor=ankle;since=now; }
        // A foot that never left the ground (a shuffle, a slide) must rest first.
        if(now-since<(lifted ? .045 : .25)) return false;
        lifted=false;
        if(printed && Flat(ankle-last)<.1f*unitsPerMetre && std::fabs(ankle.y-last.y)<64 && Dot(toe,lastToe)>.9f) return false;
        printed=true;last=ankle;lastToe=toe;
        return true;
    }
};

struct Print {
    Surface surface;
    Vec3 u,v;            // half axes: across the boot (outward), along it to the toe
    int16_t room=-1;
    double born=0;
};

// The oldest first. New prints trample what is under them.
struct PrintTrail {
    static constexpr int kMax=256;
    std::vector<Print> items;
    void Clear() { items.clear(); }
    void Add(const Print& p) {
        const float reach=.55f*Length(p.v);
        items.erase(std::remove_if(items.begin(),items.end(),[&](const Print& q) { return Length(q.surface.point-p.surface.point)<reach; }),items.end());
        if(int(items.size())>=kMax) items.erase(items.begin());
        items.push_back(p);
    }
    void Expire(double now,double seconds) {
        while(!items.empty() && now-items.front().born>=seconds) items.erase(items.begin());
    }
    // 1 fresh .. 0 gone: slowly with age, and early only when the trail is full.
    float Strength(int i,double now,double seconds) const {
        const float t=std::clamp(float((now-items[size_t(i)].born)/seconds),0.f,1.f);
        const float age=t<.1f ? 1.f : 1-(t-.1f)/.9f;
        const float room=float(i+1+kMax-int(items.size()))/48.f;
        return std::min(age,std::min(room,1.f));
    }
};

// A boot on `s`, its ankle at `ankle`. The left boot is the right one mirrored.
inline bool MakePrint(const Surface& s,Vec3 toe,bool left,int16_t room,double now,Print& out) {
    Vec3 along=toe-s.normal*Dot(toe,s.normal);
    if(s.normal.y>-.7f || !Normalize(along)) return false;
    Vec3 across=Cross(along,s.normal);
    if(!Normalize(across)) return false;
    out.surface=s;out.surface.point=s.point+along*kBootCentre;
    out.u=across*(left ? -2*kBootHalfWidth : 2*kBootHalfWidth);out.v=along*(kBootHalfLength/.8f);
    out.room=room;out.born=now;
    return true;
}
// Packed for the shader: where the light falls from, in the boot's own axes (64
// steps), and the strength.
inline float PrintSeed(const Print& p,float strength) {
    const Vec3 light{.6f,0,.8f};
    float a=std::atan2(Dot(light,p.v)/Length(p.v),Dot(light,p.u)/Length(p.u))/6.2831853f;
    if(a<0) a+=1;
    return 40.f+(float(int(a*64)%64)+.01f+std::clamp(strength,0.f,1.f)*.98f)/6.5f;
}

// SnowMap.inl: tiles sorted by x then z, 8x8 masks, heights in steps of 256.
template<class Tile>
bool SnowAt(const Tile* tiles,int count,const uint64_t* masks,Vec3 p) {
    const int x=int(p.x)>>10,z=int(p.z)>>10,cell=((int(p.z)&1023)>>7)*8+((int(p.x)&1023)>>7);
    auto before=[](const Tile& t,int key) { return int(t.x)*256+t.z<key; };
    for(const Tile* t=std::lower_bound(tiles,tiles+count,x*256+z,before);t!=tiles+count && t->x==x && t->z==z;++t)
        if(std::fabs(p.y-float(t->y)*256)<=400 && (masks[t->mask]>>cell&1)) return true;
    return false;
}

} // namespace tr::bulletdecals
