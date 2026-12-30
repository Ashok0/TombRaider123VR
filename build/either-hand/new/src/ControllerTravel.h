#pragma once
#include "BodyFollower.h"
namespace tr::firstperson {
// Translation has its own observations. Facing confidence and glance timers
// cannot release (or suppress) a step. Compare all three tracked positions,
// retaining height so a tilted controller pair is not a sideways translation.
struct ControllerTravel {
    static constexpr float NearHeadTurnRadius=.4f, UpperBodyTurnRadius=.85f;
    struct Sample { Vec neck{},left{},right{},position{}; double time=0; float yaw=0; };
    Sample samples[64]{};int count=0,next=0;
    Vec origin{},positionOrigin{};bool valid=false,active=false;
    double last=0;
    double supportedSince=-1;
    static Vec Mid(const Sample& s) {return Scale(Add(s.left,s.right),.5f);}
    struct AxesFrame { Vec axis[3]; };
    static Vec Normal(Vec v) { const float n=Length(v);return n>.00001f ? Scale(v,1/n) : Vec{}; }
    static AxesFrame Axes(const Sample& s) {
        const Vec across=Normal(Sub(s.right,s.left));
        const Vec up=Normal(Sub(Sub(s.neck,Mid(s)),Scale(across,Dot(Sub(s.neck,Mid(s)),across))));
        return {{across,up,Cross(across,up)}};
    }
    static Vec Carry(Vec v,const AxesFrame& a,const AxesFrame& b) {
        return Add(Add(Scale(b.axis[0],Dot(v,a.axis[0])),Scale(b.axis[1],Dot(v,a.axis[1]))),Scale(b.axis[2],Dot(v,a.axis[2])));
    }
    static bool TurnInPlace(Vec beforeEye,Vec beforeLeft,Vec beforeRight,Vec eye,Vec left,Vec right) {
        const Vec a=Flat(Sub(beforeRight,beforeLeft)),b=Flat(Sub(right,left));
        if(Length(a)<.12f || Length(b)<.12f || std::fabs(Length(a)-Length(b))>.02f) return false;
        const float turn=BodyAngle(std::atan2(b.x,b.z)-std::atan2(a.x,a.z));
        if(std::fabs(turn)<.005f || std::fabs(turn)>.7f) return false;
        const Vec oldMid=Flat(Scale(Add(beforeLeft,beforeRight),.5f)),mid=Flat(Scale(Add(left,right),.5f));
        const Vec d=Sub(mid,YawVector(oldMid,turn));
        const float c=1-std::cos(turn),z=std::sin(turn),den=c*c+z*z;
        const Vec pivot{(c*d.x+z*d.z)/den,0,(-z*d.x+c*d.z)/den};
        const Vec predicted=Add(pivot,YawVector(Sub(Flat(beforeEye),pivot),turn));
        return Length(Sub(pivot,Flat(beforeEye)))<NearHeadTurnRadius &&
            Length(Sub(predicted,Flat(eye)))<.005f+Length(Flat(Sub(eye,beforeEye)))*.1f;
    }
    static bool Shared(const Sample& s,const Sample& q) {
        const Vec h=Flat(Sub(q.neck,s.neck));const float distance=Length(h);
        // This independent admission path recovers sizeable steps rejected by
        // the fine-motion observer. Small walking remains with that observer;
        // centimetre-scale aiming drift cannot acquire this path.
        if(distance<.06f) return false;
        const Vec aPair=Normal(Sub(s.right,s.left)),bPair=Normal(Sub(q.right,q.left));
        if(Length(Sub(aPair,bPair))*Length(Sub(s.neck,Mid(s)))>distance*.5f) return false;
        const Vec l=Sub(q.left,s.left),r=Sub(q.right,s.right),full=Sub(q.neck,s.neck);
        const float tolerance=.006f+distance*.30f;
        if(Length(Sub(l,full))>tolerance || Length(Sub(r,full))>tolerance) return false;
        return !PlantedArc(s,q);
    }
    static bool PlantedArc(const Sample& s,const Sample& q,bool includeYaw=true) {
        const float distance=Length(Flat(Sub(q.neck,s.neck)));
        // A rigid arc of the tracked triangle about the upper body is leaning
        // or turning, even when all three devices move in the same direction.
        // Test a range of torso pivots rather than assuming one neck length.
        if(Length(Sub(s.right,s.left))>.12f && Length(Sub(q.right,q.left))>.12f &&
           Length(Sub(s.neck,Mid(s)))>.15f && Length(Sub(q.neck,Mid(q)))>.15f) {
            const AxesFrame a=Axes(s),b=Axes(q);
            for(float depth:{0.f,.3f,.6f,.9f}) {
                const Vec pivot=Sub(s.neck,{0,depth,0});
                const Vec predictedHead=Add(q.neck,Carry(Sub(pivot,s.neck),a,b));
                if(Length(Flat(Sub(predictedHead,pivot)))<distance*.45f) return true;
            }
            const Vec oldPair=Flat(Sub(s.right,s.left)),newPair=Flat(Sub(q.right,q.left));
            const float turn=BodyAngle(std::atan2(newPair.x,newPair.z)-std::atan2(oldPair.x,oldPair.z));
            if(includeYaw && std::fabs(turn)>.025f) {
                const Vec d=Sub(Flat(Mid(q)),YawVector(Flat(Mid(s)),turn));
                const float c=1-std::cos(turn),z=std::sin(turn),den=c*c+z*z;
                const Vec pivot{(c*d.x+z*d.z)/den,0,(-z*d.x+c*d.z)/den};
                const Vec predicted=Add(pivot,YawVector(Sub(Flat(s.neck),pivot),turn));
                if(Length(Sub(pivot,Flat(s.neck)))<UpperBodyTurnRadius &&
                   Length(Sub(predicted,Flat(q.neck)))<.025f+distance*.15f) return true;
            }
        }
        return false;
    }
    Vec Update(Vec neck,Vec left,Vec right,double now,bool walking,Vec position={},float yaw=0) {
        if(!valid || now<last || now-last>.15 || walking) {
            *this={};valid=true;last=now;
        }
        const Sample q{neck,left,right,position,now,yaw};
        bool supported=false;Sample start{};
        for(int k=0;k<count;++k) {
            const auto& s=samples[(next-count+k+64)%64];const double age=now-s.time;
            if(age<.20 || age>.60 || std::fabs(BodyAngle(q.yaw-s.yaw))>.10f || !Shared(s,q)) continue;
            bool consistent=true;
            const float distance=Length(Flat(Sub(q.neck,s.neck)));
            for(int j=k+1;j<count && consistent;++j) {
                const auto& mid=samples[(next-count+j+64)%64];
                const Vec delta=Sub(mid.neck,s.neck);
                const float tolerance=.008f+distance*.30f;
                consistent=std::fabs(BodyAngle(mid.yaw-s.yaw))<.10f && Length(Sub(Sub(mid.left,s.left),delta))<tolerance &&
                    Length(Sub(Sub(mid.right,s.right),delta))<tolerance;
            }
            if(consistent) {supported=true;start=s;break;}
        }
        // Historical travel establishes intent, but cannot authorize a new
        // head-only pose after the controllers stop. This check has no grace
        // period inherited from the preceding step or turn.
        bool currentShared=false;
        if(count) {
            const auto& previous=samples[(next+63)%64];
            const Vec h=Flat(Sub(neck,previous.neck));const float distance=Length(h);
            const Vec l=Flat(Sub(left,previous.left)),r=Flat(Sub(right,previous.right));
            const Vec common=Scale(Add(l,r),.5f);
            currentShared=distance>.00001f && Length(l)>.00002f && Length(r)>.00002f &&
                Dot(common,h)>0 && Length(common)>distance*.2f;
        }
        // Do not bank head-only displacement for a later controller gesture.
        // A short confirmed window can release only its own shared travel.
        if(!supported) {supportedSince=-1;active=false;}
        else if(supportedSince<0) {
            supportedSince=now;origin=start.neck;positionOrigin=start.position;
        }
        Vec travel{};
        active=false;
        if(supported && currentShared && now-supportedSince>=.10 && !walking) {
            // Consume the observed shared displacement once, including its
            // short acquisition window. Never add already applied movement.
            const Vec observed=Flat(Sub(neck,origin));
            travel=Flat(Sub(observed,Sub(position,positionOrigin)));
            // The other observer may have released an older pending step
            // during this window. Do not rewind that accepted displacement.
            if(Dot(travel,observed)<=0) travel={};
            active=true;origin=neck;positionOrigin=Add(position,travel);
        }
        last=now;
        if(!count || now-samples[(next+63)%64].time>=.008) {
            samples[next]=q;next=(next+1)%64;count=std::min(64,count+1);
        }
        return travel;
    }
    void Commit(Vec position,double now) {
        // Observations and their applied position must describe the same pose.
        // Storing the pre-step position here loses one increment every time
        // natural arm sway hands movement back to the fine-motion observer.
        if(count && samples[(next+63)%64].time==now) samples[(next+63)%64].position=position;
        if(active) positionOrigin=position;
    }
};
}
