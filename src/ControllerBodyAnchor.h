#pragma once
#include "BodyFollower.h"
#include "PlantedPivotEvidence.h"
#include "InspectionStepEvidence.h"
#include "InspectionTurnEvidence.h"
#include "CoherentBodyMotion.h"
namespace tr::firstperson {
// Controller POSITIONS, not their aim. Require coordinated head/hand travel.
// A fixed reference and separate entry/continuation thresholds reject noise without
// mistaking a slow cumulative physical step for stationary hands.
// A physical step needs repeated directional agreement, not one frame where
// headset sway happens to coincide with controller noise. This state is separate
// from facing and keeps its own observation references across detector resets.
struct PhysicalStepIntent {
    bool valid=false,moving=false;int samples=0;
    Vec neck{},hands[2]{},direction{};
    double began=0,last=0;
    void Capture(Vec eye,Vec left,Vec right,double now) {
        valid=true;moving=false;samples=0;neck=eye;hands[0]=left;hands[1]=right;
        direction={};began=last=now;
    }
    bool Observe(Vec eye,Vec left,Vec right,double now,bool coherent) {
        if(!valid || now<last || now-last>.12) Capture(eye,left,right,now);
        const Vec travel=Flat(Sub(eye,neck));const float distance=Length(travel);
        if(coherent && distance>=.006f &&
           Length(Flat(Sub(left,hands[0])))>=.001f && Length(Flat(Sub(right,hands[1])))>=.001f) {
            const Vec next=Scale(travel,1/distance);
            if(samples==0 || Dot(next,direction)<.85f) {samples=1;began=now;moving=false;}
            else ++samples;
            direction=next;neck=eye;hands[0]=left;hands[1]=right;last=now;
            if(samples>=2 && now-began>=.04) moving=true;
        }
        return moving;
    }
};
struct ControllerBodyAnchor {
    RoomscaleHeadingRecovery heading;
    CoherentBodyMotion coherentMotion;
    PhysicalStepIntent stepIntent;
    PlantedPivotEvidence pivotEvidence,inspectionEvidence;
    InspectionStepEvidence inspectionStep;
    InspectionTurnEvidence inspectionTurn;
    OpposedStanceRecovery opposedRecovery;
    float turnOutput=0; // Facing is supplied exclusively as an absolute target.
    bool valid=false,held=false,rotating=false,translating=false;
    bool inspectionHold=false;
    bool loweredInspectionHold=false;
    bool inspectionTurnActive=false;
    double lastInspectionStep=-INFINITY;
    uint64_t serial=0;
    double time=0,moved=0,referenceTime=0,rotated=0,translated=0;
    float base=0,yaw=0,height=0,motionYaw=0;
    int reason=0;float handTravel[2]{};
    Vec visualHead{},visualOffset{},visualCorrection{};
    // Final horizontal mesh placement is separate from the posture solver's
    // established anchor. Cosmetic turn centering must not change hip height.
    Vec renderHead{},renderOffset{};
    Vec hands[2]{},sampleHands[2]{},sampleEye{},offset{},head{},motionEye{},consumedTravel{};
    float sampleHeadYaw=0,sampleGazeYaw=0;double headOnlySince=-1;
    Vec placementHands[2]{},placementEye{},placementNeck{},placementAnchor{},neutralEyeOffset{};
    Vec sampleNeckOffset{},placementNeckOffset{},motionPivot{};float motionGazeYaw=0;
    float placementFacing=0,placementHeadYaw=0;
    Vec motionSampleHands[2]{};double handMotionTime=0;bool placementQuiet=false;
    void CapturePlacementEvidence(Vec eye,Vec left,Vec right,float headYaw,Vec neckOffset) {
        placementNeckOffset=neckOffset;
        placementHands[0]=left;placementHands[1]=right;placementEye=eye;placementHeadYaw=headYaw;
    }
    void CapturePlacement(Vec eye,Vec neck,Vec left,Vec right,float headYaw,Vec neckOffset) {
        CapturePlacementEvidence(eye,left,right,headYaw,neckOffset);
        placementNeck=neck;placementAnchor=head;
        const Vec pair=Sub(right,left);placementFacing=std::atan2(pair.x,pair.z);
    }
    void Reset() { *this={}; }
    float TrackingYaw(const BodyFollower& follower,double now,float headYaw) const {
        // Crouched weapon passes can draw only the hands, leaving the body
        // follower valid but unsampled. Its old yaw must not overwrite turns
        // accepted while the mesh is hidden. Match the follower's own expiry.
        if(follower.valid && now>=follower.time && now-follower.time<=.25)
            return follower.TrackingYaw();
        return valid ? (heading.active ? heading.target : yaw) : headYaw;
    }
    void Update(uint64_t frame,double now,Vec eye,Vec left,Vec right,float artificial,float bodyYaw,bool tracked,bool walking,float headYaw=0,float neckMetres=.15f,Vec headForward={},float physicalHeightDrop=0,bool allowBodyTurn=true) {
        if(!tracked || !Finite({IdentityBasis(),eye}) || !Finite({IdentityBasis(),left}) ||
           !Finite({IdentityBasis(),right}) || !Finite({IdentityBasis(),headForward}) || !std::isfinite(now+artificial+bodyYaw+headYaw+neckMetres)) {Reset();return;}
        // The forward eye-to-neck offset shrinks horizontally when looking
        // down. Normalizing its XZ projection invents lateral neck travel in
        // a downward glance. Preserve the tracked forward vector's pitch;
        // zero supplies the legacy level-head model for yaw-only callers.
        const Vec neckOffset=Scale(Length(headForward)>.1f ? Flat(headForward) :
            YawVector({0,0,1},headYaw),std::clamp(neckMetres,0.f,.4f));
        const Vec walkEye=Sub(eye,neckOffset);
        // Locomotion yaw freezes near vertical to avoid turning the camera.
        // Planted-glance evidence still needs the raw gaze direction. Keep
        // separate references so returning to walking never mixes the two.
        const float gazeYaw=std::hypot(headForward.x,headForward.z)>.05f ? std::atan2(headForward.x,headForward.z) : headYaw;
        const bool raisedHands=left.y>eye.y-.5f && right.y>eye.y-.5f;
        if(valid && serial==frame && artificial==base) return;
        const bool turn=valid && std::fabs(BodyAngle(artificial-base))>1.e-6f;
        if(!valid || now<time || now-time>.5 || turn) {
            // This correction is the body-to-eye separation in tracking space.
            // Keep it in that basis so artificial yaw carries the body with the
            // eye. Counter-rotating it pins the correction in world space and
            // makes the mesh drift sideways until each full revolution.
            // Only VRSystem's pending eye translation is counter-rotated.
            const bool carryVisual=turn && now>=time && now-time<=.5;
            const Vec carriedOffset=carryVisual ? visualOffset : Vec{};
            const Vec carriedRenderOffset=carryVisual ? renderOffset : Vec{};
            const Vec calibratedEyeOffset=neutralEyeOffset;
            *this={};valid=true;held=true;serial=frame;time=moved=referenceTime=rotated=now;base=artificial;
            // Recentring while looking down makes calibrated height drop zero.
            // That is not evidence that an inspection ended or feet moved.
            loweredInspectionHold=headForward.y<-.85f;
            motionSampleHands[0]=sampleHands[0]=hands[0]=left;
            motionSampleHands[1]=sampleHands[1]=hands[1]=right;handMotionTime=now;
            neutralEyeOffset=YawVector(neckOffset,-bodyYaw);
            visualHead=head=eye;motionEye=walkEye;motionYaw=headYaw;motionGazeYaw=gazeYaw;
            if(carryVisual) {
                visualOffset=carriedOffset;visualHead=Sub(eye,visualOffset);
                visualCorrection=Sub(visualHead,head);neutralEyeOffset=calibratedEyeOffset;
            }
            renderOffset=carriedRenderOffset;renderHead=Sub(eye,renderOffset);
            motionPivot=Sub(head,YawVector({0,0,std::clamp(neckMetres,0.f,.4f)},bodyYaw));yaw=bodyYaw;height=eye.y;reason=turn ? 4 : 0;
            CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
            stepIntent.Capture(walkEye,left,right,now);
            sampleEye=eye;sampleHeadYaw=headYaw;sampleGazeYaw=gazeYaw;sampleNeckOffset=neckOffset;
            heading.Update(eye,left,right,bodyYaw,headYaw,now,head);return;
        }
        const Vec slowPair=Flat(Sub(right,left));
        const float slowFacing=heading.valid ? BodyAngle(heading.bodyOrigin+std::atan2(slowPair.x,slowPair.z)-heading.facingOrigin) : bodyYaw;
        if(walking) coherentMotion.Reset();
        const bool slowMotion=!walking && Length(headForward)>.1f && coherentMotion.Update(eye,left,right,headYaw,now,allowBodyTurn && headForward.y>-.90f,std::fabs(BodyAngle(headYaw-slowFacing))<.104719755f);
        const bool slowTurn=slowMotion && coherentMotion.turn,slowStep=slowMotion && coherentMotion.step;
        // Evidence may span several frames, but a new head pose cannot spend
        // old controller travel after both controllers have stopped.
        const bool freshHands=Length(Flat(Sub(left,sampleHands[0])))>1.e-6f ||
            Length(Flat(Sub(right,sampleHands[1])))>1.e-6f;
        const Vec previousPair=Flat(Sub(sampleHands[1],sampleHands[0])),currentPair=Flat(Sub(right,left));
        const float handMotion[2]={Length(Flat(Sub(left,sampleHands[0]))),Length(Flat(Sub(right,sampleHands[1])))};
        const float currentHandTravel=std::max(handMotion[0],handMotion[1]);
        const float currentHeadTravel=Length(Flat(Sub(eye,sampleEye)));
        const float signedHeadTurn=BodyAngle(raisedHands && held && !heading.turning ? gazeYaw-sampleGazeYaw : headYaw-sampleHeadYaw);
        const float currentHeadTurn=std::fabs(signedHeadTurn);
        const float signedHandTurn=Length(previousPair)>.05f && Length(currentPair)>.05f ?
            BodyAngle(std::atan2(currentPair.x,currentPair.z)-std::atan2(previousPair.x,previousPair.z)) : 0;
        const float currentHandTurn=std::fabs(signedHandTurn);
        // A pending turn checkpoint is not fresh evidence for this head pose.
        // If the headset moves independently now, retire that positional
        // checkpoint instead of applying the new glance to the old turn.
        const bool headOnlyTravel=currentHeadTravel>std::max(.0015f,currentHandTravel*2.f);
        const bool headOnlyMotion=headOnlyTravel ||
            (currentHandTravel<.003f && currentHeadTurn>.002f && currentHeadTurn>currentHandTurn*2.2f);
        if(headOnlyMotion) {if(headOnlySince<0) headOnlySince=now;}
        else headOnlySince=-1;
        const bool retirePlacement=headOnlyTravel && (now-headOnlySince>=.05 ||
            currentHeadTravel>std::max(.003f,currentHandTravel*2.f));
        const bool currentTurn=signedHeadTurn*signedHandTurn>0 &&
            std::fabs(signedHeadTurn-signedHandTurn)<std::max(.008f,currentHeadTurn*.5f);
        const Vec previousNeck=Sub(sampleEye,sampleNeckOffset);
        const Vec neckStep=Flat(Sub(walkEye,previousNeck));const float neckDistance=Length(neckStep);
        const Vec handStep[2]={Flat(Sub(left,sampleHands[0])),Flat(Sub(right,sampleHands[1]))};
        const bool currentStep=neckDistance>.0001f &&
            Dot(handStep[0],neckStep)>.95f*Length(handStep[0])*neckDistance &&
            Dot(handStep[1],neckStep)>.95f*Length(handStep[1])*neckDistance &&
            Length(Sub(handStep[0],neckStep))<std::max(.0005f,neckDistance*.35f) &&
            Length(Sub(handStep[1],neckStep))<std::max(.0005f,neckDistance*.35f);
        sampleEye=eye;sampleHeadYaw=headYaw;sampleGazeYaw=gazeYaw;sampleNeckOffset=neckOffset;
        sampleHands[0]=left;sampleHands[1]=right;
        // Position confidence also expires when only millimetre tracking noise
        // remains. Retire the pending geometry, without changing the held body
        // or consuming any unapplied turn. Cumulative real motion renews it.
        if(Length(Flat(Sub(left,motionSampleHands[0])))>.006f ||
           Length(Flat(Sub(right,motionSampleHands[1])))>.006f) {
            motionSampleHands[0]=left;motionSampleHands[1]=right;handMotionTime=now;
        }
        const bool quietHands=now-handMotionTime>=.10 && !slowMotion;
        if(quietHands && !placementQuiet) CapturePlacementEvidence(eye,left,right,headYaw,neckOffset);
        placementQuiet=quietHands;
        const float dt=float(std::clamp(now-time,0.,.05));serial=frame;time=now;turnOutput=0;
        if(now-rotated>=.12 || walking) rotating=false;
        if(walking) heading={};
        // A downward head-led inspection can eventually carry both hands
        // far enough to satisfy ordinary turn entry. Do not retroactively
        // convert that glance into a turn when the hands catch up. Keep this
        // separate from position/step evidence so physical walking still works.
        const Vec facingPair=Flat(Sub(right,left));
        const float controllerFacingBefore=heading.valid && Length(facingPair)>.05f ?
            BodyAngle(heading.bodyOrigin+std::atan2(facingPair.x,facingPair.z)-heading.facingOrigin) : bodyYaw;
        const bool wasInspection=inspectionHold || loweredInspectionHold;
        const bool inspectionArc=inspectionEvidence.Update(eye,left,right,headForward,now,-.55f);
        const bool wasRecovering=opposedRecovery.active;
        const bool recoveringOpposed=opposedRecovery.Update(now,bodyYaw,headYaw,controllerFacingBefore,
            Length(facingPair),eye,head,wasInspection,walking || !allowBodyTurn);
        if(wasRecovering && !recoveringOpposed) {
            // Replant at the displayed body after the accepted pose completes.
            // Unapplied inspection gestures cannot survive this handoff.
            heading={};
        }
        const bool inspectionOrbit=inspectionTurn.Update(eye,left,right,headForward,headYaw,now) && allowBodyTurn;
        const bool inspectionTurnConfirmed=inspectionOrbit || recoveringOpposed || slowTurn;
        if(inspectionTurnConfirmed) inspectionTurnActive=true;
        else if(!heading.turning) inspectionTurnActive=false;
        // Fresh ordinary turn evidence is also sufficient. Requiring the
        // inspection-specific entry path lets a downward gaze cancel a turn
        // already admitted by the normal controller classifier.
        const bool continuingPhysicalTurn=heading.turning && now<=heading.continuousUntil;
        if(slowStep || inspectionStep.Update(eye,left,right,headYaw,now)) lastInspectionStep=now;
        const bool releaseInspection=inspectionTurnConfirmed || continuingPhysicalTurn || walking || now-lastInspectionStep<2. || headForward.y>-.35f ||
            std::fabs(BodyAngle(gazeYaw-bodyYaw))<.174532925f;
        if(releaseInspection) inspectionHold=false;
        else if(inspectionArc && headForward.y<-.55f && !heading.turning &&
                std::fabs(BodyAngle(gazeYaw-controllerFacingBefore))>.34906585f)
            inspectionHold=true;
        const auto holdHeading=[&]() {
            // Freeze output without losing the stance's absolute controller
            // facing. Releasing a hold must include the turn already observed,
            // not restart yaw from the middle of a physical rotation.
            if(!heading.valid) heading.Update(eye,left,right,bodyYaw,headYaw,now,head);
            heading.Capture(eye,left,right,headYaw,now);
            heading.target=bodyYaw;heading.active=heading.established=false;
            rotating=false;yaw=bodyYaw;
        };
        if(inspectionHold) holdHeading();
        // A deep inspection can rotate head AND hands coherently over planted
        // feet. Once the player is lowered and looking steeply down, a later
        // correlated sample must not promote the same inspection to a turn.
        // Use calibrated physical height (including the neck arc), not the
        // animated landing camera or a gaze-dependent posture compensation.
        if(inspectionTurnConfirmed || continuingPhysicalTurn || walking || now-lastInspectionStep<2. ||
           (headForward.y>-.35f && physicalHeightDrop<.05f) || !std::isfinite(physicalHeightDrop))
            loweredInspectionHold=false;
        else if(headForward.y<-.85f && physicalHeightDrop>.18f)
            loweredInspectionHold=true;
        // Looking up or taking a step ends an inspection without authorizing
        // its arm gestures as unconsumed yaw. Only a proven turn keeps that
        // earlier facing reference for recovery.
        if(wasInspection && !inspectionHold && !loweredInspectionHold &&
           !inspectionTurnConfirmed && !continuingPhysicalTurn) heading={};
        if(loweredInspectionHold) holdHeading();
        // Entry evidence must not revoke an established step or body turn.
        // Only fresh, independently corroborated inspection arcs hold a stance.
        const bool plantedPivot=pivotEvidence.Update(eye,left,right,headForward,now) && !inspectionTurnConfirmed && !walking && !heading.turning && !translating;
        if(plantedPivot) {
            // Reject output, but retain the absolute stance reference. Early
            // physical-turn samples can resemble a lean; discarding their
            // origin loses those degrees even after the turn is confirmed.
            holdHeading();
            stepIntent.Capture(walkEye,left,right,now);translating=false;
        }
        if(slowTurn || inspectionOrbit) {
            // Both classifiers already verify a sustained head/hand trajectory.
            // Enter continuation directly; starting another 7 cm acquisition
            // window here creates a second delay after releasing inspection.
            const bool wasTurning=heading.turning;
            heading.Update(eye,left,right,bodyYaw,headYaw,now,head);
            if(!wasTurning && !heading.turning) heading.Capture(eye,left,right,headYaw,now);
            if(!heading.sampleAccepted) heading.target=slowFacing;
            heading.active=heading.established=heading.turning=heading.sampleAccepted=true;
            heading.continuousUntil=now+.38;
        } else if(recoveringOpposed) {
            heading.target=opposedRecovery.target;
            heading.active=heading.established=heading.turning=heading.sampleAccepted=true;
            heading.continuousUntil=now+.38;
        } else heading.Update(eye,left,right,bodyYaw,headYaw,now,head);
        const Vec recoveryStart=head;
        rotating=heading.turning;
        if(heading.established || rotating) yaw=bodyYaw;
        // Walking owns an independent observation window. Remove the rigid
        // turn around the neck before comparing travel; curved walking does
        // not produce parallel raw controller displacements.
        const Vec beforePair=Flat(Sub(hands[1],hands[0])),afterPair=Flat(Sub(right,left));
        const float beforeSpan=Length(beforePair),afterSpan=Length(afterPair);
        const Vec headDelta=Flat(Sub(walkEye,motionEye));
        float h=Length(headDelta);const float headTurn=BodyAngle(raisedHands && held && !heading.turning ? gazeYaw-motionGazeYaw : headYaw-motionYaw);
        const float glanceTurn=raisedHands && held ? BodyAngle(gazeYaw-motionGazeYaw) : headTurn;
        // A planted torso can swivel over its stance without taking a step.
        // Test that motion around the held body pivot, not around the moving
        // neck. Established turns/walking retain their previous fit/transport.
        Vec stepDelta=headDelta;
        Vec delta[2]{},common{};float best=INFINITY;bool usePlantedPivot=false;
        auto candidate=[&](float angle) {
            if(std::fabs(angle)>.7f) return;
            const Vec pivot=usePlantedPivot ? motionPivot : motionEye;
            const Vec d[2]={Flat(Sub(left,Add(pivot,YawVector(Sub(hands[0],pivot),angle)))),
                            Flat(Sub(right,Add(pivot,YawVector(Sub(hands[1],pivot),angle))))};
            const Vec step=usePlantedPivot ? Flat(Sub(walkEye,Add(pivot,YawVector(Sub(motionEye,pivot),angle)))) : headDelta;
            const Vec shared=Scale(Add(d[0],d[1]),.5f);
            const float error=Length(Sub(shared,step));
            if(error<best) {best=error;common=shared;delta[0]=d[0];delta[1]=d[1];stepDelta=step;h=Length(step);}
        };
        // Fit body travel after removing rotation of the controller frame.
        // While head and body agree, alternate fits tolerate opposing arm
        // swing. A head-led glance must not choose a different fit merely
        // because an aiming arc happens to match the headset's side lean.
        // A gaze/body mismatch persists after the short movement window is
        // refreshed. A sideways glance must not become an ordinary step just
        // because its next few degrees are small.
        const float controllerFacing=heading.valid && afterSpan>.05f ?
            BodyAngle(heading.bodyOrigin+std::atan2(afterPair.x,afterPair.z)-heading.facingOrigin) : bodyYaw;
        bool headLeading=std::fabs(BodyAngle((raisedHands && held ? gazeYaw : headYaw)-controllerFacing))>.35f;
        usePlantedPivot=headLeading && raisedHands && held && !heading.turning;
        if(beforeSpan>.05f && afterSpan>.05f) {
            const float pairTurn=BodyAngle(std::atan2(afterPair.x,afterPair.z)-std::atan2(beforePair.x,beforePair.z));
            const bool headLedIncrement=std::fabs(glanceTurn)>.06f && std::fabs(pairTurn)<std::fabs(glanceTurn)*.5f;
            headLeading=headLeading || headLedIncrement;
            usePlantedPivot=headLeading && raisedHands && held && !heading.turning;
            if(headLeading || (!headLedIncrement && std::fabs(BodyAngle(pairTurn-headTurn))<.15f)) candidate(pairTurn);
            if(!headLeading && !headLedIncrement && std::fabs(BodyAngle(pairTurn-headTurn))<.08f) candidate(headTurn);
        }
        // Extended arms magnify tiny aiming angles into lateral hand travel.
        // During a glance, retain the observed controller rotation; neither
        // ignoring that rotation nor substituting head yaw can authorize a
        // step. Without a usable pair, retain the ordinary bilateral test.
        if(!headLeading || beforeSpan<=.05f || afterSpan<=.05f) candidate(0);
        const float c=Length(common);
        const float rawTravel[2]={Length(Flat(Sub(left,hands[0]))),Length(Flat(Sub(right,hands[1])))};
        handTravel[0]=rawTravel[0];handTravel[1]=rawTravel[1];
        const float threshold=held && !slowStep ? .025f : .003f;
        // Both real controllers must travel; removing a head rotation from
        // fixed hands is never sufficient evidence. Allow modest arm swing
        // around the common step, but reject large asymmetric gestures.
        const bool translationCoherent=slowStep || !plantedPivot && h>0 && c>0 &&
            (!headLeading || (Dot(delta[0],delta[1])>.95f*Length(delta[0])*Length(delta[1]) &&
                Length(Sub(delta[0],delta[1]))<std::max(.008f,c*.25f))) &&
            Dot(common,stepDelta)>.95f*c*h &&
            Length(Sub(common,stepDelta))<std::max(.012f,h*.25f) &&
            Length(Sub(delta[0],stepDelta))<std::max(headLeading ? .012f : .035f,h*(headLeading ? .25f : .5f)) &&
            Length(Sub(delta[1],stepDelta))<std::max(headLeading ? .012f : .035f,h*(headLeading ? .25f : .5f));
        // Only admission uses the stance-relative residual. Existing accepted
        // movement transport stays in neck coordinates to preserve turn/step
        // consumption and avoid double-counting pending angular progress.
        const bool stepConfirmed=slowStep || stepIntent.Observe(walkEye,left,right,now,
            freshHands && !quietHands && translationCoherent);
        if(!walking && !stepConfirmed && !held) {held=true;height=eye.y;yaw=bodyYaw;}
        const bool inspectionPlanted=(inspectionHold || loweredInspectionHold) && now-lastInspectionStep>=2.;
        const bool ambiguousPair=beforeSpan<.12f || afterSpan<.12f;
        const bool translation=!inspectionPlanted && (!ambiguousPair || now-lastInspectionStep<2.) && (!(headOnlyTravel || (currentHeadTurn>.025f && currentHeadTurn>currentHandTurn*2.2f)) || currentStep) && stepConfirmed && freshHands && !quietHands && translationCoherent && c>=threshold && h>=threshold &&
            rawTravel[0]>=threshold*.35f && rawTravel[1]>=threshold*.35f &&
            Length(Flat(Scale(Add(Sub(left,hands[0]),Sub(right,hands[1])),.5f)))>=std::max(threshold*.8f,h*.5f);
        if(translation) {translating=true;translated=now;}
        else if(now-translated>=.12) translating=false;
        // There is only one authority for physical facing: the planted-stance
        // classifier. Fine head/hand correlation cannot bypass its confidence.
        const bool rotation=freshHands && !quietHands && !walking && heading.sampleAccepted;
        if(rotation) rotated=now;
        // Position has one reference, independent of the long-lived facing
        // origin. Moving arms in/out must not be replayed as body translation
        // when angular tracking resumes after a pause.
        const Vec oldPair=Flat(Sub(placementHands[1],placementHands[0]));
        const Vec newPair=Flat(Sub(right,left));
        const bool pairUsable=Length(oldPair)>.05f && Length(newPair)>.05f;
        const float placementTurn=pairUsable ? BodyAngle(std::atan2(newPair.x,newPair.z)-std::atan2(oldPair.x,oldPair.z)) : 0.f;
        const Vec oldMid=Scale(Add(placementHands[0],placementHands[1]),.5f),newMid=Scale(Add(left,right),.5f);
        const Vec predictedEye=Add(newMid,YawVector(Sub(placementEye,oldMid),placementTurn));
        const float placementError=Length(Flat(Sub(predictedEye,eye)));
        const bool placementCoherent=placementError<.05f;
        const float placementTravel[2]={Length(Flat(Sub(left,placementHands[0]))),Length(Flat(Sub(right,placementHands[1])))};
        // During a confirmed curved step one hand can pass close to the turn
        // pivot. Require stronger rigid-pose agreement for that asymmetric
        // travel, rather than waiting for both hands to cover the same distance.
        const bool rigidTravel=rotation && placementError<.01f &&
            std::fabs(BodyAngle(headYaw-placementHeadYaw-placementTurn))<.04f &&
            std::min(placementTravel[0],placementTravel[1])>.003f;
        const bool freshPlacement=std::max(placementTravel[0],placementTravel[1])>=(slowTurn ? .003f : .025f) &&
            (std::min(placementTravel[0],placementTravel[1])>=(slowTurn ? .003f : .025f) || rigidTravel);
        // Observation refreshes must not revive an old positional origin.
        // Allow small pivot-model error during articulated turns, but retire
        // an origin over 8 cm away from the refreshed neck observation.
        // Retirement preserves the held mesh position; it is not recentering.
        const Vec observedNeck=Sub(placementEye,placementNeckOffset);
        const bool stalePlacement=Length(Flat(Sub(observedNeck,placementNeck)))>.08f;
        if(stalePlacement) CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
        bool placed=false,placementPending=false;
        if(!stalePlacement && (rotation && (currentTurn || (currentHeadTravel<1.e-6f && currentHeadTurn<1.e-6f) || (std::min(handMotion[0],handMotion[1])>.003f && currentHandTravel>.008f))) && !headOnlyMotion && pairUsable && (freshPlacement || translation) && placementCoherent) {
            // Fresh bilateral movement and the headset agree on this frame.
            // Carry the existing intentional lean, rather than integrating
            // small arm-pose fitting errors into a permanent body displacement.
            const float y=head.y;
            const float positionTurn=BodyAngle(std::atan2(newPair.x,newPair.z)-placementFacing);
            const Vec proposal=Add(walkEye,YawVector(Flat(Sub(placementAnchor,placementNeck)),positionTurn));
            const Vec travel=Flat(Sub(proposal,head));const float distance=Length(travel);
            // Consume an accepted correction continuously, at at most 1.35 m/s
            // beyond current tracked travel. Keep the unconsumed turn in its
            // original frame; treating a partial correction as a new lean
            // would leave the mesh off-center after the turn finishes.
            const float limit=currentHeadTravel+1.35f*dt;
            placementPending=distance>limit;
            head=Add(head,Scale(travel,placementPending ? limit/distance : 1.f));head.y=y;
            consumedTravel=headDelta;placed=true;
        }
        if(translation && !walking && !placed) {
            // Track the already consumed displacement in the SAME neck-space
            // coordinates as the walking detector, never as a hand-fit offset.
            const Vec travel=Sub(headDelta,consumedTravel);
            head=Add(head,travel);
            placementAnchor=Add(placementAnchor,travel);placementNeck=Add(placementNeck,travel);
            // A step alone cannot consume the pending rotation. Keep its
            // positional frame and advance only the translation component.
            CapturePlacementEvidence(eye,left,right,headYaw,neckOffset);
        }
        // Discard incoherent translation immediately. Waiting for the
        // old timeout lets a later coincidental hand sample release a lean.
        if(!translation && !rotation && !translationCoherent) {
            hands[0]=left;hands[1]=right;motionEye=walkEye;motionYaw=headYaw;motionGazeYaw=gazeYaw;
            motionPivot=Sub(head,YawVector({0,0,std::clamp(neckMetres,0.f,.4f)},bodyYaw));
            referenceTime=now;consumedTravel={};
        }
        if((placed && !placementPending) || retirePlacement) CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
        else if(freshPlacement && !placementCoherent) {
            // Learn changed arm geometry without discarding unconsumed body
            // rotation. The positional frame advances only when the body does.
            CapturePlacementEvidence(eye,left,right,headYaw,neckOffset);
        }
        if(walking || translation || rotation) {
            // Move the body by corroborated travel, never erase an existing
            // head-only lean merely because a hand-motion gate released.
            // Accepted placement above owns the position change. Neither
            // this bookkeeping nor facing can assign a second body position.
            if(walking || translation) {
                hands[0]=left;hands[1]=right;motionEye=walkEye;motionYaw=headYaw;motionGazeYaw=gazeYaw;
            motionPivot=Sub(head,YawVector({0,0,std::clamp(neckMetres,0.f,.4f)},bodyYaw));referenceTime=now;consumedTravel={};
            }
            if(walking || translation) {moved=now;held=false;}
            reason=walking ? 3 : rotation ? 2 : 1;
        }
        if(!walking && !translation && now-moved>=.12) {
            if(!held) {held=true;height=eye.y;yaw=bodyYaw;}
        }
        // Refresh only the movement detector after unrelated head/hand motion.
        // Keep the held body anchor untouched. Old gestures cannot accumulate
        // for seconds and become a body step when the head happens to pass by.
        if(!walking && !translationCoherent && now-referenceTime>=.25) {
            hands[0]=left;hands[1]=right;motionEye=walkEye;motionYaw=headYaw;motionGazeYaw=gazeYaw;
            motionPivot=Sub(head,YawVector({0,0,std::clamp(neckMetres,0.f,.4f)},bodyYaw));referenceTime=now;consumedTravel={};
            if(!rotation && std::fabs(placementTurn)<.02f) CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
        }
        if(!walking) offset=Flat(Sub(eye,head));
        else {
            // Explicit stick travel recentres smoothly; physical hand movement
            // must never release the entire accumulated head-only displacement.
            const float length=Length(offset);
            if(length>0) offset=Scale(offset,std::max(0.f,1-dt/length));
            head=Sub(eye,offset);height=eye.y;yaw=bodyYaw;
            CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
        }
        if(recoveringOpposed) {
            // A completed physical turnaround can leave the frozen body on
            // the old side of the player. Recenter only toward the latched
            // accepted position, with the same bounded speed as normal turns.
            const Vec travel=Flat(Sub(opposedRecovery.position,recoveryStart));const float distance=Length(travel);
            head=recoveryStart;
            if(distance>0) head=Add(head,Scale(travel,std::min(distance,1.35f*dt)/distance));
            offset=Flat(Sub(eye,head));yaw=bodyYaw;
            CapturePlacement(eye,walkEye,left,right,headYaw,neckOffset);
        }
        // Cosmetic centering must never alter the physical anchor consumed by
        // collision/roomscale movement. Preserve its independent lean history.
        const bool visualTravel=translation || (translating && translationCoherent && freshHands && !quietHands);
        const Vec previousVisualHead=visualHead;
        if(walking || Length(headForward)<=.1f) {
            visualCorrection={};visualHead=head;
        } else if(visualTravel || rotation || recoveringOpposed) {
            if(visualTravel) {
                const Vec centered=Add(walkEye,YawVector(neutralEyeOffset,bodyYaw));
                const Vec gap=Flat(Sub(centered,Add(head,visualCorrection)));
                const float distance=Length(gap);
                if(distance>0) visualCorrection=Add(visualCorrection,Scale(gap,std::min(distance,.5f*dt)/distance));
            }
            const Vec travel=Flat(Sub(Add(head,visualCorrection),visualHead));
            const float distance=Length(travel),limit=currentHeadTravel+(rotation || recoveringOpposed ? 1.35f : .5f)*dt;
            if(distance>0) visualHead=Add(visualHead,Scale(travel,std::min(distance,limit)/distance));
        }
        visualOffset=Flat(Sub(eye,visualHead));
        // Carry the old posture anchor's movement, then retire turn residuals
        // only in the final render placement. Neither this correction nor its
        // height can feed back into body size, standing contacts or crouching.
        renderHead=Add(renderHead,Flat(Sub(visualHead,previousVisualHead)));
        if(rotation || visualTravel || walking) {
            const Vec target=rotation ? Add(walkEye,YawVector(neutralEyeOffset,bodyYaw)) : visualHead;
            const Vec gap=Flat(Sub(target,renderHead));const float distance=Length(gap);
            const float limit=currentHeadTravel+(rotation ? 1.35f : .5f)*dt;
            if(distance>0) renderHead=Add(renderHead,Scale(gap,std::min(distance,limit)/distance));
        }
        renderOffset=Flat(Sub(eye,renderHead));
    }
};
}
