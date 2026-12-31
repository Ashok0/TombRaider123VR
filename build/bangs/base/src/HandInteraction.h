#pragma once
#include "MotionGunMath.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tr::firstperson {
// How far a hand may be from a handle, and Lara from the object, in metres.
// The offset at the moment of grabbing is kept for the whole pull, so a loose
// grab does not make a lever jump toward the hand.
namespace reach {
constexpr float Handle=.30f;   // palm to lever/wheel handle
constexpr float LeverHeld=.80f; // initial gap plus the lever's own travel
constexpr float Body=1.5f;     // Lara to lever, beyond its native collision box
constexpr float Panel=.25f;    // palm to push button when squeezing
constexpr float CrouchedIcon=.60f; // sideways only; see HandAtActionIcon
constexpr float Icon=.45f;     // palm to a native Action icon
}

// One tracked controller's grip and trigger, reduced to press edges.
// Bits: 1<<hand is that hand's grip, 4<<hand its trigger.
struct InteractPresses {
    unsigned down=0,consumed=0;
    static constexpr unsigned Bit(int hand,int button) { return 1u<<(hand+button*2); }
    // The trigger threshold matches XInput's own (30/255): the game must never
    // see a partial pull as Equip/Shoot before we have seen it as a grab.
    unsigned Update(const float grip[2],const float trigger[2]) {
        unsigned next=0;
        for(int hand=0;hand<2;++hand) {
            if(grip[hand]>.5f) next|=Bit(hand,0);
            const unsigned t=Bit(hand,1);
            if(trigger[hand]>((down&t) ? .08f : .117f)) next|=t;
        }
        const unsigned pressed=next&~down;
        down=next;consumed&=down; // consumed until physically released
        return pressed;
    }
};

// Nearest point of an axis-aligned box.
inline motiongun::Vec ClampToBox(motiongun::Vec p,motiongun::Vec low,motiongun::Vec high) {
    return {std::clamp(p.x,low.x,high.x),std::clamp(p.y,low.y,high.y),std::clamp(p.z,low.z,high.z)};
}
}
