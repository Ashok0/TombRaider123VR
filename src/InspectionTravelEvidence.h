#pragma once
#include "BodyFollower.h"
namespace tr::firstperson {
// Looking down can sweep the upper body over planted feet. A few matching
// increments in that sweep are not a step. Require sustained common travel
// of the neck and both hands before releasing positional support.
struct InspectionTravelEvidence {
    struct Sample {Vec neck{},left{},right{};double time=0;float gaze=0;};
    Sample samples[128]{};int next=0,count=0;
    double glanceUntil=0;
    bool Update(Vec neck,Vec left,Vec right,double now,float gaze=0) {
        if(count && (now<samples[(next+127)%128].time || now-samples[(next+127)%128].time>.15)) *this={};
        const Sample current{neck,left,right,now,gaze};
        // Use raw gaze here: locomotion yaw is deliberately frozen when the
        // head points down. Otherwise a near-vertical glance looks stationary.
        for(int k=count-1;k>=0;--k) {
            const auto& s=samples[(next-count+k+128)%128];const double age=now-s.time;
            if(age<.15) continue;if(age>.35) break;
            if(std::fabs(BodyAngle(gaze-s.gaze))>.10f) glanceUntil=now+.6;
        }
        bool accepted=false;
        for(int k=count-1;k>=0 && !accepted;--k) {
            const auto& s=samples[(next-count+k+128)%128];const double age=now-s.time;
            const bool extended=age>=.55;
            // Clean common travel can qualify quickly, even while glancing.
            // Natural arm sway needs a longer, straight trajectory with a
            // settled head. Never admit only the matching tail of a glance.
            if(age<.20 || (age>.35 && !extended) || age>.85) continue;
            if(extended && now<glanceUntil) continue;
            const Vec travel=Flat(Sub(neck,s.neck));const float distance=Length(travel);
            if(distance<(extended?.04f:.004f)) continue;
            const float tolerance=extended ? .008f+distance*.25f : .002f+distance*.08f;
            bool coherent=true;float progress=0;
            for(int j=k+1;j<=count && coherent;++j) {
                const auto& q=j==count ? current : samples[(next-count+j+128)%128];
                const Vec full=Sub(q.neck,s.neck),h=Flat(full);
                const float along=Dot(h,travel)/distance;
                coherent=Length(Sub(Sub(q.left,s.left),full))<tolerance &&
                    Length(Sub(Sub(q.right,s.right),full))<tolerance &&
                    Dot(h,travel)>=-.00001f;
                if(extended) coherent=coherent && std::fabs(q.neck.y-s.neck.y)<.03f &&
                    std::fabs(BodyAngle(q.gaze-s.gaze))<.10f && along>=progress-.002f &&
                    Length(Sub(h,Scale(travel,along/distance)))<.015f;
                progress=std::max(progress,along);
            }
            accepted=coherent;
        }
        if(!count || now-samples[(next+127)%128].time>=.008) {
            samples[next]=current;next=(next+1)%128;count=std::min(128,count+1);
        }
        return accepted;
    }
};
}
