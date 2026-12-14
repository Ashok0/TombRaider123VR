#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tr::motiongun {
// Physical shotgun pump for first-person motion guns. After every shot that
// actually fires, the next shot waits until the left (support) hand pulls back
// toward the right (trigger) hand and pushes forward again, just as Lara racks
// the shotgun between shots in third person. Distance between the two hands is
// used so the gesture works with any controller model or grip angle.
struct PumpAction {
    static constexpr float Stroke=.06f;   // metres each way
    static constexpr float MaxReach=.80f; // hands farther apart are not holding the gun
    bool chambered=true, pulled=false, tracking=false;
    float extreme=0;

    void Reset() { *this={}; }
    void Fired() { chambered=false;pulled=false;tracking=false; }
    // distance: metres between left and right controllers; valid=false when
    // either pose is unavailable. Returns true when this sample re-chambers.
    bool Sample(bool valid,float distance) {
        if(chambered) return false;
        if(!valid || !std::isfinite(distance) || distance>MaxReach) { tracking=pulled=false;return false; }
        if(!tracking) { tracking=true;extreme=distance;return false; }
        if(!pulled) {
            extreme=std::max(extreme,distance);
            if(extreme-distance>=Stroke) { pulled=true;extreme=distance; }
            return false;
        }
        extreme=std::min(extreme,distance);
        if(distance-extreme<Stroke) return false;
        chambered=true;pulled=tracking=false;
        return true;
    }
    // A completed slide rack (see ShotgunSlide) chambers the next shell.
    void Rack() { chambered=true;pulled=tracking=false; }
};

// "Pump first" flash on the slide: two quick yellow pulses over one second.
// elapsedMs is the time since the reminder; returns strength 0..1.
inline float PumpGlow(uint64_t elapsedMs) {
    constexpr uint64_t Duration=1000;
    if(elapsedMs>=Duration) return 0;
    const float t=float(elapsedMs)/Duration;
    const float pulse=.65f+.35f*std::cos(t*4*3.14159265f); // peaks at 0, .5 and 1
    return .85f*pulse*(1-t*.5f);
}

// A trigger press on a two-handed shotgun that still needs pumping asks for a
// short reminder buzz on the left (pump) hand. Only the press edge counts, and
// presses closer together than Gap share one reminder.
struct PumpReminder {
    static constexpr uint64_t Gap=600; // ms
    bool wasDown=false, reminded=false;
    uint64_t last=0;
    void Reset() { *this={}; }
    bool Update(bool down,bool unpumped,uint64_t now) {
        const bool pressed=down && !wasDown;
        wasDown=down;
        if(!pressed || !unpumped) return false;
        if(reminded && now-last<Gap) return false;
        reminded=true;last=now;
        return true;
    }
};
} // namespace tr::motiongun
