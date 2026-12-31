// VR Options > Controller Type on OpenVR, through the production VRSystem and a
// mock openvr_api.dll. Fails if the choice needs a restart or an INI edit.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <openvr.h>
// A clock the test advances, so nothing here waits for real seconds.
static unsigned long long testClock=1000000;
static unsigned long long WINAPI TestTick() { return testClock; }
#define GetTickCount64 TestTick
#include "../src/StereoMath.h"
#include "../src/BodyFollower.h"
#define private public
#include "../src/VRSystem.h"
#undef private
#include "../src/VRSystem.cpp"
#include "openvr_mock.h"
#include "vr_test_stubs.h"
using namespace tr;
static int checks;
static void Check(bool ok,const char* what) { ++checks;if(!ok) { std::printf("FAIL: %s\n",what);std::exit(1); } }
static OpenVrMock* mock;
static VRSystem::HandState hands[2];
// One game frame, including BringUpVR's retry when the session is down.
static void Frame() { testClock+=16;if(!VR().active()) VR().Init();VR().BeginFrame();VR().ReadControllers(hands); }
static void Frames(int n) { while(n--) Frame(); }
static bool Neutral() { return !hands[1].btnLower && hands[1].stickX==0; }
int main() {
    HMODULE dll=LoadLibraryW(L"openvr_api.dll");auto get=reinterpret_cast<OpenVrMock*(*)()>(GetProcAddress(dll,"MockGet"));
    Check(get!=nullptr,"mock runtime loads");mock=get();
    auto& vr=VR();testConfig.openXr=false;testConfig.monoTracking=false;testConfig.valveIndexControllers=false;
    Check(vr.Init() && mock->sessions==1,"starts in Touch mode");Frames(5);
    uint32_t w=0,h=0;vr.GetEyeSize(w,h);vr.m_trackingFromRuntime.r[0][3]=.25f; // a recentred player
    Check(hands[1].valid && vr.poseValid(),"legacy input works");

    // The player pushes right on Controller Type and keeps holding.
    mock->stickX[1]=1;mock->lower[1]=true;Frame();Check(hands[1].stickX==1,"menu receives the press");
    testConfig.valveIndexControllers=true;mock->eyeW=80;
    Frame();
    Check(vr.active() && mock->sessions==2 && vr.m_input && vr.m_indexInput.Ready() && !mock->lateManifests,"choosing Index registers its bindings without a restart");
    Check(Neutral(),"held press is not repeated in the new session");
    Frames(60);Check(Neutral(),"still held, still ignored");
    mock->stickX[1]=0;mock->lower[1]=false;Frames(20);
    mock->lower[1]=true;mock->grip[0]=1;Frame();
    Check(hands[1].btnLower && !hands[0].btnLower && hands[0].grip==1 && hands[1].grip==0,"Index A and grip force arrive separately");
    mock->lower[1]=false;mock->grip[0]=0;
    uint32_t w2=0,h2=0;vr.GetEyeSize(w2,h2);Check(w2==w && h2==h,"eye texture size is unchanged");
    Check(vr.poseValid() && vr.m_trackingFromRuntime.r[0][3]==.25f && vr.m_rawHeadPose.m[0][3]==.25f,"calibration survives");
    Frames(2000);Check(testConfig.valveIndexControllers && mock->sessions==2,"working Index controllers keep the mode");
    mock->asleep=1;Frames(2000);Check(testConfig.valveIndexControllers,"sleeping controllers later on do not change it");mock->asleep=0;Frames(5);

    testConfig.valveIndexControllers=false;Frames(40);
    Check(mock->sessions==3 && !vr.m_input && hands[1].valid,"back to Touch works live too");
    mock->lower[1]=true;Frame();Check(hands[1].btnLower,"Touch buttons work again");mock->lower[1]=false;Frame();

    mock->index=0;testConfig.valveIndexControllers=true;Frames(400);
    Check(testConfig.valveIndexControllers,"Touch controllers get some time to answer");
    mock->dashboard=1;Frames(2000);Check(testConfig.valveIndexControllers,"an open SteamVR dashboard does not count");mock->dashboard=0;
    Frames(700);Check(!testConfig.valveIndexControllers && hands[1].valid,"a wrong choice returns to Touch by itself");
    mock->noBindings=1;testConfig.valveIndexControllers=true;Frames(40);
    Check(!testConfig.valveIndexControllers && hands[1].valid,"missing bindings folder returns to Touch");mock->noBindings=0;

    mock->index=1;mock->failInits=2;testConfig.valveIndexControllers=true;Frame();Check(!vr.active(),"a failed reopen is reported as down");
    Frames(40);Check(vr.active() && vr.m_input && hands[1].valid && testConfig.valveIndexControllers,"and is retried in Index mode");

    vr.Shutdown();testConfig.valveIndexControllers=true;Check(vr.Init() && vr.m_input,"saved Index setting works from startup");Frames(3);
    Check(hands[1].valid && !vr.m_inputHeld,"startup adds no input delay");
    vr.Shutdown();
    // A Steam Frame tester's log: SteamVR says "oculus_touch", the profile tells.
    mock->frame=1;testConfig.valveIndexControllers=false;testConfig.controllerDiagnostics=true;
    LogOpen(L"controller-trace-test.log");Check(vr.Init(),"Frame session");Frames(80);
    mock->lower[1]=true;Frames(3);mock->lower[1]=false;Frames(3);vr.Shutdown();LogClose();
    std::ifstream file("controller-trace-test.log");const std::string log((std::istreambuf_iterator<char>(file)),{});
    const auto has=[&](const char* t) { return log.find(t)!=std::string::npos; };
    Check(has("that is a Steam Frame controller") && has("headset-type=frame_hmd"),"log identifies Frame hardware");
    Check(has("right lower button (A) PRESSED") && has("right lower button (A) released"),"log shows each press and release");
    Check(has("right trigger was NEVER received") && !has("right lower button (A) was NEVER"),"log lists what never arrived");
    size_t named=0;for(size_t at=0;(at=log.find("that is a Steam Frame",at))!=std::string::npos;++at) ++named;
    Check(named==2,"each controller is named once, not every second");
    Check(!mock->errors && !mock->lateManifests,"session calls are balanced");
    std::printf("PASS: %d controller switch checks\n",checks);
}
