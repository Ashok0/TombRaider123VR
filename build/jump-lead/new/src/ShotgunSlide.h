#pragma once
#include <algorithm>
#include <cmath>
#include "MotionGunMath.h"

namespace tr::motiongun {
// Deliberate pump gesture: a brief forward push of the left hand along the
// shotgun's barrel. Input is the left hand's position RELATIVE TO THE RIGHT
// HAND (translation only, metres), so aiming, wrist rotation, walking and
// moving the whole gun with both hands never count. Each sample is projected
// on the CURRENT barrel direction, so angled pushes count by their forward
// component (a 60 degree push needs twice the motion).
struct PumpGesture {
    static constexpr float Distance=.035f; // metres forward ...
    static constexpr float Window=.20f;    // ... within this many seconds
    static constexpr float Cooldown=.35f;  // one push = one pump
    struct Sample { double time; float p[3]; };
    Sample history[128]{};
    int count=0;
    double last=-1e9;

    void Reset() { count=0;last=-1e9; }
    bool Update(bool valid,const float rel[3],const float forward[3],double now) {
        if(!valid || !std::isfinite(rel[0]+rel[1]+rel[2]+forward[0]+forward[1]+forward[2]) ||
           !std::isfinite(now)) { count=0;return false; }
        int kept=0;
        for(int i=0;i<count;++i)
            if(now-history[i].time<=Window && now>=history[i].time) history[kept++]=history[i];
        count=kept;
        bool push=false;
        for(int i=0;i<count && !push;++i) {
            float along=0;
            for(int k=0;k<3;++k) along+=(rel[k]-history[i].p[k])*forward[k];
            push=along>=Distance;
        }
        if(push && now-last>=Cooldown) { last=now;count=0;return true; }
        if(count==128) { std::copy(history+1,history+128,history);--count; }
        history[count++]={now,{rel[0],rel[1],rel[2]}};
        return false;
    }
};

// Rendered slide while Lara's left hand holds the forend: one quick rack
// (back to the receiver, then forward) per detected pump.
// travel: 0 = forward stop, 1 = racked against the receiver.
struct ShotgunSlide {
    static constexpr float Back=.10f, Forward=.14f; // seconds
    bool gripped=false;
    float travel=0;
    double start=-1;

    void Reset() { *this={}; }
    void Rack(double now) { start=now; }
    // Returns true on the frame the rack completes (shell chambered).
    bool Update(double now) {
        gripped=true;
        if(start<0 || !std::isfinite(now)) { travel=0;return false; }
        const float t=float(now-start);
        if(t<0) { start=-1;travel=0;return false; }
        if(t<Back) { travel=t/Back;return false; }
        if(t<Back+Forward) { travel=1.f-(t-Back)/Forward;return false; }
        start=-1;travel=0;
        return true;
    }
};

// Left (support) hand on the shotgun forend, or let go. The shotgun stays in
// its two-handed hold either way; only Lara's left wrist follows the real left
// controller while it is far from the forend (pointing, pushing, reaching in a
// fight), then eases back onto the forend once the controller returns near it.
// Hysteresis keeps a hand hovering at one distance from flickering.
struct ShotgunSupportHand {
    static constexpr float Release=.30f; // metres from the forend: let go
    static constexpr float Regrip=.18f;  // metres from the forend: take it again
    static constexpr float Blend=.15f;   // seconds to move between the two
    bool started=false, held=true;
    float weight=1;                      // 1 = on the forend, 0 = free
    double last=-1;

    void Reset() { *this={}; }
    // distance: metres between the tracked left wrist and the forend grip.
    // The first sample after a reset takes whichever state the hand is in,
    // with no blend: the hand was already following the controller.
    float Update(float distance,double now) {
        if(!std::isfinite(now)) return weight;
        if(!started) {
            started=true;last=now;
            held=!std::isfinite(distance) || distance<Release;
            return weight=held ? 1.f : 0.f;
        }
        if(std::isfinite(distance) && (held ? distance>Release : distance<Regrip)) held=!held;
        const float step=now>last ? float(now-last)/Blend : 0.f;
        last=now;
        weight=held ? std::min(1.f,weight+step) : std::max(0.f,weight-step);
        return weight;
    }
    // Pumping needs the hand fully back on the forend.
    bool OnForend() const { return held && weight>=1; }
};

// Shortest-arc wrist blend (uniform scale kept), origins lerped. t=0 is a,
// t=1 is b exactly.
inline Frame BlendWrist(const Frame& a,const Frame& b,float t) {
    if(!(t>0)) return a;
    if(!(t<1)) return b;
    struct Q { float w,x,y,z; };
    auto det=[](const Basis& m) {
        const auto& r=m.r;
        return r[0][0]*(r[1][1]*r[2][2]-r[1][2]*r[2][1])-r[0][1]*(r[1][0]*r[2][2]-r[1][2]*r[2][0])+
               r[0][2]*(r[1][0]*r[2][1]-r[1][1]*r[2][0]);
    };
    auto toQ=[](const Basis& m,float s) {
        float r[3][3];
        for(int i=0;i<3;++i) for(int j=0;j<3;++j) r[i][j]=m.r[i][j]/s;
        const float trace=r[0][0]+r[1][1]+r[2][2];
        Q q{};
        if(trace>0) {
            const float k=std::sqrt(trace+1)*2;
            q={.25f*k,(r[2][1]-r[1][2])/k,(r[0][2]-r[2][0])/k,(r[1][0]-r[0][1])/k};
        } else if(r[0][0]>r[1][1] && r[0][0]>r[2][2]) {
            const float k=std::sqrt(1+r[0][0]-r[1][1]-r[2][2])*2;
            q={(r[2][1]-r[1][2])/k,.25f*k,(r[0][1]+r[1][0])/k,(r[0][2]+r[2][0])/k};
        } else if(r[1][1]>r[2][2]) {
            const float k=std::sqrt(1+r[1][1]-r[0][0]-r[2][2])*2;
            q={(r[0][2]-r[2][0])/k,(r[0][1]+r[1][0])/k,.25f*k,(r[1][2]+r[2][1])/k};
        } else {
            const float k=std::sqrt(1+r[2][2]-r[0][0]-r[1][1])*2;
            q={(r[1][0]-r[0][1])/k,(r[0][2]+r[2][0])/k,(r[1][2]+r[2][1])/k,.25f*k};
        }
        return q;
    };
    const float da=det(a.basis),db=det(b.basis);
    if(!(da>1e-12f) || !(db>1e-12f)) return t<.5f ? a : b;
    const float sa=std::cbrt(da),sb=std::cbrt(db);
    const Q qa=toQ(a.basis,sa);Q qb=toQ(b.basis,sb);
    if(qa.w*qb.w+qa.x*qb.x+qa.y*qb.y+qa.z*qb.z<0) qb={-qb.w,-qb.x,-qb.y,-qb.z};
    Q q{qa.w+(qb.w-qa.w)*t,qa.x+(qb.x-qa.x)*t,qa.y+(qb.y-qa.y)*t,qa.z+(qb.z-qa.z)*t};
    const float n=std::sqrt(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z);
    if(!(n>1e-6f) || !std::isfinite(n)) return t<.5f ? a : b;
    q={q.w/n,q.x/n,q.y/n,q.z/n};
    const float s=sa+(sb-sa)*t;
    Frame out{};
    auto& r=out.basis.r;
    r[0][0]=s*(1-2*(q.y*q.y+q.z*q.z));r[0][1]=s*2*(q.x*q.y-q.z*q.w);r[0][2]=s*2*(q.x*q.z+q.y*q.w);
    r[1][0]=s*2*(q.x*q.y+q.z*q.w);r[1][1]=s*(1-2*(q.x*q.x+q.z*q.z));r[1][2]=s*2*(q.y*q.z-q.x*q.w);
    r[2][0]=s*2*(q.x*q.z-q.y*q.w);r[2][1]=s*2*(q.y*q.z+q.x*q.w);r[2][2]=s*(1-2*(q.x*q.x+q.y*q.y));
    out.origin={a.origin.x+(b.origin.x-a.origin.x)*t,a.origin.y+(b.origin.y-a.origin.y)*t,
                a.origin.z+(b.origin.z-a.origin.z)*t};
    return out;
}
} // namespace tr::motiongun
