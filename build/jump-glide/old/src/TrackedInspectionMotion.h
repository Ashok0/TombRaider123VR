#pragma once
#include "BodyFollower.h"
namespace tr::firstperson {
// Positions alone can look like a sidestep when the upper body rocks over
// planted feet. Corroborating tilt in all three tracked ORIENTATIONS identifies
// that articulated inspection; a hand gesture or head-only turn cannot do so.
struct TrackedInspectionMotion {
    struct Sample {Vec eye{},left{},right{};Basis orientation[3]{};double time=0;};
    Sample samples[64]{};int next=0,count=0;
    static Vec Tilt(const Basis& before,const Basis& after) {
        float r[3][3]{};
        for(int i=0;i<3;++i) for(int j=0;j<3;++j)
            for(int k=0;k<3;++k) r[i][j]+=after.r[i][k]*before.r[j][k];
        // Horizontal components of the relative rotation's axis*sin(angle).
        // Ordinary yaw about vertical is deliberately excluded.
        return {(r[2][1]-r[1][2])*.5f,0,(r[1][0]-r[0][1])*.5f};
    }
    static bool MatchingTilt(const Sample& s,const Basis* current,float minimum) {
        const Vec h=Tilt(s.orientation[0],current[0]);const float angle=Length(h);
        if(angle<minimum || angle>.35f) return false;
        for(int hand=1;hand<3;++hand) {
            const Vec v=Tilt(s.orientation[hand],current[hand]);
            if(Dot(v,h)<.85f*Length(v)*angle || Length(Sub(v,h))>.012f+angle*.25f) return false;
        }
        return true;
    }
    bool Update(Vec eye,Vec left,Vec right,const Basis* orientation,double now) {
        if(!orientation){*this={};return false;}
        if(count && (now<samples[(next+63)%64].time || now-samples[(next+63)%64].time>.15)) *this={};
        bool tilted=false;
        for(int k=count-1;k>=0 && !tilted;--k) {
            const auto& s=samples[(next-count+k+64)%64];const double age=now-s.time;
            if(age<.15 || age>.60) continue;
            const float distance=Length(Flat(Sub(eye,s.eye)));
            if(distance>.025f && MatchingTilt(s,orientation,.025f)) tilted=true;
        }
        // A fresh rigid translation with quiet tilt starts a new movement.
        // Clear the angular history on that evidence, rather than imposing a
        // cooldown after the glance. A stationary tail cannot spend old travel.
        bool straight=false;
        for(int k=count-1;k>=0 && !straight;--k) {
            const auto& s=samples[(next-count+k+64)%64];const double age=now-s.time;
            if(age<.08 || age>.20) continue;
            const Vec travel=Sub(eye,s.eye);const float distance=Length(Flat(travel));
            if(distance<.008f || Length(Sub(Sub(left,s.left),travel))>.001f+distance*.05f ||
               Length(Sub(Sub(right,s.right),travel))>.001f+distance*.05f) continue;
            straight=true;
            for(int device=0;device<3;++device)
                if(Length(Tilt(s.orientation[device],orientation[device]))>.002f) straight=false;
        }
        if(straight){next=count=0;tilted=false;}
        if(!count || now-samples[(next+63)%64].time>=.008) {
            auto& s=samples[next];s.eye=eye;s.left=left;s.right=right;s.time=now;
            for(int i=0;i<3;++i)s.orientation[i]=orientation[i];
            next=(next+1)%64;count=std::min(64,count+1);
        }
        return tilted;
    }
};
}
