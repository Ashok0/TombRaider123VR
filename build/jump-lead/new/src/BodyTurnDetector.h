#pragma once
#include "BodyFollower.h"

namespace tr::firstperson {
// Separates a physical BODY turn from a head-only GLANCE using the HMD and both
// controllers. All inputs are tracking-space metres/radians (+Z forward);
// artificial (stick/snap) yaw must never enter this signal.
//
// Physical model: a glance rotates the head about the neck while the torso,
// and therefore the hands, stay put. A body turn rotates the head AND carries
// both hands around the same vertical axis. Over a short sliding window we
// compare how far the hands swung around the neck with how far the gaze
// swung. Hands following the head (ratio near 1) is a turn; hands lagging well
// behind (ratio near 0, typically ~0.3 from sympathetic arm motion) is a glance.
//
// Only coherent rotation feeds the torso estimate, a deadband absorbs the
// residual sympathetic sway, and once a turn is recognised the body converges
// fully so Lara finishes facing where the player now stands.
struct BodyTurnDetector {
    struct Settings {
        float window=.12f;          // seconds: sliding window for the coherence ratio
        float minCoherence=.45f;    // hand/head rotation ratio below which motion is a glance
        float fullCoherence=.70f;   // ratio at which rotation is fully a body turn
        float maxCoherence=2.5f;    // hands spinning far more than the head: arm gesture, not torso
        float minHeadWindow=.02f;   // radians the head must move in the window to judge coherence
        float headShare=.5f;        // body turn magnitude mixes hand and head swing
        float deadband=.30f;        // radians of torso evidence before Lara starts turning
        float settle=.35f;          // seconds without coherent rotation ends a turn
        float recenter=.5f;         // seconds: during a confirmed turn, realign body with gaze
        float leak=.10f;            // rad/s: torso evidence relaxes toward the body at rest
        float neckLimit=2.0f;       // radians: no real glance exceeds this head/torso twist
        float untrackedSlack=1.0f;  // radians of head slack when the hands give no evidence
        float minHandRadius=.06f;   // metres from the neck for a hand to carry yaw evidence
    };
    bool valid=false,turning=false,handEvidence=false;
    float body=0,torso=0,gaze=0;
    float windowHands=0,windowGaze=0,coherence=0;
    double time=0,lastRotation=0;
    Vec pivot{},hands[2]{};bool handsTracked=false;

    void Reset() {*this={};}
    // Robust heading at every pitch: when looking down the top of the head
    // points forward; when looking up it points back. Roll barely matters.
    static float GazeYaw(Vec forward,Vec up,float fallback) {
        const float s=forward.y<0 ? 1.f : -1.f;
        const Vec d{forward.x+up.x*s,0,forward.z+up.z*s};
        if(!std::isfinite(d.x+d.z) || std::hypot(d.x,d.z)<.05f) return fallback;
        return std::atan2(d.x,d.z);
    }
    // Best rigid yaw (about the vertical through each frame's own neck pivot)
    // carrying the previous hand layout onto the current one.
    static bool HandRotation(Vec pivotBefore,const Vec (&before)[2],Vec pivotAfter,const Vec (&after)[2],float minRadius,float& out) {
        float cross=0,dot=0;int used=0;
        for(int i=0;i<2;++i) {
            const Vec a=Flat(Sub(before[i],pivotBefore)),b=Flat(Sub(after[i],pivotAfter));
            if(Length(a)<minRadius || Length(b)<minRadius) continue;
            cross+=a.z*b.x-a.x*b.z;dot+=a.x*b.x+a.z*b.z;++used;
        }
        if(!used || dot<=0) return false;
        out=std::atan2(cross,dot);return std::isfinite(out);
    }
    // Returns the tracking-space body yaw Lara should face.
    // initialBody seeds a fresh detector (e.g. the currently rendered facing)
    // so restarting after a tracking gap never snaps Lara to the gaze.
    float Update(double now,float gazeYaw,Vec neckPivot,Vec left,Vec right,bool tracked,const Settings& s={},float initialBody=NAN) {
        if(!std::isfinite(now+gazeYaw) || !Finite({IdentityBasis(),neckPivot})) {Reset();return std::isfinite(initialBody) ? initialBody : gazeYaw;}
        tracked=tracked && Finite({IdentityBasis(),left}) && Finite({IdentityBasis(),right});
        if(!valid || now<time || now-time>.5) {
            const bool keep=valid;const float kept=body;
            Reset();valid=true;body=torso=keep ? kept : std::isfinite(initialBody) ? BodyAngle(initialBody) : gazeYaw;
            gaze=gazeYaw;time=lastRotation=now;pivot=neckPivot;hands[0]=left;hands[1]=right;handsTracked=tracked;
            return body;
        }
        const float dt=float(now-time);
        const float dGaze=BodyAngle(gazeYaw-gaze);
        const Vec current[2]={left,right};
        float dHands=0;
        handEvidence=tracked && handsTracked && HandRotation(pivot,hands,neckPivot,current,s.minHandRadius,dHands);
        if(!handEvidence) dHands=0;
        const float decay=dt>0 ? std::exp(-dt/s.window) : 1.f;
        windowGaze=windowGaze*decay+dGaze;windowHands=windowHands*decay+dHands;
        coherence=std::fabs(windowGaze)>=s.minHeadWindow ? windowHands/windowGaze : 0.f;
        float weight=0;
        if(handEvidence && std::fabs(windowGaze)>=s.minHeadWindow && coherence<=s.maxCoherence)
            weight=std::clamp((coherence-s.minCoherence)/(s.fullCoherence-s.minCoherence),0.f,1.f);
        const float step=weight*((1-s.headShare)*dHands+s.headShare*dGaze);
        torso=BodyAngle(torso+step);
        if(std::fabs(step)>.0005f) lastRotation=now;
        // A neck cannot twist without limit. Beyond it the body must have
        // turned, whatever the hands did (also covers lost controllers).
        const float limit=handEvidence ? s.neckLimit : s.untrackedSlack;
        const float twist=BodyAngle(gazeYaw-torso);
        bool beyondNeck=false;
        if(std::fabs(twist)>limit) {torso=BodyAngle(gazeYaw-std::copysign(limit,twist));lastRotation=now;beyondNeck=true;}
        const float deviation=BodyAngle(torso-body);
        // Exceeding the neck limit is conclusive: no deadband before following.
        if(!turning && (beyondNeck || std::fabs(deviation)>s.deadband)) turning=true;
        if(turning) {
            // A turn that began mid-glance carries the old head/torso offset
            // with it. Physical turns end with head and shoulders realigned,
            // so only an already-confirmed turn may draw the body to the gaze.
            if(dt>0) torso=BodyAngle(torso+BodyAngle(gazeYaw-torso)*(1-std::exp(-dt/s.recenter)));
            body=torso;
            if(now-lastRotation>s.settle) turning=false;
        } else if(std::fabs(windowHands)<.01f) {
            // Sympathetic sway that never became a turn decays away.
            const float relax=std::min(std::fabs(deviation),s.leak*dt);
            torso=BodyAngle(torso-std::copysign(relax,deviation));
        }
        gaze=gazeYaw;time=now;pivot=neckPivot;hands[0]=left;hands[1]=right;handsTracked=tracked;
        return body;
    }
};
}
