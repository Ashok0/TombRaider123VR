#pragma once
#include "BodyFollower.h"
namespace tr::firstperson {
// A short motion window cannot resolve a slow or already completed turnaround.
// Opposed head AND hand-frame facing sustained over a planted stance provides
// a second, pose-based escape. Latch the accepted pose: subsequent head glances
// must not drag the target around while the renderer catches up.
struct OpposedStanceRecovery {
    bool active=false;double began=-1,last=0,acceptedAt=0;
    float target=0,acceptedHead=0;Vec position{};
    void Reset() {*this={};}
    bool Update(double now,float body,float head,float hands,float span,Vec eye,Vec anchor,
                bool inspecting,bool walking) {
        if(walking || (last && (now<last || now-last>.5))) Reset();
        last=now;
        if(active) {
            // Include the remainder of a real turn during catch-up. Advance
            // only when head and controller frame supply matching new yaw;
            // either device moving alone leaves the accepted pose untouched.
            const float h=BodyAngle(head-acceptedHead),c=BodyAngle(hands-target);
            if(span>=.12f && std::fabs(h)>.0174533f && std::fabs(c)>.0174533f && h*c>0 &&
               std::fabs(BodyAngle(h-c))<.08f && std::fabs(BodyAngle(head-hands))<.43633231f) {
                target=hands;acceptedHead=head;position=eye;acceptedAt=now;
            }
            if(now-acceptedAt>.35 && std::fabs(BodyAngle(target-body))<.025f && Length(Flat(Sub(position,anchor)))<.005f) {
                active=false;began=-1;
            }
            return active;
        }
        const bool opposed=!walking && inspecting && span>=.12f &&
            std::fabs(BodyAngle(head-body))>2.0943951f &&
            std::fabs(BodyAngle(hands-body))>2.0943951f &&
            std::fabs(BodyAngle(head-hands))<.43633231f;
        if(!opposed) {began=-1;return false;}
        if(began<0) began=now;
        if(now-began<.75) return false;
        active=true;target=hands;acceptedHead=head;position=eye;acceptedAt=now;began=-1;return true;
    }
};
// A downward inspection is a persistent stance, not a permanent ban on turns.
// Release it after a sustained turn of the tracked triangle around the body.
// Short turns require a tighter orbit fit than broad recovery sweeps.
struct InspectionTurnEvidence {
    struct Sample { Vec eye{},left{},right{},forward{};float yaw=0;double time=0; };
    Sample samples[100]{};int next=0,count=0;
    double permittedUntil=0;
    bool Update(Vec eye,Vec left,Vec right,Vec forward,float yaw,double now) {
        if(count && (now<samples[(next+99)%100].time || now-samples[(next+99)%100].time>.15)) *this={};
        if(count && now-samples[(next+99)%100].time<.025) return now<permittedUntil;
        const Sample current{eye,left,right,forward,yaw,now};
        const Vec pair=Flat(Sub(right,left)),mid=Scale(Add(left,right),.5f);
        const float facing=std::atan2(pair.x,pair.z);
        float freshTurn=0;
        for(int k=count-1;k>=0;--k) {
            const auto& recent=samples[(next-count+k+100)%100];
            if(now-recent.time<.10) continue;
            if(now-recent.time>.16) break;
            const Vec p=Flat(Sub(recent.right,recent.left));
            const float a=BodyAngle(facing-std::atan2(p.x,p.z));
            const float h=BodyAngle(yaw-recent.yaw);
            if(std::fabs(a)>.012f && std::fabs(h)>.008f && a*h>0) freshTurn=a;
            break;
        }
        bool accepted=false;
        for(int k=0;freshTurn!=0 && k<count && !accepted;++k) {
            const auto& start=samples[(next-count+k+100)%100];
            const double age=now-start.time;
            if(age<.30 || age>2.) continue;
            const Vec initialPair=Flat(Sub(start.right,start.left));
            if(Length(initialPair)<.12f || Length(pair)<.12f) continue;
            const float initialFacing=std::atan2(initialPair.x,initialPair.z);
            const float angle=BodyAngle(facing-initialFacing),head=BodyAngle(yaw-start.yaw);
            // A wider sweep tolerates foot-to-foot pivot changes. The shorter
            // escape requires a single stable orbit, keeping side inspections
            // that merely carry the hands with the head planted.
            const bool wide=std::fabs(angle)>=1.9198622f;
            // A short, tightly fitted orbit can establish intent before the
            // broad escape threshold. Keep pitch/height stable and test every
            // intermediate pose so lowering the head or sweeping the arms
            // cannot unlock a planted inspection.
            const bool compact=std::fabs(angle)<1.3962634f;
            // Returning from a downward inspection changes head pitch/height
            // during a real turn. Admit that transition only with a substantial
            // new bilateral orbit; a stable-pitch requirement loses the turn
            // before the standing gate releases and resets its reference.
            const bool rising=compact && age<=.75 && std::fabs(angle)>=.35f &&
                forward.y>-.55f && start.forward.y<-.55f &&
                forward.y-start.forward.y>.15f && eye.y-start.eye.y>.015f;
            // Near-vertical gaze makes a small correlated inspection ambiguous;
            // retain the broad recovery path for that posture.
            if(compact && (forward.y<=-.90f || start.forward.y<=-.90f)) continue;
            const float positionError=rising ? .04f : compact ? .012f : wide ? .06f : .04f;
            if(std::fabs(angle)<.12f || std::fabs(angle)>2.8f || (compact && age>.75) || angle*head<=0 ||
               angle*freshTurn<=0 || std::fabs(BodyAngle(angle-head))>(compact ? .04f+std::fabs(angle)*.15f : wide ? .25f : .15f)) continue;
            const Vec initialMid=Scale(Add(start.left,start.right),.5f);
            const Vec predictedEye=Add(mid,YawVector(Sub(start.eye,initialMid),angle));
            if(Length(Flat(Sub(predictedEye,eye)))>positionError) continue;
            const Vec translation=Sub(mid,YawVector(initialMid,angle));
            const float c=1-std::cos(angle),s=std::sin(angle),den=c*c+s*s;
            const Vec pivot{(c*translation.x+s*translation.z)/den,eye.y,
                            (-s*translation.x+c*translation.z)/den};
            if(Length(Flat(Sub(pivot,eye)))>(rising ? .24f : compact ? .15f : .18f)) continue;
            float low=eye.y,high=eye.y,lowPitch=forward.y,highPitch=forward.y;
            float last=0,reverse=0;bool coherent=true;
            for(int j=k;j<=count && coherent;++j) {
                const auto& sample=j==count ? current : samples[(next-count+j+100)%100];
                const Vec p=Flat(Sub(sample.right,sample.left));
                if(Length(p)<.12f) {coherent=false;break;}
                const float a=BodyAngle(std::atan2(p.x,p.z)-initialFacing);
                const float delta=BodyAngle(a-last);last=a;
                if(delta*angle<0) reverse+=std::fabs(delta);
                low=std::min(low,sample.eye.y);high=std::max(high,sample.eye.y);
                lowPitch=std::min(lowPitch,sample.forward.y);highPitch=std::max(highPitch,sample.forward.y);
                const Vec m=Scale(Add(sample.left,sample.right),.5f);
                const Vec predicted=Add(m,YawVector(Sub(start.eye,initialMid),a));
                const Vec orbit=Add(pivot,YawVector(Sub(initialMid,pivot),a));
                coherent=high-low<=(rising ? .15f : compact ? .025f : wide ? .06f : .04f) && highPitch-lowPitch<=(rising ? .65f : compact ? .06f : wide ? .16f : .12f) && reverse<=(compact ? .02f : .10f) &&
                    (!compact || (sample.forward.y>-.90f && std::fabs(Length(p)-Length(initialPair))<=(rising ? .05f : .015f))) &&
                    std::fabs(BodyAngle(sample.yaw-start.yaw-a))<=(compact ? .04f+std::fabs(angle)*.15f : wide ? .25f : .18f) &&
                    Length(Flat(Sub(predicted,sample.eye)))<=positionError && (wide || Length(Flat(Sub(orbit,m)))<=(rising ? .035f : compact ? .012f : .035f));
            }
            accepted=coherent;
        }
        samples[next]=current;next=(next+1)%100;count=std::min(100,count+1);
        // Only fresh observed motion renews this bridge into the existing turn
        // classifier. Holding still cannot release inspection on a timer.
        if(accepted) permittedUntil=now+.35;
        return now<permittedUntil;
    }
};
}
