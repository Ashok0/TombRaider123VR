#pragma once
// Bullet-hole placement, independent of the game so it can be unit tested.
//
// The game reports a bullet striking room geometry through
// TriggerRicochetSpark(..., 8, 0), at a point pulled back 1/32 of the shot
// length toward the shooter. Room geometry is described only by a "solid"
// query (inside a wall sector, below the floor or above the ceiling), so the
// exact surface point and its normal are recovered by probing that query.
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace tr::bulletdecals {

struct Vec3 { float x=0,y=0,z=0; };
inline Vec3 operator+(Vec3 a,Vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec3 operator-(Vec3 a,Vec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec3 operator*(Vec3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
inline float Dot(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Vec3 Cross(Vec3 a,Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline float Length(Vec3 a) { return std::sqrt(Dot(a,a)); }
inline bool Finite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
inline bool Normalize(Vec3& a) {
    const float l=Length(a);
    if(!std::isfinite(l) || l<1e-6f) return false;
    a=a*(1/l);return true;
}

struct Surface { Vec3 point,normal; };

// The first surface from `pulled` along the unit vector `dir`, within `range`.
// Solid(Vec3) -> bool. World units; Y is down (TR convention).
template<class Solid>
bool LocateAlong(Vec3 pulled,Vec3 dir,float range,Solid solid,Surface& out) {
    Vec3 open=pulled;
    if(solid(open)) {
        bool found=false;
        for(float back=8;back<=64;back+=8) if(!solid(pulled-dir*back)) { open=pulled-dir*back;found=true;break; }
        if(!found) return false;
    }
    constexpr float step=8;
    Vec3 hit{};bool struck=false;
    for(float t=step;t<=range;t+=step) {
        const Vec3 p=open+dir*step;
        if(solid(p)) { hit=p;struck=true;break; }
        open=p;
    }
    if(!struck) return false;
    for(int i=0;i<5;++i) {
        const Vec3 mid=(open+hit)*.5f;
        if(solid(mid)) hit=mid;else open=mid;
    }
    // Axis probes: the normal points from the solid side to the open side.
    constexpr float k=16;
    const Vec3 axes[3]={{1,0,0},{0,1,0},{0,0,1}};
    Vec3 normal{};
    for(const auto& a:axes) {
        const float plus=solid(open+a*k) ? 1.f : 0.f,minus=solid(open-a*k) ? 1.f : 0.f;
        normal=normal-a*(plus-minus);
    }
    if(!Normalize(normal)) normal=dir*-1.f;
    // Floors and ceilings can be sloped: fit the actual surface height.
    const bool floor=normal.y<-.7f,ceiling=normal.y>.7f;
    if(floor || ceiling) {
        auto surfaceY=[&](float x,float z,float& y) {
            // Start on the open side and walk toward the surface.
            const float toward=floor ? 1.f : -1.f;
            Vec3 a{x,open.y-toward*96,z};
            if(solid(a)) return false;
            Vec3 b=a;bool found=false;
            for(int i=0;i<32;++i) { b.y+=toward*8;if(solid(b)) { found=true;break; } a=b; }
            if(!found) return false;
            for(int i=0;i<5;++i) { Vec3 m=(a+b)*.5f;if(solid(m)) b=m;else a=m; }
            y=(a.y+b.y)*.5f;return true;
        };
        float px,mx,pz,mz;
        if(surfaceY(open.x+32,open.z,px) && surfaceY(open.x-32,open.z,mx) &&
           surfaceY(open.x,open.z+32,pz) && surfaceY(open.x,open.z-32,mz)) {
            const float gx=(px-mx)/64,gz=(pz-mz)/64;
            Vec3 fitted=floor ? Vec3{gx,-1,gz} : Vec3{-gx,1,-gz};
            if(Normalize(fitted) && std::fabs(fitted.y)>.5f) normal=fitted;
        }
    }
    // A face we shot through from behind is not a visible surface.
    if(Dot(normal,dir)>-.05f) return false;
    out.point=(open+hit)*.5f;out.normal=normal;
    return true;
}

template<class Solid>
bool LocateSurface(Vec3 pulled,Vec3 source,Solid solid,Surface& out) {
    if(!Finite(pulled) || !Finite(source)) return false;
    Vec3 dir=pulled-source;
    const float length=Length(dir);
    if(!Normalize(dir)) return false;
    // The game's pull-back is length/32; allow for an estimated source.
    return LocateAlong(pulled,dir,std::clamp(length/31.f+96.f,48.f,2048.f),solid,out);
}

// A decal is still valid while solid geometry remains behind it and open
// space in front (doors that open, flipmaps and moved blocks remove it).
template<class Solid>
bool StillAttached(const Surface& s,Solid solid) {
    return solid(s.point-s.normal*12.f) && !solid(s.point+s.normal*12.f);
}

struct Decal {
    Surface surface;
    Vec3 u,v;       // in-plane half axes, world units
    int16_t room=-1;
    uint32_t seed=0;
    // Blood only.
    uint8_t stain=0;      // Stain
    float size=1;         // times u/v: how much later blood has enlarged it
    uint64_t born=0;      // ms; a pool spreads from here
};

// Orientation in the plane is varied per hole so repeats do not tile.
inline Decal MakeDecal(const Surface& s,float radius,int16_t room,uint32_t seed) {
    Decal d;d.surface=s;d.room=room;d.seed=seed;
    const Vec3 n=s.normal;
    Vec3 helper=std::fabs(n.y)<.9f ? Vec3{0,1,0} : Vec3{1,0,0};
    Vec3 a=Cross(helper,n);Normalize(a);
    Vec3 b=Cross(n,a);
    const float angle=float(seed%6283u)*.001f;
    const float c=std::cos(angle),si=std::sin(angle);
    d.u=(a*c+b*si)*radius;d.v=(b*c-a*si)*radius;
    return d;
}

// Fixed-capacity ring: the oldest hole is replaced first.
template<int Capacity>
struct DecalRing {
    Decal items[Capacity];
    int count=0,next=0;
    void Clear() { count=next=0; }
    void Add(const Decal& d,int limit) {
        limit=std::clamp(limit,1,Capacity);
        if(count>limit) { count=limit;next%=limit; }
        items[next]=d;next=(next+1)%limit;
        if(count<limit) ++count;
    }
    void RemoveAt(int i) {
        if(i<0 || i>=count) return;
        // Keep ring order simple: move the last live slot into the hole.
        items[i]=items[count-1];--count;
        next=count;
    }
};

// --- blood -----------------------------------------------------------------
enum Stain : uint8_t { kHole=0,kWallStain=1,kFloorStain=2,kPool=3 };

// Where the blood of one hit flies: on through the target along the shot, and
// two drops that fall with some of that motion. `random(i)` is 0..1.
constexpr int kBloodRays=3;
struct BloodRay { Vec3 dir;float range; };
template<class Random>
BloodRay BloodSpray(int i,Vec3 forward,Random random) {
    const Vec3 spread{random(0)-.5f,random(1)-.5f,random(2)-.5f};
    BloodRay ray;
    if(i==0) { ray.dir=forward+spread*.5f;ray.range=1100; }
    else { ray.dir=Vec3{forward.x,0,forward.z}*(.15f+.5f*random(3))+Vec3{spread.x*.5f,1,spread.z*.5f};ray.range=2048; }
    if(!Normalize(ray.dir)) ray.dir={0,1,0};
    return ray;
}

// A hit on blood that is already there enlarges that stain, so a long fight on
// one spot does not use up the limit or stack into black.
template<int Capacity>
bool JoinStain(DecalRing<Capacity>& ring,const Surface& s,float radius) {
    for(int i=0;i<ring.count;++i) {
        Decal& d=ring.items[i];
        const Vec3 delta=s.point-d.surface.point;
        const float off=Dot(delta,d.surface.normal),now=Length(d.u)*d.size;
        if(Dot(s.normal,d.surface.normal)<.9f || std::fabs(off)>24) continue;
        if(Length(delta-d.surface.normal*off)>.55f*std::max(now,radius)) continue;
        if(d.stain!=kPool) d.size=std::min(d.size*1.08f,1.8f);
        return true;
    }
    return false;
}

// A pool spreads quickly, then slows to its full size.
inline float PoolSpread(uint64_t ageMs) {
    const float t=std::min(float(ageMs)/12000.f,1.f);
    return .25f+.75f*(1-(1-t)*(1-t)*(1-t));
}

} // namespace tr::bulletdecals
