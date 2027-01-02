#pragma once
// BigSplash.h -- how large Lara's water-entry splash is, from how far she fell.
//
// The games already splash, launching the crown at -40 x fall speed. But fall
// speed almost stops growing after about 1.3 blocks (gravity drops from 6 to 1
// per tick at 128), so a dive off a cliff looks like a hop off a ledge. This
// sizes the crown by the drop instead. Pure maths; WaterSplash.cpp applies it.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tr { namespace splash {

constexpr float kBlock=1024.f;
constexpr float kSmallDrop=1.5f*kBlock;   // below this the native splash is right
constexpr float kFirstHeight=540.f;       // native crown at that drop, world units (423 = one metre)
constexpr float kMaxHeight=1900.f;

// Crown height in world units; 0 = leave the native splash alone.
inline float CrownHeight(float drop,float amount) {
    if(!(drop>kSmallDrop) || !(amount>0)) return 0;
    // 3 blocks 1.8 m, 8 blocks 3.5 m, 12 blocks and up 4.5 m.
    return std::min((kFirstHeight+.14f*(drop-kSmallDrop))*amount,std::clamp(kMaxHeight*amount,kMaxHeight,3000.f));
}

// Crown height for a launch speed v is v*v*square + v*linear. Both systems were
// measured by running the real game code (tools/water_splash_test.cpp).
struct Peak { float square,linear; };
constexpr Peak kPeakTR123{5.40e-6f,.0278f},kPeakTR45{3.81e-6f,.0355f};
inline float LaunchFor(float height,Peak p) {
    return (std::sqrt(p.linear*p.linear+4*p.square*height)-p.linear)/(2*p.square);
}

struct Scale { float up=1,out=1; };       // launch and spread multipliers, never below 1
inline Scale ScaleFor(int nativeYVel,float drop,float amount,Peak peak) {
    Scale s;const float want=CrownHeight(drop,amount),v=std::fabs(float(nativeYVel));
    if(want<=0) return s;
    // int16 fields: stop short of wrapping round to a downward launch.
    const float launch=std::min(LaunchFor(want,peak),32000.f);
    if(v<1 || launch<=v) return s;
    s.up=launch/v;
    s.out=std::clamp(std::pow(want/kFirstHeight,.4f),1.f,1.9f);
    return s;
}
inline int16_t Times(int16_t value,float scale) {
    return int16_t(std::clamp(float(value)*scale,-32000.f,32000.f));
}

// The highest point since Lara last stood, swam, hung or rose.
class FallTracker {
public:
    void Reset() { m_have=false; }
    // y is positive downwards, as in the game.
    void Update(float y,int fallSpeed,bool inWater) {
        if(!m_have || inWater || fallSpeed<=0 || std::fabs(y-m_last)>2048.f) m_top=y;
        else m_top=std::min(m_top,y);
        m_last=y;m_have=true;
    }
    float Drop(float waterY) const { return m_have ? std::max(0.f,waterY-m_top) : 0.f; }
private:
    float m_top=0,m_last=0;bool m_have=false;
};
} } // namespace tr::splash
