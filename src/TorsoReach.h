#pragma once
#include "TorsoClearance.h"

namespace tr::firstperson {
// Reach assistance is a visual, rigid bend about the pelvis. Both shoulder
// sockets travel with the chest; feet, hips, tracked hands and head stay put.
// Recompute from the unassisted pose, never from last frame's fitted arms.
inline bool AssistTorsoReach(Frame (&pose)[15],const Frame (&arms)[2][3],
                            const Frame (&hands)[2],float units,float percent,
                            const TorsoEnvelope& envelope,Vec eye) {
    if(!std::isfinite(units) || units<=1) return false;
    constexpr float maxAngle=.13962634f; // Eight degrees; at most 6 cm at a socket.
    const Vec hip=pose[0].origin;
    float reach[2]{};
    for(int hand=0;hand<2;++hand) {
        if(!Finite(hands[hand])) return false;
        reach[hand]=(Length(Sub(arms[hand][1].origin,arms[hand][0].origin))+
                     Length(Sub(arms[hand][2].origin,arms[hand][1].origin)))*ConnectedArmScale(percent);
        if(!std::isfinite(reach[hand]) || reach[hand]<units*.05f) return false;
    }
    const auto bend=[&](Vec angle) {
        const float magnitude=Length(angle);
        const Basis rotation=magnitude>1.e-7f ? RotationMatrix(AxisRotation(Scale(angle,1/magnitude),magnitude)) : IdentityBasis();
        return Frame{rotation,Sub(hip,Transform(rotation,hip))};
    };
    const float penalty=units*units*.035f;
    const auto cost=[&](Vec angle) {
        const auto transform=bend(angle);
        float result=penalty*Dot(angle,angle);
        for(int hand=0;hand<2;++hand) {
            const float excess=std::max(0.f,Length(Sub(hands[hand].origin,
                Transform(transform,arms[hand][0].origin)))-reach[hand]*.98f);
            result+=excess*excess;
        }
        return result;
    };
    Vec angle{};
    for(int iteration=0;iteration<8;++iteration) {
        const auto transform=bend(angle);
        Vec torque=Scale(angle,-penalty);float curvature=penalty;
        for(int hand=0;hand<2;++hand) {
            const Vec shoulder=Transform(transform,arms[hand][0].origin);
            const Vec offset=Sub(hands[hand].origin,shoulder);const float distance=Length(offset);
            const float excess=std::max(0.f,distance-reach[hand]*.98f);
            if(excess<=0 || distance<.001f) continue;
            const Vec lever=Cross(Sub(shoulder,hip),Scale(offset,1/distance));
            torque=Add(torque,Scale(lever,excess));curvature+=Dot(lever,lever);
        }
        const Vec next=LimitLength(Add(angle,Scale(torque,.5f/curvature)),maxAngle);
        if(cost(next)>=cost(angle)) break;
        angle=next;
    }
    if(Length(angle)<1.e-6f) return true;
    const float clearance=std::min(1.f,envelope.Clearance(pose[7],eye,units*.05f));
    const auto safe=[&](float amount) {
        const auto transform=bend(Scale(angle,amount));
        for(int hand=0;hand<2;++hand) {
            const Vec shoulder=Transform(transform,arms[hand][0].origin);
            if(Length(Sub(shoulder,arms[hand][0].origin))>units*.06f) return false;
            // Helping one arm must not overextend the other farther than it
            // already was. Opposing reaches retain their independent stretch.
            const float before=Length(Sub(hands[hand].origin,arms[hand][0].origin));
            if(Length(Sub(hands[hand].origin,shoulder))>std::max(before,reach[hand])+units*.001f) return false;
        }
        return envelope.Clearance(Multiply(transform,pose[7]),eye,units*.05f)>=clearance;
    };
    float amount=0;
    for(int step=1;step<=8;++step) {
        const float next=step/8.f;
        if(safe(next)) {amount=next;continue;}
        float hi=next;
        for(int i=0;i<14;++i) {const float mid=(amount+hi)*.5f;if(safe(mid)) amount=mid;else hi=mid;}
        break;
    }
    const auto transform=bend(Scale(angle,amount));
    for(int joint=7;joint<14;++joint) pose[joint]=Multiply(transform,pose[joint]);
    return true;
}
}
