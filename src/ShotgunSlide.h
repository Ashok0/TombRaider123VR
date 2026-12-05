#pragma once
#include <algorithm>
#include <cmath>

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
} // namespace tr::motiongun
