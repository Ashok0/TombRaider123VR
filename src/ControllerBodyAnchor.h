#pragma once
#include "BodyFollower.h"

namespace tr::firstperson {
// Tracking-space adapter. Horizontal neck-pivot displacement belongs to roomscale;
// controllers pose hands and never classify or veto movement. Inspired by
// REFramework FirstPerson::update_player_roomscale / update_player_body_rotation
// (22c713cef9372b918c08d3c0550fcec0ea6714e4), implemented for TR's existing sweep.
// The legacy name is retained for rendering/calibration call-site compatibility.
struct ControllerBodyAnchor {
    struct Heading {bool active=false;float target=0;} heading;
    bool valid=false,held=false,rotating=false,translating=false,verticalHeading=false;
    uint64_t serial=0;double time=0;
    float base=0,yaw=0,height=0,positionYaw=0,turnOutput=0;
    int reason=0;float handTravel[2]{};
    Vec head{},offset{},visualHead{},visualOffset{},visualCorrection{},renderHead{},renderOffset{};
    Vec previousHands[2]{},neckReference{};
    // Geometric head lever, not a movement classifier. OpenVR bases use -Z
    // forward; our tracking vectors use +Z forward. Include the vertical lever
    // so pitch/roll cannot masquerade as lateral walking while looking down.
    static Vec NeckLever(float metres,float headYaw,Vec forward,const Basis* orientations) {
        const float length=std::clamp(metres,0.f,.4f);
        Vec up{0,1,0};
        if(orientations && Finite({orientations[0],{}})) {
            const auto& r=orientations[0].r;
            forward={-r[0][2],-r[1][2],r[2][2]};
            up={r[0][1],r[1][1],-r[2][1]};
        } else {
            if(!Finite({IdentityBasis(),forward}) || Length(forward)<.1f)
                forward=YawVector({0,0,1},headYaw);
            // Forward-only callers have no roll; reconstruct their pitch up.
            const float horizontal=std::hypot(forward.x,forward.z);
            if(horizontal>.0001f)up={-forward.x*forward.y/horizontal,horizontal,-forward.z*forward.y/horizontal};
        }
        return Flat(Add(Scale(forward,length),Scale(up,length*(.08f/.15f))));
    }
    void Reset(){*this={};}
    float TrackingYaw(const BodyFollower& follower,double now,float headYaw) const {
        if(follower.valid && now>=follower.time && now-follower.time<=.25)
            return follower.TrackingYaw();
        return valid?yaw:headYaw;
    }
    Vec MeshOffset(Vec modelEye,float bodyYaw) const {
        // Changing facing alone must not orbit the mesh around the calibrated
        // model-eye offset. Translation still follows the HMD exactly once.
        return Sub(offset,Sub(YawVector(modelEye,bodyYaw),YawVector(modelEye,positionYaw)));
    }
    void Update(uint64_t frame,double now,Vec eye,Vec left,Vec right,float artificial,float bodyYaw,
                bool tracked,bool walking,float headYaw=0,float neckMetres=.15f,Vec forward={},
                float physicalHeightDrop=0,bool allowBodyTurn=true,float orientationYaw=NAN,
                const Basis* orientations=nullptr) {
        if(!tracked || !Finite({IdentityBasis(),eye}) ||
           !std::isfinite(now+artificial+bodyYaw+headYaw+neckMetres)) {Reset();return;}
        if(valid && serial==frame && base==artificial)return;
        const bool fresh=!valid || now<time || now-time>.5;
        const Vec lever=NeckLever(neckMetres,headYaw,forward,orientations);
        const Vec before=head;
        if(fresh) {
            Reset();valid=true;positionYaw=bodyYaw;height=eye.y;
            neckReference=lever;
        }
        // This reference belongs to physical tracking space, just like the
        // current lever. Artificial yaw rotates their world-space result; it
        // must not rewrite the user's anatomy/reference inside tracking space.
        // Never rewrite vertical tracking/calibration, or accumulate deltas
        // across a reset. The VR origin and collision consumer own rebasing.
        offset=Sub(lever,neckReference);
        head={eye.x-offset.x,height,eye.z-offset.z};
        translating=!fresh && Length(Flat(Sub(head,before)))>1.e-6f;
        held=!translating;
        Vec facing=forward;
        if(orientations && Finite({orientations[0],{}})) {
            const auto& r=orientations[0].r;
            facing={-r[0][2],-r[1][2],r[2][2]};
        }
        float target=std::isfinite(orientationYaw)?orientationYaw:headYaw;
        if(Finite({IdentityBasis(),facing}) && Length(facing)>.1f) {
            // A rolled right axis acquires apparent yaw when looking down.
            // Project gaze instead: pitch/roll cannot rotate a fixed heading.
            // Only the near-vertical singularity needs a held last heading.
            const float horizontal=std::hypot(facing.x,facing.z);
            if(horizontal<.1f)verticalHeading=true;
            else if(horizontal>.15f)verticalHeading=false;
            target=verticalHeading ? (fresh?bodyYaw:yaw) : std::atan2(facing.x,facing.z);
        }
        yaw=allowBodyTurn ? BodyAngle(target) : bodyYaw;
        rotating=allowBodyTurn && std::fabs(BodyAngle(yaw-bodyYaw))>1.e-6f;
        heading.active=allowBodyTurn;heading.target=yaw;
        reason=walking?3:translating?1:rotating?2:0;
        serial=frame;time=now;base=artificial;
        const Vec hands[2]={left,right};
        for(int i=0;i<2;++i) {
            handTravel[i]=Finite({IdentityBasis(),hands[i]}) ? Length(Flat(Sub(hands[i],previousHands[i]))) : 0;
            previousHands[i]=Finite({IdentityBasis(),hands[i]}) ? hands[i] : Vec{};
        }
        visualHead=renderHead=head;visualOffset=renderOffset=offset;visualCorrection={};
    }
};
}
