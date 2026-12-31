// XrBackend.h -- optional OpenXR runtime (VRRuntime=OpenXR).
//
// Speaks OpenVR's conventions on purpose: poses are head/controller-to-tracking
// 3x4 matrices, tangents have IVRSystem::GetProjectionRaw's signs, and hand
// poses are moved from OpenXR's grip to the raw device origin the aiming,
// holster and arm code was calibrated against. Nothing outside VRSystem.cpp
// can tell which runtime is active. Shared verbatim by TR1-3 and TR4-6.
#pragma once
#include <cstdint>
#include <openvr.h>

namespace tr { namespace xrb {

struct Settings {
    float superSample=1;          // on top of the runtime's recommended size
    int eyeWidth=0,eyeHeight=0;   // explicit size, 0 = recommended
    float handPitchDegrees=0;     // fine adjustment of both hands
};
struct Hand {
    bool index=false;             // Valve Index: grip is a force sensor
    bool valid=false,lower=false,upper=false,stickClick=false;
    float stickX=0,stickY=0,trigger=0,grip=0;
};
struct Frame {
    bool paced=false;             // xrWaitFrame paced this frame
    bool recentered=false;        // the runtime moved its origin before this pose
    bool headValid=false,handValid[2]{};
    vr::HmdMatrix34_t head{},hand[2]{};
    bool eyesValid=false;
    vr::HmdMatrix34_t eyeToHead[2]{};
    float tangents[2][4]{};       // l, r, t, b per eye
};
enum class Start { Ready, Retry, Unavailable };

// Needs the game's GL context current on the calling (render) thread.
// Unavailable: no loader/runtime/OpenGL support, so OpenVR is worth trying.
Start Init(const Settings& settings,Frame& first,uint32_t& eyeW,uint32_t& eyeH);
void Shutdown();
// Waits for the runtime, begins a frame and samples every pose for it.
// `seated` leaves the eye-level origin; otherwise heights are above the floor.
void BeginFrame(bool seated,Frame& out);
// Copies both halves of the double-wide texture and ends the frame.
void Submit(unsigned texture,uint32_t eyeW,uint32_t eyeH,bool flipV);
void ReadHands(Hand out[2]);      // as sampled by the last BeginFrame
void LogInput();                 // runtime, headset, controller profiles, live values and sources
void Haptic(int hand,unsigned short microseconds);

}} // namespace tr::xrb
