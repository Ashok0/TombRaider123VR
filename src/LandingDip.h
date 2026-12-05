#pragma once
#include <algorithm>
#include <cmath>

namespace tr::firstperson {
// Presentation only: a short camera/body dip after a soft (ordinary) landing.
// Soft landings skip the native recovery clip and keep the stabilized eye, so
// without this they would feel weightless. Hard landings already play the
// native crouch-and-rise and never trigger this. Depth follows impact speed.
struct LandingDip {
    static constexpr float DownSeconds=.09f, UpSeconds=.32f;
    static constexpr float MetresPerFallUnit=.0011f, MaxMetres=.14f, MinFall=12.f;
    double start=-1;
    float depth=0; // metres

    void Reset() { *this={}; }
    bool Active(double now) const { return start>=0 && now-start<DownSeconds+UpSeconds; }
    // fallSpeed: native units/tick (positive = descending) just before contact.
    void Trigger(double now,int fallSpeed,float scale) {
        const float d=fallSpeed<MinFall || !(scale>0) ? 0.f :
            std::min(MaxMetres,float(fallSpeed)*MetresPerFallUnit)*std::min(scale,3.f);
        if(d<=0) return;
        // A landing during a dip never shallows it.
        if(Active(now) && Metres(now)>=d) return;
        start=now;depth=d;
    }
    // Downward offset in metres.
    float Metres(double now) const {
        if(!Active(now) || now<start) return 0.f;
        const float t=float(now-start);
        if(t<DownSeconds) return depth*std::sin(1.5707963f*t/DownSeconds);
        const float u=(t-DownSeconds)/UpSeconds;
        return depth*.5f*(1.f+std::cos(3.1415926f*u));
    }
};
} // namespace tr::firstperson
