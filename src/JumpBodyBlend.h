#pragma once
#include "BodyFollower.h"

namespace tr::firstperson {
// Blend animation ownership, not locomotion or tracking. Joint-local directions
// retain bone lengths; the reference follows native vertical jump travel live.
struct JumpBodyBlend {
    const void* owner=nullptr;
    bool valid=false,blending=false;
    int mode=0;
    uint64_t serial=0;
    double time=0,start=0;
    Frame last[15]{},from[15]{},sample[15]{};
    // Landing: the feet touch down where they were in the air, then glide out
    // to the stance. Relative to the reference, like the pelvis.
    static constexpr double Body=.18,Contact=.08,Settle=.42;
    bool footing=false;
    float glide=0;
    Frame air[2]{};
    void Reset() { *this={}; }
    static float Ease(double t) { const float c=float(std::clamp(t,0.,1.));return c*c*(3-2*c); }
    Frame Foot(const Frame& airborne,const Frame& to,double since) const {
        const float s=Ease(glide),contact=Ease(since/Contact);
        Frame out=to;
        out.origin={airborne.origin.x+(to.origin.x-airborne.origin.x)*s,
            // Y is down: a pointed toe never starts the landing below the floor.
            std::min(airborne.origin.y+(to.origin.y-airborne.origin.y)*contact,to.origin.y),
            airborne.origin.z+(to.origin.z-airborne.origin.z)*s};
        // The sole flattens with the body; the toes turn out with the glide.
        const Vec a=Transform(airborne.basis,{0,0,1}),b=Transform(to.basis,{0,0,1});
        float turn=0;
        if(std::hypot(a.x,a.z)>.5f*Length(a) && std::hypot(b.x,b.z)>.5f*Length(b))
            turn=std::remainder(std::atan2(a.x,a.z)-std::atan2(b.x,b.z),6.2831853f);
        if(std::fabs(turn)>1.2f) turn=0;
        const Basis flat=Multiply(RotationMatrix(AxisRotation({0,1,0},turn*(1-s))),to.basis);
        out.basis=BlendRotation(airborne.basis,flat,Ease(since/Body));
        for(int col=0;col<3;++col) {
            const float scale=Length({to.basis.r[0][col],to.basis.r[1][col],to.basis.r[2][col]});
            for(int row=0;row<3;++row) out.basis.r[row][col]*=scale;
        }
        return out;
    }
    bool Apply(const void* model,uint64_t frame,double now,int next,bool publish,
               const Frame& reference,Frame (&pose)[15],bool standing=false) {
        constexpr int parent[15]={-1,0,1,2,0,4,5,0,7,8,9,7,11,12,7};
        Frame inverse{};if(!std::isfinite(now) || !Inverse(reference,inverse)) return false;
        Frame local[15]{};
        for(int j=0;j<15;++j) {
            if(!Finite(pose[j])) return false;
            Frame inv=inverse;
            if(parent[j]>=0 && !Inverse(pose[parent[j]],inv)) return false;
            local[j]=Multiply(inv,pose[j]);
        }
        if(!publish) return true; // Attachment draws never seed body history.
        if(owner!=model || !valid || now<time || now-time>.25) {
            Reset();owner=model;valid=true;mode=next;serial=frame;time=now;
            for(int j=0;j<15;++j) last[j]=sample[j]=local[j];
            return true;
        }
        if(serial!=frame || mode!=next) {
            // Setting off again mid-glide hands the feet to the gait sooner.
            if(footing) glide=std::min(1.f,glide+float((now-time)/(standing ? Settle : Body)));
            if(mode!=next) {
                // Native impact kneels and constrained contacts stay authored.
                // Blend takeoff, ordinary landing and return from a hard landing.
                blending=next!=2;start=now;
                for(int j=0;j<15;++j) from[j]=last[j];
                footing=next==0;glide=0;
                for(int leg=0;leg<2;++leg) {
                    const int hip=1+leg*3;
                    air[leg]=Multiply(Multiply(Multiply(from[0],from[hip]),from[hip+1]),from[hip+2]);
                }
            }
            if(glide>=1) footing=false;
            serial=frame;time=now;mode=next;
            for(int j=0;j<15;++j) sample[j]=local[j];
        }
        const float t=blending ? float(std::clamp((time-start)/Body,0.,1.)) : 1.f;
        if(t>=1) blending=false;
        if(t>=1 && !footing) {
            // Outside a transition retain the exact production palette; a
            // hierarchy round-trip would introduce needless stereo rounding.
            for(int j=0;j<15;++j) last[j]=local[j];
            return true;
        }
        const float w=t*t*(3-2*t);
        Frame desired[15]{};for(int j=0;j<15;++j) desired[j]=pose[j];
        if(t<1) for(int j=0;j<15;++j) {
            Frame out=sample[j];
            {
                out.basis=BlendRotation(from[j].basis,sample[j].basis,w);
                // Restore each joint's current visual scale after quaternion blending.
                for(int col=0;col<3;++col) {
                    const float scale=Length({sample[j].basis.r[0][col],sample[j].basis.r[1][col],sample[j].basis.r[2][col]});
                    for(int row=0;row<3;++row) out.basis.r[row][col]*=scale;
                }
                if(j==0) {
                    // The eye fit owns horizontal body placement throughout.
                    out.origin.y=from[j].origin.y+(out.origin.y-from[j].origin.y)*w;
                } else {
                    const float length=Length(sample[j].origin),before=Length(from[j].origin);
                    if(length>.001f && before>.001f)
                        out.origin=Scale(Transform(BlendRotation(IdentityBasis(),Align(from[j].origin,sample[j].origin),w),from[j].origin),length/before);
                }
            }
            pose[j]=Multiply(parent[j]<0 ? reference : pose[parent[j]],out);
        }
        if(footing) {
            Frame supported[4]={pose[0],pose[7]},legs[15]{};
            for(int leg=0;leg<2;++leg)
                supported[2+leg]=Multiply(reference,Foot(air[leg],Multiply(inverse,desired[3+leg*3]),time-start));
            // Bend from the blended legs, so neither end of the glide moves a knee.
            for(int j=0;j<15;++j) legs[j]=pose[j];
            if(!ReposeTorso(pose,supported,Transform(reference.basis,{0,0,1}),legs,true)) return false;
        }
        for(int j=0;j<15;++j) {
            Frame inv=inverse;
            if(parent[j]>=0 && !Inverse(pose[parent[j]],inv)) return false;
            last[j]=Multiply(inv,pose[j]);
        }
        return true;
    }
};
}
