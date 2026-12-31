#pragma once
#include "FirstPersonBodyIK.h"
#include <cstdint>

namespace tr::firstperson {
inline float BodyAngle(float angle) { return std::remainder(angle,6.28318530718f); }
inline Vec Flat(Vec v) { return {v.x,0,v.z}; }
inline Vec YawVector(Vec v,float yaw) {
    return {v.x*std::cos(yaw)+v.z*std::sin(yaw),v.y,-v.x*std::sin(yaw)+v.z*std::cos(yaw)};
}
struct BodyFollowSettings {
    float yawSlack=.785398163f;
    float leanRadius=.15f, leanRelease=.09f, followSpeed=.9f;
};
// Capture once in an ordinary standing pose. Size is not a per-frame IK
// degree of freedom: ducking, walking and leaning must never shrink the body.
struct BodySizeCalibration {
    bool valid=false;
    float factor=1,units=0,standingStature=0,eyeGap=0;
    bool torsoFitted=false;
    void Reset() { *this={}; }
    bool Capture(const Frame (&native)[15],Vec anchor,float standingEyeY,float worldUnits) {
        if(valid) return true;
        if(!std::isfinite(standingEyeY+worldUnits) || worldUnits<=1) return false;
        for(const auto& joint:native) if(!Finite(joint)) return false;
        const float floor=std::max(native[3].origin.y,native[6].origin.y);
        const float available=floor-standingEyeY;
        float relaxedHipHeight=0;
        for(int first:{1,4}) {
            const float a=Length(Sub(native[first+1].origin,native[first].origin));
            const float b=Length(Sub(native[first+2].origin,native[first+1].origin));
            if(a<.001f || b<.001f) return false;
            // Near full extension defines standing stature. Even 1% of leg
            // length left unused produces a visible ~16-degree knee bend.
            relaxedHipHeight+=(a+b)*.99995f+native[first].origin.y-native[0].origin.y;
        }
        const float stature=relaxedHipHeight*.5f+native[0].origin.y-anchor.y;
        if(!std::isfinite(stature+available) || stature<worldUnits*.5f || available<worldUnits*.5f) return false;
        factor=std::clamp(available/stature,.5f,1.5f);units=worldUnits;standingStature=stature;valid=true;return true;
    }
    bool FitTorso(const Frame (&native)[15],Vec low,Vec high,float standingEyeY) {
        if(!valid || torsoFitted || units<=1 || standingStature<=0) return false;
        const float floor=std::max(native[3].origin.y,native[6].origin.y);
        float uprightHip=-INFINITY;
        for(int first:{1,4}) {
            const float a=Length(Sub(native[first+1].origin,native[first].origin));
            const float b=Length(Sub(native[first+2].origin,native[first+1].origin));
            const Vec delta=Sub(native[first+2].origin,native[first].origin);
            const float reach=(a+b)*.99995f,horizontal=delta.x*delta.x+delta.z*delta.z;
            if(horizontal>=reach*reach) return false;
            uprightHip=std::max(uprightHip,native[first+2].origin.y-std::sqrt(reach*reach-horizontal)-
                (native[first].origin.y-native[0].origin.y));
        }
        float top=INFINITY;
        for(int corner=0;corner<8;++corner) {
            const Vec local{corner&1 ? high.x : low.x,corner&2 ? high.y : low.y,corner&4 ? high.z : low.z};
            top=std::min(top,Transform(native[7],local).y);
        }
        // Measure the visible collar at FULL leg extension. Calibrating from
        // a bent animation fits a taller torso once the standing constraint
        // subsequently lifts the pelvis. Keep a fixed eye-to-collar reserve.
        top+=uprightHip-native[0].origin.y;
        const float height=floor-top,available=floor-standingEyeY-units*.25f;
        if(!std::isfinite(height+available) || height<units*.4f || available<=0) return false;
        // Uniform, floor-anchored fitting preserves proportions. Limit the
        // refinement to 15%; never resize continuously with gaze or crouch.
        const float fitted=std::clamp(available/height,factor*.85f,factor);
        eyeGap=(factor-fitted)*standingStature;
        factor=fitted;torsoFitted=true;return true;
    }
};
// Evaluate hands in the BODY frame, never the current gaze frame. Looking
// aside cannot turn two stationary forward controllers into a new body hint.
inline bool HandsSupportFacing(Vec left,Vec right,Vec leftAim,Vec rightAim,float yaw,bool held=false) {
    const Vec forward{std::sin(yaw),0,std::cos(yaw)};
    Vec a{},b{};
    return Unit(Flat(leftAim),a) && Unit(Flat(rightAim),b) &&
        Dot(Flat(left),forward)>(held ? .10f : .15f) && Dot(Flat(right),forward)>(held ? .10f : .15f) &&
        Dot(a,forward)>(held ? .65f : .8f) && Dot(b,forward)>(held ? .65f : .8f);
}
inline float BodyChestTwist(float headTwist,bool handsForward) {
    if(handsForward) return 0;
    const float excess=std::max(0.f,std::fabs(headTwist)-.523598776f); // Neck owns first 30 degrees.
    return std::copysign(std::min(excess*.35f,.34906585f),headTwist);
}
inline float StandingPostureWeight(float drop) {
    const float t=std::clamp((drop-.10f)/.10f,0.f,1.f);
    return 1-t*t*(3-2*t);
}
// World positions are metres. Update once per tracked pose, independent of
// skin/hand/holster passes and stereo eyes. Artificial turns are applied whole.
// Recognize a physical body turn from the HEAD and BOTH hand positions.
// Inputs stay in tracking space: artificial yaw must never enter this signal.
// Head-only glances, aiming one hand, tracking loss and pose discontinuities
// retain the ordinary neck slack instead of dragging the body around.
struct PhysicalBodyTurn {
    bool valid=false;
    uint64_t serial=0;
    double time=0,referenceTime=0;
    float head=0,hand[2]{},radius[2]{},turn=0,pairYaw=0,pairSpan=0,samplePairYaw=0;
    void Reset() { *this={}; }
    float Observe(uint64_t frame,double now,float headYaw,Vec left,Vec right,bool tracked) {
        const Vec hands[2]={Flat(left),Flat(right)};
        float angles[2]{},lengths[2]{};
        if(!tracked || !std::isfinite(now+headYaw) || !Finite({IdentityBasis(),left}) || !Finite({IdentityBasis(),right})) {Reset();return 0;}
        for(int i=0;i<2;++i) {
            lengths[i]=Length(hands[i]);
            if(lengths[i]<.12f || lengths[i]>1.5f) {Reset();return 0;}
            angles[i]=std::atan2(hands[i].x,hands[i].z);
        }
        if(valid && serial==frame) return turn;
        const float delta=BodyAngle(headYaw-head);
        const bool fresh=!valid || now<time || now-time>.1 || now-referenceTime>.25 || std::fabs(delta)>=.35f;
        bool coherent=!fresh && now>time && std::fabs(delta)>.00001f;
        for(int i=0;i<2;++i) {
            const float movement=BodyAngle(angles[i]-hand[i]);
            coherent=coherent && std::fabs(movement-delta)<=std::fabs(delta)*.65f &&
                lengths[i]>radius[i]*.8f && lengths[i]<radius[i]*1.25f;
        }
        // Relative-to-head hand angles also change when the head moves
        // between stationary controllers. The line joining the hands cancels
        // that parallax and must corroborate a real physical turn as well.
        const Vec pair=Sub(hands[1],hands[0]);const float span=Length(pair);
        const float yaw=std::atan2(pair.x,pair.z),pairDelta=BodyAngle(yaw-pairYaw);
        const float pairStep=BodyAngle(yaw-samplePairYaw);samplePairYaw=yaw;
        // Do not spend old hand motion on a new head-only glance after stopping.
        coherent=coherent && pairStep*delta>0 && std::fabs(pairStep)>.00001f && pairSpan>.12f && span>pairSpan*.9f && span<pairSpan*1.1f &&
            std::fabs(BodyAngle(pairDelta-delta))<=std::fabs(delta)*.35f;
        turn=coherent ? delta : 0.f;
        // A rejected noisy sample is not a new motion reference. Accumulate
        // up to 250 ms, then emit the full corroborated angle exactly once.
        // Otherwise controller jitter permanently loses degrees every frame.
        // Discontinuities and uncorroborated gestures still expire normally.
        if(coherent || fresh) {
            head=headYaw;pairYaw=yaw;pairSpan=span;referenceTime=now;
            for(int i=0;i<2;++i) {hand[i]=angles[i];radius[i]=lengths[i];}
        }
        valid=true;serial=frame;time=now;
        return turn;
    }
};
// Independent body-relative hand bearings: unlike the line joining the
// controllers, these remain usable when the hands meet or change spacing.
// Calibrate each hand's rest angle so an asymmetric stance is not a turn.
// The third cue is the last head-corroborated controller frame, carried by
// controller motion. Substituting live HMD yaw here breaks the planted hold.
struct BodyRelativeFacing {
    float handOffset[2]{};
    void Capture(Vec anchor,float bodyYaw,Vec left,Vec right) {
        const Vec pelvis=Sub(anchor,YawVector({0,0,.15f},bodyYaw));
        const Vec hands[2]={left,right};
        for(int i=0;i<2;++i) {
            const Vec arm=Flat(Sub(hands[i],pelvis));
            handOffset[i]=BodyAngle(std::atan2(arm.x,arm.z)-bodyYaw);
        }
    }
    float Estimate(Vec anchor,float bodyYaw,float confirmedFacing,Vec left,Vec right) const {
        const float guide=confirmedFacing;
        const Vec pelvis=Sub(anchor,YawVector({0,0,.15f},bodyYaw));
        const Vec hands[2]={left,right};
        // Average offsets around the accepted guide, including when that guide
        // lies opposite the current body. +/-180 wrap must not cancel votes.
        const float guideWeight=.5f+std::clamp(std::fabs(BodyAngle(guide-bodyYaw))/.8f,0.f,1.f);
        float sum=0,weight=guideWeight;
        for(int i=0;i<2;++i) {
            const Vec arm=Flat(Sub(hands[i],pelvis));const float reach=Length(arm);
            if(reach<.08f) continue;
            const float hint=BodyAngle(std::atan2(arm.x,arm.z)-handOffset[i]);
            const float offset=std::clamp(BodyAngle(hint-guide),-.9f,.9f);
            const float w=std::clamp(reach/.45f,.25f,1.5f);
            sum+=offset*w;weight+=w;
        }
        return BodyAngle(guide+sum/weight);
    }
};
// Infer a planted stance until sustained head + bilateral controller motion
// supports a whole-body turn. This is deliberately conservative: three tracked
// devices cannot observe feet, and a glance with small hand adjustments is not
// sufficient evidence to move the inferred stance.
struct RoomscaleHeadingRecovery {
    BodyRelativeFacing bodyFacing;
    bool valid=false,active=false,established=false,turning=false,sampleAccepted=false;
    float target=0,headReference=0;
    float facingOrigin=0,bodyOrigin=0;Vec facingAnchor{},facingMid{};
    Vec eyeReference{},hands[2]{},lastHands[2]{},quietHands[2]{};
    double referenceTime=0,quietSince=0,geometryRejectedSince=-1;int coherentSamples=0;Vec evaluatedHands[2]{};
    Vec filteredHands[2]{},windowHands[2]{},windowRawHands[2]{};
    double filterTime=0,windowTime=0,continuousUntil=0,stillSince=-1;
    float windowHead=0;
    void Capture(Vec eye,Vec left,Vec right,float headYaw,double now) {
        headReference=headYaw;geometryRejectedSince=-1;
        filteredHands[0]=windowHands[0]=windowRawHands[0]=left;
        filteredHands[1]=windowHands[1]=windowRawHands[1]=right;
        filterTime=windowTime=now;windowHead=headYaw;continuousUntil=0;stillSince=-1;
        eyeReference=eye;hands[0]=lastHands[0]=quietHands[0]=left;
        hands[1]=lastHands[1]=quietHands[1]=right;referenceTime=quietSince=now;turning=false;coherentSamples=0;evaluatedHands[0]=left;evaluatedHands[1]=right;
    }
    void Replant(Vec left,Vec right,Vec anchor,float bodyYaw) {
        const Vec pair=Sub(right,left);facingOrigin=std::atan2(pair.x,pair.z);
        bodyOrigin=active ? target : bodyYaw;facingAnchor=anchor;facingMid=Scale(Add(left,right),.5f);
        bodyFacing.Capture(anchor,bodyOrigin,left,right);
    }
    void Update(Vec eye,Vec left,Vec right,float bodyYaw,float headYaw,double now,Vec anchor={}) {
        sampleAccepted=false;
        if(!valid) {
            valid=true;target=bodyYaw;
            Capture(eye,left,right,headYaw,now);Replant(left,right,anchor,bodyYaw);return;
        }
        // Expired turn evidence is discarded BEFORE examining another head
        // pose. Old hand motion cannot be revived by the next glance.
        if(turning && now>continuousUntil) {Capture(eye,left,right,headYaw,now);return;}
        const float filterWeight=1-std::exp(-35*float(std::clamp(now-filterTime,0.,.1)));
        filterTime=now;
        filteredHands[0]=Add(filteredHands[0],Scale(Sub(left,filteredHands[0]),filterWeight));
        filteredHands[1]=Add(filteredHands[1],Scale(Sub(right,filteredHands[1]),filterWeight));
        if(active && std::fabs(BodyAngle(target-bodyYaw))<.00001f) active=false;
        if(Length(Flat(Sub(left,quietHands[0])))>.02f || Length(Flat(Sub(right,quietHands[1])))>.02f) {
            quietHands[0]=left;quietHands[1]=right;quietSince=now;
        }
        // Replant after the hands settle. A previous successful turn must not
        // permanently lower the evidence required for the next one.
        if(now-quietSince>.65) {Capture(eye,left,right,headYaw,now);Replant(left,right,anchor,bodyYaw);return;}
        const Vec beforePair=Flat(Sub(hands[1],hands[0])),afterPair=Flat(Sub(right,left));
        const float beforeSpan=Length(beforePair),afterSpan=Length(afterPair);
        // Hand spacing is a pose choice, not evidence that feet stopped.
        // Refresh unusable geometry so one changed pose cannot latch us out.
        if(beforeSpan<.05f || afterSpan<.05f) {
            if(geometryRejectedSince<0) geometryRejectedSince=now;
            else if(now-geometryRejectedSince>.25) Capture(eye,left,right,headYaw,now);
            return;
        }
        if(turning && Length(Flat(Sub(left,lastHands[0])))<1.e-6f && Length(Flat(Sub(right,lastHands[1])))<1.e-6f) {
            if(stillSince<0) stillSince=now;
            else if(now-stillSince>.1) Capture(eye,left,right,headYaw,now);
            return;
        }
        stillSince=-1;
        const float heading=BodyAngle(std::atan2(afterPair.x,afterPair.z)-std::atan2(beforePair.x,beforePair.z));
        const float headTurn=BodyAngle(headYaw-headReference);
        const Vec beforeMid=Scale(Add(hands[0],hands[1]),.5f),afterMid=Scale(Add(left,right),.5f);
        const Vec predictedEye=Add(afterMid,YawVector(Sub(eyeReference,beforeMid),heading));
        // Reject gestures that deform the tracked triangle instead of carrying
        // head and hands together. Allow modest elbow articulation during turns.
        if(!turning && Length(Flat(Sub(predictedEye,eye)))>.10f) {
            // Keep absolute facing/anchor origins, but learn the new elbow
            // posture. Reacquisition still requires fresh bilateral travel.
            if(geometryRejectedSince<0) geometryRejectedSince=now;
            else if(now-geometryRejectedSince>.25) Capture(eye,left,right,headYaw,now);
            return;
        }
        geometryRejectedSince=-1;
        if(!turning) {
            // A short hand-to-hand line magnifies wrist adjustments. Require
            // the independently measured hand midpoint around the head to
            // corroborate entry; close hands can still make a real turn.
            if(beforeSpan<.12f || afterSpan<.12f) {
                const Vec before=Flat(Sub(beforeMid,eyeReference)),after=Flat(Sub(afterMid,eye));
                const float midTurn=BodyAngle(std::atan2(after.x,after.z)-std::atan2(before.x,before.z));
                if(Length(before)<.12f || Length(after)<.12f || midTurn*headTurn<=0 ||
                   std::fabs(BodyAngle(midTurn-headTurn))>std::max(.04f,std::fabs(headTurn)*.4f)) return;
            }
            if(Length(Flat(Sub(left,evaluatedHands[0])))<.025f || Length(Flat(Sub(right,evaluatedHands[1])))<.025f) return;
            evaluatedHands[0]=left;evaluatedHands[1]=right;
            if(headTurn*heading<=0 || std::fabs(BodyAngle(headTurn-heading))>std::max(.12f,std::fabs(heading)*.45f)) {
                coherentSamples=0;return;
            }
            ++coherentSamples;
            if(coherentSamples<2 || now-referenceTime<.12 || std::fabs(heading)<.22f ||
               Length(Flat(Sub(left,hands[0])))<.07f || Length(Flat(Sub(right,hands[1])))<.07f) return;
            filteredHands[0]=windowHands[0]=windowRawHands[0]=left;
            filteredHands[1]=windowHands[1]=windowRawHands[1]=right;
            windowHead=headYaw;windowTime=now;continuousUntil=now+.38;
        } else {
            // Once intent is established, follow a filtered controller frame
            // continuously. A short history sustains intent through tracking
            // noise; it expires when bilateral motion stops.
            if(now-windowTime>=.18) {
                const auto before=Sub(windowHands[1],windowHands[0]),after=Sub(filteredHands[1],filteredHands[0]);
                const float turn=BodyAngle(std::atan2(after.x,after.z)-std::atan2(before.x,before.z));
                const float head=BodyAngle(headYaw-windowHead);
                const bool support=Length(Flat(Sub(filteredHands[0],windowHands[0])))>.005f &&
                    Length(Flat(Sub(filteredHands[1],windowHands[1])))>.005f &&
                    std::fabs(turn)>.012f;
                // A head-led glance with modest hand drift terminates the
                // intent, including its unfinished blend. It cannot convert
                // old controller momentum into more mesh rotation.
                const bool handGesture=Length(Flat(Sub(left,windowRawHands[0])))>.02f &&
                    Length(Flat(Sub(right,windowRawHands[1])))>.02f;
                const bool headSupports=(!handGesture || std::fabs(head)>.008f) &&
                    !(std::fabs(head)>.20f && std::fabs(head)>std::fabs(turn)*2.2f);
                // Both arms can keep sweeping after the feet and head stop.
                // A successful entry is not permanent permission to follow
                // controller facing; renew it with fresh head agreement too.
                if(support && !headSupports) {
                    target=bodyYaw;active=established=false;
                    Capture(eye,left,right,headYaw,now);Replant(left,right,anchor,bodyYaw);return;
                }
                if(support && headSupports) continuousUntil=now+.38;
                windowHands[0]=filteredHands[0];windowHands[1]=filteredHands[1];windowHead=headYaw;windowTime=now;
                windowRawHands[0]=left;windowRawHands[1]=right;
            }
            if(now>continuousUntil) return;
        }
        // Preserve absolute progress across rejected articulated samples.
        // Only a newly planted stance establishes a new orientation origin.
        const Vec renderPair=Sub(filteredHands[1],filteredHands[0]);
        const float absolute=BodyAngle(std::atan2(renderPair.x,renderPair.z)-facingOrigin);
        // Carry the last head-corroborated frame with accepted controller
        // motion. Live gaze must not enter the blend during a planted glance.
        const float confirmedFacing=BodyAngle(bodyOrigin+absolute);
        // Keep the facing reference controller-owned. A positional correction
        // must not feed back into yaw and turn a head glance into rotation.
        const Vec renderMid=Scale(Add(filteredHands[0],filteredHands[1]),.5f);
        const Vec facingReference=Add(renderMid,YawVector(Sub(facingAnchor,facingMid),absolute));
        target=bodyFacing.Estimate(facingReference,bodyYaw,confirmedFacing,filteredHands[0],filteredHands[1]);
        active=established=turning=sampleAccepted=true;
        lastHands[0]=left;lastHands[1]=right;
    }
};
struct BodyFollower {
    PhysicalBodyTurn physicalTurn;
    bool valid=false,turning=false,stepping=false,supportedHands=false,physicalLocked=true;
    uint64_t serial=0;
    double time=0;
    float yaw=0,base=0,phase=0,stepWeight=0,pendingPhysicalTurn=0;
    Vec root{},nativeRoot{},lastPivot{},stepDirection{0,0,1};
    void Reset() { *this={}; }
    // Cached yaw belongs to cached base, which can lag a native roll or stick
    // turn until rendering resumes. Queries must name the frame they need.
    float TrackingYaw() const { return BodyAngle(yaw-base); }
    float WorldYaw(float artificialYaw) const { return BodyAngle(TrackingYaw()+artificialYaw); }
    void Update(uint64_t frame,double now,float artificialYaw,float headYaw,float travelYaw,
                Vec goal,Vec native,bool moving,const BodyFollowSettings& s,Vec turnPivot={},bool handsForward=false,
                bool pivotFootprint=false,float trackedTurn=0,bool holdPhysical=false,bool holdHeadTurn=false,float physicalTarget=NAN,bool allowHeldTurn=false,bool fixedRoomscalePivot=false) {
        if(!std::isfinite(now+artificialYaw+headYaw+travelYaw) ||
           !Finite({IdentityBasis(),goal}) || !Finite({IdentityBasis(),native})) { Reset();return; }
        if(!valid || now<time || now-time>.25 || Length(Sub(native,nativeRoot))>2) {
            valid=true;turning=stepping=false;serial=frame;time=now;
            yaw=headYaw;base=artificialYaw;root=Flat(goal);nativeRoot=native;lastPivot=Flat(turnPivot);phase=stepWeight=0;pendingPhysicalTurn=0;
            stepDirection=YawVector({0,0,1},headYaw);
            supportedHands=handsForward;physicalLocked=true;return;
        }
        // Transport the IK footprint with the accepted body anchor before
        // rotating it. Orbiting the old root around a newly moved pivot makes
        // the feet drift away from the pelvis on every physical-turn sample.
        if(serial!=frame || artificialYaw!=base) {
            if(pivotFootprint && holdPhysical && !moving && (!fixedRoomscalePivot || artificialYaw!=base)) root=Add(root,Sub(Flat(turnPivot),lastPivot));
            lastPivot=Flat(turnPivot);
        }
        const float turn=BodyAngle(artificialYaw-base);
        if(turn!=0) {
            stepDirection=YawVector(stepDirection,turn);
            pendingPhysicalTurn=0;physicalLocked=true;
            yaw=BodyAngle(yaw+turn);
            root=Add(Flat(turnPivot),YawVector(Sub(root,Flat(turnPivot)),turn));
            if(pivotFootprint && !fixedRoomscalePivot) goal=Add(Flat(turnPivot),YawVector(Sub(goal,Flat(turnPivot)),turn));
        }
        base=artificialYaw;
        if(serial==frame) return;
        supportedHands=handsForward;
        const float dt=float(std::clamp(now-time,0.0,.05));time=now;serial=frame;
        // Artificial travel carries the body; physical root consumption must
        // not count the same HMD displacement a second time.
        if(moving) root=Add(root,Flat(Sub(native,nativeRoot)));
        nativeRoot=native;
        // Corroborated roomscale turning follows the same pivot as a stick
        // turn. Preserve any existing head-only glance rather than snapping
        // the torso to the current gaze when the whole body starts turning.
        const bool recoveringHeading=std::isfinite(physicalTarget) && !moving;
        if(moving || recoveringHeading) pendingPhysicalTurn=0;
        else if(std::isfinite(trackedTurn)) pendingPhysicalTurn=BodyAngle(pendingPhysicalTurn+trackedTurn);
        // Separate the planted lower body from the desired torso facing.
        // A meaningful accepted angular error releases the lock; frame-time
        // convergence then follows continuously instead of timing motion packets.
        const float facingError=recoveringHeading ? BodyAngle(physicalTarget-yaw) : 0.f;
        if(recoveringHeading && allowHeldTurn && std::fabs(facingError)>.008726646f) physicalLocked=false;
        if(!recoveringHeading) physicalLocked=true;
        float physical=recoveringHeading && !physicalLocked ?
            std::clamp(facingError*(1-std::exp(-50*dt)),-3.14159265f*dt,3.14159265f*dt) :
            !recoveringHeading && (!holdPhysical || allowHeldTurn) && !moving ? std::clamp(pendingPhysicalTurn,-.35f,.35f) : 0.f;
        if(recoveringHeading && !allowHeldTurn && std::fabs(facingError)<.008726646f) {
            physical=facingError;physicalLocked=true;
        }
        if(!recoveringHeading) pendingPhysicalTurn-=physical;
        yaw=BodyAngle(yaw+physical);
        if(pivotFootprint && physical!=0 && !fixedRoomscalePivot) {
            root=Add(Flat(turnPivot),YawVector(Sub(root,Flat(turnPivot)),physical));
            goal=Add(Flat(turnPivot),YawVector(Sub(goal,Flat(turnPivot)),physical));
        }
        const float delta=BodyAngle(headYaw-yaw);
        // Angular slack, without a timed chase: every degree beyond the
        // boundary is carried in this pose. Stopping the head stops the body.
        const bool supported=handsForward && !moving && !turning && std::fabs(delta)<1.3962634f;
        // A positional controller hold freezes physical body following;
        // explicit stick motion still owns travel and artificial yaw above.
        const float change=moving ? BodyAngle(travelYaw-yaw) : (holdPhysical || holdHeadTurn || supported) ? 0.f :
            delta-std::clamp(delta,-s.yawSlack,s.yawSlack);
        turning=std::fabs(change)>.00001f;
        yaw=BodyAngle(yaw+change);
        if(pivotFootprint && change!=0) {
            root=Add(Flat(turnPivot),YawVector(Sub(root,Flat(turnPivot)),change));
            if(!fixedRoomscalePivot) goal=Add(Flat(turnPivot),YawVector(Sub(goal,Flat(turnPivot)),change));
        }
        if(fixedRoomscalePivot && holdPhysical && !moving) root=Flat(goal);
        const Vec offset=holdPhysical && !moving ? Vec{} : Flat(Sub(goal,root));const float distance=Length(offset);
        // Once an actual step starts, bring the visual body back under the
        // player. Collision-root hysteresis can retain a larger lean margin;
        // retaining it here as well leaves a permanent torso displacement.
        const float settleRadius=std::min(s.leanRelease,.02f);
        if(!stepping && distance>std::min(s.leanRadius,.04f)) stepping=true;
        if(stepping && distance<=settleRadius+.001f) stepping=false;
        Vec move{};
        if(distance>0 && (moving || stepping)) {
            const float excess=std::max(0.f,distance-(moving ? 0.f : settleRadius));
            move=Scale(offset,std::min(excess,s.followSpeed*dt)/distance);root=Add(root,move);
        }
        // Only accepted physical translation drives the inferred walking legs.
        // Turning in place and stick travel must not start a roomscale stride.
        const float stride=moving ? 0.f : Length(move);
        if(stride>.00001f) stepDirection=Scale(move,1/stride);
        phase=std::fmod(phase+stride*15.f,6.28318530718f);
        const float weight=dt>0 ? std::clamp(stride/(dt*.18f),0.f,1.f) : 0.f;
        stepWeight+=(weight-stepWeight)*(1-std::exp(-12*dt));
        if(weight==0 && stepWeight<.001f) stepWeight=0;
    }
};
struct RoomscaleFollower {
    bool following=false;
    Vec Request(Vec offset,float dt,const BodyFollowSettings& s) {
        offset=Flat(offset);const float distance=Length(offset);
        if(!std::isfinite(distance) || distance>2 || !std::isfinite(dt)) { following=false;return {}; }
        if(!following && distance>s.leanRadius) following=true;
        if(following && distance<=s.leanRelease+.001f) following=false;
        if(!following || distance==0) return {};
        return Scale(offset,std::min(std::max(0.f,distance-s.leanRelease),s.followSpeed*std::clamp(dt,0.f,.05f))/distance);
    }
};
// A real jump: the neck rises fast above where the player has been standing
// still. The baseline follows settled standing height, so calibration error
// or a change of posture does not matter; a squat, rising slowly onto tiptoe
// or standing back up from a crouch does not fire. Re-arms only after standing
// still again, so one leap gives one jump. A detected leap is held for a short
// while, so it still lands if Lara becomes able to jump a moment later.
struct PhysicalJump {
    static constexpr float kRise=.05f;    // metres above settled standing
    static constexpr float kSpeed=.9f;    // peak upward neck speed, m/s
    static constexpr double kArm=.2,kHold=.3,kPress=.15;
    bool valid=false,armed=false;
    // Per-update reports for logging.
    bool fired=false,detected=false,expired=false,nearMiss=false;
    float baseline=0,last=0,velocity=0,peak=0,rise=0,maxRise=0;
    double lastTime=0,stillSince=0,pressUntil=0,pendingUntil=0;
    // drop: metres below standing (negative is above). True while the
    // synthetic Jump press should be held.
    bool Update(bool enabled,float drop,double now) {
        fired=detected=expired=nearMiss=false;
        if(!std::isfinite(drop) || !std::isfinite(now)) { valid=armed=false;pendingUntil=0;return now<pressUntil; }
        if(!valid || now<lastTime || now-lastTime>.1) {
            valid=true;armed=false;baseline=last=drop;velocity=peak=maxRise=0;lastTime=stillSince=now;
            return now<pressUntil;
        }
        const double dt=now-lastTime;
        if(dt<=0) return now<pressUntil;
        const float speed=float((last-drop)/dt);
        velocity+=(speed-velocity)*float(std::min(1.0,dt/.03));
        last=drop;lastTime=now;
        const bool still=std::fabs(velocity)<.25f && drop<.2f;
        if(!still) {
            stillSince=now;
            peak=std::max(peak,velocity);
            maxRise=std::max(maxRise,baseline-drop);
        } else {
            // A movement just ended: report a near miss so tuning has data.
            if(armed && maxRise>=.03f && !pendingUntil) { nearMiss=true;rise=maxRise; }
            peak=maxRise=0;
            baseline+=(drop-baseline)*float(std::min(1.0,dt/.5));
            if(now-stillSince>=kArm) armed=true;
        }
        if(drop>.3f) armed=false; // crouching is not a take-off
        if(armed && baseline-drop>=kRise && peak>=kSpeed) {
            armed=false;detected=true;rise=baseline-drop;pendingUntil=now+kHold;
        }
        if(pendingUntil) {
            if(enabled) { pendingUntil=0;fired=true;pressUntil=now+kPress; }
            else if(now>=pendingUntil) { pendingUntil=0;expired=true; }
        }
        return now<pressUntil;
    }
};
struct HeightCrouch {
    bool active=false;
    bool standingOverride=false,standHeld=false;
    bool Update(bool enabled,float drop,bool stand=false) {
        if(!std::isfinite(drop)) { *this={};return false; }
        // TR1/2 can restore the visible body by button while still physically
        // low. Rearm only after rising, rather than hiding again next poll.
        if(drop<=.23f) standingOverride=false;
        // Keep a button override through a jump/fall until the player rises.
        if(!enabled) { active=false;standHeld=stand;return false; }
        if(stand && !standHeld && (active || drop>=.55f)) standingOverride=true;
        standHeld=stand;
        if(standingOverride) active=false;
        // Allow a visible IK squat before native Duck hides the body.
        else if(!active && drop>=.55f) active=true;
        else if(active && drop<=.23f) active=false;
        return active;
    }
};
// TR3 Modern Controls have a built-in crouch toggle (no TR4/5 hold setting).
// Present physical posture as the native latch during Lara simulation, with
// no repeated button press that could toggle it back off. Native clearance and
// crawl/duck/stand animations still own the actual transition.
struct PhysicalCrouchInputScope {
    static constexpr uint32_t Duck=uint32_t(1)<<29, Latch=0x40;
    uint32_t* input=nullptr;
    uint32_t* flags=nullptr;
    uint32_t savedDuck=0,savedLatch=0;
    bool modern=false,held=false;
    PhysicalCrouchInputScope(uint32_t* nativeInput,uint32_t* nativeFlags,bool modernControls,bool physicalHeld)
        :input(nativeInput),flags(nativeFlags),modern(modernControls),held(physicalHeld) {
        if(!input || !flags) { input=flags=nullptr;return; }
        savedDuck=*input&Duck;savedLatch=*flags&Latch;
        if(modern) {
            *flags=(*flags&~Latch)|((held || savedDuck) ? Latch : 0);
            *input&=~Duck;
        } else if(held) *input|=Duck;
    }
    ~PhysicalCrouchInputScope() {
        if(!input) return;
        *input=(*input&~Duck)|savedDuck;
        // A physical hold must not leave a new toggle behind outside the tick.
        // Do not undo a native latch clear (fall/crawl-to-hang), or re-latch
        // after the user stands up. Preserve all unrelated native flag edits.
        if(modern && held && (*flags&Latch)) *flags=(*flags&~Latch)|savedLatch;
    }
    PhysicalCrouchInputScope(const PhysicalCrouchInputScope&)=delete;
    PhysicalCrouchInputScope& operator=(const PhysicalCrouchInputScope&)=delete;
};
// Side/back gaits swing the authored torso even with fixed tracking. Keep the
// last ordinary ground upper-body reference in Lara's root/yaw frame, then
// solve real headset lean and controller motion on top. Animated feet remain
// targets, rather than freezing a whole walking palette.
struct GroundGaitReference {
    bool valid=false;
    Frame local[15]{};
    void Reset() { *this={}; }
    bool Apply(Frame (&pose)[15],const Frame& root,bool sideways,bool capture,bool trackedArms,Vec forward) {
        Frame inverse{};
        if(!Inverse(root,inverse)) return false;
        if(capture && (!valid || !sideways)) {
            for(int j=0;j<15;++j) local[j]=Multiply(inverse,pose[j]);
            valid=true;
        }
        if(!valid || !sideways) return true;
        Frame stable[15]{};
        for(int j=0;j<15;++j) stable[j]=Multiply(root,local[j]);
        const Frame targets[4]={stable[0],stable[7],pose[3],pose[6]};
        if(!ReposeTorso(pose,targets,forward)) return false;
        pose[14]=stable[14];
        if(trackedArms) for(int j=8;j<14;++j) pose[j]=stable[j];
        return true;
    }
};

// Filter only inferred body motion, never tracked head/controller targets.
struct TorsoPoseFilter {
    bool valid=false,mountPending=false,recovering=false,lastGrip=false;
    bool planted=false,standingValid=false;
    uint64_t serial=0;
    double time=0;
    float cadence=1.f/90.f;
    Frame cached[4]{},eyeRelative[4]{},stance[7]{},standingHip{};
    Vec nativeContacts[2]{};
    bool contactsValid=false;
    void Reset() { *this={}; }
    void Mount() { mountPending=true; }
    bool Update(uint64_t frame,double now,const Frame& reference,const Frame& eye,
                bool idle,bool grip,Frame (&pose)[15],Vec forward,bool plant=false,float postureDrop=0,
                const Vec* contacts=nullptr,bool authoredKnees=false) {
        constexpr int joint[4]={0,7,3,6};
        Frame inverse{},inverseEye{};
        if(!Inverse(reference,inverse) || !Inverse(eye,inverseEye)) return false;
        Frame desired[4]{};
        for(int i=0;i<4;++i) desired[i]=Multiply(inverse,pose[joint[i]]);
        const bool fresh=!valid || now<time || (now-time>.25 && !mountPending);
        // Keep contacts AND leg geometry: solving from fresh head-driven legs
        // every frame reintroduces knee jitter even if the feet are filtered.
        const bool hold=plant && idle && !grip && !recovering && !mountPending && !lastGrip;
        if(fresh || !hold) { planted=standingValid=false;contactsValid=false; }
        // STOP may arrive before the sprint/jump palette finishes blending.
        // Only native animation contacts can invalidate the standing latch;
        // tracked eye movement must never feed this comparison.
        if(hold && contacts && contactsValid &&
           (Length(Sub(contacts[0],nativeContacts[0]))>.01f ||
            Length(Sub(contacts[1],nativeContacts[1]))>.01f)) planted=standingValid=false;
        if(hold) {
            if(!planted) {
                for(int j=0;j<7;++j) stance[j]=Multiply(inverse,pose[j]);
                if(contacts) { nativeContacts[0]=contacts[0];nativeContacts[1]=contacts[1];contactsValid=true; }
                planted=true;
            }
            const float support=StandingPostureWeight(postureDrop);
            if(!standingValid && support==1) { standingHip=desired[0];standingValid=true; }
            if(standingValid) {
                const Vec before=desired[0].origin;
                const Vec lean=Flat(Sub(before,standingHip.origin));
                const float distance=Length(lean);
                // The follower and neck already provide roomscale slack.
                // This last stage rejects only residual pose noise; another
                // large lean radius here leaves the hips behind real steps.
                const Vec excess=distance>.02f ? Scale(lean,(distance-.02f)/distance) : Vec{};
                desired[0].origin.x=standingHip.origin.x+excess.x;
                desired[0].origin.z=standingHip.origin.z+excess.z;
                desired[0].origin.y+=(standingHip.origin.y-desired[0].origin.y)*support;
                desired[0].basis=standingHip.basis;
                desired[1].origin=Add(desired[1].origin,Sub(desired[0].origin,before));
            }
            desired[2]=stance[3];desired[3]=stance[6];
        }
        if(fresh) { valid=true;serial=frame;time=now;for(int i=0;i<4;++i) cached[i]=desired[i]; }
        // Simulation can finish a mount between two draws of one tracking
        // sample. Do not swallow that transition by updating lastGrip below
        // without first transporting the cached pose into the new frame.
        if(!fresh && (serial!=frame || grip!=lastGrip || (!grip && mountPending))) {
            const double elapsed=now-time;
            float dt=float(std::clamp(elapsed,0.,.05));time=now;serial=frame;
            if(elapsed>0 && elapsed<=.05) cadence=dt;
            if(!grip && (mountPending || lastGrip)) {
                for(int i=0;i<4;++i) cached[i]=Multiply(inverse,Multiply(eye,eyeRelative[i]));
                recovering=true;mountPending=false;
                dt=std::min(dt,cadence);
            }
            bool settled=true;
            for(int i=0;i<4;++i) {
                if(grip || (!idle && !recovering)) { cached[i]=desired[i];continue; }
                const Vec delta=Sub(desired[i].origin,cached[i].origin);
                const float distance=Length(delta),dead=recovering ? 0.f : .003f;
                if(distance>dead) cached[i].origin=Add(cached[i].origin,
                    Scale(delta,std::min((distance-dead)*(1-std::exp(-12*dt)),1.2f*dt)/distance));
                Frame invCached{};Inverse({cached[i].basis,{}},invCached);
                const Basis deltaRotation=Multiply(desired[i].basis,invCached.basis);
                const auto q=RotationOf(deltaRotation);
                const float angle=2*std::atan2(Length(q.v),std::fabs(q.w));
                const float angularDead=recovering ? 0.f : .0174533f;
                if(angle>angularDead) {
                    // Follow only the excess, as the positional deadzone does.
                    // Applying the WHOLE angle at the boundary produces a
                    // repeated ~0.2-degree pulse from tiny idle animation.
                    const Basis change=LimitRotation(deltaRotation,std::min((angle-angularDead)*(1-std::exp(-12*dt)),4.f*dt));
                    cached[i].basis=Multiply(change,cached[i].basis);
                }
                const float oldScale=Length(Transform(cached[i].basis,{1,0,0}));
                const float newScale=Length(Transform(desired[i].basis,{1,0,0}));
                if(oldScale>1.e-5f) for(auto& row:cached[i].basis.r) for(auto& v:row) v*=newScale/oldScale;
                if(Length(Sub(desired[i].origin,cached[i].origin))>.003f || angle>.02f) settled=false;
            }
            if(recovering && settled) recovering=false;
        }
        lastGrip=grip;
        if(grip) {
            for(int i=0;i<4;++i) { cached[i]=desired[i];eyeRelative[i]=Multiply(inverseEye,pose[joint[i]]); }
            return true;
        }
        Frame target[4]{},legReference[7]{};
        for(int i=0;i<4;++i) target[i]=Multiply(reference,cached[i]);
        if(planted) {
            for(int j=0;j<7;++j) legReference[j]=Multiply(reference,stance[j]);
            target[2]=legReference[3];target[3]=legReference[6];
        }
        if(!ReposeTorso(pose,target,forward,planted ? legReference : nullptr,authoredKnees)) return false;
        for(int i=0;i<4;++i) eyeRelative[i]=Multiply(inverseEye,pose[joint[i]]);
        return true;
    }
};
// Largest |forward.y| (sine of head pitch) treated as a level gaze for any
// standing-height measurement.
constexpr float kLevelGaze=.17f;
struct AutoBodyCalibration {
    int level=-1,water=-1;
    bool pending=false,waiting=false;
    double since=0;
    Vec sample{};
    bool Observe(int nextLevel,int nextWater) {
        const bool enteredWater=(nextWater==1 || nextWater==2 || nextWater==4) && water!=1 && water!=2 && water!=4;
        const bool changed=nextLevel!=level || enteredWater;
        level=nextLevel;water=nextWater;
        if(changed) { pending=true;waiting=false; }
        return changed;
    }
    bool Ready(bool standing,Vec head,double now,Vec forward={}) {
        if(!pending) return false;
        // Native STOP does not mean the player is upright. Taking a new
        // neutral during a downward inspection makes looking up add that
        // inspection's height loss to the camera permanently.
        // About 10 degrees. The eye-to-neck levelling is only an estimate, and its
        // error grows with pitch: even 20 degrees down stored a camera low enough
        // to sit at Lara's chest. Height is only ever measured from a level gaze.
        const bool levelHead=Length(forward)<.1f || std::fabs(forward.y)<kLevelGaze;
        if(!standing || !levelHead || !std::isfinite(now) || !Finite({IdentityBasis(),head}) ||
           !Finite({IdentityBasis(),forward})) { waiting=false;return false; }
        if(!waiting || now<since || Length(Sub(head,sample))>.025f) {
            waiting=true;since=now;sample=head;return false;
        }
        if(now-since<.25) return false;
        pending=waiting=false;return true;
    }
};
} // namespace tr::firstperson
