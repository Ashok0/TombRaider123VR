// Strict stand-in for openxr_loader.dll: OpenGL swapchains, scripted poses and
// input, and an error count for every call made out of order. Test use only.
#include <windows.h>
#include <unknwn.h>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "openxr_mock.h"
#pragma comment(lib,"opengl32.lib")

static MockControl c;
extern "C" __declspec(dllexport) MockControl* MockGet() { return &c; }
static void Fail(const char* what) { if(!c.errors++) strcpy_s(c.firstError,what); }
#define NEED(x,what) do { if(!(x)) { Fail(what);return XR_ERROR_CALL_ORDER_INVALID; } } while(0)
template<class T> static T H(uint64_t v) { return reinterpret_cast<T>(uintptr_t(v)); }
template<class T> static uint64_t V(T h) { return uint64_t(reinterpret_cast<uintptr_t>(h)); }

enum { Local=101,Stage,View,LeftHand,RightHand };
static std::vector<std::string> paths{""};
static std::map<uint64_t,std::string> actions; // handle -> name
static std::map<std::pair<XrPath,uint64_t>,std::vector<std::string>> bound;
static struct { GLuint tex[3];int next=0;bool held=false,waited=false; } chain[2];
static bool instance,session,begun,waited,inFrame,attached,readySent;
static XrView located[2];
static XrTime now=1000000000;static HGLRC own;static int chains;

static XrResult XRAPI_CALL Str(XrInstance,XrResult r,char* out) { sprintf_s(out,XR_MAX_RESULT_STRING_SIZE,"%d",int(r));return XR_SUCCESS; }
static XrResult XRAPI_CALL Exts(const char*,uint32_t cap,uint32_t* n,XrExtensionProperties* p) {
    *n=c.noFrameProfile ? 1 : 2;if(cap) { strcpy_s(p[0].extensionName,c.noOpenGl ? "XR_KHR_D3D11_enable" : XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);if(*n==2) strcpy_s(p[1].extensionName,"XR_VALVE_frame_controller_interaction"); }return XR_SUCCESS; }
static bool frameEnabled;
static XrResult XRAPI_CALL Create(const XrInstanceCreateInfo* info,XrInstance* i) { frameEnabled=info->enabledExtensionCount==2; NEED(!instance,"two instances");instance=true;++c.instances;*i=H<XrInstance>(1);return XR_SUCCESS; }
static XrResult XRAPI_CALL Destroy(XrInstance) { NEED(instance && !session,"instance destroyed around a live session");instance=false;return XR_SUCCESS; }
static XrResult XRAPI_CALL Props(XrInstance,XrInstanceProperties* p) { strcpy_s(p->runtimeName,"Mock");return XR_SUCCESS; }
static XrResult XRAPI_CALL System(XrInstance,const XrSystemGetInfo*,XrSystemId* id) { if(c.headsetMissing) return XR_ERROR_FORM_FACTOR_UNAVAILABLE;*id=1;return XR_SUCCESS; }
static XrResult XRAPI_CALL SysProps(XrInstance,XrSystemId,XrSystemProperties* p) { strcpy_s(p->systemName,"Mock headset");return XR_SUCCESS; }
static XrResult XRAPI_CALL Views(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t,uint32_t* n,XrViewConfigurationView* v) {
    *n=2;for(int i=0;i<2;++i) { v[i].recommendedImageRectWidth=64;v[i].recommendedImageRectHeight=48;v[i].maxImageRectWidth=100;v[i].maxImageRectHeight=100; }return XR_SUCCESS; }
static bool reqs;static HDC boundDc;static HGLRC boundRc;
static XrResult XRAPI_CALL Reqs(XrInstance,XrSystemId,XrGraphicsRequirementsOpenGLKHR*) { reqs=true;return XR_SUCCESS; }
static XrResult XRAPI_CALL Session(XrInstance,const XrSessionCreateInfo* i,XrSession* s) {
    const auto* b=static_cast<const XrGraphicsBindingOpenGLWin32KHR*>(i->next);
    NEED(reqs && b && b->type==XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR && b->hGLRC==wglGetCurrentContext() && b->hDC,"bad graphics binding");
    boundDc=b->hDC;boundRc=b->hGLRC;session=true;readySent=begun=waited=inFrame=attached=false;chains=0;*s=H<XrSession>(2);return XR_SUCCESS; }
static XrResult XRAPI_CALL DestroySession(XrSession) { NEED(session,"no session");NEED(wglMakeCurrent(boundDc,boundRc),"session closed after its OpenGL context (Virtual Desktop hangs here)");for(int i=0;i<chains;++i) glDeleteTextures(3,chain[i].tex);session=begun=false;++c.sessionsDestroyed;return XR_SUCCESS; }
static XrResult XRAPI_CALL BeginS(XrSession,const XrSessionBeginInfo*) { NEED(readySent && !begun,"begin before READY");begun=true;return XR_SUCCESS; }
static XrResult XRAPI_CALL EndS(XrSession) { NEED(begun,"end without begin");begun=false;return XR_SUCCESS; }
static XrResult XRAPI_CALL Poll(XrInstance,XrEventDataBuffer* e) {
    const auto state=[&](XrSessionState s) { auto& x=reinterpret_cast<XrEventDataSessionStateChanged&>(*e);x.type=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED;x.state=s;return XR_SUCCESS; };
    if(session && !readySent && !c.neverReady) { readySent=true;return state(XR_SESSION_STATE_READY); }
    if(c.stop) { c.stop=0;return state(XR_SESSION_STATE_STOPPING); }
    if(c.resume) { c.resume=0;return state(XR_SESSION_STATE_READY); }
    if(c.profileChanged) { c.profileChanged=0;e->type=XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED;return XR_SUCCESS; }
    if(c.announceRecenter) { c.announceRecenter=0;auto& x=reinterpret_cast<XrEventDataReferenceSpaceChangePending&>(*e);
        x.type=XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING;x.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;x.changeTime=now+25000000;return XR_SUCCESS; }
    return XR_EVENT_UNAVAILABLE; }
static XrResult XRAPI_CALL RefSpace(XrSession,const XrReferenceSpaceCreateInfo* i,XrSpace* s) {
    *s=H<XrSpace>(i->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL ? Local : i->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_STAGE ? Stage : View);return XR_SUCCESS; }
static XrResult XRAPI_CALL ActSpace(XrSession,const XrActionSpaceCreateInfo* i,XrSpace* s) { *s=H<XrSpace>(paths[size_t(i->subactionPath)].find("right")!=std::string::npos ? RightHand : LeftHand);return XR_SUCCESS; }
static XrPosef P(const float* p) { return {{p[0],p[1],p[2],p[3]},{p[4],p[5],p[6]}}; }
static XrResult XRAPI_CALL Loc(XrSpace s,XrSpace b,XrTime t,XrSpaceLocation* l) {
    NEED(inFrame && t==now,"located outside the frame");
    l->locationFlags=15;const auto id=V(s);
    if(V(b)==Stage) { l->pose=P(c.localInStage);return XR_SUCCESS; }
    if(V(b)!=Local) { Fail("unexpected base space"); }
    if(id==View) l->pose=P(c.head);else { l->pose=P(c.grip[id==RightHand]);if(!c.handTracked[id==RightHand]) l->locationFlags=0; }
    return XR_SUCCESS; }
static XrResult XRAPI_CALL LocViews(XrSession,const XrViewLocateInfo* i,XrViewState* st,uint32_t,uint32_t* n,XrView* v) {
    NEED(inFrame && i->displayTime==now,"views located outside the frame");st->viewStateFlags=c.headLost ? 0 : 15;*n=2;
    for(int e=0;e<2;++e) { v[e].pose=P(c.eye[e]);v[e].fov={c.fov[e][0],c.fov[e][1],c.fov[e][2],c.fov[e][3]};located[e]=v[e]; }return XR_SUCCESS; }
static XrResult XRAPI_CALL Formats(XrSession,uint32_t cap,uint32_t* n,int64_t* f) { *n=2;if(cap) { f[0]=0x8058;f[1]=0x8C43; }return XR_SUCCESS; }
static XrResult XRAPI_CALL Swap(XrSession,const XrSwapchainCreateInfo* i,XrSwapchain* s) {
    NEED(i->format==0x8C43 && chains<2,"swapchain format");c.width=i->width;c.height=i->height;auto& k=chain[chains];k={};
    GLint old=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&old);glGenTextures(3,k.tex);
    for(auto t:k.tex) { glBindTexture(GL_TEXTURE_2D,t);glTexImage2D(GL_TEXTURE_2D,0,0x8C43,i->width,i->height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); }
    glBindTexture(GL_TEXTURE_2D,old);*s=H<XrSwapchain>(10+chains++);return XR_SUCCESS; }
static XrResult XRAPI_CALL Images(XrSwapchain s,uint32_t cap,uint32_t* n,XrSwapchainImageBaseHeader* p) {
    *n=3;auto* g=reinterpret_cast<XrSwapchainImageOpenGLKHR*>(p);if(cap) for(int i=0;i<3;++i) g[i].image=chain[V(s)-10].tex[i];return XR_SUCCESS; }
static XrResult XRAPI_CALL Acquire(XrSwapchain s,const XrSwapchainImageAcquireInfo*,uint32_t* i) { auto& k=chain[V(s)-10];NEED(!k.held && inFrame,"double acquire");k.held=true;k.waited=false;k.next=(k.next+1)%3;*i=k.next;return XR_SUCCESS; }
static XrResult XRAPI_CALL WaitI(XrSwapchain s,const XrSwapchainImageWaitInfo*) { auto& k=chain[V(s)-10];NEED(k.held,"wait without acquire");k.waited=true;return XR_SUCCESS; }
static XrResult XRAPI_CALL Release(XrSwapchain s,const XrSwapchainImageReleaseInfo*) { auto& k=chain[V(s)-10];NEED(k.held && k.waited,"release without wait");k.held=false;if(c.stealContext) wglMakeCurrent(nullptr,nullptr);return XR_SUCCESS; }
static XrResult XRAPI_CALL WaitF(XrSession,const XrFrameWaitInfo*,XrFrameState* s) { if(c.loseSession) { c.loseSession=0;return XR_ERROR_SESSION_LOST; }
    NEED(begun && !waited,"wait frame order");waited=true;now+=10000000;s->predictedDisplayTime=now;s->shouldRender=!c.hidden;if(c.stealContext) wglMakeCurrent(nullptr,nullptr);return XR_SUCCESS; }
static XrResult XRAPI_CALL BeginF(XrSession,const XrFrameBeginInfo*) { NEED(waited && !inFrame,"begin frame order");waited=false;inFrame=true;return XR_SUCCESS; }
static XrResult XRAPI_CALL EndF(XrSession,const XrFrameEndInfo* e) {
    NEED(inFrame && e->displayTime==now && !chain[0].held && !chain[1].held,"end frame order");inFrame=false;++c.frames;c.layers=int(e->layerCount);
    if(e->layerCount) { const auto* l=reinterpret_cast<const XrCompositionLayerProjection*>(e->layers[0]);NEED(l->viewCount==2 && V(l->space)==Local,"layer");
        for(int i=0;i<2;++i) { NEED(V(l->views[i].subImage.swapchain)==uint64_t(10+i),"eye swapchain");
            if(memcmp(&l->views[i].pose,&located[i].pose,28) || memcmp(&l->views[i].fov,&located[i].fov,16)) Fail("submitted view differs from the rendered one");
            c.submitted[i]=chain[i].tex[chain[i].next]; } }
    return XR_SUCCESS; }
static XrResult XRAPI_CALL ToPath(XrInstance,const char* s,XrPath* p) { for(size_t i=1;i<paths.size();++i) if(paths[i]==s) { *p=i;return XR_SUCCESS; }paths.push_back(s);*p=paths.size()-1;return XR_SUCCESS; }
static XrResult XRAPI_CALL FromPath(XrInstance,XrPath p,uint32_t cap,uint32_t* n,char* out) { NEED(p && p<paths.size(),"bad path");*n=uint32_t(paths[size_t(p)].size()+1);if(cap>=*n) strcpy_s(out,cap,paths[size_t(p)].c_str());return XR_SUCCESS; }
static XrResult XRAPI_CALL ActSet(XrInstance,const XrActionSetCreateInfo*,XrActionSet* s) { *s=H<XrActionSet>(3);return XR_SUCCESS; }
static XrResult XRAPI_CALL Act(XrActionSet,const XrActionCreateInfo* i,XrAction* a) { static uint64_t id=1000;*a=H<XrAction>(++id);actions[id]=i->actionName;return XR_SUCCESS; }
static XrResult XRAPI_CALL Suggest(XrInstance,const XrInteractionProfileSuggestedBinding* s) {
    NEED(!attached,"bindings after attach");if(paths[size_t(s->interactionProfile)].find("valve/frame")!=std::string::npos) NEED(frameEnabled,"Frame profile without its extension");for(uint32_t i=0;i<s->countSuggestedBindings;++i) bound[{s->interactionProfile,V(s->suggestedBindings[i].action)}].push_back(paths[size_t(s->suggestedBindings[i].binding)]);return XR_SUCCESS; }
static XrResult XRAPI_CALL Attach(XrSession,const XrSessionActionSetsAttachInfo*) { NEED(!attached,"attached twice");attached=true;return XR_SUCCESS; }
static XrResult XRAPI_CALL Sync(XrSession,const XrActionsSyncInfo*) { NEED(attached,"sync before attach");return c.unfocused ? XR_SESSION_NOT_FOCUSED : XR_SUCCESS; }
static XrPath Current() { XrPath p=0;ToPath(nullptr,c.index==2 ? "/interaction_profiles/valve/frame_controller_valve" : c.index==3 ? "/interaction_profiles/example/unknown" : c.index ? "/interaction_profiles/valve/index_controller" : "/interaction_profiles/oculus/touch_controller",&p);return p; }
// Input is keyed by the physical path the active profile bound to this action.
static const char* Source(const XrActionStateGetInfo* i) {
    const auto& hand=paths[size_t(i->subactionPath)];const auto it=bound.find({Current(),V(i->action)});
    if(it!=bound.end()) for(auto& b:it->second) if(b.rfind(hand+"/",0)==0) return b.c_str();return nullptr; }
static float Value(const char* path,int axis=0) { for(auto& in:c.inputs) if(in.path[0] && !strcmp(in.path,path)) return in.value[axis];return 0; }
// Several buttons on one action: the strongest wins, as OpenXR specifies.
static float Any(const XrActionStateGetInfo* i) {
    const auto& hand=paths[size_t(i->subactionPath)];const auto it=bound.find({Current(),V(i->action)});float best=0;
    if(it!=bound.end()) for(auto& b:it->second) if(b.rfind(hand+"/",0)==0) best=std::max(best,Value(b.c_str()));return best; }
static XrResult XRAPI_CALL Sources(XrSession,const XrBoundSourcesForActionEnumerateInfo* i,uint32_t cap,uint32_t* n,XrPath* out) {
    const auto it=bound.find({Current(),V(i->action)});*n=0;if(it!=bound.end()) for(auto& b:it->second) { XrPath p=0;ToPath(nullptr,b.c_str(),&p);if(*n<cap) out[*n]=p;++*n; }return XR_SUCCESS; }
static XrResult XRAPI_CALL SourceName(XrSession,const XrInputSourceLocalizedNameGetInfo*,uint32_t cap,uint32_t* n,char* out) { *n=5;if(cap>=5) strcpy_s(out,cap,"Mock");return XR_SUCCESS; }
static XrResult XRAPI_CALL GetF(XrSession,const XrActionStateGetInfo* i,XrActionStateFloat* s) { const char* p=Source(i);s->isActive=p!=nullptr;s->currentState=Any(i);return XR_SUCCESS; }
static XrResult XRAPI_CALL GetB(XrSession,const XrActionStateGetInfo* i,XrActionStateBoolean* s) { const char* p=Source(i);s->isActive=p!=nullptr;s->currentState=Any(i)>.5f;return XR_SUCCESS; }
static XrResult XRAPI_CALL Get2(XrSession,const XrActionStateGetInfo* i,XrActionStateVector2f* s) { const char* p=Source(i);s->isActive=p!=nullptr;if(p) s->currentState={Value(p,0),Value(p,1)};return XR_SUCCESS; }
static XrResult XRAPI_CALL GetP(XrSession,const XrActionStateGetInfo* i,XrActionStatePose* s) { s->isActive=Source(i)!=nullptr;return XR_SUCCESS; }
static XrResult XRAPI_CALL Prof(XrSession,XrPath,XrInteractionProfileState* s) { s->interactionProfile=Current();return XR_SUCCESS; }
static XrResult XRAPI_CALL Buzz(XrSession,const XrHapticActionInfo* i,const XrHapticBaseHeader* h) { const int hand=paths[size_t(i->subactionPath)].find("right")!=std::string::npos;
    ++c.haptics[hand];c.amplitude[hand]=reinterpret_cast<const XrHapticVibration*>(h)->amplitude;return Source(reinterpret_cast<const XrActionStateGetInfo*>(i)) ? XR_SUCCESS : XR_ERROR_PATH_UNSUPPORTED; }

extern "C" __declspec(dllexport) XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance,const char* n,PFN_xrVoidFunction* out) {
    static const std::map<std::string,void*> table{
#define F(name,fn) {"xr" name,reinterpret_cast<void*>(&fn)}
        F("ResultToString",Str),F("EnumerateInstanceExtensionProperties",Exts),F("CreateInstance",Create),F("DestroyInstance",Destroy),F("GetInstanceProperties",Props),
        F("GetSystem",System),F("GetSystemProperties",SysProps),F("EnumerateViewConfigurationViews",Views),F("GetOpenGLGraphicsRequirementsKHR",Reqs),F("CreateSession",Session),
        F("DestroySession",DestroySession),F("BeginSession",BeginS),F("EndSession",EndS),F("PollEvent",Poll),F("CreateReferenceSpace",RefSpace),F("CreateActionSpace",ActSpace),
        F("LocateSpace",Loc),F("LocateViews",LocViews),F("EnumerateSwapchainFormats",Formats),F("CreateSwapchain",Swap),F("EnumerateSwapchainImages",Images),
        F("AcquireSwapchainImage",Acquire),F("WaitSwapchainImage",WaitI),F("ReleaseSwapchainImage",Release),F("WaitFrame",WaitF),F("BeginFrame",BeginF),F("EndFrame",EndF),
        F("StringToPath",ToPath),F("PathToString",FromPath),F("CreateActionSet",ActSet),F("CreateAction",Act),F("SuggestInteractionProfileBindings",Suggest),
        F("AttachSessionActionSets",Attach),F("SyncActions",Sync),F("GetActionStateFloat",GetF),F("GetActionStateBoolean",GetB),F("GetActionStateVector2f",Get2),
        F("GetActionStatePose",GetP),F("GetCurrentInteractionProfile",Prof),F("ApplyHapticFeedback",Buzz),F("EnumerateBoundSourcesForAction",Sources),F("GetInputSourceLocalizedName",SourceName)};
    const auto it=table.find(n);*out=it==table.end() ? nullptr : reinterpret_cast<PFN_xrVoidFunction>(it->second);
    return *out ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}
