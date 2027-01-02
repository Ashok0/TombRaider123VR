// FirstPerson.h -- put the eye where Lara's eye is.
//
// The stereo layer composes finalView = eyeView * gameView, so it never needs
// to know where the game camera is: move the GAME's camera and everything
// downstream follows -- the stereo view, the head-frustum culling, the item
// bounds, both renderers. That is what this does, by rewriting the camera pose
// the engine hands to phd_GenerateW2V for the scene render.
//
// A stable tracking-to-world heading drives rendering and locomotion. The
// physical movement drags the body through native collision queries; the
// engine keeps animation and movement triggers.
#pragma once

namespace tr { void FirstPersonFlareMotion(bool allowed); }
#include <cstdint>
#include "MotionGunMath.h"

namespace tr {
unsigned FirstPersonHolsterGrips(bool left,bool right,bool leftValid,bool rightValid,bool allowed);
int FirstPersonDrawLara(void* item,void* app,int (__fastcall* draw)(void*));
bool FirstPersonPhysicalDuck(bool allowed=true,bool stand=false);
// True while a real jump should hold Jump (first person, Lara able to jump).
bool FirstPersonPhysicalJump(bool allowed);
bool FirstPersonFlareTip(int32_t (&tip)[3]);

// Install or drop the hook to match the bound game DLL and the config. Cheap
// and idempotent; call once per frame beside SkyUpdate().
void FirstPersonUpdate();
// Force Modern Controls only in active first person; restore the entry mode on exit.
void FirstPersonControlModeUpdate();

// Toggle the complete first-person package at runtime. Third person remains
// the engine's original camera/input path; first person enables the head
// anchor, stable heading, roomscale drag and directional gait handling as one
// unit. Called by the merged-pad Y+LT chord.
void FirstPersonToggle();
// Right Grip owns a nearby lever or button interaction (including RT priority);
// otherwise retain Walk. Buttons still activate through hand contact.
bool FirstPersonSwitchGrip(bool down,bool allowed);
// Either hand's grip or trigger beside something interactive. eligible and the
// result use 1<<hand for grips and 4<<hand for triggers; returned buttons belong
// to the interaction until released and must not reach the game.
unsigned FirstPersonInteract(const float grip[2],const float trigger[2],unsigned eligible);
// True while such a press should act as native Action.
bool FirstPersonInteractAction();
// Lara is ducking or crawling in first person (TR3).
bool FirstPersonCrouched();
// Preserve world/body heading when the runtime resets its tracking origin.
void FirstPersonTrackingOriginChanged(float yawCorrection);
// Measure standing height/body size again once Lara stands still with the
// player's head level (System button, stale height). Logs the reason.
void FirstPersonRequestStandingCalibration(const char* why);

// Drop the hook. Called from RemoveHooks.
void FirstPersonShutdown();

// True while the scene camera is being anchored to Lara's head, i.e. what the
// headset is showing is first person. False at the title screen, in the
// inventory, during death, fixed and cinematic cameras, and whenever the anchor could
// not be resolved.
bool FirstPersonActive();
// Native light-camera rendering; bypass eye/HMD and orthographic-panel injection.
bool FirstPersonShadowPass();
bool FirstPersonCalibrationKeyReserved(int virtualKey);
// Corrected, unmasked palette for a tracked hand draw; null outside that scope.
const float* FirstPersonHandSkin(int& wristJoint);
// Right-hand shotgun draw: model-space pump-slide offset (xyz). False otherwise.
bool FirstPersonShotgunSlide(float offset[4]);
// Full native palette during a masked first-person body draw only.
// Complete animation palette for jiggle sampling, before arm IK/visibility masking.
const float* FirstPersonNativeBodySkin();
const float* FirstPersonBodySkin(uint32_t& visibleJoints);
bool FirstPersonBodyClearance(float out[4],uint64_t& mask);
// Wet sheen per HD palette slot (36) while Lara's own body draws.
bool FirstPersonWetSkin(float out[36]);
// World position of a tracked controller's grip (0 left, 1 right) while the
// first-person body draws its hands from the controllers; false otherwise.
bool FirstPersonTrackedHandWorld(int hand,float out[3]);
bool FirstPersonTorsoMeasureInfo(float inverse[12],uint64_t& mask,bool& measured);
bool FirstPersonTorsoBufferKnown(unsigned buffer);
void FirstPersonTorsoMeasure(unsigned buffer,const float low[3],const float high[3],unsigned vertices);
uint32_t FirstPersonBodyWristSeamMask();
// Complete tracked light-pass palette before native attachment masking.
const float* FirstPersonShadowSkin(uint32_t& visibleJoints,uint32_t& wristJoints);
bool FirstPersonWristCentre(float out[3]);
// The last rendered scene eye, before stereo head translation. False when the
// first-person gameplay camera is unavailable.
bool FirstPersonSceneEye(int32_t out[3]);
// TR3 MP5 telescopic sight: the eyepiece (y = scope axis, x = wrist right)
// and the scope camera, which sits on the muzzle looking down the shot ray
// so the crosshair is the point of impact. False unless the MP5 is up and
// its drawn mesh has been bound this level.
bool FirstPersonRifleScopePose(motiongun::Frame& lens,motiongun::Frame& camera,float* radiusMetres=nullptr);
// Lara's controller-driven arms/hands are drawing (kept out of the scope image).
bool FirstPersonDrawingTrackedArms();
// Inside Lara's own body or braid draw (HD models).
bool FirstPersonDrawingLara();
// Aim diagnostics: log a new bullet hole against the last traced shot.
// Lara's ankles and where her toes point, in the world; left foot first. From
// the legs as the mod draws them when it does (`drawn`), otherwise from her
// animation. False while she is swimming, wading or riding.
struct FootPose { float ankle[3],toe[3]; };
bool LaraFeet(FootPose out[2],bool& drawn);
void FirstPersonAimCheckHole(const float point[3]);
// Returns true when physical Y was consumed to holster first-person guns.
bool FirstPersonGunTriggers(uint8_t& left, uint8_t& right, bool chordConsumed, bool y=false, bool chordLeftHeld=false);

// Called after merging physical and VR pads. Records manual intent for the
// simulation hook and applies HMD-relative steering through jump preparation
// and flight. Physical displacement never enters the gamepad axes.
void FirstPersonInput(float& leftX, float& leftY, float& rightX, bool shifted,
                      bool jumpPressed, bool walkPressed = false);

} // namespace tr
