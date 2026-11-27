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
    void Reset() { *this={}; }
    bool Apply(const void* model,uint64_t frame,double now,int next,bool publish,
               const Frame& reference,Frame (&pose)[15]) {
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
            if(mode!=next) {
                // Native impact kneels and constrained contacts stay authored.
                // Blend takeoff, ordinary landing and return from a hard landing.
                blending=next!=2;start=now;
                for(int j=0;j<15;++j) from[j]=last[j];
            }
            serial=frame;time=now;mode=next;
            for(int j=0;j<15;++j) sample[j]=local[j];
        }
        const float t=blending ? float(std::clamp((time-start)/.18,0.,1.)) : 1.f;
        if(t>=1) {
            blending=false;
            // Outside a transition retain the exact production palette; a
            // hierarchy round-trip would introduce needless stereo rounding.
            for(int j=0;j<15;++j) last[j]=local[j];
            return true;
        }
        const float w=t*t*(3-2*t);
        Frame desired[15]{};for(int j=0;j<15;++j) desired[j]=pose[j];
        for(int j=0;j<15;++j) {
            Frame out=sample[j];
            if(t<1) {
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
        if(t<1 && next==0) {
            const Frame supported[4]={pose[0],pose[7],desired[3],desired[6]};
            if(!ReposeTorso(pose,supported,Transform(reference.basis,{0,0,1}),desired)) return false;
        }
        if(t>=1) blending=false;
        for(int j=0;j<15;++j) {
            Frame inv=inverse;
            if(parent[j]>=0 && !Inverse(pose[parent[j]],inv)) return false;
            last[j]=Multiply(inv,pose[j]);
        }
        return true;
    }
};
}
