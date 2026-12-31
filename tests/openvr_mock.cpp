// Stand-in openvr_api.dll. Enforces the rule that made the Controller Type menu
// useless: an action manifest is refused once the session has polled events.
// As in SteamVR, action mode and legacy controller reads exclude each other.
#include <windows.h>
#include <cstring>
#include <map>
#include <string>
#include "openvr_mock_base.h"
#include "openvr_mock.h"
using namespace vr;
static OpenVrMock c;
static bool open,polled,manifest;
static std::map<std::string,VRActionHandle_t> actions;
static std::string Name(VRActionHandle_t h) { for(auto& a:actions) if(a.second==h) return a.first;return {}; }
static int HandOf(const std::string& n) { return n.find("/right_")!=std::string::npos; }
struct System : InertVRSystem {
    void GetRecommendedRenderTargetSize(uint32_t* w,uint32_t* h) override { *w=c.eyeW;*h=64; }
    void GetProjectionRaw(EVREye,float* l,float* r,float* t,float* b) override { *l=*t=-1;*r=*b=1; }
    bool PollNextEvent(VREvent_t*,uint32_t) override { polled=true;return false; }
    ETrackedDeviceClass GetTrackedDeviceClass(TrackedDeviceIndex_t d) override { return d ? TrackedDeviceClass_Controller : TrackedDeviceClass_HMD; }
    uint32_t GetStringTrackedDeviceProperty(TrackedDeviceIndex_t d,ETrackedDeviceProperty p,char* out,uint32_t cap,ETrackedPropertyError* e) override {
        if(e) *e=TrackedProp_Success;const char* v=p==Prop_ControllerType_String ? (d ? "oculus_touch" : "frame_hmd") : p==Prop_InputProfilePath_String && c.frame ? "{frame_controller}/input/frame_controller_profile.json" : "mock";
        strcpy_s(out,cap,v);return uint32_t(strlen(v)+1); }
    bool IsInputAvailable() override { return !c.dashboard; }
    bool IsTrackedDeviceConnected(TrackedDeviceIndex_t) override { return true; }
    TrackedDeviceIndex_t GetTrackedDeviceIndexForControllerRole(ETrackedControllerRole r) override { return r==TrackedControllerRole_LeftHand ? 1 : 2; }
    bool GetControllerState(TrackedDeviceIndex_t d,VRControllerState_t* s,uint32_t) override {
        *s={};if(manifest || c.asleep) return false;
        s->rAxis[0].x=c.stickX[d-1];if(c.lower[d-1]) s->ulButtonPressed|=ButtonMaskFromId(k_EButton_A);return true; }
} static system_;
struct Compositor : InertVRCompositor {
    EVRCompositorError WaitGetPoses(TrackedDevicePose_t* p,uint32_t n,TrackedDevicePose_t*,uint32_t) override {
        for(uint32_t i=0;i<n;++i) { p[i]={};auto& m=p[i].mDeviceToAbsoluteTracking.m;m[0][0]=m[1][1]=m[2][2]=1;m[1][3]=1.6f;p[i].bPoseIsValid=p[i].bDeviceIsConnected=i<3; }
        return VRCompositorError_None; }
} static compositor;
struct Input : InertVRInput {
    EVRInputError SetActionManifestPath(const char*) override { if(polled) { ++c.lateManifests;return VRInputError_InvalidParam; }if(c.noBindings) return VRInputError_InvalidParam;manifest=true;return VRInputError_None; }
    EVRInputError GetActionSetHandle(const char*,VRActionSetHandle_t* h) override { *h=1;return VRInputError_None; }
    EVRInputError GetActionHandle(const char* n,VRActionHandle_t* h) override { auto& v=actions[n];if(!v) v=100+actions.size();*h=v;return VRInputError_None; }
    EVRInputError GetAnalogActionData(VRActionHandle_t h,InputAnalogActionData_t* d,uint32_t,VRInputValueHandle_t) override {
        const auto n=Name(h);*d={};d->bActive=manifest && c.index && !c.asleep && !c.dashboard;
        if(d->bActive && n.find("_stick")!=std::string::npos) d->x=c.stickX[HandOf(n)];
        if(d->bActive && n.find("_grip")!=std::string::npos) d->x=c.grip[HandOf(n)];return VRInputError_None; }
    EVRInputError GetDigitalActionData(VRActionHandle_t h,InputDigitalActionData_t* d,uint32_t,VRInputValueHandle_t) override {
        const auto n=Name(h);*d={};d->bActive=manifest && c.index && !c.asleep && !c.dashboard;
        d->bState=d->bActive && n.find("_lower")!=std::string::npos && c.lower[HandOf(n)];return VRInputError_None; }
} static input;
extern "C" {
__declspec(dllexport) OpenVrMock* MockGet() { return &c; }
__declspec(dllexport) uint32_t VR_InitInternal(EVRInitError* e,EVRApplicationType) {
    if(open) ++c.errors;if(c.failInits) { --c.failInits;*e=VRInitError_Init_HmdNotFound;return 0; }
    open=true;polled=manifest=false;++c.sessions;*e=VRInitError_None;return 1; }
__declspec(dllexport) void VR_ShutdownInternal() { if(!open) ++c.errors;open=manifest=false; }
__declspec(dllexport) void* VR_GetGenericInterface(const char* n,EVRInitError* e) {
    *e=VRInitError_None;if(!open) { ++c.errors;return nullptr; }
    if(!strcmp(n,IVRSystem_Version)) return static_cast<IVRSystem*>(&system_);
    if(!strcmp(n,IVRCompositor_Version)) return static_cast<IVRCompositor*>(&compositor);
    if(!strcmp(n,IVRInput_Version)) return static_cast<IVRInput*>(&input);
    *e=VRInitError_Init_InterfaceNotFound;return nullptr; }
}
