#pragma once
// FirstPerson.cpp on synthetic engine memory: stubs, module layout and a posed
// TR1/2/3 body. Taken from the locomotion suite's fixtures, without its tests.
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <openvr.h>
#include "../src/StereoMath.h"
#define private public
#include "../src/VRSystem.h"
#include "../src/InlineHook.h"
#undef private
#include "../tools/TrackingTestClock.h"
#define QueryPerformanceCounter trackingtest::Counter
#include "../src/FirstPerson.cpp"
#undef QueryPerformanceCounter
#include "../src/Gamepad.cpp"

namespace tr {
int CurrentGame() { return g_boundDll ? g_boundDll->module[4]-L'1' : -1; }
bool testInventoryScene=false;
bool InventorySceneDrawing() { return testInventoryScene; }
bool InventorySceneReady() { return false; }
bool testFlareReady=false;
bool CollectionFlareReady() { return testFlareReady; }
bool VRSystem::LevelHeadPose(vr::HmdMatrix34_t&) const { return false; }
void BulletDecalShotSource(int32_t,int32_t,int32_t) {}
void SceneCameraCapture(const int32_t*) {}
void HeadAudioShot(float,float,float) {}
Affine VRSystem::AnchoredEyeView(Eye,const vr::HmdMatrix34_t&) const { return Affine::Identity(); }
// Fixtures predate the 10 cm / 80% shipped body fit; keep their original fit.
inline Config LegacyFitConfig() { Config c; c.firstPersonBodyForwardCm=0; c.firstPersonArmLengthPercent=100; return c; }
Config testConfig=LegacyFitConfig();
VRSystem testVR;
RenderState testRenderState{};
RenderState& VidState() { return testRenderState; }
int testWater=0;
int testConfigFlags=0;
int testLevelType=0;
int testInventory=0,testLevel=0;
bool testPoseAvailable=true;
int testMissingHand=-1;
vr::HmdMatrix34_t testControllerPose[2]{};
float testHandDown[2]{};
motiongun::Vec testControllerOffset[2]{};
VRSystem::HandState testHands[2]{};
void VRSystem::ReadControllers(HandState hands[2]) const { std::memcpy(hands,testHands,sizeof(testHands)); }
void* XInputGetStateSlot() { return nullptr; }
bool VRSystem::ControllerHeightBelowHead(int hand,float& down) const {
    down=testHandDown[hand]; return testPoseAvailable;
}
int testHapticShots[2]{};
int testLedgeCatches=0;
void VRSystem::HolsterHoverHaptic(int,bool) {}
void VRSystem::LedgeCatchHaptic() { ++testLedgeCatches; }
void VRSystem::GunShotHaptic(int hand) { if (hand>=0 && hand<2) ++testHapticShots[hand]; }
float testViewRight=0, testViewForward=0, testViewRise=0, testHeadPitch=0;
int testPivotCount=0;
float testPivotTurn=0;
const Config& Cfg() { return testConfig; }
VRSystem& VR() { return testVR; }
int LaraWaterStatus() { return testWater; }
int32_t AppFlag(uint32_t offset) { return offset==drva::app_off::cfg_flags ? testConfigFlags :
    offset==drva::app_off::InInv ? testInventory : offset==drva::app_off::level ? testLevel :
    offset==drva::app_off::level_type ? testLevelType : 0; }
void SetAppFlagBits(uint32_t offset,uint32_t mask,uint32_t value) {
    if (offset==drva::app_off::cfg_flags) testConfigFlags=int((uint32_t(testConfigFlags)&~mask)|(value&mask));
}
float LiveWorldUnitsPerMetre() { return 1000; }
float testHeadYaw=0;
bool testAllowRecenter=false,testAllowConsume=false;
int testRecenterCalls=0;
float VRSystem::HeadYawRadians() const { return testHeadYaw; }
void VRSystem::PivotHeadFloorOffset(float turn) { ++testPivotCount; testPivotTurn=turn; }
float testFloorRight=0,testFloorForward=0;
void VRSystem::HeadFloorOffset(float& x,float& z) const { x=testFloorRight;z=testFloorForward; }
// Unrelated first-person entry points must never be reached by these tests.
float VRSystem::HeadPitchRadians() const { return testHeadPitch; }
void VRSystem::RecenterView() { RecenterHead(); }
void VRSystem::RecenterHead(bool) { if (!testAllowRecenter) std::abort(); ++testRecenterCalls; }
void VRSystem::FirstPersonViewOffset(float& x,float& z) const { x=testViewRight; z=testViewForward; }
float VRSystem::HeadVerticalOffset() const { return testViewRise; }
float testPostureNeckDrop=0;
float VRSystem::FirstPersonPostureDrop() const { return -testViewRise-testPostureNeckDrop; }
void VRSystem::ConsumeHeadFloorOffset(float x,float z) {
    if(!testAllowConsume && (x!=0 || z!=0)) std::abort();
    testViewRight-=x;testViewForward-=z;testFloorRight-=x;testFloorForward-=z;
    for(auto& h:testControllerOffset) {h.x-=x;h.z-=z;}
}
bool VRSystem::ControllerPose(int hand,vr::HmdMatrix34_t& pose) const {
    pose=testControllerPose[hand]; return testPoseAvailable && testMissingHand!=hand;
}
bool VRSystem::FirstPersonControllerOffset(int hand,float& x,float& y,float& z) const {
    x=testControllerOffset[hand].x;y=testControllerOffset[hand].y;z=testControllerOffset[hand].z;
    return testPoseAvailable && testMissingHand!=hand;
}
void VRSystem::PumpReminderHaptic(int) {}
float VRSystem::FirstPersonNeckDrop() const { return 0; }
int ParallaxBeginItemDraw(bool,int,int) { return 0; }
void ParallaxEndItemDraw(int) {}
bool WetSkinLevels(float*) { return false; }
const GameDllLayout* GameDllBound() { return g_boundDll; }
uint64_t GameDllBase() { return g_boundBase; }
const motiongun::Calibration& LiveMotionGunCalibration() { static motiongun::Calibration fit{}; return fit; }
void AdjustMotionGunCalibration(int) { std::abort(); }
void RestoreMotionGunCalibration() { std::abort(); }
bool SaveMotionGunCalibration() { std::abort(); }
}


extern "C" void ClassicItemMatrixBridge(const tr::PHD_3DPOS*,const tr::PHD_3DPOS*) {} // tested on its own
namespace {
using namespace tr;
using tr::locomotion::MovementWorld;
alignas(16) uint8_t module[8192]{}, item[3664]{};
GameDllLayout dll{};
int checks=0;
template<class T> T& Field(size_t offset) { return *reinterpret_cast<T*>(item+offset); }
void Check(bool ok,const char* label) {
    ++checks;
    if (!ok) { std::fprintf(stderr,"FAIL: %s\n",label); std::exit(1); }
}
void Reset(int state,locomotion::Vec stick,bool smooth,float heading=0) {
    g_nativeJumpCompression=nullptr;
    std::memset(item,0,sizeof(item));
    std::memset(module,0,sizeof(module));
    dll={}; dll.module=L"tomb1.dll"; dll.laraItem=8; dll.camera=32; dll.analogInput=160;
    dll.input=176; dll.lara=256;
    g_boundBase=reinterpret_cast<uint64_t>(module); g_boundDll=&dll;
    *Ptr<uint8_t*>(dll.laraItem)=item;
    Field<int16_t>(off::item_hit_points)=1000;
    Field<int16_t>(off::item_anim_state)=int16_t(state);
    Field<int16_t>(off::item_goal_state)=int16_t(state);
    Field<int16_t>(off::item_speed)=10;
    testConfig=LegacyFitConfig();
    testConfig.firstPersonFullBodyIK=false; // Legacy movement fixtures; body fixtures opt in explicitly.
    testInventory=0;testLevel=0;testInventoryScene=false;g_inventoryScenePoseValid=false;
    ResetBodyFollower();g_autoBodyCalibration={};ResetPhysicalHolsters();
    g_worldInventory.Reset();testFlareReady=false;
    testFloorRight=testFloorForward=0;
    testConfig.firstPersonWallCollision=true; // Legacy clearance fixtures explicitly exercise opt-in collision.
    testConfig.enabled=true;
    testConfig.firstPersonMovementStabilization=smooth;
    testConfig.firstPersonRoomscaleMove=false;
    testConfig.firstPersonDriftLog=false;
    testVR.m_system=reinterpret_cast<vr::IVRSystem*>(1);
    testVR.m_poseValid=true;
    testWater=0; testConfigFlags=0; testLevelType=0; testPoseAvailable=true;testMissingHand=-1;
    g_runtimeEnabled=g_active=g_haveHeading=g_haveManualInput=true;
    g_headingItem=item; g_heading.base=heading; g_headingLevel=0;
    g_ledgeCatch.Reset(); testLedgeCatches=0; g_ledgePull.Reset(); g_groundJump.Reset(); g_groundJump.Bind(item,0); testHandDown[0]=testHandDown[1]=0;
    for (auto& pose:testControllerPose) { pose={}; pose.m[0][0]=pose.m[1][1]=pose.m[2][2]=1; }
    g_manualLocal=stick; g_manualWorld=MovementWorld(stick,heading);
    g_shifted=g_jumpPressed=false;
    g_groundMoveAction=0; g_stabilizeRoot=g_hardStopRoot=false;
    g_rootMotion.Reset();g_stanceEye.Reset();g_crouchDrive=false;g_crouchWeaponScope=nullptr;
    *Ptr<int16_t>(dll.lara+40)=-1;
    testPivotCount=0; testPivotTurn=0;
}
void ArmSetup(int game,int state) {
    using namespace tr;
    Reset(state,{},true);
    dll.module=game==1 ? L"tomb1.dll" : game==2 ? L"tomb2.dll" : L"tomb3.dll";
    dll.objects=600; dll.joints=1024;
    testConfig.firstPersonMotionGuns=false;
    *Ptr<int16_t>(dll.lara+4)=1;
    g_meshOverride=false; g_meshItem=nullptr;
    g_headHidden=g_rollHidden=g_crouchHidden=g_ledgeArmsOnly=g_unarmedArmsHidden=false;
    g_unarmedArmVisibility={}; g_renderArm=-1; g_scenePoseValid=false;
    Field<uint32_t>(off::item_mesh_bits)=0x7fff;
}
float ikNative[32*12]{};
void __cdecl NativeIKJoints(uint8_t*) {
    std::memcpy(tr::Ptr<float>(dll.joints),ikNative,sizeof(ikNative));
}
void IKSetup(int game=1) {
    using namespace tr;
    ArmSetup(game,1);
    dll.objects=2048; dll.joints=6500; dll.renderPass=200; dll.frameFrac=204;
    dll.laraHands=4500;
    dll.w2vMatrix=1200;
    Ptr<int32_t>(dll.w2vMatrix)[0]=Ptr<int32_t>(dll.w2vMatrix)[5]=Ptr<int32_t>(dll.w2vMatrix)[10]=16384;
    testConfig.firstPersonMotionGuns=true; testConfigFlags=1;
    g_scenePoseValid=true; g_scenePose={0,-650,80}; g_bodyVisualOffset={};
    g_bodyWallOffset={};g_ladderTorsoOffset={};g_groundEye.Reset();
    g_unarmedTwist[0]={};g_unarmedTwist[1]={};
    g_bodySkinScope=true;
    g_hGetJoints.m_trampoline=reinterpret_cast<void*>(&NativeIKJoints);
    auto* bind=Ptr<float>(dll.objects+192);
    std::fill(ikNative,ikNative+384,0.f);
    for (int i=0;i<15;++i) {
        bind[i*16]=bind[i*16+5]=bind[i*16+10]=bind[i*16+15]=1;
        auto frame=motiongun::Frame{firstperson::IdentityBasis(),{float(i*10),-700,0}};
        if (i>=8 && i<=13) {
            const int segment=(i-8)%3; const float side=i<11 ? 1.f : -1.f;
            frame.origin={side*(segment ? 300.f : 180.f),-550.f+segment*170.f,0};
        }
        motiongun::WriteRows(frame,ikNative+i*12);
        for (uint32_t offset:{off::item_joints_cur,off::item_joints_prev}) {
            auto* native=reinterpret_cast<int32_t*>(item+offset+i*48);
            for (int j=0;j<12;++j) native[j]=int32_t(ikNative[i*12+j]*16384);
        }
    }
}
void SetMotionHooks(bool installed) {
    using namespace tr;
    for (auto* hook:{&g_hGetJoints,&g_hDrawCreatureHD,&g_hFireWeapon,
                     &g_hGetTargetOnLOS,&g_hAnimatePistols}) hook->m_installed=installed;
}
void ReadyArmedIK(int game) {
    IKSetup(game);SetMotionHooks(true);
    dll.nextItemActive=210;dll.getSpheres=dll.findTargetPoint=dll.los=1;
    *tr::Ptr<int16_t>(dll.lara+2)=4;
    tr::testConfig.firstPersonUnarmedIK=false;
    Check(tr::MotionReady(),"armed IK is available independently of the unarmed option");
}
void BodyRig(int game,bool armed) {
    using namespace tr;
    ReadyArmedIK(game);
    if(!armed) { *Ptr<int16_t>(dll.lara+2)=0;testConfig.firstPersonUnarmedIK=true; }
    Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=2;
    const motiongun::Vec points[15]={{0,-500,0},{-100,-500,0},{-100,-260,70},{-100,0,0},
        {100,-500,0},{100,-260,70},{100,0,0},{0,-650,0},
        {180,-700,0},{240,-460,30},{180,-250,70},{-180,-700,0},{-240,-460,30},{-180,-250,70},{0,-850,0}};
    for(int i=0;i<15;++i) {
        auto* bind=Ptr<float>(dll.objects+192)+i*16;
        bind[12]=-points[i].x;bind[13]=-points[i].y;bind[14]=-points[i].z;
        motiongun::WriteRows({firstperson::IdentityBasis(),{}},ikNative+i*12);
        for(auto offset:{off::item_joints_cur,off::item_joints_prev}) {
            auto* p=reinterpret_cast<int32_t*>(item+offset+i*48);
            p[3]=int32_t(points[i].x*16384);p[7]=int32_t(points[i].y*16384);p[11]=int32_t(points[i].z*16384);
        }
    }
    testHeadYaw=testViewRise=testViewRight=testViewForward=0;
    testConfig.firstPersonJoint=14;testConfig.firstPersonAnchorX=testConfig.firstPersonAnchorY=testConfig.firstPersonAnchorZ=0;
    g_scenePose={0,-850,0};g_groundEye.Reset();g_bodyVisualOffset=g_bodyWallOffset={};
    testControllerOffset[0]={-.25f,.35f,.1f};testControllerOffset[1]={.25f,.35f,.1f};
    testVR.m_rawHeadPose={{{1,0,0,0},{0,1,0,1.7f},{0,0,1,0}}};
}
}
