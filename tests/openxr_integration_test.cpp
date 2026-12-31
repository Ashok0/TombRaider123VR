// VRRuntime=OpenXR through the production VRSystem, against the mock runtime.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <openvr.h>
#include "../src/StereoMath.h"
#include "../src/BodyFollower.h"
#define private public
#include "../src/VRSystem.h"
#undef private
#include "../src/VRSystem.cpp"
#include "openxr_mock.h"
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")
#include "vr_test_stubs.h"
using namespace tr;
static int checks;
static void Check(bool ok,const char* what) { ++checks;if(!ok) { std::printf("FAIL: %s\n",what);std::exit(1); } }
static bool Near(float a,float b,float e=.0005f) { return std::fabs(a-b)<e; }
static void Pose(float* p,float yaw,float x,float y,float z) { const float v[7]={0,std::sin(yaw/2),0,std::cos(yaw/2),x,y,z};std::memcpy(p,v,sizeof(v)); }
// TR4-6 and TR1-3 name the stored hand pose differently.
template<class T> auto HandPose(T& v,int h,int)->decltype((v.m_rawControllerPose[h])) { return v.m_rawControllerPose[h]; }
template<class T> auto HandPose(T& v,int h,long)->decltype((v.m_controllerPose[h])) { return v.m_controllerPose[h]; }
static MockControl* mock;
static GLuint texture;
static void Head(float yaw,float x,float y,float z) {
    Pose(mock->head,yaw,x,y,z);
    for(int e=0;e<2;++e) { const float s=e ? .032f : -.032f;Pose(mock->eye[e],yaw,x+s*std::cos(yaw),y,z-s*std::sin(yaw)); }
}
static void Step() { VR().Submit(texture,64,48);VR().BeginFrame(); }
int main() {
    HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,16,16,nullptr,nullptr,nullptr,nullptr);HDC dc=GetDC(window);
    PIXELFORMATDESCRIPTOR pf{sizeof(pf),1,PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER,PFD_TYPE_RGBA,32};
    SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf);wglMakeCurrent(dc,wglCreateContext(dc));
    mock=reinterpret_cast<MockControl*(*)()>(GetProcAddress(LoadLibraryW(L"openxr_loader.dll"),"MockGet"))();
    glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,128,48,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    const float d=3.14159265f/180,fov[2][4]={{-54*d,40*d,44*d,-55*d},{-40*d,54*d,44*d,-55*d}};std::memcpy(mock->fov,fov,sizeof(fov));
    Pose(mock->localInStage,0,0,1.6f,0);Head(0,0,0,0);mock->handTracked[0]=mock->handTracked[1]=1;
    for(int h=0;h<2;++h) Pose(mock->grip[h],0,h ? .2f : -.2f,-.4f,-.3f);

    auto& vr=VR();
    testConfig.openXr=true;testConfig.monoTracking=false;testConfig.positionalTracking=true;testConfig.valveIndexControllers=false;
    testConfig.superSample=3; // OpenVR's setting must not leak in
    mock->headsetMissing=1;Check(!vr.Init() && !vr.active() && !vr.m_openXrUnavailable,"missing headset stays on OpenXR for the next attempt");mock->headsetMissing=0;
    Check(vr.Init() && vr.active() && !vr.m_system,"OpenXR starts without SteamVR");
    uint32_t w=0,h=0;vr.GetEyeSize(w,h);Check(w==64 && h==48,"eye size ignores the OpenVR SuperSample");
    vr.BeginFrame();
    Check(vr.poseValid() && vr.CompositorPaced() && Near(vr.m_rawHeadPose.m[1][3],1.6f),"head tracked, floor-relative, headset paced");
    for(int e=0;e<2;++e) {
        const auto& off=vr.m_eyeFromHead[e];Check(Near(off.r[0][3],e ? -.032f : .032f),"stereo separation");
        mat4 p{};vr.EyeProjection(e ? Eye::Right : Eye::Left,16,32768,p);
        const float l=std::tan(fov[e][0]),r=std::tan(fov[e][1]),up=std::tan(fov[e][2]),down=std::tan(-fov[e][3]);
        Check(Near(p.m[0],2/(r-l)) && Near(p.m[8],(l+r)/(r-l)),"horizontal projection");
        Check(Near(std::fabs(p.m[5]),2/(up+down)) && Near(std::fabs(p.m[9]),(down-up)/(up+down)),"vertical projection");
    }
    Check(vr.m_controllerPoseValid[0] && vr.m_controllerPoseValid[1] && HandPose(vr,0,0).m[0][3]<HandPose(vr,1,0).m[0][3],"hands on their own sides");

    strcpy_s(mock->inputs[0].path,"/user/hand/right/input/trigger/value");mock->inputs[0].value[0]=.8f;
    strcpy_s(mock->inputs[1].path,"/user/hand/left/input/squeeze/value");mock->inputs[1].value[0]=.7f;
    strcpy_s(mock->inputs[2].path,"/user/hand/right/input/a/click");mock->inputs[2].value[0]=1;
    strcpy_s(mock->inputs[3].path,"/user/hand/left/input/thumbstick");mock->inputs[3].value[1]=1;
    Step();VRSystem::HandState hands[2];vr.ReadControllers(hands);
    Check(hands[1].valid && Near(hands[1].trigger,.8f) && hands[1].btnLower && !hands[1].btnUpper && (hands[1].rawPressed&vr::ButtonMaskFromId(vr::k_EButton_SteamVR_Trigger)),"right hand input");
    Check(hands[0].valid && Near(hands[0].grip,.7f) && Near(hands[0].stickY,1) && !hands[0].btnLower,"left hand input");
    // Index is recognised from the runtime, whatever the OpenVR setting says.
    strcpy_s(mock->inputs[4].path,"/user/hand/left/input/squeeze/force");
    mock->index=1;mock->profileChanged=1;Step();
    for(const float force:{.4f,.6f,.4f,.3f}) {
        mock->inputs[4].value[0]=force;static bool held=false;held=force>=.55f || (held && force>.35f);
        Step();vr.ReadControllers(hands);Check(hands[0].grip==(held ? 1.f : 0.f),"Index grip force has a press/release gap");
    }
    mock->index=0;mock->profileChanged=1;Step();
    vr.GunShotHaptic(1);Step();Check(mock->haptics[1]>0 && !mock->haptics[0],"gun shot buzzes the firing hand");

    // The player turns 50 degrees in the room and recentres: the runtime's
    // forward follows them, so in LOCAL the head is straight ahead again.
    Head(50*d,0,0,0);Step();const float turned=vr.HeadYawRadians();const int before=originChanges;
    Pose(mock->localInStage,50*d,0,1.6f,0);Head(0,0,0,0);Step();
    const float now=vr.HeadYawRadians();
    Check(originChanges==before+1 && Near(std::fabs(originYaw),50*d,.002f) && Near(originYaw,turned-now,.002f),"recentre hands the old heading to first person exactly once");
    Step();Step();Check(originChanges==before+1,"recentre does not repeat");

    mock->stop=1;Step();Check(vr.active() && !vr.poseValid() && !vr.CompositorPaced(),"headset off: game continues on the monitor's pace");
    mock->resume=1;Step();Step();Check(vr.poseValid() && vr.CompositorPaced(),"headset back on");
    Step();Check(mock->layers==1 && mock->frames>5,"frames reach the headset");
    vr.Shutdown();Check(!vr.active() && mock->sessionsDestroyed==1,"shutdown closes the session");
    if(mock->errors) std::printf("first misuse: %s\n",mock->firstError);
    Check(!mock->errors,"no call order violations");
    std::printf("PASS: %d OpenXR VRSystem checks\n",checks);
}
