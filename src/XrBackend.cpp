#include "XrBackend.h"
#include "Log.h"
#include <windows.h>
#include <unknwn.h>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace tr { namespace xrb {
namespace {

#define XR_FUNCTIONS(X) \
    X(ResultToString) X(GetInstanceProperties) X(DestroyInstance) X(GetSystem) X(GetSystemProperties) \
    X(EnumerateViewConfigurationViews) X(CreateSession) X(DestroySession) X(BeginSession) X(EndSession) \
    X(PollEvent) X(CreateReferenceSpace) X(CreateActionSpace) X(LocateSpace) X(LocateViews) \
    X(EnumerateSwapchainFormats) X(CreateSwapchain) X(EnumerateSwapchainImages) X(AcquireSwapchainImage) \
    X(WaitSwapchainImage) X(ReleaseSwapchainImage) X(WaitFrame) X(BeginFrame) X(EndFrame) \
    X(StringToPath) X(PathToString) X(CreateActionSet) X(CreateAction) X(SuggestInteractionProfileBindings) \
    X(AttachSessionActionSets) X(SyncActions) X(GetActionStateFloat) X(GetActionStateBoolean) \
    X(GetActionStateVector2f) X(GetActionStatePose) X(GetCurrentInteractionProfile) X(ApplyHapticFeedback) \
    X(EnumerateBoundSourcesForAction) X(GetInputSourceLocalizedName)
#define X(n) PFN_xr##n n=nullptr;
struct Api { XR_FUNCTIONS(X) } xr;
#undef X
PFN_xrGetInstanceProcAddr g_getProc=nullptr;

constexpr GLenum kReadFbo=0x8CA8,kDrawFbo=0x8CA9,kReadBinding=0x8CAA,kDrawBinding=0x8CA6,
    kColor0=0x8CE0,kFramebufferSrgb=0x8DB9;
constexpr int64_t kSrgb8A8=0x8C43,kRgba8=0x8058;
struct Gl {
    void (APIENTRY* CopyImageSubData)(GLuint,GLenum,GLint,GLint,GLint,GLint,GLuint,GLenum,GLint,GLint,GLint,GLint,GLsizei,GLsizei,GLsizei)=nullptr;
    void (APIENTRY* GenFramebuffers)(GLsizei,GLuint*)=nullptr;
    void (APIENTRY* DeleteFramebuffers)(GLsizei,const GLuint*)=nullptr;
    void (APIENTRY* BindFramebuffer)(GLenum,GLuint)=nullptr;
    void (APIENTRY* FramebufferTexture2D)(GLenum,GLenum,GLenum,GLuint,GLint)=nullptr;
    void (APIENTRY* BlitFramebuffer)(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum)=nullptr;
} gl;

// Runtimes that bridge OpenGL to D3D may leave their own context current.
struct ContextGuard {
    HDC dc=wglGetCurrentDC();HGLRC rc=wglGetCurrentContext();
    void Restore() const { if(wglGetCurrentContext()!=rc || wglGetCurrentDC()!=dc) wglMakeCurrent(dc,rc); }
    ~ContextGuard() { Restore(); }
};

using Mat=vr::HmdMatrix34_t;
Mat Identity() { return {{{1,0,0,0},{0,1,0,0},{0,0,1,0}}}; }
Mat Mul(const Mat& a,const Mat& b) {
    Mat r{};
    for(int i=0;i<3;++i) for(int j=0;j<4;++j)
        r.m[i][j]=a.m[i][0]*b.m[0][j]+a.m[i][1]*b.m[1][j]+a.m[i][2]*b.m[2][j]+(j==3 ? a.m[i][3] : 0);
    return r;
}
Mat Inverse(const Mat& a) {
    Mat r{};
    for(int i=0;i<3;++i) {
        for(int j=0;j<3;++j) r.m[i][j]=a.m[j][i];
        r.m[i][3]=-(a.m[0][i]*a.m[0][3]+a.m[1][i]*a.m[1][3]+a.m[2][i]*a.m[2][3]);
    }
    return r;
}
Mat FromPose(const XrPosef& p) {
    const auto& q=p.orientation;const auto& t=p.position;
    return {{{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y-q.z*q.w),2*(q.x*q.z+q.y*q.w),t.x},
             {2*(q.x*q.y+q.z*q.w),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z-q.x*q.w),t.y},
             {2*(q.x*q.z-q.y*q.w),2*(q.y*q.z+q.x*q.w),1-2*(q.x*q.x+q.y*q.y),t.z}}};
}
// SteamVR's component_local: rotate about X, then Y, then Z, in degrees.
Mat Component(float x,float y,float z,float rx,float ry,float rz) {
    const auto axis=[](int k,float degrees) {
        const float half=degrees*3.14159265f/360;XrPosef p{};p.orientation.w=std::cos(half);
        (&p.orientation.x)[k]=std::sin(half);return FromPose(p);
    };
    auto m=Mul(axis(2,rz),Mul(axis(1,ry),axis(0,rx)));
    m.m[0][3]=x;m.m[1][3]=y;m.m[2][3]=z;return m;
}

enum Profile { Touch, Index, Vive, Wmr, SteamFrame, ProfileCount };
const char* const kFrameExtension="XR_VALVE_frame_controller_interaction";
const char* const kProfiles[]={"/interaction_profiles/oculus/touch_controller","/interaction_profiles/valve/index_controller",
    "/interaction_profiles/htc/vive_controller","/interaction_profiles/microsoft/motion_controller","/interaction_profiles/valve/frame_controller_valve"};

// Grip pose measured in the raw OpenVR device frame, from SteamVR's own render
// models (openxr_grip for Touch, handgrip where that is not listed).
Mat GripInRaw(int profile,int hand) {
    const float side=hand ? -1.f : 1.f;
    if(profile==Index) return Component(-.003851f*side,.003715f,.075948f,15.392f,-2.071f*side,.303f*side);
    if(profile==Vive || profile==Wmr) return Component(0,.003f,.097f,5.037f,0,0);
    // SteamVR 2.15 driver, openxr_grip. The Touch transform would tilt these 18 degrees.
    if(profile==SteamFrame) return Component(-.003117f*side,-.004277f,.099501f,2.8091f,0,0);
    return Component(.007f*side,-.00182941f,.1019482f,20.6f,0,0);
}

enum { Stick, Trigger, Grip, Lower, Upper, StickClick, GripPose, Buzz, ActionCount };

struct State {
    HMODULE loader=nullptr;
    HDC dc=nullptr;HGLRC rc=nullptr;HWND window=nullptr; // the session's OpenGL binding
    XrInstance instance=XR_NULL_HANDLE;
    XrSystemId system=XR_NULL_SYSTEM_ID;
    XrSession session=XR_NULL_HANDLE;
    XrSessionState sessionState=XR_SESSION_STATE_UNKNOWN;
    bool running=false,inFrame=false,shouldRender=false,viewsValid=false,lost=false,loggedLayer=false;
    XrTime displayTime=0;
    XrSpace local=XR_NULL_HANDLE,stage=XR_NULL_HANDLE,view=XR_NULL_HANDLE,hands[2]{};
    XrView views[2]{};
    XrSwapchain chain[2]{};
    std::vector<XrSwapchainImageOpenGLKHR> images[2];
    uint32_t width=0,height=0;
    bool copyImage=true;
    GLuint fbo[2]{};
    XrActionSet actionSet=XR_NULL_HANDLE;
    XrAction actions[ActionCount]{};
    XrPath handPath[2]{},profilePath[ProfileCount]{};
    int profile[2]{Touch,Touch};
    std::string runtimeName,systemName,profileName[2]{"none reported yet","none reported yet"};
    bool frameExtension=false;
    Hand input[2]{};
    XrTime changeTime=0;           // pending reference space change, 0 = none
    Mat stageFromLocal=Identity();
    bool haveStage=false;
    ULONGLONG nextRestart=0;
};
State s;
Settings g_settings;
DWORD g_thread=0;
void (WINAPI* g_exitProcess)(UINT)=ExitProcess;
BOOL (WINAPI* g_deleteContext)(HGLRC)=wglDeleteContext;
bool g_abandoned=false;

bool Ok(XrResult result,const char* what) {
    if(XR_SUCCEEDED(result)) return true;
    char name[XR_MAX_RESULT_STRING_SIZE]="?";
    if(s.instance && xr.ResultToString) xr.ResultToString(s.instance,result,name);
    if(result==XR_ERROR_SESSION_LOST || result==XR_ERROR_INSTANCE_LOST) s.lost=true;
    static int lines=0;
    if(lines<200) { ++lines;LogF("openxr: %s failed: %s (%d)",what,name,int(result)); }
    return false;
}

// Destroys everything but the loader. Render thread only.
void Teardown() {
    ContextGuard context;
    const auto session=s.session;const auto instance=s.instance;
    if(session && s.rc && !wglMakeCurrent(s.dc,s.rc)) {
        Log("openxr: the OpenGL context is already gone; leaving the runtime alone");
        const auto loader=s.loader;s=State{};s.loader=loader;s.nextRestart=~0ull;g_abandoned=true;
        return;
    }
    if(gl.DeleteFramebuffers && s.fbo[0] && wglGetCurrentContext()) gl.DeleteFramebuffers(2,s.fbo);
    const auto loader=s.loader;const auto restart=s.nextRestart;
    if(session && xr.DestroySession) xr.DestroySession(session); // owns swapchains, spaces and attached actions
    if(instance && xr.DestroyInstance) xr.DestroyInstance(instance);
    s=State{};s.loader=loader;s.nextRestart=restart;
}

// Closing a session needs the game's window and OpenGL context: without them
// Virtual Desktop's runtime spins forever in glGetError. The game destroys both
// before it exits, so the session closes just ahead of whichever goes first.
// Leaving it open is no option either: runtimes crash when the process dies
// around a live session.
void CloseBeforeContext(const char* why) {
    if(GetCurrentThreadId()!=g_thread || (!s.session && !s.instance)) return;
    LogF("openxr: closing the session (%s)",why);
    Teardown();s.nextRestart=GetTickCount64()+1000; // a rebuilt window may carry on
}
LRESULT CALLBACK WindowHook(int code,WPARAM wp,LPARAM lp) {
    const auto* m=reinterpret_cast<const CWPSTRUCT*>(lp);
    if(code==HC_ACTION && m->message==WM_DESTROY && m->hwnd==s.window && s.window) CloseBeforeContext("game window closing");
    return CallNextHookEx(nullptr,code,wp,lp);
}
BOOL WINAPI DeleteContextDetour(HGLRC rc) {
    if(rc && rc==s.rc) CloseBeforeContext("OpenGL context closing");
    return g_deleteContext(rc);
}
void WINAPI ExitProcessDetour(UINT code) {
    if(GetCurrentThreadId()==g_thread) Shutdown();
    // The runtime could not be closed. The game has finished its own cleanup,
    // so end here rather than let DLL teardown trip over the runtime.
    if(g_abandoned) TerminateProcess(GetCurrentProcess(),code);
    g_exitProcess(code);
}
void* PatchImport(const char* name,void* detour) {
    auto* base=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    const auto* nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if(dir.VirtualAddress) for(auto* d=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+dir.VirtualAddress);d->Name;++d) {
        if(!d->OriginalFirstThunk) continue;
        auto* names=reinterpret_cast<IMAGE_THUNK_DATA*>(base+d->OriginalFirstThunk);
        auto* slots=reinterpret_cast<IMAGE_THUNK_DATA*>(base+d->FirstThunk);
        for(;names->u1.AddressOfData;++names,++slots) {
            if(IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) ||
               std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+names->u1.AddressOfData)->Name,name)) continue;
            DWORD old=0;
            if(!VirtualProtect(&slots->u1.Function,sizeof(void*),PAGE_READWRITE,&old)) return nullptr;
            void* original=reinterpret_cast<void*>(slots->u1.Function);
            slots->u1.Function=reinterpret_cast<ULONGLONG>(detour);
            VirtualProtect(&slots->u1.Function,sizeof(void*),old,&old);
            return original;
        }
    }
    LogF("openxr: the game does not import %s",name);
    return nullptr;
}
void HookExit() {
    static bool hooked=false;
    if(hooked) return;
    hooked=true;
    // The originals stay callable even if an import is missing.
    if(void* p=PatchImport("ExitProcess",reinterpret_cast<void*>(&ExitProcessDetour))) g_exitProcess=reinterpret_cast<decltype(g_exitProcess)>(p);
    if(void* p=PatchImport("wglDeleteContext",reinterpret_cast<void*>(&DeleteContextDetour))) g_deleteContext=reinterpret_cast<decltype(g_deleteContext)>(p);
    if(!SetWindowsHookExW(WH_CALLWNDPROC,WindowHook,nullptr,GetCurrentThreadId())) LogF("openxr: window hook failed (%lu)",GetLastError());
}

bool LoadGl() {
    const auto get=[](const char* name) {
        auto p=reinterpret_cast<INT_PTR>(wglGetProcAddress(name));
        return p>=-1 && p<=3 ? nullptr : reinterpret_cast<void*>(p);
    };
#define LOAD(n) gl.n=reinterpret_cast<decltype(gl.n)>(get("gl" #n))
    LOAD(CopyImageSubData);LOAD(GenFramebuffers);LOAD(DeleteFramebuffers);LOAD(BindFramebuffer);
    LOAD(FramebufferTexture2D);LOAD(BlitFramebuffer);
#undef LOAD
    return gl.GenFramebuffers && gl.DeleteFramebuffers && gl.BindFramebuffer && gl.FramebufferTexture2D && gl.BlitFramebuffer;
}

XrPath Path(const std::string& text) {
    XrPath path=XR_NULL_PATH;Ok(xr.StringToPath(s.instance,text.c_str(),&path),text.c_str());return path;
}

std::string PathText(XrPath path) {
    char text[XR_MAX_PATH_LENGTH]{};uint32_t count=0;
    return path && XR_SUCCEEDED(xr.PathToString(s.instance,path,sizeof(text),&count,text)) ? text : "none";
}

bool CreateActions() {
    s.handPath[0]=Path("/user/hand/left");s.handPath[1]=Path("/user/hand/right");
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy_s(set.actionSetName,"game");strcpy_s(set.localizedActionSetName,"Tomb Raider VR");
    if(!Ok(xr.CreateActionSet(s.instance,&set,&s.actionSet),"xrCreateActionSet")) return false;
    const struct { const char* name;const char* label;XrActionType type; } defs[ActionCount]={
        {"stick","Thumbstick",XR_ACTION_TYPE_VECTOR2F_INPUT},{"trigger","Trigger",XR_ACTION_TYPE_FLOAT_INPUT},
        {"grip","Grip",XR_ACTION_TYPE_FLOAT_INPUT},{"lower","A or X button",XR_ACTION_TYPE_BOOLEAN_INPUT},
        {"upper","B or Y button",XR_ACTION_TYPE_BOOLEAN_INPUT},{"stick_click","Thumbstick click",XR_ACTION_TYPE_BOOLEAN_INPUT},
        {"grip_pose","Hand position",XR_ACTION_TYPE_POSE_INPUT},{"vibration","Vibration",XR_ACTION_TYPE_VIBRATION_OUTPUT}};
    for(int i=0;i<ActionCount;++i) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        strcpy_s(info.actionName,defs[i].name);strcpy_s(info.localizedActionName,defs[i].label);
        info.actionType=defs[i].type;info.countSubactionPaths=2;info.subactionPaths=s.handPath;
        if(!Ok(xr.CreateAction(s.actionSet,&info,&s.actions[i]),defs[i].name)) return false;
    }
    // "x|a" is left|right where the hands differ; commas join several buttons.
    static const char* const bindings[ProfileCount][ActionCount]={
        {"/input/thumbstick","/input/trigger/value","/input/squeeze/value","/input/x/click|/input/a/click","/input/y/click|/input/b/click","/input/thumbstick/click","/input/grip/pose","/output/haptic"},
        {"/input/thumbstick","/input/trigger/value","/input/squeeze/force","/input/a/click","/input/b/click","/input/thumbstick/click","/input/grip/pose","/output/haptic"},
        {"/input/trackpad","/input/trigger/value","/input/squeeze/click",nullptr,"/input/menu/click","/input/trackpad/click","/input/grip/pose","/output/haptic"},
        {"/input/thumbstick","/input/trigger/value","/input/squeeze/click","/input/trackpad/click","/input/menu/click","/input/thumbstick/click","/input/grip/pose","/output/haptic"},
        // Steam Frame, grouped as SteamVR itself does for Touch games.
        {"/input/thumbstick","/input/trigger/value,/input/bumper/click","/input/squeeze/value","/input/dpad_down/click|/input/a/click",
         "/input/dpad_left/click,/input/dpad_up/click,/input/dpad_right/click|/input/b/click,/input/x/click,/input/y/click","/input/thumbstick/click","/input/grip/pose","/output/haptic"}};
    int accepted=0;
    for(int p=0;p<ProfileCount;++p) {
        if(p==SteamFrame && !s.frameExtension) continue; // SteamVR then maps the Touch bindings
        std::vector<XrActionSuggestedBinding> list;
        for(int a=0;a<ActionCount;++a) if(bindings[p][a]) for(int hand=0;hand<2;++hand) {
            std::string path=bindings[p][a];const auto split=path.find('|');
            if(split!=std::string::npos) path=hand ? path.substr(split+1) : path.substr(0,split);
            for(size_t from=0;from<=path.size();) {
                const auto to=std::min(path.find(',',from),path.size());
                list.push_back({s.actions[a],Path((hand ? "/user/hand/right" : "/user/hand/left")+path.substr(from,to-from))});
                from=to+1;
            }
        }
        XrInteractionProfileSuggestedBinding suggest{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        s.profilePath[p]=suggest.interactionProfile=Path(kProfiles[p]);
        suggest.countSuggestedBindings=uint32_t(list.size());suggest.suggestedBindings=list.data();
        accepted+=Ok(xr.SuggestInteractionProfileBindings(s.instance,&suggest),kProfiles[p]);
    }
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets=1;attach.actionSets=&s.actionSet;
    if(!accepted || !Ok(xr.AttachSessionActionSets(s.session,&attach),"xrAttachSessionActionSets")) return false;
    for(int hand=0;hand<2;++hand) {
        XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        info.action=s.actions[GripPose];info.subactionPath=s.handPath[hand];info.poseInActionSpace.orientation.w=1;
        if(!Ok(xr.CreateActionSpace(s.session,&info,&s.hands[hand]),"xrCreateActionSpace")) return false;
    }
    return true;
}

// Loader to swapchains. The runtime announces READY through PollEvents later.
Start Open() {
    ContextGuard context;
    if(!s.loader) s.loader=LoadLibraryW(L"openxr_loader.dll");
    if(!s.loader) { Log("openxr: openxr_loader.dll not found next to the game");return Start::Unavailable; }
    g_getProc=reinterpret_cast<PFN_xrGetInstanceProcAddr>(GetProcAddress(s.loader,"xrGetInstanceProcAddr"));
    if(!g_getProc || !wglGetCurrentContext() || !LoadGl()) { Log("openxr: loader export or OpenGL functions missing");return Start::Unavailable; }
    PFN_xrCreateInstance create=nullptr;PFN_xrEnumerateInstanceExtensionProperties list=nullptr;
    g_getProc(XR_NULL_HANDLE,"xrCreateInstance",reinterpret_cast<PFN_xrVoidFunction*>(&create));
    g_getProc(XR_NULL_HANDLE,"xrEnumerateInstanceExtensionProperties",reinterpret_cast<PFN_xrVoidFunction*>(&list));
    uint32_t count=0;
    if(!create || !list || !Ok(list(nullptr,0,&count,nullptr),"runtime discovery (is an OpenXR runtime set as active?)")) return Start::Unavailable;
    std::vector<XrExtensionProperties> extensions(count,{XR_TYPE_EXTENSION_PROPERTIES});
    if(!Ok(list(nullptr,count,&count,extensions.data()),"xrEnumerateInstanceExtensionProperties")) return Start::Unavailable;
    if(std::none_of(extensions.begin(),extensions.end(),[](const XrExtensionProperties& e) { return !std::strcmp(e.extensionName,XR_KHR_OPENGL_ENABLE_EXTENSION_NAME); })) {
        Log("openxr: the active runtime does not support OpenGL games");return Start::Unavailable;
    }
    s.frameExtension=std::any_of(extensions.begin(),extensions.end(),[](const XrExtensionProperties& e) { return !std::strcmp(e.extensionName,kFrameExtension); });
    const char* enabled[]={XR_KHR_OPENGL_ENABLE_EXTENSION_NAME,kFrameExtension};
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(info.applicationInfo.applicationName,"Tomb Raider Remastered VR");strcpy_s(info.applicationInfo.engineName,"TombRaiderVR");
    info.applicationInfo.applicationVersion=1;info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    info.enabledExtensionCount=s.frameExtension ? 2 : 1;info.enabledExtensionNames=enabled;
    if(!Ok(create(&info,&s.instance),"xrCreateInstance")) return Start::Unavailable;
    bool complete=true;
#define X(n) g_getProc(s.instance,"xr" #n,reinterpret_cast<PFN_xrVoidFunction*>(&xr.n));complete=complete && xr.n;
    XR_FUNCTIONS(X)
#undef X
    if(!complete) { Log("openxr: runtime lacks core functions");return Start::Unavailable; }
    XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
    if(XR_SUCCEEDED(xr.GetInstanceProperties(s.instance,&runtime)))
        s.runtimeName=runtime.runtimeName,
        LogF("openxr: runtime %s %u.%u.%u",runtime.runtimeName,XR_VERSION_MAJOR(runtime.runtimeVersion),
            XR_VERSION_MINOR(runtime.runtimeVersion),XR_VERSION_PATCH(runtime.runtimeVersion));

    XrSystemGetInfo get{XR_TYPE_SYSTEM_GET_INFO};get.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if(!Ok(xr.GetSystem(s.instance,&get,&s.system),"xrGetSystem (is the headset connected?)")) return Start::Retry;
    XrSystemProperties props{XR_TYPE_SYSTEM_PROPERTIES};
    if(XR_SUCCEEDED(xr.GetSystemProperties(s.instance,s.system,&props))) { s.systemName=props.systemName;LogF("openxr: headset %s",props.systemName); }
    PFN_xrGetOpenGLGraphicsRequirementsKHR requirements=nullptr;XrGraphicsRequirementsOpenGLKHR needs{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    g_getProc(s.instance,"xrGetOpenGLGraphicsRequirementsKHR",reinterpret_cast<PFN_xrVoidFunction*>(&requirements));
    if(!requirements || !Ok(requirements(s.instance,s.system,&needs),"xrGetOpenGLGraphicsRequirementsKHR")) return Start::Unavailable;
    XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    binding.hDC=wglGetCurrentDC();binding.hGLRC=wglGetCurrentContext();
    s.dc=binding.hDC;s.rc=binding.hGLRC;s.window=WindowFromDC(s.dc);
    XrSessionCreateInfo session{XR_TYPE_SESSION_CREATE_INFO,&binding};session.systemId=s.system;
    if(!Ok(xr.CreateSession(s.instance,&session,&s.session),"xrCreateSession")) return Start::Retry;

    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};space.poseInReferenceSpace.orientation.w=1;
    space.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;
    if(!Ok(xr.CreateReferenceSpace(s.session,&space,&s.local),"LOCAL space")) return Start::Retry;
    space.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_VIEW;
    if(!Ok(xr.CreateReferenceSpace(s.session,&space,&s.view),"VIEW space")) return Start::Retry;
    space.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_STAGE;
    if(XR_FAILED(xr.CreateReferenceSpace(s.session,&space,&s.stage))) {
        s.stage=XR_NULL_HANDLE;Log("openxr: no STAGE space; heights stay relative to the recentred headset");
    }

    XrViewConfigurationView views[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};count=0;
    if(!Ok(xr.EnumerateViewConfigurationViews(s.instance,s.system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,2,&count,views),
        "xrEnumerateViewConfigurationViews")) return Start::Retry;
    const float scale=std::isfinite(g_settings.superSample) ? std::clamp(g_settings.superSample,.25f,4.f) : 1.f;
    const auto size=[&](int explicitSize,uint32_t recommended,uint32_t limit) {
        const uint32_t wanted=uint32_t((explicitSize>0 ? uint32_t(explicitSize) : recommended)*scale);
        return std::max(2u,(limit ? std::min(wanted,limit) : wanted)&~1u);
    };
    s.width=size(g_settings.eyeWidth,views[0].recommendedImageRectWidth,views[0].maxImageRectWidth);
    s.height=size(g_settings.eyeHeight,views[0].recommendedImageRectHeight,views[0].maxImageRectHeight);
    LogF("openxr: recommended eye %ux%u, using %ux%u",views[0].recommendedImageRectWidth,views[0].recommendedImageRectHeight,s.width,s.height);

    count=0;xr.EnumerateSwapchainFormats(s.session,0,&count,nullptr);
    std::vector<int64_t> formats(count);xr.EnumerateSwapchainFormats(s.session,count,&count,formats.data());
    // The eye texture holds display-ready (gamma) pixels in either colour
    // scheme; the sRGB format says so to the compositor, as OpenVR's
    // ColorSpace_Gamma did. The pixels themselves are copied bit for bit.
    const auto has=[&](int64_t f) { return std::find(formats.begin(),formats.end(),f)!=formats.end(); };
    const int64_t format=has(kSrgb8A8) ? kSrgb8A8 : has(kRgba8) ? kRgba8 : 0;
    if(!format) { Log("openxr: runtime offers no 8-bit RGBA swapchain");return Start::Unavailable; }
    if(format==kRgba8) Log("openxr: no sRGB swapchain; colours may look washed out");
    for(int eye=0;eye<2;++eye) {
        XrSwapchainCreateInfo c{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        c.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        c.format=format;c.sampleCount=1;c.width=s.width;c.height=s.height;c.faceCount=c.arraySize=c.mipCount=1;
        if(!Ok(xr.CreateSwapchain(s.session,&c,&s.chain[eye]),"xrCreateSwapchain")) return Start::Retry;
        count=0;xr.EnumerateSwapchainImages(s.chain[eye],0,&count,nullptr);
        s.images[eye].assign(count,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        if(!Ok(xr.EnumerateSwapchainImages(s.chain[eye],count,&count,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(s.images[eye].data())),"xrEnumerateSwapchainImages")) return Start::Retry;
    }
    context.Restore();
    gl.GenFramebuffers(2,s.fbo);
    s.copyImage=gl.CopyImageSubData!=nullptr;
    if(!CreateActions()) return Start::Retry;
    return Start::Ready;
}

void PollEvents() {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while(xr.PollEvent(s.instance,&event)==XR_SUCCESS) {
        if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            s.sessionState=reinterpret_cast<XrEventDataSessionStateChanged&>(event).state;
            static const char* const names[]={"UNKNOWN","IDLE","READY","SYNCHRONIZED","VISIBLE","FOCUSED","STOPPING","LOSS_PENDING","EXITING"};
            LogF("openxr: session %s",unsigned(s.sessionState)<9 ? names[s.sessionState] : "?");
            if(s.sessionState==XR_SESSION_STATE_READY) {
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};begin.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                s.running=Ok(xr.BeginSession(s.session,&begin),"xrBeginSession");
            } else if(s.sessionState==XR_SESSION_STATE_STOPPING) {
                s.running=s.inFrame=false;Ok(xr.EndSession(s.session),"xrEndSession");
            } else if(s.sessionState==XR_SESSION_STATE_LOSS_PENDING || s.sessionState==XR_SESSION_STATE_EXITING) s.lost=true;
        } else if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) s.lost=true;
        else if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const auto& change=reinterpret_cast<XrEventDataReferenceSpaceChangePending&>(event);
            if(change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL) s.changeTime=std::max<XrTime>(change.changeTime,1);
        } else if(event.type==XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED) {
            for(int hand=0;hand<2;++hand) {
                XrInteractionProfileState state{XR_TYPE_INTERACTION_PROFILE_STATE};
                if(XR_FAILED(xr.GetCurrentInteractionProfile(s.session,s.handPath[hand],&state))) continue;
                const auto name=PathText(state.interactionProfile);
                bool known=false;
                for(int p=0;p<ProfileCount;++p) if(state.interactionProfile && state.interactionProfile==s.profilePath[p]) { s.profile[hand]=p;known=true; }
                if(name!=s.profileName[hand]) LogF("openxr: %s hand uses %s%s",hand ? "right" : "left",name.c_str(),
                    known || !state.interactionProfile ? "" : " (not one of ours: please report)");
                s.profileName[hand]=name;
            }
        }
        event={XR_TYPE_EVENT_DATA_BUFFER};
    }
}

void EndFrame(const XrCompositionLayerBaseHeader* layer) {
    if(!s.inFrame) return;
    s.inFrame=false;
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};end.displayTime=s.displayTime;
    end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;end.layerCount=layer ? 1 : 0;end.layers=layer ? &layer : nullptr;
    Ok(xr.EndFrame(s.session,&end),"xrEndFrame");
}

bool Locate(XrSpace space,XrSpace base,Mat& out) {
    if(!space || !base) return false;
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    constexpr XrSpaceLocationFlags need=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if(XR_FAILED(xr.LocateSpace(space,base,s.displayTime,&location)) || (location.locationFlags&need)!=need) return false;
    out=FromPose(location.pose);return true;
}

void SyncInput() {
    s.input[0]=s.input[1]={};
    XrActiveActionSet active{s.actionSet,XR_NULL_PATH};XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets=1;sync.activeActionSets=&active;
    if(xr.SyncActions(s.session,&sync)!=XR_SUCCESS) return; // not focused: hands idle
    for(int hand=0;hand<2;++hand) {
        const auto get=[&](int action) { return XrActionStateGetInfo{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,s.actions[action],s.handPath[hand]}; };
        const auto value=[&](int action) {
            const auto info=get(action);XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
            return XR_SUCCEEDED(xr.GetActionStateFloat(s.session,&info,&state)) && state.isActive && std::isfinite(state.currentState)
                ? std::clamp(state.currentState,0.f,1.f) : 0.f;
        };
        const auto pressed=[&](int action) {
            const auto info=get(action);XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
            return XR_SUCCEEDED(xr.GetActionStateBoolean(s.session,&info,&state)) && state.isActive && state.currentState;
        };
        auto& h=s.input[hand];h.index=s.profile[hand]==Index;
        const auto pose=get(GripPose);XrActionStatePose poseState{XR_TYPE_ACTION_STATE_POSE};
        h.valid=XR_SUCCEEDED(xr.GetActionStatePose(s.session,&pose,&poseState)) && poseState.isActive;
        const auto stick=get(Stick);XrActionStateVector2f axes{XR_TYPE_ACTION_STATE_VECTOR2F};
        if(XR_SUCCEEDED(xr.GetActionStateVector2f(s.session,&stick,&axes)) && axes.isActive &&
           std::isfinite(axes.currentState.x) && std::isfinite(axes.currentState.y)) {
            h.stickX=std::clamp(axes.currentState.x,-1.f,1.f);h.stickY=std::clamp(axes.currentState.y,-1.f,1.f);
        }
        h.trigger=value(Trigger);h.grip=value(Grip);
        h.lower=pressed(Lower);h.upper=pressed(Upper);h.stickClick=pressed(StickClick);
    }
}

// Recentering moves LOCAL inside the room. Runtimes may or may not announce it,
// so watch the transform too; 5 cm / 3 degrees is far above tracking drift.
bool OriginMoved() {
    bool moved=false;
    if(s.changeTime && s.displayTime>=s.changeTime) { s.changeTime=0;moved=true; }
    Mat now{};
    if(!Locate(s.local,s.stage,now)) return moved;
    if(s.haveStage) {
        float distance=0,trace=0;
        for(int i=0;i<3;++i) {
            distance+=(now.m[i][3]-s.stageFromLocal.m[i][3])*(now.m[i][3]-s.stageFromLocal.m[i][3]);
            for(int j=0;j<3;++j) trace+=now.m[i][j]*s.stageFromLocal.m[i][j];
        }
        if(!moved && distance<.0025f && trace>1+2*std::cos(3*3.14159265f/180)) return false;
        moved=true;
    }
    s.stageFromLocal=now;s.haveStage=true;
    return moved;
}

bool CopyEye(int eye,GLuint texture,uint32_t sourceW,uint32_t sourceH,bool flipV) {
    ContextGuard context;
    uint32_t index=0;XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wait.timeout=XR_INFINITE_DURATION;
    if(!Ok(xr.AcquireSwapchainImage(s.chain[eye],nullptr,&index),"xrAcquireSwapchainImage")) return false;
    const bool ready=Ok(xr.WaitSwapchainImage(s.chain[eye],&wait),"xrWaitSwapchainImage") && index<s.images[eye].size();
    context.Restore(); // before any GL call: the runtime may have switched it
    if(ready) {
        const GLuint target=s.images[eye][index].image;
        const GLint left=eye ? GLint(sourceW) : 0;
        bool copied=false;
        if(s.copyImage && !flipV && sourceW==s.width && sourceH==s.height) {
            for(int i=0;i<16 && glGetError()!=GL_NO_ERROR;++i) {}
            gl.CopyImageSubData(texture,GL_TEXTURE_2D,0,left,0,0,target,GL_TEXTURE_2D,0,0,0,0,GLsizei(s.width),GLsizei(s.height),1);
            copied=glGetError()==GL_NO_ERROR;
            if(!copied) { s.copyImage=false;Log("openxr: direct texture copy refused; using a framebuffer blit"); }
        }
        if(!copied) {
            GLint read=0,draw=0;glGetIntegerv(kReadBinding,&read);glGetIntegerv(kDrawBinding,&draw);
            const auto scissor=glIsEnabled(GL_SCISSOR_TEST),srgb=glIsEnabled(kFramebufferSrgb);
            GLboolean mask[4]{};glGetBooleanv(GL_COLOR_WRITEMASK,mask);
            glDisable(GL_SCISSOR_TEST);glDisable(kFramebufferSrgb);glColorMask(1,1,1,1);
            gl.BindFramebuffer(kReadFbo,s.fbo[0]);gl.FramebufferTexture2D(kReadFbo,kColor0,GL_TEXTURE_2D,texture,0);
            gl.BindFramebuffer(kDrawFbo,s.fbo[1]);gl.FramebufferTexture2D(kDrawFbo,kColor0,GL_TEXTURE_2D,target,0);
            gl.BlitFramebuffer(left,0,left+GLint(sourceW),GLint(sourceH),0,flipV ? GLint(s.height) : 0,GLint(s.width),
                flipV ? 0 : GLint(s.height),GL_COLOR_BUFFER_BIT,sourceW==s.width && sourceH==s.height ? GL_NEAREST : GL_LINEAR);
            gl.FramebufferTexture2D(kReadFbo,kColor0,GL_TEXTURE_2D,0,0);gl.FramebufferTexture2D(kDrawFbo,kColor0,GL_TEXTURE_2D,0,0);
            gl.BindFramebuffer(kReadFbo,GLuint(read));gl.BindFramebuffer(kDrawFbo,GLuint(draw));
            glColorMask(mask[0],mask[1],mask[2],mask[3]);
            if(scissor) glEnable(GL_SCISSOR_TEST);
            if(srgb) glEnable(kFramebufferSrgb);
        }
        glFlush();
    }
    return Ok(xr.ReleaseSwapchainImage(s.chain[eye],nullptr),"xrReleaseSwapchainImage") && ready;
}

} // namespace

void BeginFrame(bool seated,Frame& out) {
    out=Frame{};
    ContextGuard context;
    if(s.lost) {
        Log("openxr: session ended by the runtime; reconnecting every 5 seconds");
        Teardown();if(!g_abandoned) s.nextRestart=GetTickCount64()+5000;
    }
    if(!s.session) {
        // The headset or the streaming app went away mid-game. Eye size is
        // fixed by the renderer, so CopyEye scales if the new session differs.
        if(!g_thread || GetTickCount64()<s.nextRestart) return;
        s.nextRestart=GetTickCount64()+5000;
        if(Open()!=Start::Ready) { Teardown();return; }
        Log("openxr: session recreated");
    }
    EndFrame(nullptr); // a frame the game began but never presented
    PollEvents();
    s.input[0]=s.input[1]={};
    if(!s.running || s.lost) return;
    XrFrameState state{XR_TYPE_FRAME_STATE};
    if(!Ok(xr.WaitFrame(s.session,nullptr,&state),"xrWaitFrame")) return;
    if(!Ok(xr.BeginFrame(s.session,nullptr),"xrBeginFrame")) return;
    s.inFrame=true;s.shouldRender=state.shouldRender;s.displayTime=state.predictedDisplayTime;s.viewsValid=false;
    out.paced=true;
    SyncInput();
    out.recentered=OriginMoved();

    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};locate.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locate.displayTime=s.displayTime;locate.space=s.local;
    XrViewState viewState{XR_TYPE_VIEW_STATE};uint32_t count=0;s.views[0]=s.views[1]={XR_TYPE_VIEW};
    constexpr XrViewStateFlags need=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
    s.viewsValid=Ok(xr.LocateViews(s.session,&locate,&viewState,2,&count,s.views),"xrLocateViews") && count==2 &&
        (viewState.viewStateFlags&need)==need;
    Mat head{};
    out.headValid=s.viewsValid && Locate(s.view,s.local,head);
    if(out.headValid) {
        const auto toHead=Inverse(head);out.eyesValid=true;
        for(int eye=0;eye<2;++eye) {
            out.eyeToHead[eye]=Mul(toHead,FromPose(s.views[eye].pose));
            const auto& f=s.views[eye].fov;
            // GetProjectionRaw order: its "top" is the downward tangent.
            const float t[4]={std::tan(f.angleLeft),std::tan(f.angleRight),std::tan(f.angleDown),std::tan(f.angleUp)};
            for(int i=0;i<4;++i) { out.tangents[eye][i]=t[i];out.eyesValid=out.eyesValid && std::isfinite(t[i]); }
        }
    }
    // LOCAL follows the player's recentering but starts at eye level; lift it
    // to the floor so "standing" means what it does under OpenVR.
    const float floorHeight=!seated && s.haveStage ? s.stageFromLocal.m[1][3] : 0;
    out.head=head;out.head.m[1][3]+=floorHeight;
    for(int hand=0;hand<2;++hand) {
        Mat grip{};
        out.handValid[hand]=s.input[hand].valid && Locate(s.hands[hand],s.local,grip);
        if(!out.handValid[hand]) continue;
        out.hand[hand]=Mul(Mul(grip,Inverse(GripInRaw(s.profile[hand],hand))),Component(0,0,0,g_settings.handPitchDegrees,0,0));
        out.hand[hand].m[1][3]+=floorHeight;
    }
}

void Submit(unsigned texture,uint32_t eyeW,uint32_t eyeH,bool flipV) {
    if(!s.inFrame) return;
    ContextGuard context;
    if(!s.shouldRender || !s.viewsValid || !texture || !eyeW || !eyeH) { EndFrame(nullptr);return; }
    const bool left=CopyEye(0,texture,eyeW,eyeH,flipV),right=CopyEye(1,texture,eyeW,eyeH,flipV);
    if(!left || !right) { EndFrame(nullptr);return; }
    XrCompositionLayerProjectionView views[2]{};
    for(int eye=0;eye<2;++eye) {
        views[eye].type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        views[eye].pose=s.views[eye].pose;views[eye].fov=s.views[eye].fov;
        views[eye].subImage.swapchain=s.chain[eye];
        views[eye].subImage.imageRect.extent={int32_t(s.width),int32_t(s.height)};
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space=s.local;layer.viewCount=2;layer.views=views;
    EndFrame(reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer));
    if(!s.loggedLayer) { s.loggedLayer=true;Log("openxr: first stereo frame submitted"); }
}

Start Init(const Settings& settings,Frame& first,uint32_t& eyeW,uint32_t& eyeH) {
    g_settings=settings;
    ContextGuard context;
    const auto result=Open();
    if(result!=Start::Ready) { Teardown();return result; }
    // Field of view and eye spacing exist only once a session is running.
    const auto deadline=GetTickCount64()+5000;
    do {
        BeginFrame(false,first);
        if(s.lost || !s.session) break;
        if(first.eyesValid) {
            EndFrame(nullptr);
            eyeW=s.width;eyeH=s.height;g_thread=GetCurrentThreadId();HookExit();
            return Start::Ready;
        }
        if(!first.paced) Sleep(5);
    } while(GetTickCount64()<deadline);
    Log("openxr: the headset did not start tracking within 5 seconds (is it being worn?)");
    Teardown();
    return Start::Retry;
}

void Shutdown() {
    if(!s.session && !s.instance) return;
    // Also reached from DLL detach. Once the process is being torn down the
    // runtime's threads are already dead, so leave it alone.
    if(g_thread && GetCurrentThreadId()!=g_thread) return;
    const auto ending=reinterpret_cast<BOOLEAN (NTAPI*)()>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlDllShutdownInProgress"));
    if(ending && ending()) return;
    Teardown();s.nextRestart=~0ull;
    if(!g_abandoned) Log("openxr: session closed");
}

void ReadHands(Hand out[2]) { out[0]=s.input[0];out[1]=s.input[1]; }

void LogInput() {
    LogF("input-probe: OpenXR runtime=%s headset=%s session-state=%d running=%d Steam-Frame-extension=%d",
        s.runtimeName.c_str(),s.systemName.c_str(),int(s.sessionState),s.running,s.frameExtension);
    if(!s.session) return;
    if(s.sessionState!=XR_SESSION_STATE_FOCUSED) Log("input-probe: HINT the session is not FOCUSED (state 5): a system menu is open or the headset is off, so buttons are withheld.");
    static const char* const names[ActionCount]={"stick","trigger","grip","lower","upper","stick-click","hand-pose","haptic"};
    for(int hand=0;hand<2;++hand) {
        const auto& h=s.input[hand];
        LogF("input-probe: %s profile=%s tracked=%d stick=%.2f,%.2f trigger=%.2f grip=%.2f lower=%d upper=%d stick-click=%d",hand ? "right" : "left",
            s.profileName[hand].c_str(),h.valid,h.stickX,h.stickY,h.trigger,h.grip,h.lower,h.upper,h.stickClick);
    }
    for(int a=0;a<ActionCount;++a) {
        XrBoundSourcesForActionEnumerateInfo info{XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO};info.action=s.actions[a];
        XrPath paths[16]{};uint32_t count=0;
        const auto result=xr.EnumerateBoundSourcesForAction(s.session,&info,16,&count,paths);
        if(XR_FAILED(result)) { LogF("input-probe: %s bound sources unavailable (%d)",names[a],int(result));continue; }
        if(!count) LogF("input-probe: %s is bound to NOTHING",names[a]);
        for(uint32_t i=0;i<count && i<16;++i) {
            XrInputSourceLocalizedNameGetInfo get{XR_TYPE_INPUT_SOURCE_LOCALIZED_NAME_GET_INFO};get.sourcePath=paths[i];
            get.whichComponents=XR_INPUT_SOURCE_LOCALIZED_NAME_INTERACTION_PROFILE_BIT|XR_INPUT_SOURCE_LOCALIZED_NAME_COMPONENT_BIT;
            char text[256]{};uint32_t size=0;xr.GetInputSourceLocalizedName(s.session,&get,sizeof(text),&size,text);
            LogF("input-probe: %s <- %s \"%s\"",names[a],PathText(paths[i]).c_str(),text);
        }
    }
}

void Haptic(int hand,unsigned short microseconds) {
    if(!s.running || hand<0 || hand>1) return;
    // The scheduler re-sends short pulses; bridge to the next rendered frame.
    XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION};
    vibration.amplitude=std::clamp(microseconds/3999.f,.05f,1.f);
    vibration.duration=20000000;vibration.frequency=XR_FREQUENCY_UNSPECIFIED;
    XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,s.actions[Buzz],s.handPath[hand]};
    xr.ApplyHapticFeedback(s.session,&info,reinterpret_cast<const XrHapticBaseHeader*>(&vibration));
}

}} // namespace tr::xrb
