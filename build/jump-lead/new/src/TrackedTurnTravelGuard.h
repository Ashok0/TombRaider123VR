#pragma once
#include "ControllerTravel.h"
namespace tr::firstperson {
// A turn's eye orbit is not roomscale translation. Keep the raw tracking
// observations separate from step references, which are frequently rebased.
struct TrackedTurnTravelGuard {
    struct Sample { Vec eye{},left{},right{};float yaw=0;double time=0; };
    Sample samples[64]{};int count=0,next=0;bool active=false;
    static Vec Mid(const Sample& s) {return Scale(Add(s.left,s.right),.5f);}
    static bool Arc(const Sample& a,const Sample& b) {
        const Vec before=Flat(Sub(a.right,a.left)),after=Flat(Sub(b.right,b.left));
        if(Length(before)<.12f || Length(after)<.12f ||
           std::fabs(Length(before)-Length(after))>.02f) return false;
        const float angle=BodyAngle(std::atan2(after.x,after.z)-std::atan2(before.x,before.z));
        const float headTurn=BodyAngle(b.yaw-a.yaw);
        if(std::fabs(angle)<.035f || std::fabs(angle)>.7f ||
           headTurn*angle<=0 || std::fabs(headTurn)<std::fabs(angle)*.70f ||
           std::fabs(headTurn)>std::fabs(angle)*1.30f) return false;
        const float headTravel=Length(Flat(Sub(b.eye,a.eye)));
        const float handTravel=Length(Flat(Sub(Mid(b),Mid(a))));
        // The hands sweep around the body. A common displacement of all three
        // trackers is a step, even if the player also changes their facing.
        if(handTravel<headTravel*1.25f) return false;
        // A yaw preserves the full tracking triangle, including height. A
        // sidestep accompanied by a head dip or arm swing must not be fitted
        // as a turn merely because its horizontal projection looks similar.
        const float tolerance=.006f+handTravel*.15f;
        const Vec predictedEye=Add(Mid(b),YawVector(Sub(a.eye,Mid(a)),angle));
        if(Length(Sub(predictedEye,b.eye))>tolerance ||
           Length(Sub(Sub(b.right,b.left),YawVector(Sub(a.right,a.left),angle)))>tolerance) return false;
        const Vec d=Sub(Flat(Mid(b)),YawVector(Flat(Mid(a)),angle));
        const float c=1-std::cos(angle),z=std::sin(angle),den=c*c+z*z;
        const Vec pivot{(c*d.x+z*d.z)/den,0,(-z*d.x+c*d.z)/den};
        const Vec predicted=Add(pivot,YawVector(Sub(Flat(a.eye),pivot),angle));
        return Length(Sub(pivot,Flat(a.eye)))<ControllerTravel::NearHeadTurnRadius &&
            Length(Sub(predicted,Flat(b.eye)))<.006f+handTravel*.15f;
    }
    bool Update(Vec eye,Vec left,Vec right,float yaw,double now,bool walking) {
        if(walking || (count && (now<samples[(next+63)%64].time ||
                                now-samples[(next+63)%64].time>.5))) *this={};
        const Sample current{eye,left,right,yaw,now};active=false;
        bool freshTranslation=false;
        if(count) {
            const auto& previous=samples[(next+63)%64];
            const Vec h=Flat(Sub(eye,previous.eye));const float distance=Length(h);
            const float tolerance=.0008f+distance*.50f;
            freshTranslation=distance>.001f &&
                Length(Sub(Flat(Sub(left,previous.left)),h))<tolerance &&
                Length(Sub(Flat(Sub(right,previous.right)),h))<tolerance;
        }
        // A new step can start before a previous turn leaves the history.
        // Look for fresh common translation over a short measured interval;
        // do not wait for the angular observation window to expire.
        for(int k=count-1;k>=0 && !freshTranslation;--k) {
            const auto& before=samples[(next-count+k+64)%64];
            const double age=now-before.time;
            if(age<.06 || age>.12) continue;
            const Vec h=Flat(Sub(eye,before.eye));const float distance=Length(h);
            const float tolerance=.002f+distance*.25f;
            freshTranslation=distance>.008f &&
                Length(Sub(Flat(Sub(left,before.left)),h))<tolerance &&
                Length(Sub(Flat(Sub(right,before.right)),h))<tolerance;
        }
        if(!walking && !freshTranslation) {
            for(int k=count-1;k>=0;--k) {
                const auto& before=samples[(next-count+k+64)%64];
                const double age=now-before.time;
                if(age>=.10 && age<=.45 && Arc(before,current)) {active=true;break;}
            }
        }
        if(!count || now-samples[(next+63)%64].time>=.008) {
            samples[next]=current;next=(next+1)%64;count=std::min(64,count+1);
        }
        return active;
    }
};
}
