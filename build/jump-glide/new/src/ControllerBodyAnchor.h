#pragma once
#include "BodyFollower.h"
#include "BodyTurnDetector.h"

namespace tr::firstperson {
// Tracking-space adapter. Horizontal neck-pivot displacement belongs to roomscale.
// Body FACING comes from BodyTurnDetector: HMD and both controllers together
// separate a physical turn (Lara rotates) from a head-only glance (she does
// not). Controllers never veto translation. Inspired by
// REFramework FirstPerson::update_player_roomscale / update_player_body_rotation
// (22c713cef9372b918c08d3c0550fcec0ea6714e4), implemented for TR's existing sweep.
// The legacy name is retained for rendering/calibration call-site compatibility.
struct ControllerBodyAnchor {
    struct Heading {bool sampleAccepted=false;bool active=false;float target=0;} heading;struct {bool moving=false;double last=0;} stepIntent;double moved=0;
    bool valid=false,held=false,rotating=false,translating=false;
    BodyTurnDetector turn;
    uint64_t serial=0;double time=0;
    float base=0,yaw=0,height=0,neckLength=.15f,turnOutput=0;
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
    // Camera minus Lara's eye. Her eye sits one neutral neck lever in front of
    // the player's neck pivot along HER facing: a glance (fixed facing) leaves
    // it planted while the camera swings about the neck, and once a physical
    // turn brings her facing to the gaze it lands exactly on the camera again.
    // It must not depend on the yaw at which tracking began; that history made
    // the camera orbit off-centre during real turns until a full revolution.
    Vec MeshOffset(float bodyYaw) const {
        return Sub(Add(offset,neckReference),YawVector({0,0,neckLength},bodyYaw));
    }
    void Update(uint64_t frame,double now,Vec eye,Vec left,Vec right,float artificial,float bodyYaw,
                bool tracked,bool walking,float headYaw=0,float neckMetres=.15f,Vec forward={},
                float physicalHeightDrop=0,bool allowBodyTurn=true,float orientationYaw=NAN,
                const Basis* orientations=nullptr,bool handsTracked=true) {
        if(!tracked || !Finite({IdentityBasis(),eye}) ||
           !std::isfinite(now+artificial+bodyYaw+headYaw+neckMetres)) {Reset();return;}
        if(valid && serial==frame && base==artificial)return;
        const bool fresh=!valid || now<time || now-time>.5;
        const Vec lever=NeckLever(neckMetres,headYaw,forward,orientations);
        const Vec before=head;
        if(fresh) {
            Reset();valid=true;height=eye.y;
            neckReference=lever;
        }
        // This reference belongs to physical tracking space, just like the
        // current lever. Artificial yaw rotates their world-space result; it
        // must not rewrite the user's anatomy/reference inside tracking space.
        // Never rewrite vertical tracking/calibration, or accumulate deltas
        // across a reset. The VR origin and collision consumer own rebasing.
        offset=Sub(lever,neckReference);
        neckLength=std::clamp(neckMetres,0.f,.4f);
        head={eye.x-offset.x,height,eye.z-offset.z};
        translating=!fresh && Length(Flat(Sub(head,before)))>1.e-6f;
        held=!translating;
        // Gaze yaw stays defined at every pitch: when looking down at Lara's
        // hips the top of the head points forward, so it carries the heading.
        Vec facing=forward,up{0,1,0};
        if(orientations && Finite({orientations[0],{}})) {
            const auto& r=orientations[0].r;
            facing={-r[0][2],-r[1][2],r[2][2]};
            up={r[0][1],r[1][1],-r[2][1]};
        } else if(Finite({IdentityBasis(),facing})) {
            const float horizontal=std::hypot(facing.x,facing.z);
            if(horizontal>.0001f) up={-facing.x*facing.y/horizontal,horizontal,-facing.z*facing.y/horizontal};
        }
        const float fallback=std::isfinite(orientationYaw)?orientationYaw:headYaw;
        const float gaze=Finite({IdentityBasis(),facing}) && Length(facing)>.1f ?
            BodyTurnDetector::GazeYaw(facing,up,fallback) : fallback;
        // Rotation is judged about the neck, not the eyes, so a glance's own
        // head swing cannot look like the hands orbiting the body.
        const Vec neck=Sub(eye,lever);
        const float facingTarget=turn.Update(now,gaze,neck,left,right,handsTracked,{},bodyYaw);
        yaw=allowBodyTurn ? facingTarget : bodyYaw;
        rotating=allowBodyTurn && turn.turning;
        // Heading recovery is live only while a turn runs or the rendered body
        // has not yet reached its target. Glances leave it idle.
        heading.active=allowBodyTurn && (rotating || std::fabs(BodyAngle(yaw-bodyYaw))>1.e-4f);
        heading.target=yaw;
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
