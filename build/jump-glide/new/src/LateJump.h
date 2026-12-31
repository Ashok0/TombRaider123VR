#pragma once
#include <cmath>

namespace tr::firstperson {
// First person leaves the ground on the tick Jump is pressed. The original game
// reads the stick for about ten more ticks before takeoff, so a push that
// arrives in that time turns the rising upright jump into the leap it would have
// become. Speeds are the native takeoff commands, identical in TR1-5: upright
// (-110 up, 2 forward), directional (-100 up, 50 forward), gravity 6 per tick.
struct LateJump {
    static constexpr int Window=10,Up=-110,Leap=-100,Speed=50,Gravity=6;
    static constexpr float Flight=-Leap*2.f/Gravity-1; // ticks back to takeoff height
    const void* owner=nullptr;
    int level=-1,launchY=0,ticks=0; // completed airborne ticks
    int speed=0,drop=0;             // nonzero speed: gliding
    void Reset() { *this={}; }
    void Arm(const void* item,int currentLevel,int y) { *this={};owner=item;level=currentLevel;launchY=y; }
    // Advances one tick; false once this jump is over or no longer ours.
    bool Tick(const void* item,int currentLevel,bool airborne) {
        if(!owner) return false;
        if(owner!=item || level!=currentLevel || !airborne) { Reset();return false; }
        ++ticks;return true;
    }
    bool CanTurn(int fallSpeed) const {
        return owner && !speed && ticks>0 && ticks<=Window && fallSpeed==Up+Gravity*ticks;
    }
    // A late leap has less air left and starts above the native arc. Cover the
    // same ground and lose the extra height by the time she is back level.
    void Turn(int& fallSpeed,int& forward) {
        const float left=Flight-ticks;
        speed=int(std::lround(Speed*Flight/left));
        drop=int(std::lround((Leap-Up)*ticks/left));
        fallSpeed+=Leap-Up+drop;forward=speed;
    }
    // Back at takeoff height: fall on exactly as the native leap would.
    void Settle(int& fallSpeed,int& forward) {
        if(!speed || ticks<int(Flight)) return;
        if(forward==speed) { forward=Speed;fallSpeed-=drop; }
        Reset();
    }
};
}
