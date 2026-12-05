#pragma once
#include <algorithm>
#include <cmath>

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
} // namespace tr::motiongun
