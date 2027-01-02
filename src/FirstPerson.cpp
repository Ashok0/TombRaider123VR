#include "FirstPerson.h"
#include "Parallax.h"
#include "WetDrips.h"
#include "SwitchPosePath.h"
#include "ButtonTouch.h"
#include "ValveTurn.h"
#include "GameDll.h"
#include "Engine.h"
#include "Config.h"
#include "InlineHook.h"
#include "VRSystem.h"
#include "Log.h"
#include "LocomotionMath.h"
#include "ManorPianoCollision.h"
#include "FirstPersonStabilization.h"
#include "FirstPersonClearance.h"
#include "FirstPersonVisibility.h"
#include "FirstPersonActionIcon.h"
#include "MotionGunMath.h"
#include "FlareThrowMotion.h"
#include "MotionGunInput.h"
#include "PumpAction.h"
#include "ShotgunSlide.h"
#include "FirstPersonIK.h"
#include "BodyFollower.h"
#include "ControllerBodyAnchor.h"
#include "GroundTorso.h"
#include "TorsoClearance.h"
#include "TorsoReach.h"
#include "ClassicBodyRender.h"
#include "PistolAnimationBlend.h"
#include "PhysicalHolster.h"
#include "CollectionParity.h"
#include "Gamepad.h"
#include "LedgePullGesture.h"
#include "LedgeCatchHaptics.h"
#include "JumpLanding.h"
#include "LandingDip.h"
#include "JumpArmIK.h"
#include "TraversalArmIK.h"
#include "JumpBodyBlend.h"
#include "LateJump.h"
#include "BulletDecals.h"
#include "SceneCamera.h"
#include "HeadAudio.h"
#include "HeavyWeaponMesh.h"

#include <windows.h>
#include <intrin.h>
#include <cstdint>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <vector>

namespace tr {
namespace {

// --- engine types, from the PDBs (tools\typedump.py) ------------------------
//
// Identical in tomb1/2/3.dll, like every other struct this mod reads.

// 20 bytes. What phd_GenerateW2V consumes and what ITEM_INFO::pos is.
struct PHD_3DPOS {
    int32_t x_pos, y_pos, z_pos;   //  0,  4,  8
    int16_t x_rot, y_rot, z_rot;   // 12, 14, 16
    int16_t _padding;              // 18
};

namespace off {
// ITEM_INFO, 3664 bytes
constexpr uint32_t item_mesh_bits   = 12;    // uint32, one bit per mesh
constexpr uint32_t item_object_number = 16;  // int16
constexpr uint32_t item_anim_state    = 18;  // int16
constexpr uint32_t item_goal_state    = 20;  // int16
constexpr uint32_t item_required_state = 22; // int16
constexpr uint32_t item_frame_number   = 26; // int16
constexpr uint32_t item_anim_number   = 24;  // int16
constexpr uint32_t item_room_number = 28;    // int16
constexpr uint32_t item_speed       = 34;    // int16
constexpr uint32_t item_hit_points    = 38;  // int16
constexpr uint32_t item_pos         = 88;    // PHD_3DPOS, this tick
constexpr uint32_t item_pos_prev    = 108;   // PHD_3DPOS, the previous tick
constexpr uint32_t item_flags       = 484;   // uint16, gravity_status bit 3
constexpr uint32_t item_next_active = 32;    // int16, native enemy candidate chain
constexpr uint32_t item_stride      = 0xE50;
// The animated skeleton, as GetJointAbsPosition reads it: one 3x4 matrix of
// int32 per joint, 48 bytes apart, rotation in 1/16384 fixed point and the
// translation column scaled the same way. Two copies, one per simulation tick,
// which is what makes a smooth frame possible between them.
constexpr uint32_t item_joints_prev = 0x1F0;
constexpr uint32_t item_joints_cur  = 0x820;
constexpr uint32_t joint_stride     = 48;
// ANIM_STRUCT, verified in all three PDBs and native AnimateLara.
constexpr uint32_t anim_stride = 40;
constexpr uint32_t anim_state = 10;
constexpr uint32_t anim_frame_base = 20;
constexpr uint32_t anim_frame_end = 22;
constexpr uint32_t anim_commands = 32;
// lara_info (432 bytes) and lara_arm (24 bytes), identical in TR1/2/3.
constexpr uint32_t lara_left_arm    = 272;
constexpr uint32_t lara_right_arm   = 296;
constexpr uint32_t lara_gun_status  = 2;
constexpr uint32_t lara_target      = 240;
constexpr uint32_t arm_lock         = 12;
constexpr uint32_t arm_y_rot        = 14;
constexpr uint32_t arm_x_rot        = 16;
constexpr uint32_t arm_z_rot        = 18;
// camera_info, 128 bytes
constexpr uint32_t camera_type      = 32;    // int32
// object_info, 2304 bytes: the geometry a draw is about to use. DrawLaraHD
// copies a GEOM_INFO into here before each DrawCreatureHD call, which is what
// makes the face and the sunglasses identifiable at the hook.
constexpr uint32_t object_stride    = 2304;
constexpr uint32_t object_geom      = 88;    // GEOM_INFO
// GEOM_INFO, 104 bytes
constexpr uint32_t geom_stride      = 104;
constexpr uint32_t geom_mesh        = 16;    // void*
} // namespace off

// gLaraHead is GEOM_INFO[2] -- the animated face and the sunglasses. gActorHead
// is GEOM_INFO[3], the cutscene actor's. Both are counted out of the symbol
// sizes in the PDBs (208 and 312 bytes).
constexpr int kLaraHeadGeoms  = 2;
constexpr int kActorHeadGeoms = 3;
constexpr uint32_t kArmMeshBits = firstperson::ArmMeshBits;

constexpr int kFixedShift = 14;   // 16384 == 1.0

// camera_info::type. The classic set, unchanged in the remaster: the engine
// uses 1 for a level-placed fixed camera and 4/5 for cinematic and "heavy"
// (trigger-driven) cameras. Those framings are chosen by the level designer and
// are left alone, exactly as the other TR1-3 first-person attempt does.
constexpr int32_t kCamFixed     = 1;
constexpr int32_t kCamCinematic = 4;

typedef void (__cdecl* Fn_GenerateW2V)(PHD_3DPOS*);
typedef void (__cdecl* Fn_DrawCreatureHD)(void*, int32_t);
typedef void (__cdecl* Fn_DrawHair)(int32_t);
typedef void (__cdecl* Fn_LaraAboveWater)(uint8_t*, void*);
struct JumpDll { uint32_t timestamp,compress; uint8_t signature[8]; };
#include "JumpAddresses.inl"
Fn_LaraAboveWater g_nativeJumpCompression=nullptr;
typedef void (__cdecl* Fn_LaraGun)();
typedef void (__cdecl* Fn_AnimateLara)(uint8_t*);
typedef void (__cdecl* Fn_CalculateLaraMatrices)(uint8_t*);
typedef void (__cdecl* Fn_DrawActionIndicators)();
// TR1-3 writes its skin palette to the global `joints` array. Unlike the
// TR4-5 routine, GetJoints takes only ITEM_INFO* and returns no bone count.
typedef void (__cdecl* Fn_GetJoints)(uint8_t*);
typedef int32_t (__cdecl* Fn_FireWeapon)(int32_t,void*,void*,const int16_t*);
typedef void (__cdecl* Fn_DrawGunFlash)(int32_t,int32_t,int32_t);
struct ShotVector {
    int32_t x,y,z;
    int16_t room,pad;
};
typedef int32_t (__cdecl* Fn_GetTargetOnLOS)(
    ShotVector*,ShotVector*,int32_t,int32_t);

hook::InlineHook g_hGenerateW2V;
hook::InlineHook g_hDrawToShadow;
hook::InlineHook g_hDrawCreatureHD;
hook::InlineHook g_hCrouchDraw;
hook::InlineHook g_hDrawHair;
hook::InlineHook g_hLaraAboveWater;
hook::InlineHook g_hGetCollisionInfo;
hook::InlineHook g_hLaraGun;
hook::InlineHook g_hAnimateLara;
hook::InlineHook g_hBlockCollision;
hook::InlineHook g_hCalculateLaraMatrices;
hook::InlineHook g_hDrawActionIndicators;
hook::InlineHook g_hGetJoints;
hook::InlineHook g_hFireWeapon;
hook::InlineHook g_hDrawGunFlash;
hook::InlineHook g_hShotgunEffectJoint;
hook::InlineHook g_hGetTargetOnLOS;
hook::InlineHook g_hFireHarpoon;
hook::InlineHook g_hFireRocket;
hook::InlineHook g_hFireGrenade;
hook::InlineHook g_hAnimateShotgun;
hook::InlineHook g_hAnimatePistols;

// Lara's head is mesh 14 of 15 in all three games -- the same index the camera
// anchors to, because the HD skeleton's first meshes line up with the classic
// ones. `mesh_bits` is indexed the same way: DrawLaraHD itself writes 0x600 for
// the right hand and 0x3000 for the left.
constexpr uint32_t kHeadMeshBit = firstperson::HeadMeshBit;

// 48 89 5C 24 08   mov [rsp+8], rbx   -> 5 bytes, PIC, instruction-aligned.
// The same window as PrintRoomsList and DrawSkyHD, and identical in all three
// DLLs and both builds (tools\verify_addresses.py checks it).
// Complete PIC instructions: push rbp/rsi/rdi; lea rbp,[rsp-0x47].
// Identical in all nine supported DLLs; audited against the actual hook window.
const uint8_t kDrawToShadowPrologue[] = {0x40,0x55,0x56,0x57,0x48,0x8D,0x6C,0x24,0xB9};
const uint8_t kGenerateW2VPrologue[] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };
const uint8_t kGetCollisionInfoPrologue[] = {0x40,0x53,0x55,0x56,0x57};

// 48 89 5C 24 10   mov [rsp+0x10], rbx   -> 5 bytes, PIC, instruction-aligned.
// Identical in all three DLLs and both builds. (DrawLara's own prologue is NOT
// -- it differs in every DLL -- which is one reason the head is hidden through
// mesh_bits and this function rather than by hooking DrawLara.)
const uint8_t kDrawCreatureHDPrologue[] = { 0x48, 0x89, 0x5C, 0x24, 0x10 };
// mov rax, rsp; mov [rax+10h], rbx -- the same in every supported build.
const uint8_t kDrawInventoryItemHDPrologue[] = { 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x10 };
hook::InlineHook g_hDrawInventoryItemHD;
typedef void (__cdecl* Fn_DrawInventoryItemHD)(void*, int32_t);
// TR3 DrawLara only: mov rax,rsp; push rbp; push r12 (six whole PIC bytes).
const uint8_t kCrouchDrawPrologue[] = {0x48,0x8B,0xC4,0x55,0x41,0x54};
const uint8_t kBodyDrawTR1Prologue[] = {0x40,0x55,0x41,0x54,0x48,0x83,0xEC,0x48};
const uint8_t kBodyDrawTR2Prologue[] = {0x40,0x57,0x41,0x54,0x48,0x83,0xEC,0x38};
const uint8_t kLaraMatricesTR1Prologue[] = { 0x40, 0x55, 0x56, 0x41, 0x56 };
const uint8_t kLaraMatricesTR23Prologue[] = { 0x48, 0x89, 0x5C, 0x24, 0x10 };
const uint8_t kActionIndicatorsPrologue[] = { 0x4C, 0x8B, 0xDC, 0x55, 0x41, 0x54 };
const uint8_t kGetJointsPrologue[] = { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x53, 0x10 };
const uint8_t kLaraGunTR1Prologue[] = {0x40,0x57,0x48,0x83,0xEC,0x20};
const uint8_t kLaraGunTR2Prologue[] = {0x40,0x55,0x57,0x41,0x54};
const uint8_t kLaraGunTR3Prologue[] = {0x40,0x55,0x41,0x54,0x41,0x55,0x41,0x56};
const uint8_t kFireWeaponTR1Prologue[] = {0x40,0x55,0x53,0x57,0x41,0x54};
const uint8_t kFireWeaponTR2Prologue[] = {0x40,0x55,0x53,0x41,0x54};
const uint8_t kFireWeaponTR3Prologue[] = {0x40,0x55,0x53,0x56,0x57};
const uint8_t kTargetLOSTR12Prologue[] = {0x48,0x89,0x5C,0x24,0x18};
const uint8_t kTargetLOSTR3Prologue[] = {0x40,0x55,0x53,0x56,0x57};
const uint8_t kFireHarpoonStockPrologue[] =
    {0x48,0x83,0xEC,0x48,0x83,0x3D};
const uint8_t kFireHarpoonRetailPrologue[] =
    {0x48,0x83,0xEC,0x58,0x83,0x3D};
const int kFireHarpoonStockRipFixups[] = {6};
const int kFireHarpoonRetailRipFixups[] = {6};
const uint8_t kFireExplosivePrologue[] =
    {0x4C,0x8B,0xDC,0x48,0x81,0xEC,0x88,0x00,0x00,0x00};
const uint8_t kFireGrenadePrologue[] =
    {0x4C,0x8B,0xDC,0x48,0x81,0xEC,0x88,0x00,0x00,0x00};
const uint8_t kAnimateShotgunPrologue[] = {0x89,0x4C,0x24,0x08,0x55};
const uint8_t kShotgunEffectJointPrologue[] = {0x48,0x89,0x5C,0x24,0x08};
// Whole, position-independent push instructions in all supported builds.
const uint8_t kBlockCollisionTR1Prologue[] = {0x40,0x56,0x57,0x41,0x55};
const uint8_t kBlockCollisionTR2Prologue[] = {0x40,0x55,0x56,0x57,0x41,0x55};
const uint8_t kBlockCollisionTR3Prologue[] = {0x40,0x53,0x57,0x41,0x56};
const uint8_t kAnimatePistolsPrologue[] = {0x48,0x89,0x5C,0x24,0x10};
const uint8_t kDrawGunFlashTR1Prologue[] = {0x48,0x83,0xEC,0x28,0xF6,0x05};
const int kDrawGunFlashTR1RipFixups[] = {6};
const uint8_t kDrawGunFlashTR23Prologue[] =
    {0x48,0x8B,0xC4,0x48,0x81,0xEC,0x88,0,0,0};

// DrawHair is the one hook in this mod whose window is not position
// independent:
//   48 83 EC 28              sub rsp, 0x28
//   48 8B 05 <disp32>        mov rax, [rip + disp32]     <- RIP-relative
// Eleven bytes, because five would end inside that second instruction. The
// displacement at offset 7 is fixed up when the bytes are copied to the
// trampoline, which is what kDrawHairRipFixups declares. Only the first seven
// bytes are compared, since the displacement itself differs per DLL.
const uint8_t kDrawHairPrologue[] = { 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05 };
const int kDrawHairRipFixups[] = { 7 };

const GameDllLayout* g_boundDll   = nullptr;
uint64_t             g_boundBase  = 0;
uint64_t             g_failedBase = 0;

bool     g_active      = false;   // anchored on the last scene camera
bool     g_runtimeEnabled = false; // whole first-person package, toggled in play
bool     g_runtimeInitialized = false;
bool     g_headHidden  = false;   // mesh_bits bit 14 is currently cleared
bool     g_rollHidden  = false;   // all Lara geometry suppressed during a roll
bool     g_crouchHidden = false;
bool     g_ledgeArmsOnly = false;
bool g_unarmedArmsHidden=false;
firstperson::UnarmedArmVisibility g_unarmedArmVisibility;
bool     g_meshOverride = false;
uint8_t* g_meshItem = nullptr;
uint32_t g_meshBaseBits = 0;
unsigned g_headDraws   = 0;       // Lara draws routed through the mesh_bits path
unsigned g_headSkips   = 0;       // face / sunglasses draws dropped
unsigned g_hairSkips   = 0;       // braid draws dropped
bool     g_loggedFirst = false;
bool     g_loggedVisibleGunAim = false;
bool     g_loggedActionIcon = false;
bool     g_loggedMotion = false;
bool     g_nativeEquipRequested = false;
int      g_nativeEquipStatus = -1;
bool     g_nativeEquipHoldMode = false;
uint8_t  g_lastRawLT = 0;
int      g_lastGunTraceStatus = -1;
unsigned g_motionHandPasses[2] = {};
unsigned g_motionJointCalls[2] = {};
unsigned g_motionCorrections[2] = {};
uint32_t g_motionLastMask = 0;
const char* g_motionPoseFailure[2] = {"not-built","not-built"};
HHOOK g_calibrationMessageHook=nullptr;
HWND g_calibrationWindow=nullptr;
bool g_calibrationActive=false;
motiongun::CalibrationKeys g_calibrationKeys{};
int g_calibrationCommands[64]{};
unsigned g_calibrationCommandCount=0;
bool     g_neutralTaken = false;   // the neutral is taken once first person is live
bool     g_loggedLost  = false;
unsigned g_anchored    = 0;
unsigned g_skipped     = 0;

locomotion::Heading g_heading;
stabilization::RenderTurn g_renderTurn;
stabilization::SnapTurn g_snapTurn;
stabilization::GroundEye g_groundEye;
stabilization::StanceEye g_stanceEye;
stabilization::GripEyeAlignment g_gripEye;
bool g_crouchDrive=false;
float g_crouchTravelYaw=0;
bool g_crouchBack=false;      // LS asks for a real crawl-back: Lara keeps facing the view
bool g_crouchGaitChange=false; // the outgoing crawl gait is still stopping
stabilization::MountBodyTransition g_mountBodyTransition;
stabilization::MountRootHeight g_mountRootHeight;
stabilization::MountCameraTransition g_mountCamera;
firstperson::LedgePullGesture g_ledgePull;
LedgeCatchHaptics g_ledgeCatch;
struct BlockCamera {
    const uint8_t* owner=nullptr;
    const uint8_t* items=nullptr;
    int index=-1, level=-1;
    bool following=false, exiting=false, collision=false;
    double blendStart=0;
    float height=-701, lateral=0, torsoEyeOffset=0;
    bool torsoEyeValid=false;
    locomotion::Vec facing{}, centre{};
    stabilization::Point blend{}, lastEye{}, root{};
    void Reset() { *this={}; }
    void Suspend() { following=exiting=collision=false; }
} g_blockCamera;
locomotion::Vec g_bodyVisualOffset;
locomotion::Vec g_bodyWallOffset{}, g_ladderTorsoOffset{};
bool g_controlModeOwned=false;
uint32_t g_savedControlMode=0;

void UpdateControlMode(bool active) {
    constexpr uint32_t modernControls=2u;
    if (active) {
        if (!g_controlModeOwned) {
            g_savedControlMode=uint32_t(AppFlag(drva::app_off::cfg_flags))&modernControls;
            g_controlModeOwned=true;
        }
        SetAppFlagBits(drva::app_off::cfg_flags,modernControls,modernControls);
    } else if (g_controlModeOwned) {
        SetAppFlagBits(drva::app_off::cfg_flags,modernControls,g_savedControlMode);
        g_controlModeOwned=false;
    }
}
int g_lastClimbCameraState = -1;
bool g_haveHeading = false;
uint8_t* g_headingItem = nullptr;
int g_headingLevel = -1;
float g_lastBodyYaw = 0;
locomotion::Vec g_previousBody;
float g_lastHeadWorld = 0;
locomotion::Vec g_manualLocal;
locomotion::Vec g_manualWorld;
bool g_haveManualInput = false;
bool g_shifted = false;
bool g_jumpPressed = false;
locomotion::Vec g_lateStick{}; // LS during an upright jump, which otherwise ignores it
bool g_thirdPersonBackHopPressed = false;
struct GroundJumpIntent {
    bool held=false, pending=false;
    bool edgeWaiting=false, edgeBlocked=false;
    double until=0;
    const uint8_t* owner=nullptr;
    int level=-1;
    void Reset() { *this={}; }
    void Cancel() { pending=false; edgeBlocked|=edgeWaiting; edgeWaiting=false; }
    void Bind(const uint8_t* item,int currentLevel) {
        if (owner!=item || level!=currentLevel) Cancel();
        owner=item;level=currentLevel;
    }
    void Observe(bool pressed,bool eligible,double now) {
        if (!eligible) Cancel();
        else if (pressed && !held) { pending=true; until=now+.25; edgeBlocked=false; }
        if (!pressed) {
            // Letting go before the edge jumps there and then: no press is lost.
            if (edgeWaiting) { pending=eligible; until=now+.25; edgeWaiting=false; }
            edgeBlocked=false;
        }
        held=pressed;
    }
    bool Wants(double now) {
        if (now>until) pending=false;
        return pending;
    }
} g_groundJump;
uint32_t g_groundMoveAction = 0; // Scoped stick intent, not the active native gait.
bool g_stabilizeRoot = false, g_hardStopRoot = false;
uint32_t g_stabilizeAction = 0;
locomotion::Vec g_stabilizeDirection{};
stabilization::RootMotion g_rootMotion;
PHD_3DPOS g_scenePose{};
bool g_scenePoseValid = false;
PHD_3DPOS g_inventoryScenePose{};
bool g_inventoryScenePoseValid=false;
int g_inventorySceneLevel=-1;
int g_renderArm = -1;
int g_renderWrist = -1;
float g_handSkinPalette[32*12]{};
bool g_bodySkinScope=false, g_bodySkinReady=false;
// Holster passes reuse the palette solved earlier in the same DrawLaraHD: the
// body/arm solvers are stateful and must run only for the passes they own.
bool g_bodyPaletteReuse=false, g_bodyPaletteFresh=false;
bool g_shadowSkinScope=false,g_shadowSkinReady=false;
uint32_t g_shadowMeshBits=0,g_shadowSkinMask=0,g_shadowWristMask=0;
float g_shadowSkinPalette[32*12]{};
unsigned g_armIKSolved=0, g_armIKFailed=0;
uint32_t g_bodySkinMask=0;
float g_bodySkinPalette[32*12]{}; // Complete native animation for physics.
float g_bodyRenderPalette[32*12]{}; // Eye-view IK; never feeds the simulation.
float g_holsterSkinPalette[32*12]{},g_holsterRenderPalette[32*12]{}; // body pass, for holsters
firstperson::ArmTwistState g_unarmedTwist[2]{};
firstperson::JumpArmIK g_jumpArms[2];
// Climbing release: hands blend from the grip back to the controllers.
firstperson::TraversalArmIK g_traversalArms[2];
motiongun::Vec g_handSkinCentre{};
int g_firingHand = -1;
int16_t g_firingBaseAim[2]{};
PHD_3DPOS g_firingPose{};
motiongun::Vec g_firingDirection{};
unsigned g_autoAimTraceShots=0;
motiongun::TriggerInput g_gunTriggers;
motiongun::PumpAction g_shotgunPump;
motiongun::PumpReminder g_shotgunPumpReminder;
uint64_t g_shotgunPumpGlowStart=0; // GetTickCount64 of the last "pump first" flash
motiongun::ShotgunSlide g_shotgunSlide;
motiongun::PumpGesture g_shotgunPumpGesture;
motiongun::ShotgunSupportHand g_shotgunSupport; // left hand on the forend, or let go
// Shotgun slide geometry (shared TR1-3 HAND_[BARE_]SHOTGUN.TRM forend, fully
// weighted to wrist 10): it can travel ~16 model units back along -Y.
constexpr float kShotgunSlideTravel=16.f;
struct ShotgunBinding {
    const uint8_t* item=nullptr;
    uint64_t base=0;
    int game=-1,level=-1;
    motiongun::Frame leftGrip{}; // native two-hand left wrist, in right wrist space
    motiongun::Vec travel{};     // full slide travel toward the receiver, right wrist space
    uint64_t since=0;            // pose serial of first capture; applies from the next frame
} g_shotgunBinding;
// Muzzle and bore of the drawn two-handed weapon in tracked right-wrist
// space (HeavyWeaponMesh.h through the wrist's inverse bind), captured from
// the right-hand draw. BuildGunPose fires along it.
struct HeavyAimBinding {
    const uint8_t* item=nullptr;
    uint64_t base=0;
    int game=-1,weapon=0,level=-1;
    motiongun::Vec origin{},direction{};
    // TR3 MP5 only: rear eyepiece centre, scope axis and eyepiece radius.
    bool scope=false;
    motiongun::Vec scopeOrigin{},scopeAxis{};
    float scopeRadius=0;
} g_heavyAim[2]; // [hand]: 0 left, 1 right
// The right/left wrist frame as drawn this frame, in world (aim diagnostics).
struct DrawnWristWorld { bool valid=false; uint64_t serial=0; motiongun::Frame frame{}; } g_drawnWristWorld[2];
uint64_t g_shotgunSlideSerial=0;
uint64_t g_shotgunGripSerial=0; // pose serial whose left wrist is the shotgun forend grip
double g_shotgunLastShot=-10;
motiongun::EquipInput g_gunEquip;
int g_triggerWeapon=0;
locomotion::Vec g_dragPrevious, g_dragCurrent, g_dragShown;
LARGE_INTEGER g_bodyTime{};

struct PistolArmPose {
    bool valid=false;
    bool bindReference=false;
    const uint8_t* item=nullptr;
    int game=-1,pass=0,fraction=0,weapon=0;
    uint64_t serial=0;
    motiongun::Frame joint[6]{};
} g_pistolArmPose;
// The last visible body solve supplies reach geometry, not a frozen hand pose.
// Fresh controller orientation/position is limited against it before firing.
struct ConnectedWeaponReach {
    bool valid=false;
    const uint8_t* item=nullptr;
    int game=-1,weapon=0,object=-1,level=-1;
    uint64_t serial=0;
    double time=0;
    float heading=0,units=0,bodyOffset=0,armLength=100;
    motiongun::Vec root{};
    motiongun::Frame chain[3]{};
} g_connectedWeaponReach[2];
bool g_pistolBodyScope=false,g_pistolForearmScope=false;
bool g_pistolArmSolveReady=false;
struct PistolRollHistory {
    bool valid=false;
    const uint8_t* item=nullptr;
    uint64_t serial=0;
    firstperson::ArmRollContinuity previous[2]{},current[2]{};
    float minConfidence[2]{1,1};
} g_pistolRoll;

firstperson::ArmRollContinuity PistolRollSeed(int hand,const uint8_t* item) {
    if(!g_pistolRoll.valid || g_pistolRoll.item!=item) {
        g_pistolRoll={};g_pistolRoll.valid=true;g_pistolRoll.item=item;
        g_pistolRoll.serial=VR().PoseSerial();
    } else if(g_pistolRoll.serial!=VR().PoseSerial()) {
        for(int i=0;i<2;++i) g_pistolRoll.previous[i]=g_pistolRoll.current[i];
        g_pistolRoll.serial=VR().PoseSerial();
    }
    return g_pistolRoll.previous[hand];
}
firstperson::BodyFollower g_bodyFollower;
void UpdateControllerBodyAnchor();
void ResetControllerBodyAnchor();
bool BodyControllersStationary();
bool HasControllerBodyAnchor();
bool BodyControllersPermitTravel();
void BodyTrackingOffset(float& right,float& forward,bool physical=false);
void BodyRenderTrackingOffset(float& right,float& forward);
firstperson::BodySizeCalibration g_bodySize;
firstperson::AutoBodyCalibration g_autoBodyCalibration;
firstperson::TorsoPoseFilter g_torsoPose;
firstperson::GroundTorso g_groundTorso;
firstperson::TorsoClearance g_torsoClearance;
firstperson::TorsoSurface g_torsoSurface;
firstperson::GroundGaitReference g_groundGait;
int g_groundGaitObject=-1;
bool g_bodyLanding=false;
firstperson::BodyVisibilityRecovery g_bodyVisibility;
firstperson::JumpLanding g_jumpLanding;
firstperson::LateJump g_lateJump;
firstperson::LandingDip g_landingDip;
firstperson::GroundGaitReference g_jumpBodyReference;
firstperson::JumpBodyBlend g_jumpBodyBlend;
int g_jumpBodyObject=-1;
bool g_bodyWristSeamScope=false;
uint32_t g_bodyWristSeamMask=0;
firstperson::PistolAnimationBlend g_pistolAnimation;
int g_sidearmAnimationWeapon=0;


int g_bodySizeObject=-1;
// The last completed fit, kept across body resets (level load, first person
// going live) so Lara is not drawn at native size until the new fit lands.
firstperson::BodySizeCalibration g_bodySizePrevious;
int g_bodySizePreviousObject=-1;
bool g_bodySizeProvisional=false;
firstperson::RoomscaleFollower g_roomscaleFollower;
firstperson::HeightCrouch g_heightCrouch;
LARGE_INTEGER g_roomscaleFollowTime{};
bool g_physicalCrouchCamera=false;

firstperson::BodyFollowSettings BodyFollowSettings() {
    firstperson::BodyFollowSettings s;
    s.yawSlack=Cfg().firstPersonBodyYawSlackDegrees*.01745329252f;
    s.leanRadius=Cfg().firstPersonBodyLeanRadiusMetres;s.leanRelease=s.leanRadius*.6f;
    s.followSpeed=Cfg().firstPersonBodyFollowSpeedMetres;return s;
}
// Lara's size and eye reserve are measured from the standing eye height, so
// they need the same level gaze as the height itself: looking down lowers the
// eyes along the neck arc and would fit a taller Lara with the camera at her
// chest.
bool LevelGazeNow() {
    vr::HmdMatrix34_t head{};
    return VR().HeadPose(head) && std::fabs(head.m[1][2])<firstperson::kLevelGaze;
}

void ResetBodyFollower(bool preserveFit=false) {
    ResetControllerBodyAnchor();
    for(auto& reach:g_connectedWeaponReach) reach={};
    if(!preserveFit) g_torsoSurface.Reset();
    g_torsoClearance.Reset();
    if(!preserveFit) g_groundTorso.Reset();
    for(auto& arm:g_jumpArms) arm.Reset();
    for(auto& arm:g_traversalArms) arm.Reset();
    g_mountCamera.Reset();g_gripEye.Reset();
    g_pistolRoll={};
    g_pistolArmPose.valid=false;
    g_bodyFollower.Reset();g_roomscaleFollower={};g_roomscaleFollowTime={};
    if(!preserveFit) {
        if(g_bodySize.valid && !g_bodySizeProvisional) { g_bodySizePrevious=g_bodySize;g_bodySizePreviousObject=g_bodySizeObject; }
        g_bodySize.Reset();g_bodySizeObject=-1;g_bodySizeProvisional=false;
    }
    g_torsoPose.Reset();
    g_groundGait.Reset();g_groundGaitObject=-1;
    g_bodyLanding=false;g_bodyVisibility={};
    g_jumpBodyBlend.Reset();g_lateJump.Reset();g_jumpLanding.Reset();g_landingDip.Reset();g_jumpBodyReference.Reset();g_jumpBodyObject=-1;
    g_bodyWristSeamMask=0;
    g_pistolAnimation.Reset();
    g_heightCrouch={};g_physicalCrouchCamera=false;
}


int BoundGame() { return g_boundDll ? g_boundDll->module[4]-L'0' : 0; }
int CurrentMotionWeapon() { return g_boundDll && g_boundBase ? *reinterpret_cast<int16_t*>(g_boundBase+g_boundDll->lara+4) : 0; }
motiongun::HolsterInput g_holsters;
bool PhysicalHolsterOwnsWeapon() { return g_holsters.active && CurrentMotionWeapon()==g_holsters.weapon; }
bool SidearmWeapon() { const int weapon=CurrentMotionWeapon();return weapon>=1 && weapon<=3; }
bool SidearmAnimationActive() {
    if(!g_boundDll || !g_boundBase || !SidearmWeapon() || PhysicalHolsterOwnsWeapon()) return false;
    const int status=*reinterpret_cast<const int16_t*>(g_boundBase+g_boundDll->lara+2);
    return status==2 || status==3;
}

void ResetPhysicalHolsters();


double TurnTime() {
    LARGE_INTEGER now{}, freq{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return freq.QuadPart ? double(now.QuadPart) / double(freq.QuadPart) : 0;
}

float Elapsed(LARGE_INTEGER& last) {
    LARGE_INTEGER now{}, freq{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const float seconds = last.QuadPart && freq.QuadPart
        ? static_cast<float>(double(now.QuadPart - last.QuadPart) / freq.QuadPart) : 0;
    last = now;
    return std::clamp(seconds, 0.0f, 0.05f); // never catch up a pause with a turn
}

// Native SwitchCollision/MoveLaraPosition owns facing and position here,
// even while the current animation still says walk/run/stop.
bool InteractionAligning() {
    return g_boundDll && g_boundBase &&
        (*reinterpret_cast<const uint16_t*>(g_boundBase+g_boundDll->lara+60)&0x2000u)!=0;
}

bool CanWalk(const uint8_t* item) {
    if (!item || InteractionAligning() || *reinterpret_cast<const int16_t*>(item + off::item_hit_points) <= 0 ||
        LaraWaterStatus() != 0)
        return false;
    // Ground locomotion only. Do not turn Lara away from a ladder, lever,
    // pickup, airborne state or scripted animation that owns her orientation.
    // These are the shared classic Lara states: walk, run, stop, fast-back,
    // turn right/left, back, fast-turn and step right/left.
    return locomotion::IsGroundLocomotionState(
        *reinterpret_cast<const int16_t*>(item + off::item_anim_state),BoundGame());
}

// Wading in ordinary shallow water (water_status 4; quicksand uses the native
// camera instead). Only head-relative steering and stick turning apply here:
// native wade speed and collision stay in charge, and ground-only features
// (roomscale drag, jump preparation, root stabilisation) keep using CanWalk.
bool CanWade(const uint8_t* item) {
    if (!item || InteractionAligning() || LaraWaterStatus() != 4 ||
        *reinterpret_cast<const int16_t*>(item + off::item_hit_points) <= 0 ||
        (*reinterpret_cast<const uint16_t*>(item + off::item_flags) & 8u)) return false;
    const int state = *reinterpret_cast<const int16_t*>(item + off::item_anim_state);
    return state == 65 || locomotion::IsGroundLocomotionState(state, BoundGame());
}

bool GroundBodyAvailable(const uint8_t* item) {
    // Only TR2/3 initialize and use skidoo as a vehicle item / -1 sentinel.
    // TR1 leaves this shared struct slot zero. Treating it as a vehicle there
    // disables instant takeoff, upright preparation and soft-landing recovery.
    return item && g_boundDll && g_boundBase && !InteractionAligning() && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0 &&
        (BoundGame()==1 || *reinterpret_cast<const int16_t*>(g_boundBase+g_boundDll->lara+40)<0) &&
        !(BoundGame()==3 && (*reinterpret_cast<const uint16_t*>(g_boundBase+g_boundDll->lara+60)&4u));
}
bool StandingJumpPreparation(const uint8_t* item) {
    if(!g_active || !Cfg().firstPersonMovementStabilization || !g_groundEye.valid ||
       !GroundBodyAvailable(item) || (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)) return false;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const int clip=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
    // The short takeoff clips already report jump states while Lara is still
    // grounded. Keep their crouch out of the view/body too when clearance or
    // input ownership requires native takeoff timing.
    return state==15 || (state==3 && (clip==16 || clip==18 || clip==76)) ||
        (state==25 && clip==74) || (state==26 && clip==80) ||
        (state==27 && clip==78) || (state==28 && clip==91);
}
bool CanFitStandingBody(const uint8_t* item) {
    return CanWalk(item) || StandingJumpPreparation(item) || (item && !InteractionAligning() && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0 && g_groundEye.valid &&
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state)==12);
}

// A jump uses native limb animation, but its rendered footprint must keep the
// same remaining physical displacement that standing full-body IK follows.
// This permits horizontal render placement only, not grounded IK or dragging
// Lara's airborne collision root toward the headset.
bool CanFitAirborneBody(const uint8_t* item) {
    if(!g_active || !g_haveHeading || !Cfg().firstPersonMovementStabilization ||
       !Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation || !VR().poseValid() ||
       !g_groundEye.valid || !GroundBodyAvailable(item)) return false;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    // Keep the fitted mesh until native collision replaces the jump clip,
    // including the frame where landing/contact has already cleared gravity.
    if(state==3 || state==9 || state==28) return true;
    return (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u) &&
        locomotion::IsJumpOrFallState(state);
}

bool IsLadder(const uint8_t* item) {
    return item && g_boundDll && locomotion::IsLadderState(g_boundDll->module[4]-L'0',
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state));
}

// With a weapon in hand every landing is canned: native body, camera and arms.
bool LandingWithGunsDrawn() {
    if(!g_boundDll || !g_boundBase) return false;
    const int status=*reinterpret_cast<const int16_t*>(g_boundBase+g_boundDll->lara+off::lara_gun_status);
    return status>=2 && status<=4;
}
bool OrdinaryJumpLanding(const uint8_t* item) {
    return g_active && Cfg().firstPersonMovementStabilization && g_groundEye.valid && !LandingWithGunsDrawn() &&
        g_jumpLanding.owner==item && g_jumpLanding.level==AppFlag(drva::app_off::level) &&
        g_jumpLanding.ordinary && item && CanWalk(item) && locomotion::IsLandingAnimation(
            *reinterpret_cast<const int16_t*>(item+off::item_anim_state),
            *reinterpret_cast<const int16_t*>(item+off::item_anim_number));
}
bool UseLandingCamera(const uint8_t* item) {
    return item && CanWalk(item) && !OrdinaryJumpLanding(item) && locomotion::IsLandingAnimation(
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state),
        *reinterpret_cast<const int16_t*>(item+off::item_anim_number));
}

bool NativeLandingAnimation(const uint8_t* item) {
    return g_active && g_boundDll && g_boundBase && item &&
        item==*reinterpret_cast<uint8_t**>(g_boundBase+g_boundDll->laraItem) && UseLandingCamera(item);
}

template <typename T>
T* Ptr(uint32_t rva) { return reinterpret_cast<T*>(g_boundBase + rva); }

bool CanSteerMonkeyBars(const uint8_t* item) {
    return g_boundDll && g_boundDll->module[4]==L'3' && item && !InteractionAligning() &&
        LaraWaterStatus()==0 && *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0 &&
        locomotion::IsMonkeyBarState(*reinterpret_cast<const int16_t*>(item+off::item_anim_state)) &&
        (*Ptr<uint16_t>(g_boundDll->lara+60)&0x40u)!=0;
}

bool UseGroundRollCamera(const uint8_t* item) {
    return item && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0 &&
        locomotion::IsGroundRollState(*reinterpret_cast<const int16_t*>(item+off::item_anim_state));
}

// PDB coll_info, shared by all three games. This is a private query object;
// never reuse laracoll, whose old position belongs to the animation tick.
struct RoomCollision {
    int32_t floorSamples[18];
    int32_t radius, badPos, badNeg, badCeiling;
    int32_t shift[3], old[3];
    int16_t oldState, oldAnim, oldFrame, facing, quadrant, type;
    int16_t* trigger;
    uint8_t tiltX, tiltZ, hitBaddie, hitStatic;
    uint16_t flags;
};
static_assert(sizeof(RoomCollision) == 144);
static_assert(offsetof(RoomCollision, facing) == 118);
static_assert(offsetof(RoomCollision, trigger) == 128);
static_assert(offsetof(RoomCollision, flags) == 140);
using Fn_GetCollisionInfo = void(__cdecl*)(RoomCollision*, int32_t, int32_t,
                                           int32_t, int16_t, int32_t);
using Fn_UpdateLaraRoom = void(__cdecl*)(uint8_t*, int32_t);

// Is this the ONE call that builds the scene view?
//
// phd_GenerateW2V is shared by the inventory, the pickup spin, shadows, photo
// mode and the muzzle flash, all of which must keep their own camera. The scene
// call is identified by where it returns to -- the instruction after the call
// inside S_InitialisePolyList -- which is exact and needs no assumptions about
// what the engine is doing at the time.
bool IsSceneCall(const void* ret) {
    return g_boundDll && g_boundBase &&
           reinterpret_cast<uint64_t>(ret) == g_boundBase + g_boundDll->w2vSceneReturn;
}

// TR3 ROOM_INFO.flags (+102) bit 0x80 is the swamp/quicksand room, as tested
// by native lara_as_wade. TR1/2 have no such room.
bool LaraInQuicksand(const uint8_t* item) {
    if (!item || BoundGame() != 3 || !g_boundDll->room || !g_boundDll->numberRooms) return false;
    const auto* rooms = *reinterpret_cast<uint8_t* const*>(g_boundBase + g_boundDll->room);
    const int count = *reinterpret_cast<const int16_t*>(g_boundBase + g_boundDll->numberRooms);
    const int room = *reinterpret_cast<const int16_t*>(item + off::item_room_number);
    if (!rooms || room < 0 || room >= count) return false;
    return (*reinterpret_cast<const uint16_t*>(rooms + size_t(room) * 168 + 102) & 0x80u) != 0;
}

bool Gate() {
    if (!g_boundDll || !g_boundBase)               return false;
    if (!Cfg().enabled || !g_runtimeEnabled)       return false;
    if (!VR().active() || !VR().poseValid())       return false;
    // The inventory ring and the title screen draw a scene of their own.
    if ((InInventory() && !InventorySceneDrawing()) || InTitle() || InCutscene()) return false;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    // A dying head can rotate through the floor. Let the native death camera
    // own that animation; first person resumes automatically on a live Lara.
    if (!item || !firstperson::UseHeadCamera(
            *reinterpret_cast<const int16_t*>(item+off::item_hit_points))) return false;
    // Keep native camera, complete body and input through the actual use
    // animation, even when its goal has already returned to STOP. The normal
    // camera handoff resumes FP without toggling the player's preference.
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    if (locomotion::IsSwitchAnimation(state) ||
        firstperson::QuestItemUsesThirdPerson(BoundGame(),state)) return false;
    // TR3's special switch uses the extra animation bank (state IDs 0/4),
    // rather than ordinary switch states 40/41. Keep its native camera too.
    if (g_boundDll->module[4]==L'3' && (*Ptr<uint16_t>(g_boundDll->lara+60)&4u)) return false;
    const int water = LaraWaterStatus();
    // Native camera while swimming, and in TR3 quicksand: the first-person
    // body does not fit the swamp clips. Ordinary wading stays first person.
    if (water == 1 || water == 2 || (water == 4 && LaraInQuicksand(item))) return false;

    const int32_t type = *Ptr<int32_t>(g_boundDll->camera + off::camera_type);
    if (type == kCamFixed || type >= kCamCinematic) return false;
    return true;
}

// Replace the scene camera POSITION with Lara's head. The orientation is
// deliberately left almost alone -- see below.
//
// The head position is computed from the engine's own animated skeleton rather
// than by calling GetJointAbsPosition, for two reasons. That function walks the
// matrix stack, and calling it from inside the camera hook would mean pushing
// and popping the engine's stack mid-frame for no reason. More importantly it
// answers for the CURRENT simulation tick, and the renderer draws somewhere
// between two ticks -- so a camera built from it steps at the tick rate while
// the world moves smoothly, which reads as the camera juddering against the
// world every time Lara moves.
//
// So both copies of the joint matrix are interpolated by frame_frac, exactly as
// DrawLara interpolates the body it draws. Joint matrices already carry Lara's
// body rotation but not her world position, which is added separately -- also
// interpolated, from pos_prev to pos.
int32_t Lerp(int32_t prev, int32_t cur, int32_t frac) {
    return static_cast<int32_t>(prev + (int64_t(cur) - prev) * frac / 256);
}

bool IsBlockCameraState(int state) { return state==36 || state==37 || state==38; }

// Observe the native acceptance of a particular block. Never change Lara, the
// block, input, animation cadence or collision results here.
void __cdecl Detour_BlockCollision(int16_t number,uint8_t* lara,void* collision) {
    using Fn=void (__cdecl*)(int16_t,uint8_t*,void*);
    const auto original=g_hBlockCollision.Original<Fn>();
    if (!lara || lara!=*Ptr<uint8_t*>(g_boundDll->laraItem) || number<0) {
        original(number,lara,collision); return;
    }
    const int before=*reinterpret_cast<const int16_t*>(lara+off::item_anim_state);
    const int frame=*reinterpret_cast<const int16_t*>(lara+off::item_frame_number);
    const int anim=*reinterpret_cast<const int16_t*>(lara+off::item_anim_number);
    original(number,lara,collision);
    const int after=*reinterpret_cast<const int16_t*>(lara+off::item_anim_state);
    if (!IsBlockCameraState(after) || !g_boundDll->items) return;
    const auto* items=*Ptr<uint8_t*>(g_boundDll->items);
    if (!items) return;
    const auto* block=items+size_t(number)*off::item_stride;
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(lara+off::item_pos);
    const auto& blockPos=*reinterpret_cast<const PHD_3DPOS*>(block+off::item_pos);
    const auto facing=locomotion::Rotate({0,1},locomotion::Radians(pos.y_rot));
    const locomotion::Vec delta{float(blockPos.x_pos-pos.x_pos),float(blockPos.z_pos-pos.z_pos)};
    // Ready can be restored from a save or entered in third person. Its native
    // alignment is exactly 100 units behind a 1024-wide block's near face.
    const bool alignedReady=after==38 && std::abs(blockPos.y_pos-pos.y_pos)<32 &&
        std::fabs(delta.x*facing.x+delta.z*facing.z-612)<32 &&
        std::fabs(delta.x*facing.z-delta.z*facing.x)<128;
    const bool accepted=before!=after || frame!=*reinterpret_cast<const int16_t*>(lara+off::item_frame_number) ||
        anim!=*reinterpret_cast<const int16_t*>(lara+off::item_anim_number);
    if (!accepted && !alignedReady) return;
    if (g_blockCamera.owner!=lara || g_blockCamera.items!=items || g_blockCamera.index!=number ||
        g_blockCamera.level!=AppFlag(drva::app_off::level)) g_blockCamera.Reset();
    g_blockCamera.owner=lara; g_blockCamera.items=items; g_blockCamera.index=number;
    g_blockCamera.level=AppFlag(drva::app_off::level);
    g_blockCamera.facing=facing;
}

// Movable blocks, like Lara, travel through their root joint before the item
// origin advances a tile. Interpolate the SUM in world space so that root reset
// at animation completion cannot freeze or jump the camera by 1024 units.
locomotion::Vec RenderedBlockCentre(const uint8_t* block,int frac) {
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(block+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(block+off::item_pos_prev);
    const auto* a=reinterpret_cast<const int32_t*>(block+off::item_joints_prev);
    const auto* b=reinterpret_cast<const int32_t*>(block+off::item_joints_cur);
    return {float(Lerp(prev.x_pos,pos.x_pos,frac))+Lerp(a[3],b[3],frac)/16384.f,
            float(Lerp(prev.z_pos,pos.z_pos,frac))+Lerp(a[11],b[11],frac)/16384.f};
}

bool CanModifyGroundMotion(const uint8_t* item) {
    if (!CanWalk(item)) return false;
    return locomotion::CanHardStopState(
        *reinterpret_cast<const int16_t*>(item + off::item_anim_state),
        *reinterpret_cast<const int16_t*>(item + off::item_goal_state),
        (*reinterpret_cast<const uint16_t*>(item + off::item_flags) & 0x8u) != 0,BoundGame());
}

// Lara's body collision can stop at a wall while the avatar-fit eye sits beyond
// it. Trace from her collision origin toward the rendered head in short steps,
// using the same room collision query as roomscale movement. Leave enough
// space for both eyes and the near plane at the last clear point.
void ClampHeadToCollision(const uint8_t* item, const int32_t body[3],
                          int32_t head[3], double eyeY, int capsuleHeight=762) {
    const int16_t room = *reinterpret_cast<const int16_t*>(item + off::item_room_number);
    firstperson::ClampEyeToWall(body,head,
        [&](int32_t x,int32_t z,int32_t clearX,int32_t clearZ) {
        RoomCollision coll{};
        coll.radius = firstperson::EyeWallRadius;
        // Eye clearance must not treat the empty space over a ledge as a wall.
        // Floor and ceiling obstruction are tested at the rendered eye height.
        coll.badPos = 32767;
        coll.badNeg = -32767;
        coll.badCeiling = 0;
        coll.flags = 0;
        coll.old[0] = clearX; coll.old[1] = body[1]; coll.old[2] = clearZ;
        coll.facing = locomotion::Angle(std::atan2(float(x - clearX), float(z - clearZ)));
        reinterpret_cast<Fn_GetCollisionInfo>(g_boundBase + g_boundDll->getCollisionInfo)(
            &coll, x, body[1], z, room, capsuleHeight);
        const int sampleCount = g_boundDll->module[4] == L'3' ? 6 : 4;
        return firstperson::EyeBlocked(coll.floorSamples, sampleCount, body[1], eyeY, coll.hitStatic, capsuleHeight) ||
            coll.type == 8 || coll.type == 16 || coll.type == 32 ||
            coll.shift[0] || coll.shift[2];
    });
}

bool Anchor(PHD_3DPOS& pose) {
    g_bodyWallOffset={};g_ladderTorsoOffset={};
    auto* item = *Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item) return false;

    const int joint = Cfg().firstPersonJoint;
    if (joint < 0 || joint > 31) return false;

    int32_t frac = *Ptr<int32_t>(g_boundDll->frameFrac);
    if (frac < 0)   frac = 0;
    if (frac > 256) frac = 256;

    const auto* jPrev = reinterpret_cast<const int32_t*>(
        item + off::item_joints_prev + joint * off::joint_stride);
    const auto* jCur  = reinterpret_cast<const int32_t*>(
        item + off::item_joints_cur  + joint * off::joint_stride);
    const auto& posCur  = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos);
    const auto& posPrev = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos_prev);
    const int32_t body[3] = { Lerp(posPrev.x_pos, posCur.x_pos, frac),
                              Lerp(posPrev.y_pos, posCur.y_pos, frac),
                              Lerp(posPrev.z_pos, posCur.z_pos, frac) };

    const int state = *reinterpret_cast<const int16_t*>(item + off::item_anim_state);
    const int anchorZ = locomotion::FirstPersonAnchorZ(
        state, Cfg().firstPersonAnchorZ, Cfg().firstPersonInteractionAnchorZ,BoundGame());

    // A point inside the skull rather than the neck pivot the joint sits on.
    // The avatar-fit forward offset is retracted while Lara is constrained
    // against a ledge wall or movable block; those interactions own her body
    // position, so the viewpoint must stay on her side of the contact plane.
    const int32_t local[3] = { Cfg().firstPersonAnchorX,
                               Cfg().firstPersonAnchorY,
                               anchorZ };

    int32_t head[3];
    for (int row = 0; row < 3; ++row) {
        int64_t v = Lerp(jPrev[row * 4 + 3], jCur[row * 4 + 3], frac);
        for (int col = 0; col < 3; ++col)
            v += int64_t(Lerp(jPrev[row * 4 + col], jCur[row * 4 + col], frac)) * local[col];
        head[row] = body[row] + static_cast<int32_t>(v >> kFixedShift);
    }

    // Sanity, because a bad joint index or a half-built skeleton would put the
    // camera somewhere absurd and the player inside the world. Lara's own
    // origin is about a metre from her head in any pose, so anything further
    // than four sectors away is not her head: report failure and let the frame
    // render from the game camera instead.
    const int64_t dx = int64_t(head[0]) - body[0];
    const int64_t dy = int64_t(head[1]) - body[1];
    const int64_t dz = int64_t(head[2]) - body[2];
    if (dx * dx + dy * dy + dz * dz > int64_t(4096) * 4096) {
        if (!g_loggedLost) {
            g_loggedLost = true;
            LogF("firstperson: joint %d resolved to (%d,%d,%d), which is %d,%d,%d "
                 "from Lara at (%d,%d,%d) -- not anchoring. Wrong joint index?",
                 joint, head[0], head[1], head[2],
                 int(dx), int(dy), int(dz), body[0], body[1], body[2]);
        }
        return false;
    }

    if(Cfg().firstPersonMovementStabilization && joint==14 && UseLandingCamera(item)) {
        // Impact pitch must not turn forward eye clearance into a downward
        // camera offset. Retain the animated head dip and live HMD tracking.
        const int32_t neckY=body[1]+(Lerp(jPrev[7],jCur[7],frac)>>kFixedShift);
        head[1]=std::min(head[1],neckY+std::min(0,Cfg().firstPersonAnchorY));
        if(Cfg().firstPersonFullBodyIK) {
            const auto jointY=[&](int index) {
                const auto* prev=reinterpret_cast<const int32_t*>(item+off::item_joints_prev+index*off::joint_stride);
                const auto* cur=reinterpret_cast<const int32_t*>(item+off::item_joints_cur+index*off::joint_stride);
                return body[1]+(Lerp(prev[7],cur[7],frac)>>kFixedShift);
            };
            const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
            const float size=Cfg().firstPersonBodyScale>0 ? Cfg().firstPersonBodyScale :
                g_bodySize.valid && g_bodySizeObject==object && std::fabs(g_bodySize.units-LiveWorldUnitsPerMetre())<.01f ? g_bodySize.factor : 1.f;
            const float footY=float(std::max(jointY(3),jointY(6)));
            const float eyeReserve=Cfg().firstPersonBodyScale==0 && g_bodySize.valid && g_bodySizeObject==object &&
                std::fabs(g_bodySize.units-LiveWorldUnitsPerMetre())<.01f ? g_bodySize.eyeGap : 0.f;
            float supportedEye=footY+(float(head[1])-footY)*size-eyeReserve;
            const auto* obj=object>=0 ? Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride : nullptr;
            if(g_torsoSurface.valid && g_torsoSurface.owner==obj) {
                const auto* prev=reinterpret_cast<const int32_t*>(item+off::item_joints_prev+7*off::joint_stride);
                const auto* cur=reinterpret_cast<const int32_t*>(item+off::item_joints_cur+7*off::joint_stride);
                float top=INFINITY;
                for(int corner=0;corner<8;++corner) {
                    const auto local=g_torsoSurface.Corner(corner);
                    const double y=double(Lerp(prev[7],cur[7],frac))+
                        double(Lerp(prev[4],cur[4],frac))*local.x+
                        double(Lerp(prev[5],cur[5],frac))*local.y+
                        double(Lerp(prev[6],cur[6],frac))*local.z;
                    top=std::min(top,body[1]+float(y/16384.0));
                }
                supportedEye=std::min(supportedEye,footY+(top-footY)*size-.25f*LiveWorldUnitsPerMetre());
            }
            const float trackedY=Cfg().positionalTracking && Cfg().firstPersonHeadTranslation ?
                VR().FirstPersonVerticalOffset()*LiveWorldUnitsPerMetre() : 0;
            // Share the final rendered eye with the floor-supported landing
            // pose, instead of adding physical lowering below its head.
            head[1]=std::min(head[1],int32_t(std::lround(supportedEye-trackedY)));
        }
    }
    if (IsLadder(item)) {
        int32_t neck[3]{};
        for (int row=0;row<3;++row) {
            const int64_t v=int64_t(Lerp(jPrev[row*4+3],jCur[row*4+3],frac)) +
                int64_t(Lerp(jPrev[row*4+1],jCur[row*4+1],frac))*Cfg().firstPersonAnchorY;
            neck[row]=body[row]+static_cast<int32_t>(v>>kFixedShift);
        }
        const float yaw=locomotion::Radians(posPrev.y_rot)+locomotion::Wrap(
            locomotion::Radians(posCur.y_rot)-locomotion::Radians(posPrev.y_rot))*(frac/256.f);
        const auto safe=locomotion::Rotate({float(Cfg().firstPersonAnchorX),80.f},yaw);
        g_ladderTorsoOffset={head[0]-neck[0]-safe.x,head[2]-neck[2]-safe.z};
    }

    pose.x_pos = head[0];
    pose.y_pos = head[1];
    pose.z_pos = head[2];

    // The scene hook supplies the stable tracking-to-world yaw below. The
    // headset supplies pitch/roll exactly once through the stereo layer.
    pose.x_rot = 0;
    pose.z_rot = 0;

    if (!g_loggedFirst) {
        g_loggedFirst = true;
        LogF("firstperson: anchored to joint %d at (%d,%d,%d) -- Lara at (%d,%d,%d), "
             "frac %d/256, yaw %d from %s (room %d)",
             joint, head[0], head[1], head[2], body[0], body[1], body[2], frac,
             pose.y_rot, Cfg().firstPersonYawFromLara ? "Lara's body" : "the game camera",
             *reinterpret_cast<const int16_t*>(item + off::item_room_number));
    }
    return true;
}

// Hide the head by clearing its mesh_bits bit, which is how the ENGINE hides a
// body part rather than anything invented here.
//
// The classic renderer's own draw loop in DrawLara tests `mesh_bits & bit` per
// mesh and simply skips the head. The HD renderer reaches the same result one
// step further in: DrawCreatureHD zeroes the joint matrix of every mesh whose
// bit is clear, collapsing its triangles to a point -- but only when its second
// argument is non-zero, and DrawLaraHD passes zero for the body. So the detour
// below passes one instead, and the same cleared bit then hides the head in
// both renderers.
//
// Visibility overrides compose: first person clears only the head bit, while a
// roll clears the full mask. The original mask is restored when both overrides
// end so switching views during a roll cannot leave Lara partly hidden.
uint32_t VisibleMeshBits(uint32_t base, bool head, bool roll,
                         bool crouch, bool ledge, bool hideArms=false) {
    if (roll || crouch) return 0;
    if (ledge) return base & kArmMeshBits;
    return base & ~(head ? kHeadMeshBit : 0u) & ~(hideArms ? kArmMeshBits : 0u);
}

bool MotionReady();
bool UnarmedIKReady();
bool FlareIKReady();

void SetMeshVisibility(bool hideHead, bool hideRoll,
                       bool hideCrouch = false, bool ledgeArms = false, bool hideArms = false) {
    // Tracked hands keep their arms, but must not reveal the hanging torso.
    if (MotionReady() || UnarmedIKReady()) hideCrouch=hideArms=false;
    if (!g_boundDll || !g_boundBase) return;
    auto* item = *Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item) {
        g_meshOverride = false;
        g_meshItem = nullptr;
        g_headHidden = g_rollHidden = g_crouchHidden = g_ledgeArmsOnly = g_unarmedArmsHidden = false;
        return;
    }
    if (g_meshOverride && item != g_meshItem) {
        // The old item belongs to a level that was unloaded; never dereference
        // it. Capture the new Lara independently if an override is still active.
        g_meshOverride = false;
        g_meshItem = nullptr;
    }

    auto& bits = *reinterpret_cast<uint32_t*>(item + off::item_mesh_bits);
    if (!hideHead && !hideRoll && !hideCrouch && !ledgeArms && !hideArms) {
        if (g_meshOverride && item == g_meshItem) bits = g_meshBaseBits;
        g_meshOverride = false;
        g_meshItem = nullptr;
        g_headHidden = g_rollHidden = g_crouchHidden = g_ledgeArmsOnly = g_unarmedArmsHidden = false;
        return;
    }
    if (!g_meshOverride) {
        g_meshOverride = true;
        g_meshItem = item;
        g_meshBaseBits = bits;
    } else if (!g_rollHidden && !g_crouchHidden && !g_ledgeArmsOnly) {
        // The game can change Lara's mesh mask when weapons are drawn or
        // holstered. Preserve those native changes instead of replaying the
        // mask captured when first person was first entered. During a roll our
        // zero mask owns every bit, so keep the last pre-roll snapshot.
        const uint32_t expected = VisibleMeshBits(g_meshBaseBits, g_headHidden,
            g_rollHidden, g_crouchHidden, g_ledgeArmsOnly, g_unarmedArmsHidden);
        if (bits != expected) {
            const uint32_t owned=kHeadMeshBit | (g_unarmedArmsHidden ? kArmMeshBits : 0u);
            g_meshBaseBits = (bits & ~owned) | (g_meshBaseBits & owned);
        }
    }
    g_headHidden = hideHead;
    g_rollHidden = hideRoll;
    g_crouchHidden = hideCrouch;
    g_ledgeArmsOnly = ledgeArms;
    g_unarmedArmsHidden = hideArms;
    bits = VisibleMeshBits(g_meshBaseBits, hideHead, hideRoll,
                           hideCrouch, ledgeArms, hideArms);

}

bool IsRollState(const uint8_t* item) {
    if (!item) return false;
    // Shared classic Lara state IDs: roll end, standing-roll start, underwater
    // roll and airborne roll. The first two cover the ordinary B-button roll.
    switch (*reinterpret_cast<const int16_t*>(item + off::item_anim_state)) {
    case 23: case 45: case 66: case 68: case 72: return true;
    case 74: return BoundGame()==3; // Native dashdive (running somersault).
    default: return false;
    }
}

bool IsCrouchState(const uint8_t* item) {
    if (!item || !g_boundDll || g_boundDll->module[4] != L'3') return false;
    // TR3's lara_control_routines table: duck, crawl and their turn states.
    switch (*reinterpret_cast<const int16_t*>(item + off::item_anim_state)) {
    case 71: case 80: case 81: case 84: case 85: case 86:
    case 89: case 90: return true;
    default: return false;
    }
}

bool PhysicalPostureEligible(const uint8_t* item);
bool HidePhysicalCrouchBody(const uint8_t* item) {
    return (BoundGame()==1 || BoundGame()==2) && g_heightCrouch.active &&
        PhysicalPostureEligible(item) && GroundBodyAvailable(item) &&
        !(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u);
}
bool IsHandsOnlyBodyState(const uint8_t* item) {
    return item && (IsCrouchState(item) || HidePhysicalCrouchBody(item) || firstperson::HideDirectionalJumpBody(
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state)));
}
uint32_t FirstPersonBodyMask(const uint8_t* item) {
    if(!g_active || !g_boundDll || !g_boundBase || !item || item!=*Ptr<uint8_t*>(g_boundDll->laraItem)) {
        g_bodyVisibility={};return UINT32_MAX;
    }
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const auto mask=g_bodyVisibility.Update(item,AppFlag(drva::app_off::level),TurnTime(),
        locomotion::IsLedgeArmsOnlyState(state,BoundGame()),UseLandingCamera(item),
        g_mountBodyTransition.active || g_torsoPose.recovering || g_mountCamera.active ||
        g_traversalArms[0].current.releasing || g_traversalArms[1].current.releasing,
        CanFitAirborneBody(item) && (state==3 || state==9 || state==15 || state==28));
    return IsHandsOnlyBodyState(item) || firstperson::TraversalTransitionHandsOnly(state,BoundGame(),mask)
        ? firstperson::HandMeshBits : mask;
}

// TR3's native crawl capsule and state table; these IDs are not crouching in TR1/2.
bool CanUseCrouchCamera(const uint8_t* item) {
    return IsCrouchState(item) && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0 &&
        !(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) &&
        !InteractionAligning() && *Ptr<int16_t>(g_boundDll->lara+40)<0; // skidoo
}

bool CanSteerCrouch(const uint8_t* item) {
    if (!CanUseCrouchCamera(item)) return false;
    const auto posture=[](int state) {
        switch(state) {
        case 2: case 71: case 80: case 81: case 84: case 85: case 86:
        case 89: case 90: return true;
        default: return false;
        }
    };
    // Ordinary queued crouch/crawl postures still belong to player locomotion.
    // Preserve the queue and native ceiling checks; interactions/hangs/rolls
    // retain their authored control. These state IDs are TR3-only above.
    const int required=*reinterpret_cast<const int16_t*>(item+off::item_required_state);
    return (!required || posture(required)) &&
        posture(*reinterpret_cast<const int16_t*>(item+off::item_goal_state));
}

void ApplyCrouchTravelHeading(uint8_t* item) {
    if (!g_crouchDrive || item!=g_headingItem || !CanSteerCrouch(item)) return;
    const bool backward=g_crouchBack;
    // Backward clips have negative velocity and collision samples behind Lara.
    const int16_t facing=locomotion::Angle(g_crouchTravelYaw+(backward ? locomotion::Pi : 0));
    reinterpret_cast<PHD_3DPOS*>(item+off::item_pos)->y_rot=facing;
    *Ptr<int16_t>(g_boundDll->lara+254)=facing;
    *Ptr<int16_t>(g_boundDll->lara+252)=0;
}

bool HeadAimFor(uint8_t* item) {
    // Canned landings keep the native arm animation, not the head direction.
    return item && Cfg().firstPersonHeadAim && g_active && g_haveHeading &&
           Gate() && item == g_headingItem && !NativeLandingAnimation(item) &&
           item == *Ptr<uint8_t*>(g_boundDll->laraItem);
}

void WriteHeadAim(uint8_t* item) {
    uint8_t* lara = Ptr<uint8_t>(g_boundDll->lara);
    const auto& pos = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos);
    const int16_t yaw = locomotion::Angle(
        g_heading.World(VR().HeadYawRadians()) - locomotion::Radians(pos.y_rot));
    const int16_t pitch = locomotion::Angle(VR().HeadPitchRadians());
    for (const uint32_t offset : { off::lara_left_arm, off::lara_right_arm }) {
        uint8_t* a = lara + offset;
        *reinterpret_cast<int16_t*>(a + off::arm_lock) = 1;
        *reinterpret_cast<int16_t*>(a + off::arm_y_rot) = yaw;
        *reinterpret_cast<int16_t*>(a + off::arm_x_rot) = pitch;
        *reinterpret_cast<int16_t*>(a + off::arm_z_rot) = 0;
    }
}

void __cdecl Detour_CalculateLaraMatrices(uint8_t* item) {
    if (g_boundDll && g_boundBase && HeadAimFor(item) &&
        *Ptr<int16_t>(g_boundDll->lara + off::lara_gun_status) == 4 &&
        !*Ptr<uint8_t*>(g_boundDll->lara + off::lara_target)) {
        // This pose is visual only. Native target tracking reads arm.lock, and
        // forcing that lock in the weapon simulation changes auto-targeting.
        // Restore native arm state before the next weapon simulation tick.
        uint8_t* lara = Ptr<uint8_t>(g_boundDll->lara);
        uint64_t left, right;
        std::memcpy(&left, lara + off::lara_left_arm + off::arm_lock, sizeof(left));
        std::memcpy(&right, lara + off::lara_right_arm + off::arm_lock, sizeof(right));
        WriteHeadAim(item);
        g_hCalculateLaraMatrices.Original<Fn_CalculateLaraMatrices>()(item);
        std::memcpy(lara + off::lara_left_arm + off::arm_lock, &left, sizeof(left));
        std::memcpy(lara + off::lara_right_arm + off::arm_lock, &right, sizeof(right));
        if (!g_loggedVisibleGunAim) {
            g_loggedVisibleGunAim = true;
            Log("firstperson: no-target gun pose follows HMD; native auto-aim preserved");
        }
        return;
    }
    g_hCalculateLaraMatrices.Original<Fn_CalculateLaraMatrices>()(item);
}

// This frame's native Action icons, before any HUD-only repositioning.
struct NativeIcons { actionicon::Point points[20]{};int count=0,level=-1;uint64_t time=0; } g_nativeIcons;

void __cdecl Detour_DrawActionIndicators() {
    const auto original = g_hDrawActionIndicators.Original<Fn_DrawActionIndicators>();
    g_nativeIcons.count=0;
    if (!g_active || !g_boundDll || !g_boundBase || !VR().poseValid()) {
        original();
        return;
    }
    const auto& d = *g_boundDll;
    const int count = *Ptr<int32_t>(d.nActionIndicator);
    if (count <= 0 || count > 20) { original(); return; }
    auto* points = Ptr<actionicon::Point>(d.actionIndicator);
    actionicon::Point saved[20];
    std::memcpy(saved, points, count * sizeof(saved[0]));
    std::memcpy(g_nativeIcons.points,points,count*sizeof(saved[0]));
    g_nativeIcons.count=count;g_nativeIcons.level=AppFlag(drva::app_off::level);g_nativeIcons.time=GetTickCount64();
    const float nearZ = float(*Ptr<int32_t>(d.phdZNear)) / 16384.0f;
    const float farZ = float(*Ptr<int32_t>(d.phdZFar)) / 16384.0f;
    bool changed = false;
    for (int i = 0; i < count; ++i)
        changed = actionicon::Place(points[i], Ptr<int32_t>(d.w2vMatrix),
            float(*Ptr<int32_t>(d.phdPersp)),
            float(*Ptr<int32_t>(d.phdCenterX)),
            float(*Ptr<int32_t>(d.phdCenterY)), nearZ, farZ) || changed;
    original();
    std::memcpy(points, saved, count * sizeof(saved[0]));
    if (changed && !g_loggedActionIcon) {
        g_loggedActionIcon = true;
        Log("firstperson: nearby native Action icon kept visible on HUD");
    }
}

// Is this draw about to use one of the head geometries?
//
// mesh_bits hides meshes of Lara's BODY, and her face, sunglasses and cutscene
// head are not part of it -- each is a separate GEOM_INFO that DrawLaraHD copies
// into objects[Lara].geom just before calling DrawCreatureHD. Comparing the mesh
// pointer identifies them without depending on the order of the calls or on
// which of them the outfit happens to make.
bool DrawingHeadGeometry(const uint8_t* item) {
    const int16_t obj = *reinterpret_cast<const int16_t*>(item + off::item_object_number);
    if (obj < 0) return false;

    const uint8_t* entry = Ptr<uint8_t>(g_boundDll->objects)
                         + static_cast<uint32_t>(obj) * off::object_stride;
    const void* mesh = *reinterpret_cast<void* const*>(entry + off::object_geom + off::geom_mesh);
    if (!mesh) return false;

    auto matches = [mesh](uint32_t rva, int count) {
        if (!rva) return false;
        const uint8_t* g = Ptr<uint8_t>(rva);
        for (int i = 0; i < count; ++i)
            if (mesh == *reinterpret_cast<void* const*>(g + i * off::geom_stride + off::geom_mesh))
                return true;
        return false;
    };
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    if (UseLandingCamera(item) || locomotion::IsJumpOrFallState(state)) {
        const auto* geom=entry+off::object_geom;
        const int count=*reinterpret_cast<const int32_t*>(geom+28);
        const auto* mapping=*reinterpret_cast<const int32_t* const*>(geom+48);
        if (count>0 && count<=32 && mapping) {
            bool onlyHead=true;
            for (int i=0;i<count;++i) onlyHead=onlyHead && mapping[i]==14;
            if (onlyHead) return true;
        }
    }
    return matches(g_boundDll->gLaraHead, kLaraHeadGeoms)
        || matches(g_boundDll->gActorHead, kActorHeadGeoms);
}

bool UnarmedIKReady();
bool FlareIKReady();
// The light projection is built before S_InitialisePolyList replaces the scene
// camera. Preserve its native matrix, then rebase only the receiver's origin.
bool g_shadowDepthScope=false, g_shadowReceiverPatched=false, g_loggedShadowReceiver=false;
mat4* g_shadowReceiver=nullptr;
mat4 g_nativeShadowReceiver{}, g_patchedShadowReceiver{};

void RestoreShadowReceiver() {
    if (g_shadowReceiver && g_shadowReceiverPatched &&
        !std::memcmp(g_shadowReceiver,&g_patchedShadowReceiver,sizeof(mat4))) {
        *g_shadowReceiver=g_nativeShadowReceiver;
        VidState().consts|=kShadow;
    }
    g_shadowReceiverPatched=false;
}

void __cdecl Detour_DrawToShadow(int32_t room) {
    RestoreShadowReceiver();g_shadowReceiver=nullptr;
    const bool previous=g_shadowDepthScope;g_shadowDepthScope=true;
    g_hDrawToShadow.Original<void (__cdecl*)(int32_t)>()(room);
    g_shadowDepthScope=previous;
    if (!previous && (AppFlag(drva::app_off::cfg_flags)&1) && VidState().shadow) {
        g_shadowReceiver=VidState().shadow;
        g_nativeShadowReceiver=*g_shadowReceiver;
    }
}

void RebaseShadowReceiver(const PHD_3DPOS& native,const PHD_3DPOS& scene) {
    RestoreShadowReceiver();
    if (!g_shadowReceiver || VidState().shadow!=g_shadowReceiver ||
        !g_active || !g_scenePoseValid || !(AppFlag(drva::app_off::cfg_flags)&1)) return;
    const double delta[3]={double(scene.x_pos)-native.x_pos,
                           double(scene.y_pos)-native.y_pos,
                           double(scene.z_pos)-native.z_pos};
    g_patchedShadowReceiver=g_nativeShadowReceiver;
    // Column-major M * translate(C_firstPerson - C_native): for a world point
    // P, M_new*(P-C_firstPerson) == M_native*(P-C_native). No HMD rotation,
    // light-camera change, caster movement or per-eye offset belongs here.
    for (int row=0;row<4;++row) {
        double t=g_nativeShadowReceiver.m[12+row];
        for (int axis=0;axis<3;++axis) t+=g_nativeShadowReceiver.m[axis*4+row]*delta[axis];
        g_patchedShadowReceiver.m[12+row]=float(t);
    }
    *g_shadowReceiver=g_patchedShadowReceiver;g_shadowReceiverPatched=true;
    VidState().consts|=kShadow;
    if (!g_loggedShadowReceiver) {
        LogF("firstperson shadow: receiver origin native=(%d,%d,%d) FP=(%d,%d,%d); light camera isolated",
             native.x_pos,native.y_pos,native.z_pos,scene.x_pos,scene.y_pos,scene.z_pos);
        g_loggedShadowReceiver=true;
    }
}


bool DrawingNativeShadow() {
    return g_boundDll && g_boundBase && g_boundDll->renderPass &&
        *Ptr<int32_t>(g_boundDll->renderPass)==4;
}
// Native running selects a closed-fist mesh. Replace the entire descriptor
// for this eye-view draw only; rest and run may share the same mesh pointer.
class UnarmedRestHandScope {
    uint8_t* geometry=nullptr;
    uint8_t saved[off::geom_stride]{};
public:
    UnarmedRestHandScope(uint8_t* item,int32_t useMeshBits) {
        if (!useMeshBits || !UnarmedIKReady() || !g_boundDll->laraHands ||
            item!=*Ptr<uint8_t*>(g_boundDll->laraItem)) return;
        const auto bits=*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits);
        if (!bits || (bits&~0x3600u)) return;
        const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
        if (object<0) return;
        auto* current=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride+off::object_geom;
        const auto* hands=Ptr<uint8_t>(g_boundDll->laraHands);
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        for (int restIndex:{1,6}) for(int variant:{1,3}) { // Bare/gloved run and open hands.
            if(variant==3 && state!=28 && *Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status)!=2 &&
               *Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status)!=3) continue;
            const auto* rest=hands+restIndex*off::geom_stride;
            const auto* run=rest+variant*off::geom_stride;
            if (std::memcmp(current,run,sizeof(saved)) ||
                !*reinterpret_cast<const void* const*>(rest+off::geom_mesh)) continue;
            geometry=current;
            std::memcpy(saved,current,sizeof(saved));
            std::memcpy(current,rest,sizeof(saved));
            return;
        }
    }
    ~UnarmedRestHandScope() { if (geometry) std::memcpy(geometry,saved,sizeof(saved)); }
    UnarmedRestHandScope(const UnarmedRestHandScope&)=delete;
    UnarmedRestHandScope& operator=(const UnarmedRestHandScope&)=delete;
};

// Floating empty hands need the same rigid skin and wrist cap as weapon hands.
// Keep this separate from weapon eligibility so rendering cannot enable firing.
bool g_unarmedHandScope=false;
// Pose the complete skeleton, then expose only its solved wrist to the existing
// rigid-hand shader/cap renderer. Native climbing grips and controller handoffs
// keep their existing targets; this scope changes visibility only.
int g_transitionHand=-1;

// Lara's own HD body draw (not other creatures) carries the wet sheen.
const uint8_t* g_wetSkinItem=nullptr;
bool g_drawingLaraHair=false;
struct WetSkinScope {
    const uint8_t* saved;
    explicit WetSkinScope(const void* item):saved(g_wetSkinItem) {
        g_wetSkinItem=item && g_boundDll && g_boundBase && item==*Ptr<uint8_t*>(g_boundDll->laraItem) ?
            static_cast<const uint8_t*>(item) : nullptr;
    }
    ~WetSkinScope() { g_wetSkinItem=saved; }
};

// Parallax on scenery objects only: anything that cannot be targeted (doors,
// blocks, crates, statues -- the engine marks them with DONT_TARGET hit
// points), never Lara or a creature, alive or dead.
struct ParallaxItemScope {
    int previous;
    explicit ParallaxItemScope(const void* item) {
        const auto* it=static_cast<const uint8_t*>(item);
        const bool lara=it && g_boundDll && g_boundBase && it==*Ptr<uint8_t*>(g_boundDll->laraItem);
        const int hp=it ? *reinterpret_cast<const int16_t*>(it+off::item_hit_points) : 0;
        const int object=it ? *reinterpret_cast<const int16_t*>(it+off::item_object_number) : -1;
        previous=ParallaxBeginItemDraw(it && !lara && hp==-16384,object,hp);
    }
    ~ParallaxItemScope() { ParallaxEndItemDraw(previous); }
};

// Ring items: the paper ones (the passport, open or closed, and the photo of
// Lara's home) draw without parallax; printed pages look wrong with depth.
void __cdecl Detour_DrawInventoryItemHD(void* inv, int32_t arg) {
    const int object=inv ? *reinterpret_cast<const int16_t*>(static_cast<const uint8_t*>(inv)+8) : -1;
    const wchar_t game=g_boundDll ? g_boundDll->module[4] : L'0';
    const bool paper=
        game==L'1' ? object==71 || object==73 || object==81 :   // PASSPORT_OPTION, PHOTO_OPTION, PASSPORT_CLOSED
        game==L'2' ? object==120 || object==122 || object==133 :
        game==L'3' ? object==145 || object==147 || object==158 : false;
    if (!paper) { g_hDrawInventoryItemHD.Original<Fn_DrawInventoryItemHD>()(inv,arg); return; }
    const int previous=ParallaxBeginItemDraw(false,object,0);
    g_hDrawInventoryItemHD.Original<Fn_DrawInventoryItemHD>()(inv,arg);
    ParallaxEndItemDraw(previous);
}

void __cdecl Detour_DrawCreatureHD(void* item, int32_t useMeshBits) {
    const WetSkinScope wetSkin(item);
    const ParallaxItemScope parallaxItem(item);
    if (DrawingNativeShadow()) {
        g_shadowSkinScope=true;g_shadowSkinReady=false;
        g_shadowMeshBits=useMeshBits && item ?
            *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(item)+off::item_mesh_bits) : UINT32_MAX;
        g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,useMeshBits);
        g_shadowSkinScope=g_shadowSkinReady=false;
        return;
    }
    struct PistolScope {
        bool old=g_pistolBodyScope;
        bool oldForearm=g_pistolForearmScope;
        PistolScope(void* drawItem,int32_t masked) {
            g_pistolBodyScope=!masked && (SidearmWeapon() || MotionReady());
            const uint32_t bits=drawItem ? *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(drawItem)+off::item_mesh_bits) : 0;
            g_pistolForearmScope=masked && (SidearmWeapon() || MotionReady()) && bits && !(bits&~firstperson::ArmMeshBits);
        }
        ~PistolScope() { g_pistolBodyScope=old;g_pistolForearmScope=oldForearm; }
    } pistolScope(item,useMeshBits);
    const bool lara=g_active && g_boundDll && g_boundBase &&
        item==*Ptr<void*>(g_boundDll->laraItem);
    if(lara && g_rollHidden) return; // Includes tracked weapon/body passes.
    const uint32_t bodyMask=lara ? FirstPersonBodyMask(static_cast<const uint8_t*>(item)) : UINT32_MAX;
    const bool handsOnly=bodyMask==firstperson::HandMeshBits;
    const bool armsOnly=bodyMask==firstperson::ArmMeshBits;
    const bool trackedWeapon=lara && (MotionReady() || FlareIKReady());
    const UnarmedRestHandScope restHands(static_cast<uint8_t*>(item),lara ? useMeshBits : 0);
    const bool transitionHands=lara && firstperson::TraversalTransitionHandsOnly(
        *reinterpret_cast<const int16_t*>(static_cast<const uint8_t*>(item)+off::item_anim_state),BoundGame(),g_bodyVisibility.mask);
    if(lara && handsOnly && transitionHands && !trackedWeapon) {
        if(DrawingHeadGeometry(static_cast<const uint8_t*>(item))) return;
        auto& bits=*reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(item)+off::item_mesh_bits);
        const uint32_t saved=bits,hands=(useMeshBits ? saved : UINT32_MAX)&bodyMask;
        const int previousArm=g_renderArm,previousTransition=g_transitionHand;
        const bool previousScope=g_bodySkinScope,previousPistol=g_pistolBodyScope;
        g_renderArm=-1;g_bodySkinScope=true;g_pistolBodyScope=false;
        for(int hand=0;hand<2;++hand) {
            const uint32_t bit=1u<<(hand ? 10 : 13);
            if(!(hands&bit)) continue;
            bits=bit;g_transitionHand=hand;g_renderWrist=-1;g_bodySkinReady=false;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
        }
        bits=saved;g_renderArm=previousArm;g_transitionHand=previousTransition;g_renderWrist=-1;
        g_bodySkinScope=previousScope;g_bodySkinReady=false;g_pistolBodyScope=previousPistol;
        return;
    }
    if(lara && handsOnly && !trackedWeapon && UnarmedIKReady()) {
        if(DrawingHeadGeometry(static_cast<const uint8_t*>(item))) return;
        auto& bits=*reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(item)+off::item_mesh_bits);
        const uint32_t saved=bits;
        const uint32_t hands=firstperson::HdDrawMeshBits(saved,useMeshBits!=0,false,false,false)&bodyMask;
        const int previousArm=g_renderArm;
        const bool previousScope=g_unarmedHandScope;
        g_unarmedHandScope=true;
        for(int hand=0;hand<2;++hand) {
            const uint32_t mask=hand ? 0x400u : 0x2000u;
            vr::HmdMatrix34_t pose{};
            if(!(hands&mask) || !VR().ControllerPose(hand,pose)) continue;
            bits=mask;g_renderArm=hand;g_renderWrist=-1;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
            g_renderWrist=-1;
        }
        bits=saved;g_renderArm=previousArm;g_unarmedHandScope=previousScope;
        return;
    }
    if (trackedWeapon) {
        if (DrawingHeadGeometry(static_cast<const uint8_t*>(item))) return;

        auto& bits=*reinterpret_cast<uint32_t*>(
            static_cast<uint8_t*>(item)+off::item_mesh_bits);
        const uint32_t saved=bits;
        if (!useMeshBits) {
            if(handsOnly) return;
            g_pistolBodyScope=MotionReady(); g_pistolArmPose.valid=false;
            bits=bodyMask & ~kHeadMeshBit & ~0x2400u;
            g_bodySkinScope=true;g_bodySkinReady=false;
            const bool previousWristScope=g_bodyWristSeamScope;g_bodyWristSeamScope=true;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
            if(g_bodySkinReady) {
                std::memcpy(g_holsterSkinPalette,g_bodySkinPalette,sizeof(g_holsterSkinPalette));
                std::memcpy(g_holsterRenderPalette,g_bodyRenderPalette,sizeof(g_holsterRenderPalette));
                g_bodyPaletteFresh=true;
            }
            g_bodyWristSeamScope=previousWristScope;
            g_bodySkinScope=g_bodySkinReady=false;bits=saved;g_pistolBodyScope=false;
            return;
        }
        // DrawLaraHD draws each thigh holster model as its own masked pass
        // (left 0x1/0x2, right 0x10). Draw only such pure holster passes, on
        // the main body pass's palette from this frame; every other masked
        // pass keeps its previous handling untouched.
        const uint32_t holsters=saved&bodyMask;
        if (saved && !(saved&~0x13u) && holsters && g_bodyPaletteFresh) {
            bits=holsters;g_bodySkinScope=true;g_bodySkinReady=false;g_bodyPaletteReuse=true;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
            g_bodyPaletteReuse=false;g_bodySkinScope=g_bodySkinReady=false;bits=saved;
        }
        const uint32_t forearms=saved&0x1200u&bodyMask;
        if (forearms) {
            g_pistolForearmScope=MotionReady();
            bits=forearms;g_bodySkinScope=true;g_bodySkinReady=false;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
            g_bodySkinScope=g_bodySkinReady=false;bits=saved;g_pistolForearmScope=false;
        }
        g_motionLastMask=saved;
        const uint32_t hands=motiongun::HandOnlyMask(saved);
        const int prior=g_renderArm;
        for (int hand=0;hand<2;++hand) {
            const uint32_t mask=hand ? 0x400u : 0x2000u;
            vr::HmdMatrix34_t pose{};
            if (!(hands&mask) || !VR().ControllerPose(hand,pose)) continue;
            ++g_motionHandPasses[hand];
            bits=mask; g_renderArm=hand; g_renderWrist=-1;
            g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
            g_renderWrist=-1;
        }
        bits=saved; g_renderArm=prior;
        return;
    }
    if (g_active && (g_rollHidden || g_crouchHidden) && g_boundDll && g_boundBase &&
        item == *Ptr<void*>(g_boundDll->laraItem)) return;
    if ((bodyMask!=UINT32_MAX || g_headHidden || g_ledgeArmsOnly || g_unarmedArmsHidden || UnarmedIKReady()) && g_boundDll && g_boundBase &&
        item == *Ptr<void*>(g_boundDll->laraItem)) {
        if ((handsOnly || armsOnly || g_headHidden || g_ledgeArmsOnly || UseLandingCamera(static_cast<uint8_t*>(item))) &&
            DrawingHeadGeometry(static_cast<const uint8_t*>(item))) {
            ++g_headSkips;
            return;              // the face, the sunglasses: not drawn at all
        }
        // A zero flag means this native body pass uses all joints, even if the
        // persistent mask is stale or empty. Match TR4/5: mask this draw only,
        // preserving the full hanging arms and the native hand transforms.
        auto& bits=*reinterpret_cast<uint32_t*>(
            static_cast<uint8_t*>(item)+off::item_mesh_bits);
        const uint32_t saved=bits;
        bits=firstperson::HdDrawMeshBits(saved,useMeshBits!=0,g_ledgeArmsOnly,
            g_unarmedArmsHidden && !handsOnly && !armsOnly,g_headHidden) & bodyMask;
        if (useMeshBits==0) ++g_headDraws;
        g_bodySkinScope=true;
        g_bodySkinReady=false;
        g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item,1);
        g_bodySkinScope=g_bodySkinReady=false;
        bits=saved;
        return;
    }
    g_hDrawCreatureHD.Original<Fn_DrawCreatureHD>()(item, useMeshBits);
}

// The braid. Drawn outside Lara's skeleton entirely, by its own function, so
// neither mesh_bits nor the geometry test above can reach it -- and from inside
// her head it sweeps through the view.
void __cdecl Detour_DrawHair(int32_t arg) {
    const auto* item=g_active && g_boundDll && g_boundBase ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
    const bool restricted=!DrawingNativeShadow() && item && (IsHandsOnlyBodyState(item) ||
        FirstPersonBodyMask(item)==firstperson::ArmMeshBits || FirstPersonBodyMask(item)==firstperson::HandMeshBits || UseLandingCamera(item));
    if (!DrawingNativeShadow() && g_active && (g_headHidden || g_rollHidden || g_crouchHidden ||
                     g_ledgeArmsOnly || restricted)) {
        ++g_hairSkips;
        return;
    }
    struct HairScope { HairScope() { g_drawingLaraHair=true; } ~HairScope() { g_drawingLaraHair=false; } } hair;
    g_hDrawHair.Original<Fn_DrawHair>()(arg);
}

bool RemasteredBodyRendering() {
    return (AppFlag(drva::app_off::cfg_flags)&1)!=0;
}

struct ClassicMeshDll;
const ClassicMeshDll* g_classicMeshDll=nullptr; // ClassicSkeleton.inl; set only while its calls are redirected
// Either renderer whose Lara is posed by the full body solver.
bool SolvedBodyRendering() {
    return RemasteredBodyRendering() || (g_classicMeshDll && g_boundDll && g_boundBase);
}

void TurnBodyToHead(uint8_t* item, float dt) {
    // Without the body solver (no Classic mesh calls) its last facing is stale
    // after a graphics switch and must never override live headset turning.
    const bool solvedBody=SolvedBodyRendering();
    if(!solvedBody) g_bodyFollower.Reset();
    if (!Cfg().firstPersonBodyFollowsHead || !CanWalk(item))
        return;
    using namespace locomotion;
    auto& pos = *reinterpret_cast<PHD_3DPOS*>(item + off::item_pos);
    if(solvedBody && Cfg().firstPersonFullBodyIK && g_bodyFollower.valid) { pos.y_rot=Angle(g_bodyFollower.WorldYaw(g_heading.base)); return; }
    const float delta = Wrap(g_heading.World(VR().HeadYawRadians()) - Radians(pos.y_rot));
    const float dead = std::clamp(Cfg().firstPersonBodyDeadzoneDegrees, 0.0f, 90.0f) * Pi / 180;
    const float move = std::copysign(std::max(0.0f, std::fabs(delta) - dead), delta);
    const float limit = std::max(0.0f, Cfg().firstPersonBodyTurnDegreesPerFrame) * 60 * dt * Pi / 180;
    pos.y_rot = Angle(Radians(pos.y_rot) + std::clamp(move, -limit, limit));
}

thread_local RoomCollision* g_roomscaleNativeCollision=nullptr;
thread_local uint8_t* g_roomscaleNativeItem=nullptr;
RoomCollision* g_nativeLaraCollision=nullptr;

RoomCollision* ResolveNativeLaraCollision(const uint8_t* movement,int game) {
    if(!movement || game<1 || game>3) return nullptr;
    // LaraAboveWater stores Lara's X/Y/Z into global laracoll.old. Incoming
    // RDX is not that record. Verify all three RIP-relative stores and their
    // position loads before resolving it, as in the TR4/5 roomscale fix.
    // All supported builds are checked by verify_roomscale_collision.py.
    const int x=game==1 ? 0x15 : game==2 ? 0x10 : 0x1f;
    const int y=x+(game==3 ? 18 : 11),z=y+9;
    const uint8_t loadX[]={0x8b,0x41,0x58},loadY[]={0x8b,0x41,0x5c},loadZ[]={0x8b,0x41,0x60};
    if(std::memcmp(movement+x-6,loadX,3) ||
       std::memcmp(movement+y-(game==3 ? 6 : 3),loadY,3) ||
       std::memcmp(movement+z-3,loadZ,3)) return nullptr;
    intptr_t targets[3]{};int n=0;
    for(int at:{x,y,z}) {
        if(movement[at]!=0x89 || movement[at+1]!=0x05) return nullptr;
        int32_t displacement=0;std::memcpy(&displacement,movement+at+2,4);
        targets[n++]=reinterpret_cast<intptr_t>(movement+at+6)+displacement;
    }
    if(targets[1]!=targets[0]+4 || targets[2]!=targets[0]+8) return nullptr;
    return reinterpret_cast<RoomCollision*>(targets[0]-offsetof(RoomCollision,old));
}

struct RoomscaleCollisionScope {
    RoomCollision* previous=g_roomscaleNativeCollision;
    uint8_t* previousItem=g_roomscaleNativeItem;
    explicit RoomscaleCollisionScope(uint8_t* item) {
        g_roomscaleNativeCollision=nullptr;g_roomscaleNativeItem=nullptr;
        if(!g_nativeLaraCollision || !item || item!=g_headingItem || !g_active || !g_haveHeading || !Gate() ||
           !CanWalk(item) || g_shifted || g_jumpPressed || !VR().poseValid() ||
           (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) ||
           !Cfg().firstPersonRoomscaleMove || !Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation ||
           (g_haveManualInput && locomotion::Length(g_manualLocal)>.0001f) ||
           (*Ptr<uint32_t>(g_boundDll->input)&(locomotion::Directions|locomotion::Walk|0x10u))) return;
        // STOP otherwise treats the drop within its front radius as a wall
        // and undoes the preceding roomscale sweep. Retain the allowance when
        // pausing between physical steps; native collision still chooses the
        // falling animation/gravity when the root loses support.
        g_roomscaleNativeCollision=g_nativeLaraCollision;
        g_roomscaleNativeItem=item;
    }
    ~RoomscaleCollisionScope() {
        g_roomscaleNativeCollision=previous;g_roomscaleNativeItem=previousItem;
    }
};
// Replace only the verified Manor piano's rectangular phantom corners. Hide
// this one instance from the native static pass for the duration of the query;
// all terrain and other statics still go through the original collision code.
uint64_t g_manorPianoQueries=0,g_manorPianoContacts=0;
struct ManorPianoCollisionScope {
    int32_t* meshY=nullptr;
    int32_t savedY=0;
    int feet=0,bodyHeight=0;
    explicit ManorPianoCollisionScope(const RoomCollision* coll,int32_t x,int32_t y,int32_t z,int room,int height) {
        // Furniture collision is shared by both camera modes. In particular,
        // startup third person and camera overrides must not restore the box.
        if(!coll || !Cfg().enabled || !g_boundDll || !g_boundBase || BoundGame()!=2 ||
           room!=8 || !g_boundDll->room || !g_boundDll->numberRooms ||
           coll->radius<=0 || coll->radius>400 || height<=0 || height>2048 ||
           int64_t(y)<=-1377 || int64_t(y)-height>=-27 ||
           std::abs(int64_t(x)-45568)>4096 || std::abs(int64_t(z)-83456)>4096) return;
        const int count=*Ptr<int16_t>(g_boundDll->numberRooms);
        auto* rooms=*Ptr<uint8_t*>(g_boundDll->room);
        if(!rooms || count!=99) return;
        auto* r=rooms+8*168;
        if(*reinterpret_cast<int32_t*>(r+40)!=34816 || *reinterpret_cast<int32_t*>(r+48)!=75776 ||
           *reinterpret_cast<int16_t*>(r+60)!=11 || *reinterpret_cast<int16_t*>(r+62)!=14 ||
           *reinterpret_cast<int16_t*>(r+72)!=2) return;
        auto* meshes=*reinterpret_cast<uint8_t**>(r+32);
        if(!meshes) return;
        const auto matches=[](const uint8_t* m,int x,int z,int yaw,int type) {
            return *reinterpret_cast<const int32_t*>(m)==x && *reinterpret_cast<const int32_t*>(m+4)==0 &&
                *reinterpret_cast<const int32_t*>(m+8)==z && *reinterpret_cast<const int16_t*>(m+12)==yaw &&
                *reinterpret_cast<const int16_t*>(m+18)==type;
        };
        if(!matches(meshes,45568,83456,-16384,13) || !matches(meshes+20,44544,81408,0,12)) return;
        feet=y;bodyHeight=height;
        meshY=reinterpret_cast<int32_t*>(meshes+4);savedY=*meshY;*meshY=32768;
        if(g_manorPianoQueries++==0)
            Log("collision: TR2 Manor piano outline active in both camera modes");
    }
    void Restore() { if(meshY) *meshY=savedY; }
    ~ManorPianoCollisionScope() { Restore(); }
    void Finish(RoomCollision* coll,int x,int z) {
        if(!meshY) return;
        Restore();
        const locomotion::Vec from{float(coll->old[0]),float(coll->old[2])};
        const locomotion::Vec target{float(x)+coll->shift[0],float(z)+coll->shift[2]};
        locomotion::Vec resolved;
        if(!firstperson::SweepManorPiano(from,target,float(coll->radius),resolved,float(feet),float(bodyHeight))) return;
        ++g_manorPianoContacts;
        // At a second obstacle, keep the last valid position rather than
        // allowing one collision correction to push through the other.
        if(coll->type || coll->hitStatic) resolved=from;
        coll->shift[0]=int32_t(std::lround(resolved.x))-x;
        coll->shift[2]=int32_t(std::lround(resolved.z))-z;
        coll->hitStatic=1;
        if(!coll->type) coll->type=1; // Native front-obstruction response.
    }
};
void __cdecl Detour_GetCollisionInfo(RoomCollision* coll,int32_t x,int32_t y,int32_t z,
                                    int16_t room,int32_t height) {
    ManorPianoCollisionScope piano(coll,x,y,z,room,height);
    const bool roomscale=coll && coll==g_roomscaleNativeCollision && g_roomscaleNativeItem &&
        height==762 && CanWalk(g_roomscaleNativeItem) &&
        !(*reinterpret_cast<const uint16_t*>(g_roomscaleNativeItem+off::item_flags)&8);
    const int badPos=coll ? coll->badPos : 0;
    const uint16_t lavaPit=coll ? coll->flags&4u : 0;
    if(roomscale) { coll->badPos=32512;coll->flags=uint16_t(coll->flags&~4u); }
    g_hGetCollisionInfo.Original<Fn_GetCollisionInfo>()(coll,x,y,z,room,height);
    piano.Finish(coll,x,z);
    if(roomscale) {
        coll->badPos=badPos;
        coll->flags=uint16_t((coll->flags&~4u)|lavaPit);
    }
}

// Collision-swept horizontal move of Lara's root, with the roomscale drag
// rules (walls, ceilings and drops stop it; native collision settles height).
// Returns the accepted displacement in world units.
locomotion::Vec SweepBodyRoot(uint8_t* item,locomotion::Vec requested) {
    using namespace locomotion;
    if (!item || !g_boundDll || !g_boundDll->getCollisionInfo || !g_boundDll->updateLaraRoom) return {};
    const float distance = Length(requested);
    if (!std::isfinite(distance) || distance < .5f) return {};
    auto& pos = *reinterpret_cast<PHD_3DPOS*>(item + off::item_pos);
    const Vec initial{float(pos.x_pos), float(pos.z_pos)};
    const int count = std::clamp(static_cast<int>(std::ceil(distance / 32)), 1, 128);
    const Vec step = requested * (1.0f / count);
    Vec remainder{};
    for (int i = 0; i < count; ++i) {
        remainder = remainder + step;
        const int dx = static_cast<int>(std::round(remainder.x));
        const int dz = static_cast<int>(std::round(remainder.z));
        remainder = remainder - Vec{float(dx), float(dz)};
        RoomCollision coll{};
        coll.radius = 100;
        coll.badPos = 32512; coll.badNeg = -384; coll.badCeiling = 0;
        coll.flags = 1; // Slopes remain walls; native fall handles unsupported steps.
        coll.old[0] = pos.x_pos; coll.old[1] = pos.y_pos; coll.old[2] = pos.z_pos;
        coll.facing = Angle(std::atan2(step.x, step.z));
        const int x = pos.x_pos + dx, z = pos.z_pos + dz;
        const int16_t room = *reinterpret_cast<int16_t*>(item + off::item_room_number);
        reinterpret_cast<Fn_GetCollisionInfo>(g_boundBase + g_boundDll->getCollisionInfo)(
            &coll, x, pos.y_pos, z, room, 762);
        // Preserve wall/ceiling rejection and let native Lara collision
        // settle floor height and select falling/sliding states afterwards.
        if (coll.floorSamples[0] < -384 ||
            coll.floorSamples[1] >= 0 || coll.type == 8 || coll.type == 16 || coll.type == 32)
            break;
        const int acceptedX = x + coll.shift[0] - pos.x_pos;
        const int acceptedZ = z + coll.shift[2] - pos.z_pos;
        if (!AcceptCollisionDragStep({float(dx),float(dz)},
                                      {float(acceptedX),float(acceptedZ)})) break;
        pos.x_pos += acceptedX; pos.z_pos += acceptedZ;
        reinterpret_cast<Fn_UpdateLaraRoom>(g_boundBase + g_boundDll->updateLaraRoom)(item, -381);
        if (coll.floorSamples[0]>384 || (!acceptedX && !acceptedZ)) break;
    }
    return Vec{float(pos.x_pos), float(pos.z_pos)} - initial;
}

// Stick turns pivot Lara's collision root around the stabilized eye. The
// camera does not orbit (the 2026-11-26 VRIK fix), and the calibrated eye
// offset turns WITH Lara so it stays in front of her. Previously the offset
// stayed fixed in the world: after a ~180 degree stick turn the eye sat
// behind her collision body and she stopped short of walls and crates until
// a view toggle re-captured it. Fractions carry over so smooth turns never
// drift; anything a wall blocks is dropped (the view then turns about Lara).
locomotion::Vec g_turnPivotRemainder{};
void PivotBodyAroundEye(float oldHeading,float newHeading) {
    using namespace locomotion;
    auto* item=g_boundDll && g_boundBase ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
    if (!Cfg().firstPersonMovementStabilization || !g_groundEye.valid || !item || item!=g_headingItem ||
        !CanWalk(item) || (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8)) { g_turnPivotRemainder={}; return; }
    const Vec offset{g_groundEye.local.x,g_groundEye.local.z};
    const Vec request=Rotate(offset,oldHeading)-Rotate(offset,newHeading)+g_turnPivotRemainder;
    if (Length(request)>1024) { g_turnPivotRemainder={}; return; }
    const Vec moved=SweepBodyRoot(item,request);
    // Move the interpolation start too, so the rendered root shifts exactly.
    auto& prev=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos_prev);
    prev.x_pos+=int32_t(std::lround(moved.x));prev.z_pos+=int32_t(std::lround(moved.z));
    const Vec left=request-moved;
    g_turnPivotRemainder=Length(left)<1.5f ? left : Vec{};
}

locomotion::Vec DragBody(uint8_t* item) {
    using namespace locomotion;
    if (!CanWalk(item) || g_shifted || !Cfg().firstPersonRoomscaleMove ||
        !Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation) return {};
    if(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) return {};
    // Consume physical pivot translation even after the headset stops. The
    // camera keeps the raw eye pose; its rotation about the neck is not a step.
    Vec pending;
    BodyTrackingOffset(pending.x,pending.z,true);
    const float scale = LiveWorldUnitsPerMetre();
    if (!std::isfinite(scale) || scale <= 1) return {};
    // Exclude motion already simulated but not yet displayed by interpolation.
    pending = pending - Rotate(g_dragCurrent - g_dragShown, -g_heading.base);
    // This consumer is independent of whether full-body IK is enabled.
    // Keep the existing positional deadzone, speed cap and collision sweep.
    auto settings=BodyFollowSettings();
    settings.leanRadius=std::clamp(Cfg().firstPersonRoomscaleDeadzoneMetres,0.f,settings.leanRadius);
    settings.leanRelease=std::min(settings.leanRelease,settings.leanRadius*.5f);
    const auto follow=g_roomscaleFollower.Request({pending.x,0,pending.z},Elapsed(g_roomscaleFollowTime),settings);
    const Vec request{follow.x,follow.z};
    const Vec requested=Rotate(request,g_heading.base)*scale;
    // Small sweeps cannot jump across a wall or skip a room boundary. A large
    // tracking discontinuity is left pending for recenter, never teleported.
    const float distance = Length(requested);
    if (!std::isfinite(distance) || distance < 1 || distance > scale * 2) return {};
    const Vec actual = SweepBodyRoot(item, requested);
    g_dragCurrent = g_dragCurrent + actual * (1 / scale);
    return actual * (1 / scale);
}

bool MotionWeaponSupported(int gun) {
    if (!g_boundDll) return false;
    const int last = g_boundDll->module[4] == L'1' ? 4 :
                     g_boundDll->module[4] == L'2' ? 7 : 8;
    return gun >= 1 && gun <= last;
}

// Match TR4/5: only ordinary unarmed ground movement uses the pitch gate.
// Busy hands, weapon transitions and flares retain their native visibility.
bool HideUnarmedArms(const uint8_t* item) {
    const bool eligible=g_active && g_boundDll && g_boundBase && item && !NativeLandingAnimation(item) && CanWalk(item) && !UnarmedIKReady() &&
        *Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status)==0 &&
        (*Ptr<int16_t>(g_boundDll->lara+4)==0 || MotionWeaponSupported(*Ptr<int16_t>(g_boundDll->lara+4)));
    return g_unarmedArmVisibility.Hide(eligible,eligible ? VR().HeadPitchRadians() : 0.f);
}

bool DualMotionWeapon(int gun) {
    return gun == 1 || gun == 3 ||
        (gun == 2 && g_boundDll && g_boundDll->module[4] != L'3');
}

const char* ControllerTrackingBlockedReason() {
    if (!Cfg().firstPersonMotionGuns) return "disabled-in-INI";
    if (!g_active || !g_scenePoseValid || !g_haveHeading)
        return "first-person-camera-not-ready";
    if (!g_boundDll || !g_boundBase || GameDllBound() != g_boundDll ||
        GameDllBase() != g_boundBase) return "game-DLL-changing";
    if (!g_hGetJoints.installed() || !g_hDrawCreatureHD.installed() ||
        !g_hFireWeapon.installed() || !g_hGetTargetOnLOS.installed() ||
        !g_hAnimatePistols.installed())
        return "motion-hooks-unavailable";
    if (!g_boundDll->nextItemActive || !g_boundDll->getSpheres ||
        !g_boundDll->findTargetPoint || !g_boundDll->los)
        return "motion-targeting-unavailable";
    if (!Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation)
        return "head-translation-disabled";
    if (!SolvedBodyRendering())
        return "classic-graphics";
    const auto* item = *Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item || item != g_headingItem) return "Lara-item-changed";
    return nullptr;
}

const char* MotionBlockedReason() {
    if (const auto* reason=ControllerTrackingBlockedReason()) return reason;
    if(NativeLandingAnimation(*Ptr<uint8_t*>(g_boundDll->laraItem))) return "native-landing-animation";
    const auto* lara=Ptr<uint8_t>(g_boundDll->lara);
    if (*reinterpret_cast<const int16_t*>(lara + off::lara_gun_status) != 4 &&
        !(PhysicalHolsterOwnsWeapon() && (*reinterpret_cast<const int16_t*>(lara+2)==2 || *reinterpret_cast<const int16_t*>(lara+2)==3)))
        return "guns-not-ready";
    const int gun = *reinterpret_cast<const int16_t*>(lara + 4);
    if (!MotionWeaponSupported(gun)) return "weapon-not-supported";
    if (g_boundDll->module[4]==L'2' &&
        ((gun==6 && !g_hAnimateShotgun.installed()) ||
         (gun==7 && !g_hFireHarpoon.installed()))) return "projectile-hook-unavailable";
    if (g_boundDll->module[4]==L'3' &&
        ((gun==6 && !g_hFireRocket.installed()) ||
         (gun==7 && !g_hFireGrenade.installed()) ||
         (gun==8 && !g_hFireHarpoon.installed()))) return "projectile-hook-unavailable";
    vr::HmdMatrix34_t pose{};
    if (!VR().ControllerPose(1, pose)) return "right-controller-pose-missing";
    if (DualMotionWeapon(gun) && !VR().ControllerPose(0, pose))
        return "left-controller-pose-missing";
    return nullptr;
}

bool MotionReady() {
    return MotionBlockedReason()==nullptr;
}

bool CrouchWeaponsEligible(const uint8_t* item) {
    if (!g_hLaraGun.installed() || !Gate() || item!=g_headingItem || !CanSteerCrouch(item) ||
        ControllerTrackingBlockedReason()) return false;
    int gun=*Ptr<int16_t>(g_boundDll->lara+4);
    if (!gun) gun=*Ptr<int16_t>(g_boundDll->lara+8);
    const int requested=*Ptr<int16_t>(g_boundDll->lara+6);
    if (!MotionWeaponSupported(gun) || (requested && !MotionWeaponSupported(requested))) return false;
    // Do not bypass native restrictions if the requested projectile hook is absent.
    for (int weapon : {gun,requested}) {
        if ((weapon==6 && !g_hFireRocket.installed()) ||
            (weapon==7 && !g_hFireGrenade.installed()) ||
            (weapon==8 && !g_hFireHarpoon.installed())) return false;
    }
    vr::HmdMatrix34_t pose{};
    return VR().ControllerPose(1,pose) && (!DualMotionWeapon(gun) || VR().ControllerPose(0,pose));
}

struct CrouchWeaponScope;
CrouchWeaponScope* g_crouchWeaponScope=nullptr;
struct CrouchWeaponScope {
    uint8_t* item=nullptr;
    int16_t status=0;
    uint32_t input=0,mask=0;
    bool active=false;
    explicit CrouchWeaponScope(uint8_t* candidate) {
        if (!CrouchWeaponsEligible(candidate)) return;
        item=candidate;status=*Ptr<int16_t>(g_boundDll->lara+2);
        if (status<0 || status>4) return;
        active=true;g_crouchWeaponScope=this;
        input=*Ptr<uint32_t>(g_boundDll->input);
        // Fire is 0x40 in tank controls, 0x2000000 in modern ones (lara_col_all4s).
        mask=0x20u | (status>=2 ? 0x2000040u : 0u);
        *Ptr<uint32_t>(g_boundDll->input)&=~mask;
        // Native crawling needs free hands. Tracked weapons do not use its arm pose.
        *Ptr<int16_t>(g_boundDll->lara+2)=0;
    }
    void Finish() {
        if (!active) return;
        active=false;g_crouchWeaponScope=nullptr;
        auto& nativeStatus=*Ptr<int16_t>(g_boundDll->lara+2);
        const bool ordinary=CanSteerCrouch(item) || (CanModifyGroundMotion(item) &&
            *reinterpret_cast<int16_t*>(item+off::item_required_state)==0);
        if (ordinary && nativeStatus>=0 && nativeStatus<=1) nativeStatus=status==1 ? 0 : status;
        auto& nativeInput=*Ptr<uint32_t>(g_boundDll->input);
        nativeInput=(nativeInput&~mask)|(input&mask);
    }
    ~CrouchWeaponScope() { Finish(); }
};

void EndClassicLara();
bool g_classicDrawScope=false; // inside the eye view's own DrawLara
void __cdecl Detour_CrouchDraw(uint8_t* item) {
    const auto original=g_hCrouchDraw.Original<void (__cdecl*)(uint8_t*)>();
    if (DrawingNativeShadow() || !g_active || !g_scenePoseValid || !g_boundDll || !g_boundBase ||
        item!=*Ptr<uint8_t*>(g_boundDll->laraItem)) {
        original(item);return;
    }
    const uint32_t modern=AppFlag(drva::app_off::cfg_flags)&2u;
    // DrawLara's modern-camera proximity rejection runs before the hand hooks.
    // Clear only that render gate; preserve HD graphics and restore controls.
    SetAppFlagBits(drva::app_off::cfg_flags,2u,0);
    g_classicDrawScope=true;
    original(item);
    g_classicDrawScope=false;
    EndClassicLara();
    SetAppFlagBits(drva::app_off::cfg_flags,2u,modern);
}

bool CalibrationFocused() {
    return g_calibrationWindow && GetForegroundWindow()==g_calibrationWindow;
}

LRESULT CALLBACK CalibrationMessageHook(int code, WPARAM remove, LPARAM param) {
    if (code>=0 && remove==PM_REMOVE) {
        auto* msg=reinterpret_cast<MSG*>(param);
        if (msg->hwnd==g_calibrationWindow &&
            (msg->message==WM_KEYDOWN || msg->message==WM_KEYUP ||
             msg->message==WM_SYSKEYDOWN || msg->message==WM_SYSKEYUP)) {
            const int key=int(msg->wParam)-VK_F1;
            const bool down=msg->message==WM_KEYDOWN || msg->message==WM_SYSKEYDOWN;
            const bool active=g_calibrationActive && CalibrationFocused() &&
                !InInventory() && !InTitle() && !InCutscene();
            const bool controlKey=msg->wParam==VK_CONTROL ||
                msg->wParam==VK_LCONTROL || msg->wParam==VK_RCONTROL;
            int command=-1;
            const bool consumed=controlKey
                ? g_calibrationKeys.ControlEvent(down,active,
                    (GetKeyState(VK_MENU)&0x8000)!=0)
                : g_calibrationKeys.Event(key,down,
                    (GetKeyState(VK_CONTROL)&0x8000)!=0,
                    (GetKeyState(VK_SHIFT)&0x8000)!=0,
                    (GetKeyState(VK_MENU)&0x8000)!=0,active,
                    down && (msg->lParam & (LPARAM(1)<<30)),command);
            if (consumed) {
                if (command>=0 && g_calibrationCommandCount<64)
                    g_calibrationCommands[g_calibrationCommandCount++]=command;
                msg->message=WM_NULL; msg->wParam=0; msg->lParam=0;
            }
        }
    }
    return CallNextHookEx(g_calibrationMessageHook,code,remove,param);
}

void PollMotionGunCalibration() {
    g_calibrationActive=Cfg().firstPersonMotionGunHotkeys &&
        g_boundDll && GameDllBound()==g_boundDll && GameDllBase()==g_boundBase &&
        MotionReady();
    if (!g_calibrationMessageHook && Cfg().firstPersonMotionGuns &&
        Cfg().firstPersonMotionGunHotkeys) {
        HWND window=GetForegroundWindow();
        DWORD process=0;
        const DWORD thread=GetWindowThreadProcessId(window,&process);
        if (window && process==GetCurrentProcessId() && thread==GetCurrentThreadId()) {
            g_calibrationWindow=window;
            g_calibrationMessageHook=SetWindowsHookExW(
                WH_GETMESSAGE,CalibrationMessageHook,nullptr,thread);
            if (g_calibrationMessageHook)
                Log("gun calibration: Ctrl+F1..F6 position, Ctrl+Shift+F1..F6 angles, F7 save/restore");
        }
    }
    if (g_calibrationActive && CalibrationFocused()) {
        for (unsigned i=0;i<g_calibrationCommandCount;++i) {
            const int command=g_calibrationCommands[i];
            if (command==6) {
                const bool saved=SaveMotionGunCalibration();
                MessageBeep(saved ? MB_OK : MB_ICONERROR);
            } else if (command==13) {
                RestoreMotionGunCalibration();
                MessageBeep(MB_OK);
            } else AdjustMotionGunCalibration(command);
        }
    }
    g_calibrationCommandCount=0;
}

motiongun::Vec NativeJointPoint(const uint8_t* item, int joint) {
    const int frac = std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac), 0, 256);
    const auto* prev = reinterpret_cast<const int32_t*>(
        item + off::item_joints_prev + joint * off::joint_stride);
    const auto* cur = reinterpret_cast<const int32_t*>(
        item + off::item_joints_cur + joint * off::joint_stride);
    const auto& pos = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos);
    const auto& old = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos_prev);
    return {
        float(Lerp(old.x_pos,pos.x_pos,frac)) + Lerp(prev[3],cur[3],frac)/16384.0f,
        float(Lerp(old.y_pos,pos.y_pos,frac)) + Lerp(prev[7],cur[7],frac)/16384.0f,
        float(Lerp(old.z_pos,pos.z_pos,frac)) + Lerp(prev[11],cur[11],frac)/16384.0f
    };
}

bool TrackedControllerWrist(int hand,motiongun::Frame& out,motiongun::Basis& controller,motiongun::Vec* gripLocal=nullptr);
bool ReadIKBind(const uint8_t* obj,int count,int bones,const int32_t* mapping,
                const float* poses,int joint,motiongun::Frame& bind);
int g_interactHand=1; // Hand owning the current physical grab: 0 left, 1 right.
#include "PhysicalSwitch.inl"
#include "PhysicalButton.inl"

struct GunPose {
    motiongun::Basis basis{};
    motiongun::Vec hand{}, nativeHand{}, muzzle{}, direction{};
    int16_t yaw=0, pitch=0;
    bool meshAligned=false; // muzzle/direction are the drawn barrel's (HeavyWeaponMesh.h)
};

bool TrackedControllerWrist(int hand, motiongun::Frame& out, motiongun::Basis& controller,motiongun::Vec* gripLocal) {
    if (hand<0 || hand>1) return false;
    auto rejected=[hand](const char* why) { g_motionPoseFailure[hand]=why; return false; };
    float right=0, down=0, forward=0;
    vr::HmdMatrix34_t tracked{};
    if (!VR().FirstPersonControllerOffset(hand,right,down,forward) ||
        !VR().ControllerPose(hand,tracked) ||
        !std::isfinite(right) || !std::isfinite(down) || !std::isfinite(forward) ||
        std::fabs(right)>2 || std::fabs(down)>2 || std::fabs(forward)>2)
        return rejected("controller-offset-unavailable-or-over-2m");
    const float scale=LiveWorldUnitsPerMetre();
    if (!std::isfinite(scale) || scale<=1) return rejected("invalid-world-scale");
    const auto& calibration=LiveMotionGunCalibration();
    controller=motiongun::CalibratedController(
        motiongun::ControllerBasis(tracked.m,g_heading.base),calibration);
    const motiongun::Vec physical=motiongun::HandInWorld(
        {float(g_scenePose.x_pos),float(g_scenePose.y_pos),float(g_scenePose.z_pos)},
        right,down,forward,g_heading.base,scale);
    out.basis=motiongun::GunBasis(controller);
    out.origin=motiongun::GripFrame(out.basis,physical,
        calibration.gripForwardMetres*scale,
        calibration.raiseMetres*scale,
        calibration.rightMetres*scale).origin;
    if (gripLocal) *gripLocal={-calibration.rightMetres*scale,
        calibration.gripForwardMetres*scale,-calibration.raiseMetres*scale};
    motiongun::Frame inverse{};
    return motiongun::Inverse(out,inverse);
}


void LimitConnectedWeaponWrist(uint8_t* item,int hand,motiongun::Frame& wrist);
bool MotionTriggerMode();
// While the shotgun is ready, the left wrist is the native two-hand grip on
// the tracked gun, moved back by the racked slide, while the real left
// controller is near the forend. Moved well away (ShotgunSupportHand), the
// left hand lets go and follows the controller; the shotgun keeps its
// two-handed hold and the hand eases back on when it returns. The left
// controller also supplies the pump motion, only while on the forend.
void ApplyShotgunGrip(motiongun::Frame& left) {
    auto* item=g_boundDll ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
    const auto& b=g_shotgunBinding;
    if(!Cfg().firstPersonShotgunPump || !item || CurrentMotionWeapon()!=4 ||
       *Ptr<int16_t>(g_boundDll->lara+2)!=4 || !MotionTriggerMode() ||
       b.item!=item || b.base!=g_boundBase || b.game!=int(g_boundDll->module[4]) ||
       b.level!=AppFlag(drva::app_off::level) ||
       // A grip first captured during this frame's right-hand draw starts next
       // frame, so the body, forearm and hand passes of one frame all agree.
       VR().PoseSerial()<=b.since) { g_shotgunSlide.Reset();g_shotgunPumpGesture.Reset();g_shotgunSupport.Reset();return; }
    motiongun::Frame right{};motiongun::Basis controller{};
    if(!TrackedControllerWrist(1,right,controller)) { g_shotgunSlide.Reset();g_shotgunPumpGesture.Reset();g_shotgunSupport.Reset();return; }
    LimitConnectedWeaponWrist(item,1,right);
    const float units=LiveWorldUnitsPerMetre();
    const auto grip=motiongun::Multiply(right,b.leftGrip);
    const auto back=motiongun::Transform(right.basis,b.travel);
    const float length=std::sqrt(motiongun::Dot(back,back));
    if(!(length>1e-3f) || !(units>1)) { g_shotgunSlide.Reset();g_shotgunPumpGesture.Reset();g_shotgunSupport.Reset();return; }
    if(VR().PoseSerial()!=g_shotgunSlideSerial) {
        g_shotgunSlideSerial=VR().PoseSerial();
        // Raw controller positions (no wrist rotation or grip offsets), left
        // relative to right: aiming, twisting and walking cannot look like a
        // push. Only a deliberate forward push along the barrel pumps.
        float lr=0,ld=0,lf=0,rr=0,rd=0,rf=0;
        const bool valid=VR().FirstPersonControllerOffset(0,lr,ld,lf) &&
                         VR().FirstPersonControllerOffset(1,rr,rd,rf);
        const auto l=motiongun::HandInWorld({},lr,ld,lf,g_heading.base,1.f);
        const auto r=motiongun::HandInWorld({},rr,rd,rf,g_heading.base,1.f);
        const float rel[3]={l.x-r.x,l.y-r.y,l.z-r.z};
        const float forward[3]={-back.x/length,-back.y/length,-back.z/length};
        const double now=TurnTime();
        // Tracked left wrist to the forend grip, in metres: let go when far,
        // take hold again when near (with hysteresis and a short blend).
        const float apart=std::sqrt(motiongun::Dot(motiongun::Sub(left.origin,grip.origin),
            motiongun::Sub(left.origin,grip.origin)))/units;
        const bool wasHeld=g_shotgunSupport.held;
        g_shotgunSupport.Update(apart,now);
        if(g_shotgunSupport.held!=wasHeld)
            LogF("firstperson: shotgun left hand %s forend apart=%.2fm",g_shotgunSupport.held ? "regrips" : "releases",apart);
        // A hand coming back onto the forend is not a pump push.
        if(!g_shotgunSupport.OnForend()) g_shotgunPumpGesture.Reset();
        else if(g_shotgunPumpGesture.Update(valid,rel,forward,now) && !g_shotgunPump.chambered) {
            g_shotgunSlide.Rack(now);
            LogF("firstperson: shotgun pump push detected");
        }
        // Keeps running while the hand is free: a rack already started
        // finishes, and gripped stays set so the hand-distance pump fallback
        // cannot rack the gun from a free hand.
        if(g_shotgunSlide.Update(now)) { g_shotgunPump.Rack();VR().GunShotHaptic(0); }
    }
    const float weight=g_shotgunSupport.weight;
    if(!(weight>0)) return; // let go: the left wrist stays on the controller
    const motiongun::Frame held{grip.basis,motiongun::Add(grip.origin,motiongun::Scale(back,g_shotgunSlide.travel))};
    left=motiongun::BlendWrist(left,held,weight);
    // Authored two-hand elbow bend once the hand is mostly on the forend.
    if(weight>=.5f) g_shotgunGripSerial=VR().PoseSerial();
}

// The native shotgun recoil/pump clip after each shot swings Lara's authored
// left arm (and right wrist) back and forth. The arm solves take elbow bend,
// roll and starting chain from that authored arm while the tracked wrist stays
// on the forend, so the forearm wound around the pinned wrist. While the
// shotgun is ready, remember the quiet authored arm relative to the torso and
// use it in place of the animating one until the clip is over.
struct ShotgunRestArm {
    bool valid=false,haveRight=false;
    const void* owner=nullptr;
    motiongun::Frame arm[3]{},right{}; // relative to the torso joint
};
ShotgunRestArm g_shotgunRestArm[3]; // full body, hand palette, shadow palette

bool ShotgunRestArmWanted() {
    return Cfg().firstPersonShotgunPump && g_boundDll && CurrentMotionWeapon()==4 &&
           *Ptr<int16_t>(g_boundDll->lara+2)==4 && MotionTriggerMode();
}

// arm: authored left upper arm, forearm and wrist; right: authored right
// wrist (optional). Same space as torso. Returns true when replaced.
bool UseShotgunRestArm(int slot,const void* owner,const motiongun::Frame& torso,
                       motiongun::Frame arm[3],motiongun::Frame* right) {
    auto& rest=g_shotgunRestArm[slot];
    if(!ShotgunRestArmWanted()) { rest.valid=false;return false; }
    motiongun::Frame inverse{};
    if(!motiongun::Inverse(torso,inverse)) return false;
    if(TurnTime()-g_shotgunLastShot>1.5) {
        // No recoil/pump clip is moving the arms: record the authored hold.
        rest.owner=owner;
        for(int i=0;i<3;++i) rest.arm[i]=motiongun::Multiply(inverse,arm[i]);
        rest.haveRight=right!=nullptr;
        if(right) rest.right=motiongun::Multiply(inverse,*right);
        rest.valid=true;
        return false;
    }
    if(!rest.valid || rest.owner!=owner || (right && !rest.haveRight)) return false;
    motiongun::Frame next[3]{};
    for(int i=0;i<3;++i) {
        next[i]=motiongun::Multiply(torso,rest.arm[i]);
        if(!std::isfinite(motiongun::Dot(next[i].origin,next[i].origin))) return false;
    }
    for(int i=0;i<3;++i) arm[i]=next[i];
    if(right) *right=motiongun::Multiply(torso,rest.right);
    return true;
}

bool BuildControllerWrist(int hand, motiongun::Frame& out, motiongun::Basis& controller) {
    motiongun::Vec local{};
    if (!TrackedControllerWrist(hand,out,controller,&local)) return false;
    if (hand==0) ApplyShotgunGrip(out);
    AttachPhysicalSwitchHand(hand,out,motiongun::Transform(out,local));
    return true;
}

bool FlareIKReady() {
    if(!CollectionFlareReady() || ControllerTrackingBlockedReason() || !Gate() ||
       (!Cfg().firstPersonUnarmedIK && !Cfg().firstPersonFullBodyIK) || !g_boundDll || g_boundDll->module[4]==L'1') return false;
    const int flare=g_boundDll->module[4]==L'2' ? 8 : 9;
    if(CurrentMotionWeapon()!=flare || *Ptr<int16_t>(g_boundDll->lara+2)!=0) return false;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if(NativeLandingAnimation(item)) return false;
    if(!CanFitStandingBody(item) && !CanSteerCrouch(item)) return false;
    motiongun::Frame wrist{};motiongun::Basis basis{};
    return BuildControllerWrist(0,wrist,basis);
}

int FlareLevel() {return AppFlag(drva::app_off::level);}
float FlareHeading() {return g_heading.base;}
uint32_t FlareLOS() {return g_boundDll ? g_boundDll->los : 0;}
#include "PhysicalFlareThrow.inl"

bool UnarmedIKReadyForPass(bool shadow) {
    if(!shadow && FlareIKReady()) return true;
    if (!Cfg().firstPersonUnarmedIK || !Cfg().firstPersonMotionGuns ||
        !g_active || !g_scenePoseValid || !g_haveHeading || !Gate() ||
        GameDllBound()!=g_boundDll || GameDllBase()!=g_boundBase ||
        (!shadow && DrawingNativeShadow()) || InteractionAligning() ||
        !Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation ||
        !SolvedBodyRendering()) return false;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item || item!=g_headingItem || LaraWaterStatus()!=0) return false;
    if(NativeLandingAnimation(item)) return false;
    const int status=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
    // Native ALL4S uses hands-busy even without a weapon or interaction.
    // Keep controller hands available without changing that native flag.
    const bool transition=!shadow && (status==2 || status==3) && MotionWeaponSupported(CurrentMotionWeapon());
    if (status!=0 && !transition && !(status==1 && CanSteerCrouch(item))) return false;
    const int gun=*Ptr<int16_t>(g_boundDll->lara+4);
    if (gun!=0 && !MotionWeaponSupported(gun)) return false;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    if (!CanWalk(item) && !CanSteerCrouch(item) && state!=3 && state!=9 && state!=15 &&
        state!=25 && state!=26 && state!=27 && state!=28) return false;
    if (locomotion::IsLedgeArmsOnlyState(state,BoundGame()) || IsRollState(item)) return false;
    motiongun::Frame wrist{}; motiongun::Basis controller{};
    return BuildControllerWrist(0,wrist,controller) && BuildControllerWrist(1,wrist,controller);
}

bool UnarmedIKReady() { return UnarmedIKReadyForPass(false); }

void PublishConnectedWeaponReach(uint8_t* item,int hand,const motiongun::Frame (&chain)[3],motiongun::Vec camera) {
    if(!g_active || !item || !g_boundDll || !g_boundBase || hand<0 || hand>1 || NativeLandingAnimation(item)) return;
    auto& reach=g_connectedWeaponReach[hand];
    reach={};reach.valid=true;reach.item=item;reach.game=(g_boundDll->module[4]-L'1');reach.weapon=CurrentMotionWeapon();
    reach.object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);reach.level=AppFlag(drva::app_off::level);
    reach.serial=VR().PoseSerial();reach.time=TurnTime();reach.heading=g_heading.base;
    reach.units=LiveWorldUnitsPerMetre();reach.bodyOffset=Cfg().firstPersonBodyForwardCm;reach.armLength=Cfg().firstPersonArmLengthPercent;
    const auto& root=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    reach.root={float(root.x_pos),float(root.y_pos),float(root.z_pos)};
    for(int i=0;i<3;++i) {reach.chain[i]=chain[i];reach.chain[i].origin=Add(chain[i].origin,camera);}
}
void LimitConnectedWeaponWrist(uint8_t* item,int hand,motiongun::Frame& wrist) {
    if(!g_active || !g_boundDll || !g_boundBase || !item || hand<0 || hand>1 || NativeLandingAnimation(item)) return;
    const auto& reach=g_connectedWeaponReach[hand];
    const double age=TurnTime()-reach.time;
    if(!reach.valid || reach.item!=item || reach.game!=(g_boundDll->module[4]-L'1') || reach.weapon!=CurrentMotionWeapon() ||
       reach.object!=*reinterpret_cast<const int16_t*>(item+off::item_object_number) || reach.level!=AppFlag(drva::app_off::level) ||
       VR().PoseSerial()<reach.serial || VR().PoseSerial()-reach.serial>1 || age<0 || age>.1 ||
       reach.units!=LiveWorldUnitsPerMetre() || reach.bodyOffset!=Cfg().firstPersonBodyForwardCm || reach.armLength!=Cfg().firstPersonArmLengthPercent) return;
    const auto& root=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const motiongun::Vec position{float(root.x_pos),float(root.y_pos),float(root.z_pos)};
    if(firstperson::Length(Sub(position,reach.root))>reach.units*2) return;
    const auto rotation=firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},
        firstperson::BodyAngle(g_heading.base-reach.heading)));
    const motiongun::Frame transport{rotation,Sub(position,Transform(rotation,reach.root))};
    motiongun::Frame chain[3]{},limited{};
    for(int i=0;i<3;++i) chain[i]=motiongun::Multiply(transport,reach.chain[i]);
    if(firstperson::ConnectedArmTarget(chain,wrist,limited,Cfg().firstPersonArmLengthPercent)) wrist=limited;
}

bool BuildGunPose(int hand, GunPose& out) {
    if (hand < 0 || hand > 1 || (!MotionReady() && !FlareIKReady())) return false;
    auto rejected=[hand](const char* why) {
        g_motionPoseFailure[hand]=why;
        return false;
    };
    motiongun::Frame wrist{}; motiongun::Basis controller{};
    if (!BuildControllerWrist(hand,wrist,controller)) return false;
    LimitConnectedWeaponWrist(*Ptr<uint8_t*>(g_boundDll->laraItem),hand,wrist);
    out.basis=wrist.basis; out.hand=wrist.origin;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    out.nativeHand=NativeJointPoint(item,hand ? 10 : 13);
    const auto& body=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    if (std::fabs(out.nativeHand.x-body.x_pos)>4096 ||
        std::fabs(out.nativeHand.y-body.y_pos)>4096 ||
        std::fabs(out.nativeHand.z-body.z_pos)>4096)
        return rejected("native-wrist-out-of-range");
    const int gun=*Ptr<int16_t>(g_boundDll->lara+4);
    out.muzzle=motiongun::Add(out.hand,motiongun::Transform(
        out.basis,motiongun::MuzzleLocal(gun,hand,g_boundDll->module[4]-L'1')));
    out.direction={controller.r[0][2],controller.r[1][2],controller.r[2][2]};
    // Two-handed weapons fire from the drawn muzzle along the drawn bore,
    // which their meshes tilt away from wrist +Y (see HeavyWeaponMesh.h).
    const auto& heavy=g_heavyAim[hand];
    if (heavy.item==item && heavy.base==g_boundBase &&
        heavy.game==int(g_boundDll->module[4]-L'1') && heavy.weapon==gun &&
        heavy.level==AppFlag(drva::app_off::level)) {
        out.muzzle=motiongun::Transform(motiongun::Frame{out.basis,out.hand},heavy.origin);
        out.direction=motiongun::Transform(out.basis,heavy.direction);
        out.meshAligned=true;
    }
    float yaw=0,pitch=0;
    if (!motiongun::DirectionAngles(out.direction,yaw,pitch)) return rejected("invalid-barrel-direction");
    out.yaw=locomotion::Angle(yaw);
    out.pitch=locomotion::Angle(pitch);
    if (!std::isfinite(out.hand.x) || !std::isfinite(out.hand.y) ||
        !std::isfinite(out.hand.z)) return rejected("nonfinite-hand");
    g_motionPoseFailure[hand]="pose-ok";
    return true;
}

void __cdecl Detour_ShotgunEffectJoint(uint8_t* item,int32_t* point,int32_t joint) {
    if(PhysicalFlareSpawnPoint(item,point,joint)) return;
    using Fn=void (__cdecl*)(uint8_t*,int32_t*,int32_t);
    const auto original=g_hShotgunEffectJoint.Original<Fn>();
    if (g_boundDll && g_boundBase && point) {
        const auto& d=*g_boundDll;
        const uint32_t callers[4]={d.shotgunSmokeOriginReturn,d.shotgunSmokeDirectionReturn,
                                  d.shotgunSparkOriginReturn,d.shotgunSparkDirectionReturn};
        const uint64_t caller=reinterpret_cast<uint64_t>(_ReturnAddress())-g_boundBase;
        if (motiongun::IsShotgunEffectQuery(caller,callers,
                item && item==*Ptr<uint8_t*>(d.laraItem),
                *Ptr<int16_t>(d.lara+4),joint)) {
            GunPose gun{};
            if (BuildGunPose(1,gun) && motiongun::RetargetEffectPoint(point,gun.basis,gun.hand))
                return;
        }
    }
    original(item,point,joint);
}

void __cdecl Detour_DrawGunFlash(int32_t weapon,int32_t unused,int32_t joint) {
    const auto original=g_hDrawGunFlash.Original<Fn_DrawGunFlash>();
    const int hand=joint==13 ? 0 : joint==10 ? 1 : -1;
    if (hand<0 || !g_boundDll ||
        weapon!=*Ptr<int16_t>(g_boundDll->lara+4)) {
        original(weapon,unused,joint);
        return;
    }
    GunPose gun{};
    if (!BuildGunPose(hand,gun)) {
        original(weapon,unused,joint);
        return;
    }
    int32_t* matrix=*Ptr<int32_t*>(g_boundDll->phdMxptr);
    if (!matrix) {
        original(weapon,unused,joint);
        return;
    }
    int32_t saved[12];
    std::memcpy(saved,matrix,sizeof(saved));
    if (!motiongun::RetargetFlashMatrix(matrix,
            gun.basis,motiongun::Sub(gun.hand,gun.nativeHand))) {
        original(weapon,unused,joint);
        return;
    }
    original(weapon,unused,joint);
    std::memcpy(matrix,saved,sizeof(saved));
}

#include "ControllerBodyAnchor.inl"

float BodyPlacementHeading(const uint8_t* item) {
    if(CanFitAirborneBody(item)) {
        UpdateControllerBodyAnchor();
        return locomotion::Wrap(g_heading.base+(g_controllerBodyAnchor.valid ?
            (g_controllerBodyAnchor.heading.active ? g_controllerBodyAnchor.heading.target : g_controllerBodyAnchor.yaw) :
            VR().HeadYawRadians()));
    }
    return g_bodyFollower.valid ? g_bodyFollower.WorldYaw(g_heading.base) :
        locomotion::Radians(reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot);
}

locomotion::Vec BodyMeshOffset(const uint8_t* item) {
    if(!g_active || !g_scenePoseValid || !g_boundDll || !g_boundBase ||
       DrawingNativeShadow() || !item || item!=g_headingItem || !GroundBodyAvailable(item)) return {};
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    if(!CanFitStandingBody(item) && state!=3 && state!=9 && state!=15 && (state<25 || state>29)) return {};
    // Body Position: positive moves Lara's body forward under the view,
    // negative moves it back.
    const float cm=Cfg().firstPersonBodyForwardCm;
    if(!std::isfinite(cm) || cm==0) return {};
    const float heading=BodyPlacementHeading(item);
    return locomotion::Rotate({0,std::clamp(cm,-20.f,20.f)*.01f*LiveWorldUnitsPerMetre()},heading);
}

bool BodyVisualOffsetApplies(const uint8_t* item) {
    return g_active && g_scenePoseValid && g_boundDll && g_boundBase &&
        item && item==g_headingItem && item==*Ptr<uint8_t*>(g_boundDll->laraItem) &&
        ((CanFitStandingBody(item) && !UseLandingCamera(item)) || CanFitAirborneBody(item) ||
         g_bodyWallOffset.x!=0 || g_bodyWallOffset.z!=0);
}

// Climbing contacts remain native when collision retracts the camera. Ladders
// carry retraction in their reach-limited torso clearance; ledges use the
// fixed-hand body solve (or their native animation when full-body IK is off).
void ApplyBodyWallClearance(const uint8_t* item,locomotion::Vec offset) {
    g_bodyWallOffset=offset;
    if(item && IsLadder(item)) {
        g_ladderTorsoOffset=g_ladderTorsoOffset+offset;
        g_bodyWallOffset={};
    } else if(item && locomotion::IsLedgeArmsOnlyState(*reinterpret_cast<const int16_t*>(item+off::item_anim_state),BoundGame())) g_bodyWallOffset={};
}

locomotion::Vec BodyRenderOffset() {
    return g_bodyVisualOffset+g_bodyWallOffset;
}

// Classic DrawLara builds its origin separately from the HD joint palette.
// Match the specific Lara draw call as well as both item-position pointers;
// other item draws, shadows and native gameplay queries remain untouched.
struct ClassicBodyDll { uint32_t timestamp,setItemMatrix,drawReturns[4]; };
#include "ClassicBodyAddresses.inl"
const ClassicBodyDll* g_classicBodyDll=nullptr;
hook::InlineHook g_hClassicItemMatrix;
void BeginClassicLara(uint8_t* item);
// The native leaf also preserves R8 and XMM0-5. Optimized callers rely on
// that stronger contract (S_DrawPickup keeps its object id in R8).
extern "C" void ClassicItemMatrixBridge(const PHD_3DPOS*,const PHD_3DPOS*);
extern "C" void Detour_ClassicItemMatrix(const PHD_3DPOS* previous,const PHD_3DPOS* current,uintptr_t caller) {
    const auto original=g_hClassicItemMatrix.Original<void (__cdecl*)(const PHD_3DPOS*,const PHD_3DPOS*)>();
    auto* item=g_headingItem;
    bool laraDraw=false;
    if(g_classicBodyDll) for(auto ret:g_classicBodyDll->drawReturns)
        if(ret && caller==g_boundBase+ret) laraDraw=true;
    if(g_classicBodyDll && g_boundBase && g_boundDll && g_active && g_scenePoseValid &&
       !RemasteredBodyRendering() && !DrawingNativeShadow() &&
       laraDraw &&
       item && item==*Ptr<uint8_t*>(g_boundDll->laraItem) &&
       previous==reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev) &&
       current==reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)) {
        // The solver places the whole skeleton itself, exactly as in HD.
        if(g_classicMeshDll && g_classicDrawScope) {
            original(previous,current);BeginClassicLara(item);return;
        }
        PHD_3DPOS renderPrevious{},renderCurrent{};
        const auto offset=(BodyVisualOffsetApplies(item) ? BodyRenderOffset() : locomotion::Vec{})+BodyMeshOffset(item);
        if(firstperson::ClassicBodyPositions(*previous,*current,offset,renderPrevious,renderCurrent)) {
            original(&renderPrevious,&renderCurrent);return;
        }
    }
    original(previous,current);
}
bool InstallClassicBody(const GameDllLayout& d,uint64_t base) {
    for(const auto& entry:kClassicBodyDlls) if(entry.timestamp==d.timestamp) {
        for(auto ret:entry.drawReturns) if(ret) {
            const auto* call=reinterpret_cast<const uint8_t*>(base+ret-5);
            int32_t delta=0;std::memcpy(&delta,call+1,4);
            if(call[0]!=0xe8 || int64_t(ret)+delta!=entry.setItemMatrix) return false;
        }
        constexpr uint8_t prologue[]={0x48,0x89,0x5c,0x24,0x08};
        if(!g_hClassicItemMatrix.Install(reinterpret_cast<void*>(base+entry.setItemMatrix),
            reinterpret_cast<void*>(&ClassicItemMatrixBridge),5,prologue,5,"ClassicBodyRenderOrigin")) return false;
        g_classicBodyDll=&entry;
        Log("firstperson: Classic Lara render centering ready (native R8/XMM preservation)");return true;
    }
    return false;
}

// The Classic skeleton supplies plain native joints. It must never be read
// through the skin mapping of whichever HD mesh was drawn last.
bool g_classicSolve=false;
bool g_solvedClassic=false; // renderer of the last eye-view body
int IKBones(const uint8_t* geom) {
    return g_classicSolve ? 0 : *reinterpret_cast<const int32_t*>(geom+28);
}
bool ReadIKBind(const uint8_t* obj,int count,int bones,const int32_t* mapping,
                const float* poses,int joint,motiongun::Frame& bind) {
    int pivot=-1;
    for(int i=0;i<count;++i) if((mapping ? mapping[i] : i)==joint) { pivot=i;break; }
    motiongun::Frame inverseBind{};
    if(bones>0 && pivot>=0) inverseBind=motiongun::HdInverseBind(motiongun::ReadRows(poses+pivot*12));
    else {
        // The canonical 15-joint bind remains available when a separate HD
        // body/hand mesh omits a joint from its own palette.
        const auto* p=reinterpret_cast<const float*>(obj+192)+joint*16;
        for(int row=0;row<3;++row) for(int col=0;col<3;++col) inverseBind.basis.r[row][col]=p[col*4+row];
        inverseBind.origin={p[12],p[13],p[14]};
    }
    return motiongun::Inverse(inverseBind,bind);
}
bool ReadIKJoint(const uint8_t* obj,const float* joints,int count,int bones,
                 const int32_t* mapping,const float* poses,int joint,motiongun::Frame& frame) {
    int pivot=-1;
    for(int i=0;i<count;++i) if((mapping ? mapping[i] : i)==joint) { pivot=i;break; }
    if(pivot<0) return false;
    motiongun::Frame bind{};
    if(!ReadIKBind(obj,count,bones,mapping,poses,joint,bind)) return false;
    frame=motiongun::Multiply(motiongun::ReadRows(joints+pivot*12),bind);
    motiongun::Frame inverse{};
    return motiongun::Inverse(frame,inverse);
}

bool FullBodyGripState(const uint8_t* item) {
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    return locomotion::IsLedgeArmsOnlyState(state,BoundGame());
}
bool FullBodyIKReady() {
    if(!Cfg().firstPersonFullBodyIK || ControllerTrackingBlockedReason() || !Gate()) return false;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if(NativeLandingAnimation(item)) return false;
    const int status=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
    if(!item || LaraWaterStatus()!=0 || *reinterpret_cast<const int16_t*>(item+off::item_hit_points)<=0) return false;
    if(!CanFitStandingBody(item) && !CanFitAirborneBody(item) && !CanSteerCrouch(item) && !FullBodyGripState(item)) return false;
    if(status==1 && !FullBodyGripState(item) && !CanSteerCrouch(item)) return false;
    if(status!=0 && status!=1 && !MotionWeaponSupported(CurrentMotionWeapon())) return false;
    return true;
}
bool IsNativeAirborneBodyState(const uint8_t* item) {
    return locomotion::IsJumpOrFallState(*reinterpret_cast<const int16_t*>(item+off::item_anim_state));
}
motiongun::Vec BodyPaletteCameraOrigin(uint8_t* item,const motiongun::Frame& head) {
    if(g_boundDll->w2vMatrix) {
        const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
        if(w[0] || w[5] || w[10]) return {float(w[3]),float(w[7]),float(w[11])};
    }
    return motiongun::Sub(NativeJointPoint(item,14),head.origin);
}
// Translate the complete native jump palette before hand IK. Read the real
// pelvis and render camera so animation root offsets, partial turns and both
// stereo eyes share one footprint. No joint rotation or height is changed.
bool FitAirborneBodyPalette(uint8_t* item,float* joints,int count) {
    if(!CanFitAirborneBody(item) || !g_scenePoseValid || DrawingNativeShadow() ||
       !joints || count<15 || count>32) return false;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    motiongun::Frame pelvis{},head{};
    if(!ReadIKJoint(obj,joints,count,bones,mapping,poses,0,pelvis) ||
       !ReadIKJoint(obj,joints,count,bones,mapping,poses,14,head)) return false;
    const auto camera=BodyPaletteCameraOrigin(item,head);
    locomotion::Vec view{};BodyRenderTrackingOffset(view.x,view.z);
    view=locomotion::Rotate(view,g_heading.base)*LiveWorldUnitsPerMetre();
    const auto anchor=locomotion::Rotate(g_groundEye.bodyLocal,BodyPlacementHeading(item));
    stabilization::OffsetBodyPalette(joints,count,{
        g_scenePose.x_pos+view.x-anchor.x-camera.x-pelvis.origin.x,
        g_scenePose.z_pos+view.z-anchor.z-camera.z-pelvis.origin.z});
    return true;
}

motiongun::Vec FixedBodyPlacement(uint8_t* item,motiongun::Vec pelvis,motiongun::Vec camera) {
    if(!g_active || !g_scenePoseValid || DrawingNativeShadow() ||
       !Cfg().firstPersonMovementStabilization || !g_groundEye.valid || !CanFitStandingBody(item)) return {};
    const float heading=g_bodyFollower.valid ? g_bodyFollower.WorldYaw(g_heading.base) :
        locomotion::Radians(reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot);
    const auto anchor=locomotion::Rotate(g_groundEye.bodyLocal,heading);
    locomotion::Vec view{};BodyRenderTrackingOffset(view.x,view.z);
    view=locomotion::Rotate(view,g_heading.base)*LiveWorldUnitsPerMetre();
    // Cancel horizontal animation/root settling before the user's offset and
    // hand IK. The stable eye carries intentional travel, turns and roomscale.
    return {g_scenePose.x_pos+view.x-anchor.x-camera.x-pelvis.x,0,
            g_scenePose.z_pos+view.z-anchor.z-camera.z-pelvis.z};
}

void TraceArmGlance(uint8_t* item,const float* joints,int count,int pass) {
    if(!Cfg().firstPersonDriftLog || !g_bodySkinScope || count<15 || count>32 ||
       (pass!=0 && pass!=2) ||
       (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)!=0x49) return;
    using namespace motiongun;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return;
    const float units=LiveWorldUnitsPerMetre();if(units<=1) return;
    struct Sample {
        bool valid=false;const uint8_t* item=nullptr;int status=0,weapon=0,count=0,pivot=0;
        uint64_t serial=0,since=0,last=0;
        Frame arm[3]{},torso{},controller{},head{};
        float peak[10]{};unsigned frames=0;
    };
    static Sample samples[2][2];
    const auto angle=[](const Basis& a,const Basis& b) {
        const auto q=firstperson::RotationProduct(firstperson::RotationOf(a),
            firstperson::RotationInverse(firstperson::RotationOf(b)));
        return 114.59156f*std::atan2(firstperson::Length(q.v),std::fabs(q.w));
    };
    const auto now=GetTickCount64(),serial=VR().PoseSerial();
    const int status=*Ptr<int16_t>(g_boundDll->lara+2),weapon=CurrentMotionWeapon();
    for(int hand=0;hand<2;++hand) {
        Frame arm[3]{},torso{};bool complete=true;
        for(int j=0;j<2;++j) complete=ReadIKJoint(obj,joints,count,bones,mapping,poses,(hand ? 8 : 11)+j,arm[j]) && complete;
        const int pivot=ReadIKJoint(obj,joints,count,bones,mapping,poses,hand ? 10 : 13,arm[2]) ? 2 : 1;
        vr::HmdMatrix34_t controller{},head{};
        if(!complete || !ReadIKJoint(obj,joints,count,bones,mapping,poses,7,torso) ||
           !VR().ControllerPose(hand,controller) || !VR().HeadPose(head)) continue;
        const Vec wrist=arm[pivot].origin;
        for(auto& joint:arm) joint.origin=Scale(Sub(joint.origin,wrist),1000.f/units);
        torso.origin=Scale(Sub(torso.origin,wrist),1000.f/units);
        const Frame tracked=ReadRows(&controller.m[0][0]),hmd=ReadRows(&head.m[0][0]);
        auto& s=samples[pass==2 ? 1 : 0][hand];
        if(!s.valid || s.item!=item || s.status!=status || s.weapon!=weapon || s.count!=count || s.pivot!=pivot ||
           serial<s.serial || now-s.last>250) {
            s={};s.valid=true;s.item=item;s.status=status;s.weapon=weapon;s.count=count;s.pivot=pivot;s.since=now;
        } else if(serial==s.serial) {
            for(int j=0;j<2;++j) s.peak[9]=std::max(s.peak[9],firstperson::Length(Sub(arm[j].origin,s.arm[j].origin)));
            continue;
        } else {
            const float values[]={1000*firstperson::Length(Sub(tracked.origin,s.controller.origin)),
                angle(tracked.basis,s.controller.basis),angle(hmd.basis,s.head.basis),
                firstperson::Length(Sub(arm[0].origin,s.arm[0].origin)),
                firstperson::Length(Sub(arm[1].origin,s.arm[1].origin)),
                angle(arm[0].basis,s.arm[0].basis),angle(arm[1].basis,s.arm[1].basis),
                firstperson::Length(Sub(torso.origin,s.torso.origin)),angle(torso.basis,s.torso.basis)};
            for(int i=0;i<9;++i) s.peak[i]=std::max(s.peak[i],values[i]);
            ++s.frames;
        }
        s.serial=serial;s.last=now;s.controller=tracked;s.head=hmd;s.torso=torso;
        for(int j=0;j<3;++j) s.arm[j]=arm[j];
        if(now-s.since>=500) {
            LogF("arm-glance: t=%llu pose=%llu hand=%d pass=%d status=%d gun=%d joints=%d pivot=%s frames=%u head-step=%.3fdeg controller-step=(%.3fmm,%.3fdeg) arm-relative-step=(%.3f,%.3f)mm arm-turn=(%.3f,%.3f)deg torso-relative-step=(%.3fmm,%.3fdeg) redraw=%.3fmm",
                now,serial,hand,pass,status,weapon,count,pivot==2 ? "wrist" : "elbow",s.frames,s.peak[2],s.peak[0],s.peak[1],s.peak[3],s.peak[4],s.peak[5],s.peak[6],s.peak[7],s.peak[8],s.peak[9]);
            s.since=now;s.frames=0;for(float& value:s.peak) value=0;
        }
    }
}

bool PistolBodyPoseMatches(const uint8_t* item,int pass) {
    if(!g_boundDll || !g_boundBase) return false;
    const int status=*Ptr<int16_t>(g_boundDll->lara+2);
    return (MotionReady() || (SidearmWeapon() && (status==2 || status==3 || g_pistolAnimation.blending))) && g_pistolArmPose.valid &&
        g_pistolArmPose.item==item && g_pistolArmPose.weapon==CurrentMotionWeapon() && g_pistolArmPose.game==(g_boundDll->module[4]-L'1') &&
        g_pistolArmPose.pass==pass && g_pistolArmPose.serial==VR().PoseSerial() &&
        g_pistolArmPose.fraction==*Ptr<int32_t>(g_boundDll->frameFrac);
}

bool PistolBodyArmPose(uint8_t* item,float* joints,int count,int pass,bool capture) {
    using namespace motiongun;
    if(!g_boundDll || !g_boundBase) return false;
    const int status=*Ptr<int16_t>(g_boundDll->lara+2);
    if((!MotionReady() && !(SidearmWeapon() && (status==2 || status==3 || g_pistolAnimation.blending))) || count<15 || count>32) return false;
    const int fraction=*Ptr<int32_t>(g_boundDll->frameFrac);
    if(capture) {
        // Solvers publish the complete chains, including joints omitted from
        // the visible body mesh (e.g. wrists owned by separate pistol meshes).
        if(!g_pistolArmSolveReady) return false;
        g_pistolArmPose.item=item;g_pistolArmPose.game=(g_boundDll->module[4]-L'1');
        g_pistolArmPose.pass=pass;g_pistolArmPose.fraction=fraction;g_pistolArmPose.weapon=CurrentMotionWeapon();
        g_pistolArmPose.serial=VR().PoseSerial();g_pistolArmPose.valid=true;
        return true;
    }
    if(!PistolBodyPoseMatches(item,pass)) return false;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    // Rebind the body's solved joint frames into this attachment's own mesh.
    // Never copy skin matrices between meshes with different inverse binds.
    Frame result[32]{};bool found=false;
    for(int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        if(joint<8 || joint>13) continue;
        Frame bind{},inverse{};
        if(bones>0) {
            inverse=HdInverseBind(ReadRows(poses+i*12));
            if(!Inverse(inverse,bind)) return false;
        } else if(!ReadIKBind(obj,count,bones,mapping,poses,joint,bind) || !Inverse(bind,inverse)) return false;
        result[i]=Multiply(g_pistolArmPose.joint[joint-8],inverse);
        if(!firstperson::Finite(result[i])) return false;
        found=true;
    }
    if(!found) return false;
    for(int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        if(joint>=8 && joint<=13) WriteRows(result[i],joints+i*12);
    }
    return true;
}

#include "PhysicalHolster.inl"
#include "HandInteraction.inl"

bool PrepareJumpArm(uint8_t* item,int hand,const motiongun::Frame& reference,motiongun::Frame (&chain)[3]) {
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const bool jumping=state==15 || state==28;
    if(*Ptr<int16_t>(g_boundDll->lara+2)!=0 || MotionReady() || FlareIKReady() ||
       !GroundBodyAvailable(item) || (!jumping && !CanWalk(item))) {
        g_jumpArms[hand].Reset();return true;
    }
    const bool mainBody=g_bodySkinScope &&
        (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49;
    // Store the unadjusted chain so changing the setting during a jump is
    // immediate and restoring zero cannot leave an old displacement cached.
    const auto offset=BodyMeshOffset(item);
    for(auto& joint:chain) joint.origin=Sub(joint.origin,{offset.x,0,offset.z});
    const bool result=g_jumpArms[hand].Apply(item,VR().PoseSerial(),TurnTime(),jumping,mainBody,reference,chain);
    for(auto& joint:chain) joint.origin=Add(joint.origin,{offset.x,0,offset.z});
    return result;
}

// Main body owns transition timing; attachments consume its published wrists.
bool BlendSidearmPose(uint8_t* item,motiongun::Frame (&pose)[15]) {
    if(!SidearmWeapon() || FullBodyGripState(item)) { g_pistolAnimation.Reset();return false; }
    if(!g_bodySkinScope || (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)!=0x49) return false;
    const int weapon=CurrentMotionWeapon();
    const bool physical=PhysicalHolsterOwnsWeapon();
    if(physical || g_sidearmAnimationWeapon!=weapon) g_pistolAnimation.Reset();
    g_sidearmAnimationWeapon=weapon;
    const int status=*Ptr<int16_t>(g_boundDll->lara+2);
    const bool wasBlending=g_pistolAnimation.blending;
    g_pistolAnimation.Apply(item,physical ? 0 : status,VR().PoseSerial(),TurnTime(),pose);
    return wasBlending || g_pistolAnimation.blending;
}

// Keep the calibrated visual size through native jump animation. This is a
// render-only similarity transform; no standing IK or foot planting runs here.
float AirborneBodyScale(const uint8_t* item) {
    if(!Cfg().firstPersonFullBodyIK || !CanFitAirborneBody(item)) return 1.f;
    if(Cfg().firstPersonBodyScale>0) return Cfg().firstPersonBodyScale;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    return g_bodySize.valid && g_bodySizeObject==object &&
        std::fabs(g_bodySize.units-LiveWorldUnitsPerMetre())<.01f ? g_bodySize.factor : 1.f;
}

bool BlendJumpBody(uint8_t* item,const void* model,motiongun::Frame (&pose)[15],motiongun::Vec camera,int mode,bool standing=false) {
    const bool mainBody=g_bodySkinScope &&
        (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49;
    if(!Cfg().firstPersonFullBodyIK || !Cfg().firstPersonMovementStabilization ||
       !g_groundEye.valid || (mode==0 && (!CanFitStandingBody(item) || FullBodyGripState(item)))) {
        if(mainBody) g_jumpBodyBlend.Reset();
        return true;
    }
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const float t=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256)/256.f;
    const motiongun::Frame reference{
        firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},g_heading.base)),
        {pose[0].origin.x,prev.y_pos+(pos.y_pos-prev.y_pos)*t-camera.y,pose[0].origin.z}};
    return g_jumpBodyBlend.Apply(model,VR().PoseSerial(),TurnTime(),mode,mainBody,reference,pose,standing);
}

bool FitAirborneVisualBody(uint8_t* item,float* joints,int count) {
    using namespace motiongun;
    if(!CanFitAirborneBody(item) || DrawingNativeShadow()) return false;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    const float size=AirborneBodyScale(item);
    const bool measured=g_torsoSurface.valid && g_torsoSurface.owner==obj;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    // Vertical takeoff/ascent/descent can bow the collar toward the eye too.
    // Share the forward-jump torso reference; grounded compression stays on
    // the existing standing solver and hand/leg animation remains independent.
    const bool uprightJumpReference=(state==3 || state==9 || state==15 || state==28) && g_groundTorso.valid && g_groundTorso.owner==obj &&
        std::fabs(g_groundTorso.units-LiveWorldUnitsPerMetre())<.01f;
    Frame native[15]{},posed[15]{},bind[15]{},correction[15]{};
    for(int j=0;j<15;++j) {
        if(!ReadIKJoint(obj,joints,count,bones,mapping,poses,j,native[j]) ||
           !ReadIKBind(obj,count,bones,mapping,poses,j,bind[j])) return false;
    }
    const Vec camera=BodyPaletteCameraOrigin(item,native[14]);
    const auto& current=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& previous=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const float fraction=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256)/256.f;
    // Scale around Lara's interpolated collision root, never a swinging foot
    // or the headset. Native takeoff/flight/tuck motion stays proportional.
    const Vec pivot{native[0].origin.x,previous.y_pos+(current.y_pos-previous.y_pos)*fraction-camera.y,native[0].origin.z};
    const auto offset=BodyMeshOffset(item);const Vec meshOffset{offset.x,0,offset.z};
    for(int j=0;j<15;++j) {
        posed[j]=native[j];posed[j].origin=Add(Add(pivot,Scale(Sub(native[j].origin,pivot),size)),meshOffset);
        for(auto& row:posed[j].basis.r) for(auto& value:row) value*=size;
    }
    if(uprightJumpReference) {
        const float nativeYaw=locomotion::Radians(previous.y_rot)+firstperson::BodyAngle(
            locomotion::Radians(current.y_rot)-locomotion::Radians(previous.y_rot))*fraction;
        const auto yaw=firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},nativeYaw));
        if(!g_groundTorso.HoldForwardJump(obj,posed,yaw,LiveWorldUnitsPerMetre())) return false;
    }
    const float units=LiveWorldUnitsPerMetre();
    locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
    view=locomotion::Rotate(view,g_heading.base)*units;
    const Vec eye{g_scenePose.x_pos+view.x,g_scenePose.y_pos+VR().FirstPersonVerticalOffset()*units,g_scenePose.z_pos+view.z};
    const bool mainBody=g_bodySkinScope && (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49;
    if(!BlendJumpBody(item,obj,posed,camera,1)) return false;
    if(measured) {
        if(!g_torsoClearance.Apply(obj,posed,bind,Sub(eye,camera),BodyPlacementHeading(item),units,
            VR().PoseSerial(),TurnTime(),mainBody,&g_torsoSurface)) return false;
    } else if(mainBody) g_torsoClearance.Reset();
    for(int j=0;j<15;++j) {
        // Arm-only IK adds the user offset after this helper. Avoid applying
        // it twice while still evaluating clearance at the final mesh position.
        posed[j].origin=Sub(posed[j].origin,meshOffset);
        Frame inverse{};if(!Inverse(native[j],inverse)) return false;
        correction[j]=Multiply(posed[j],inverse);
        if(!firstperson::Finite(correction[j])) return false;
    }
    for(int i=0;i<count;++i) {
        const int j=mapping ? mapping[i] : i;
        if(j>=0 && j<15) WriteRows(Multiply(correction[j],ReadRows(joints+i*12)),joints+i*12);
    }
    return true;
}

float VisualBodyPostureDrop(uint8_t* item) {
    const float stanceDrop=Cfg().firstPersonMovementStabilization && g_groundEye.valid &&
        g_stanceEye.valid && !g_physicalCrouchCamera ?
        std::max(0.f,g_stanceEye.height-g_groundEye.local.y)/LiveWorldUnitsPerMetre() : 0.f;
    const float drop=VR().FirstPersonPostureDrop()+stanceDrop+g_landingDip.Metres(TurnTime());

    // Native fall landings retain the physical posture input used before the
    // planted-glance compensation; the camera and full-body solver dip together.
    if(UseLandingCamera(item) || !Cfg().firstPersonMovementStabilization || !g_groundTorso.valid ||
       !CanFitStandingBody(item) || !HasControllerBodyAnchor()) return drop;
    const float units=LiveWorldUnitsPerMetre();
    if(units<=1 || std::fabs(g_groundTorso.units-units)>.01f) return drop;
    // The upright fit supplies this length once; never derive it from the
    // currently bent pelvis (that would feed the correction back into itself).
    // PostureDrop already removes the eye's own 8 cm vertical neck offset.
    const float hipToNeck=std::clamp(g_groundTorso.hipBelowEye/units-.08f,.45f,.95f);
    const float lean=std::hypot(g_controllerBodyAnchor.offset.x,g_controllerBodyAnchor.offset.z);
    return firstperson::PlantedPostureDrop(drop,lean,hipToNeck);
}

// Native impact/recovery owns every joint. Keep only the calibrated uniform
// visual size and user placement; no controller targets or limb solver run.
bool FitNativeLandingBody(uint8_t* item,float* joints,int count) {
    using namespace motiongun;
    if(!joints || count<15 || count>32) return false;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    Frame hip{},left{},right{};
    if(!ReadIKJoint(obj,joints,count,bones,mapping,poses,0,hip) ||
       !ReadIKJoint(obj,joints,count,bones,mapping,poses,3,left) ||
       !ReadIKJoint(obj,joints,count,bones,mapping,poses,6,right)) return false;
    const float size=!Cfg().firstPersonFullBodyIK ? 1.f : Cfg().firstPersonBodyScale>0 ? Cfg().firstPersonBodyScale :
        g_bodySize.valid && g_bodySizeObject==object && std::fabs(g_bodySize.units-LiveWorldUnitsPerMetre())<.01f ? g_bodySize.factor : 1.f;
    const Vec pivot{hip.origin.x,std::max(left.origin.y,right.origin.y),hip.origin.z};
    const auto offset=BodyMeshOffset(item);
    // Keep the facing the body had in the air and will have standing (the
    // view/controller yaw), not Lara's native heading, which can lag the view
    // and leave the landing mesh slanted. The pose itself stays native.
    const float facing=locomotion::Wrap(g_heading.base+(g_controllerBodyAnchor.valid ? g_controllerBodyAnchor.yaw : VR().HeadYawRadians()));
    const float turn=locomotion::Wrap(facing-locomotion::Radians(reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot));
    const float tc=std::cos(turn),ts=std::sin(turn);
    const Basis yaw{{{tc,0,ts},{0,1,0},{-ts,0,tc}}};
    Frame change{yaw,Add(Sub(pivot,Transform(yaw,Scale(pivot,size))),Transform(yaw,Vec{offset.x,0,offset.z}))};
    for(auto& row:change.basis.r) for(auto& value:row) value*=size;
    float result[32*12]{};
    for(int j=0;j<count;++j) {
        const auto posed=Multiply(change,ReadRows(joints+j*12));
        if(!firstperson::Finite(posed)) return false;
        WriteRows(posed,result+j*12);
    }
    // Observe the authored impact pose so its exit can crossfade back to IK.
    // Native landing contacts and timing themselves remain authoritative.
    motiongun::Frame landingPose[15]{};
    bool haveLandingPose=true;
    for(int j=0;j<15;++j)
        haveLandingPose=ReadIKJoint(obj,result,count,bones,mapping,poses,j,landingPose[j]) && haveLandingPose;
    if(haveLandingPose) BlendJumpBody(item,obj,landingPose,BodyPaletteCameraOrigin(item,landingPose[14]),2);
    if(Cfg().firstPersonDriftLog && g_bodySkinScope &&
       (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49) {
        static uint64_t lastNativeLandingPose=UINT64_MAX;
        if(lastNativeLandingPose!=VR().PoseSerial()) {
            lastNativeLandingPose=VR().PoseSerial();
            Frame head{},torso{};
            if(ReadIKJoint(obj,joints,count,bones,mapping,poses,14,head) &&
               ReadIKJoint(obj,result,count,bones,mapping,poses,7,torso)) {
                const float units=LiveWorldUnitsPerMetre();
                const float eye=g_scenePose.y_pos+VR().FirstPersonVerticalOffset()*units-BodyPaletteCameraOrigin(item,head).y;
                LogF("landing-native: pose=%llu anim=%d size=%.3f above-collar=%.2fcm IK=off",
                    static_cast<unsigned long long>(VR().PoseSerial()),
                    *reinterpret_cast<const int16_t*>(item+off::item_anim_number),size,
                    g_torsoSurface.valid && g_torsoSurface.owner==obj ? (g_torsoSurface.TopY(torso)-eye)*100/units : -1.f);
            }
        }
    }
    std::memcpy(joints,result,count*12*sizeof(float));
    return true;
}

void UpdateLandingIKState(bool nativeLanding) {
    if(g_bodyLanding==nativeLanding) return;
    // Re-seed transient pose inference at BOTH boundaries. Do not recenter
    // tracking or discard standing height, body size or roomscale inference.
    g_bodyFollower.Reset();g_torsoPose.Reset();g_torsoClearance.Reset();g_groundGait.Reset();
    for(auto& arm:g_jumpArms) arm.Reset();
    for(auto& arm:g_traversalArms) arm.Reset();
    g_pistolRoll={};g_pistolArmPose.valid=false;g_pistolArmSolveReady=false;
    g_pistolAnimation.Reset();
    g_bodyLanding=nativeLanding;
}

struct { FootPose pose[2]{};uint64_t tick=0; } g_drawnFeet;
bool ApplyFullBodyIK(uint8_t* item,float* joints,int count) {
    using namespace motiongun;
    const bool cannedLanding=NativeLandingAnimation(item);
    UpdateLandingIKState(cannedLanding);
    if(cannedLanding) return FitNativeLandingBody(item,joints,count);
    // Calibrated airborne torso fitting needs the HMD, not two valid hands.
    // Losing a controller (or entering hands-busy reach) must not replace the
    // fitted torso with native size or switch its near-eye trim to 20 cm.
    const bool airborneFit=Cfg().firstPersonFullBodyIK && !ControllerTrackingBlockedReason() && Gate() &&
        CanFitAirborneBody(item);
    if(!FullBodyIKReady() && !airborneFit) {
        g_jumpBodyBlend.Reset();
        g_torsoClearance.Reset();
        g_bodyFollower.Reset();g_torsoPose.Reset();g_groundGait.Reset();g_bodyLanding=false; // Arm-only fallback owns its animation blend.
        return false;
    }
    if(count<15 || count>32) return false;
    const bool preparingJump=StandingJumpPreparation(item);
    if(IsNativeAirborneBodyState(item) && !preparingJump) {
        // Keep native jump articulation and the calibrated visual size.
        // Clearance only bends the upper torso; arm-only IK reconnects the
        // shoulders to exact controller wrists after this visual correction.
        if(!FitAirborneVisualBody(item,joints,count)) g_torsoClearance.Reset();
        g_bodyFollower.Reset();g_torsoPose.Reset();g_groundGait.Reset();g_bodyLanding=false; // Arm-only fallback owns its animation blend.
        return false;
    }
    const bool landing=UseLandingCamera(item);

    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    Frame original[15]{},native[15]{},posed[15]{},correction[15]{},bind[15]{};
    float pistolBodyScale=1.f;
    const auto offset=BodyRenderOffset();
    const Vec fit=BodyVisualOffsetApplies(item) ? Vec{offset.x,0,offset.z} : Vec{};
    Frame paletteHead{};
    if(!ReadIKJoint(obj,joints,count,bones,mapping,poses,14,paletteHead)) return false;
    paletteHead.origin=Sub(paletteHead.origin,fit);
    const Vec paletteCamera=BodyPaletteCameraOrigin(item,paletteHead);
    for(int joint=0;joint<15;++joint) {
        if(!ReadIKJoint(obj,joints,count,bones,mapping,poses,joint,original[joint])) {
            // Separate pistol meshes own the wrists in some HD outfits.
            // Recover their native frames so the body can still publish a
            // complete fitted skeleton and blend authored draw animations.
            if(joint!=10 && joint!=13) return false;
            const auto* a=reinterpret_cast<const int32_t*>(item+off::item_joints_prev+joint*48);
            const auto* b=reinterpret_cast<const int32_t*>(item+off::item_joints_cur+joint*48);
            const int fraction=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256);
            for(int r=0;r<3;++r) for(int c=0;c<3;++c)
                original[joint].basis.r[r][c]=Lerp(a[r*4+c],b[r*4+c],fraction)/16384.f;
            original[joint].origin=Add(Sub(NativeJointPoint(item,joint),paletteCamera),fit);
        }
        if(!ReadIKBind(obj,count,bones,mapping,poses,joint,bind[joint])) return false;
        native[joint]=original[joint];native[joint].origin=Sub(native[joint].origin,fit);
    }
    // Shotgun: the quiet authored left arm while the recoil/pump clip plays.
    Frame shotgunRight=native[10];
    UseShotgunRestArm(0,obj,native[7],native+11,&shotgunRight);
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const auto& current=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& previous=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const float fraction=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256)/256.f;
    const float nativeHeading=locomotion::Radians(previous.y_rot)+locomotion::Wrap(locomotion::Radians(current.y_rot)-locomotion::Radians(previous.y_rot))*fraction;
    const Vec simulationRoot{previous.x_pos+(current.x_pos-previous.x_pos)*fraction,
        previous.y_pos+(current.y_pos-previous.y_pos)*fraction,previous.z_pos+(current.z_pos-previous.z_pos)*fraction};
    const bool mainBody=g_bodySkinScope &&
        (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49;
    const Vec cameraOffset=BodyPaletteCameraOrigin(item,native[14]);
    if(mainBody && (g_groundGaitObject!=object || !g_bodyFollower.valid)) {
        g_groundGait.Reset();g_groundGaitObject=object;
    }
    if(!CanFitStandingBody(item) || preparingJump || landing || !Cfg().firstPersonMovementStabilization) {
        if(mainBody) g_groundGait.Reset();
    } else {
        const Frame gaitRoot{firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},nativeHeading)),
                             Sub(simulationRoot,cameraOffset)};
        const bool sideBack=state==5 || state==16 || state==21 || state==22;
        if(!g_groundGait.Apply(native,gaitRoot,sideBack,mainBody,(MotionReady() || UnarmedIKReady()) && !SidearmAnimationActive(),
                              {std::sin(nativeHeading),0,std::cos(nativeHeading)})) return false;
    }
    const int anchorJoint=Cfg().firstPersonJoint;
    if(anchorJoint<0 || anchorJoint>=15) return false;
    const bool ordinaryLanding=OrdinaryJumpLanding(item);
    const Frame landingRoot{firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},nativeHeading)),
                            Sub(simulationRoot,cameraOffset)};
    const bool nativeLanding=locomotion::IsLandingAnimation(state,
        *reinterpret_cast<const int16_t*>(item+off::item_anim_number));
    if(mainBody && !nativeLanding && !preparingJump && CanFitStandingBody(item)) {
        if(g_jumpBodyObject!=object) g_jumpBodyReference.Reset();
        g_jumpBodyObject=object;
        if(!g_jumpBodyReference.Apply(native,landingRoot,false,true,true,
                                      {std::sin(nativeHeading),0,std::cos(nativeHeading)})) return false;
    } else if((ordinaryLanding || preparingJump) && g_jumpBodyObject==object && g_jumpBodyReference.valid) {
        // Retain native feet and equip arms, but remove the landing torso
        // squat before applying this frame's actual headset/controller pose.
        if(!g_jumpBodyReference.Apply(native,landingRoot,true,false,(MotionReady() || UnarmedIKReady()) && !SidearmAnimationActive(),
                                      {std::sin(nativeHeading),0,std::cos(nativeHeading)})) return false;
    }
    Vec anchorInPalette=Transform(native[anchorJoint],{float(Cfg().firstPersonAnchorX),float(Cfg().firstPersonAnchorY),
        float(locomotion::FirstPersonAnchorZ(state,Cfg().firstPersonAnchorZ,Cfg().firstPersonInteractionAnchorZ,BoundGame()))});
    // Share the camera's landing eye reference with posture reconstruction.
    // Otherwise the old pitched-forward offset raises the torso above the view.
    if(landing && Cfg().firstPersonMovementStabilization && anchorJoint==14)
        anchorInPalette.y=std::min(anchorInPalette.y,native[14].origin.y+std::min(0,Cfg().firstPersonAnchorY));
    const Vec anchor=Add(anchorInPalette,cameraOffset);
    const float scale=LiveWorldUnitsPerMetre();
    locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
    view=locomotion::Rotate(view,g_heading.base)*scale;
    const Vec eye{float(g_scenePose.x_pos)+view.x,float(g_scenePose.y_pos)+VR().FirstPersonVerticalOffset()*scale,
                  float(g_scenePose.z_pos)+view.z};
    Vec headDelta=Sub(eye,anchor);
    if(!firstperson::Finite({firstperson::IdentityBasis(),headDelta}) || firstperson::Length(headDelta)>4096) return false;
    const bool grip=FullBodyGripState(item) && !MotionReady();
    const float headYaw=locomotion::Wrap(g_heading.base+VR().HeadYawRadians());
    const Vec nativeRoot=Add(native[0].origin,cameraOffset);
    const bool moving=g_haveManualInput && !g_shifted && locomotion::Length(g_manualLocal)>.05f;
    float facing=headYaw;
    if(moving && !Cfg().firstPersonMoveWithHead) facing=std::atan2(g_manualWorld.x,g_manualWorld.z);
    // Forward controllers support the body's existing facing, independent of
    // gaze. Idle head turns should neither drag the chest nor redefine forward.
    bool handsForward=false;
    float r[2]{},d[2]{},f[2]{},headR=0,headF=0;
    VR().FirstPersonViewOffset(headR,headF);
    const bool turnHandsTracked=VR().FirstPersonControllerOffset(0,r[0],d[0],f[0]) &&
        VR().FirstPersonControllerOffset(1,r[1],d[1],f[1]);
    UpdateControllerBodyAnchor();
    const float physicalTurn=turnHandsTracked && !grip && Cfg().firstPersonBodyHandYawWeight>0 ?
        g_controllerBodyAnchor.turnOutput : 0.f;
    if(turnHandsTracked) {
        const Vec leftHint=motiongun::HandInWorld({},r[0]-headR,0,f[0]-headF,g_heading.base,1);
        const Vec rightHint=motiongun::HandInWorld({},r[1]-headR,0,f[1]-headF,g_heading.base,1);
        const Vec handHint=Scale(Add(leftHint,rightHint),.5f);
        const float bodyYaw=g_bodyFollower.valid ? g_bodyFollower.WorldYaw(g_heading.base) : nativeHeading;
        const float headDrop=VR().FirstPersonHeightDrop();
        vr::HmdMatrix34_t leftPose{},rightPose{};
        const float handHeightLimit=g_bodyFollower.supportedHands ? .6f : .5f;
        if(Cfg().firstPersonBodyHandYawWeight>0 && d[0]-headDrop<handHeightLimit && d[1]-headDrop<handHeightLimit &&
           VR().ControllerPose(0,leftPose) && VR().ControllerPose(1,rightPose)) {
            const auto leftBasis=ControllerBasis(leftPose.m,g_heading.base);
            const auto rightBasis=ControllerBasis(rightPose.m,g_heading.base);
            handsForward=firstperson::HandsSupportFacing(leftHint,rightHint,
                Transform(leftBasis,{0,0,1}),Transform(rightBasis,{0,0,1}),bodyYaw,g_bodyFollower.supportedHands);
            if(moving && handsForward)
                facing=locomotion::Wrap(facing+std::clamp(locomotion::Wrap(std::atan2(handHint.x,handHint.z)-facing),-.35f,.35f)*Cfg().firstPersonBodyHandYawWeight);
        }
    }
    // Collision retraction belongs to the shared eye/body frame, not the
    // inferred physical step. Apply it immediately once to the whole body.
    const Vec wallShift{g_bodyWallOffset.x,0,g_bodyWallOffset.z};
    locomotion::Vec bodyView{};BodyRenderTrackingOffset(bodyView.x,bodyView.z);
    bodyView=locomotion::Rotate(bodyView,g_heading.base)*scale;
    const Vec postureEye{g_scenePose.x_pos+bodyView.x,eye.y,g_scenePose.z_pos+bodyView.z};
    const Vec physicalEye=Sub(postureEye,wallShift);
    Vec followerGoal=Sub(Add(nativeRoot,headDelta),wallShift),followerNative=nativeRoot;
    if(Cfg().firstPersonMovementStabilization && g_groundEye.valid) {
        // Center the standing footprint under the eye in the BODY's facing.
        // Keeping this offset in artificial yaw leaves the hips on the old
        // side of the eye when the player physically turns around.
        // This goal is transported by BodyFollower::Update below along with
        // its cached footprint, so use the follower's cached frame here.
        const float bodyYaw=g_bodyFollower.valid ? g_bodyFollower.WorldYaw(g_heading.base) : nativeHeading;
        const auto standingOffset=locomotion::Rotate(g_groundEye.bodyLocal,bodyYaw);
        followerGoal={physicalEye.x-standingOffset.x,simulationRoot.y,physicalEye.z-standingOffset.z};
        followerNative=simulationRoot;
    }
    if(grip) g_bodyFollower.Reset();
    else g_bodyFollower.Update(VR().PoseSerial(),TurnTime(),g_heading.base,
        (BodyControllersStationary() || g_controllerBodyAnchor.valid) ? locomotion::Wrap(g_heading.base+g_controllerBodyAnchor.yaw) : headYaw,facing,
        Scale(followerGoal,1/scale),Scale(followerNative,1/scale),moving,BodyFollowSettings(),Scale(physicalEye,1/scale),handsForward,
        Cfg().firstPersonMovementStabilization && g_groundEye.valid,physicalTurn,BodyControllersStationary(),g_controllerBodyAnchor.valid,
        g_controllerBodyAnchor.heading.active && Cfg().firstPersonBodyHandYawWeight>0 ?
            locomotion::Wrap(g_heading.base+g_controllerBodyAnchor.heading.target) : NAN,g_controllerBodyAnchor.rotating,g_controllerBodyAnchor.valid);
    const float heading=grip || !g_bodyFollower.valid ? nativeHeading : g_bodyFollower.yaw;
    const Basis body{{{std::cos(heading),0,std::sin(heading)},{0,1,0},{-std::sin(heading),0,std::cos(heading)}}};
    Frame inverseBody{};Inverse({body,{}},inverseBody);
    vr::HmdMatrix34_t head{};if(!VR().HeadPose(head)) return false;
    const Basis headRotation=Multiply(ControllerBasis(head.m,g_heading.base),inverseBody.basis);
    const Vec forward{std::sin(heading),0,std::cos(heading)};
    // Physical walking leaves native Lara in STOP. Add only inferred leg
    // motion; never ask native walking animation to move the root or camera.
    const float roomscaleGait=Cfg().firstPersonRoomscaleMove && Cfg().firstPersonMovementStabilization &&
        state==2 && !moving && !grip && !preparingJump && !landing && !g_stanceEye.transition &&
        VisualBodyPostureDrop(item)<.12f ? g_bodyFollower.stepWeight : 0.f;
    if(grip) {
        if(!firstperson::SolveBody(native,headDelta,headRotation,forward,scale,posed,true)) return false;
    } else {
        const int joint=Cfg().firstPersonJoint;
        if(joint<0 || joint>=15) return false;
        // Eye, anchor and controller targets all use this render camera frame.
        // Do not mix gameplay integer joint queries into visual placement.
        if(joint==14 && g_bodyFollower.valid) {
            if(mainBody && (g_bodySizeObject!=object ||
               (g_bodySize.valid && std::fabs(g_bodySize.units-scale)>.01f))) {
                g_bodySize.Reset();g_bodySizeObject=object;g_groundTorso.Reset();g_bodySizeProvisional=false;
            }
            // Until this session's fit lands, draw with the previous fit for
            // the same model and world scale instead of native size.
            if(mainBody && !g_bodySize.valid && g_bodySizePrevious.valid &&
               g_bodySizePreviousObject==object && std::fabs(g_bodySizePrevious.units-scale)<=.01f) {
                g_bodySize=g_bodySizePrevious;g_bodySizeProvisional=true;
            }
            // Remove only physical height displacement from the eye. The
            // comfortable scene-camera height stays fixed during calibration.
            firstperson::BodySizeCalibration fresh;
            if(Cfg().firstPersonBodyScale==0 && (!g_bodySize.valid || g_bodySizeProvisional) && mainBody && state==2 &&
               !g_autoBodyCalibration.pending && !g_mountBodyTransition.active &&
               CanWalk(item) && !UseLandingCamera(item) && !g_stanceEye.transition &&
               LevelGazeNow() && std::fabs(VR().FirstPersonHeightDrop())<.06f &&
               fresh.Capture(native,anchorInPalette,
                   anchorInPalette.y+headDelta.y-VR().FirstPersonVerticalOffset()*scale,scale)) {
                g_bodySize=fresh;g_bodySizeProvisional=false;
                g_torsoPose.Reset();g_groundTorso.Reset();
                LogF("firstperson: standing body scale=%.3f (eye/floor fit; fixed until recenter or model change)",g_bodySize.factor);
            }
            if(mainBody && Cfg().firstPersonBodyScale==0 && g_bodySize.valid && !g_bodySize.torsoFitted &&
               g_torsoSurface.valid && g_torsoSurface.owner==obj && state==2 && CanWalk(item) &&
               !UseLandingCamera(item) && !g_autoBodyCalibration.pending && !g_stanceEye.transition &&
               LevelGazeNow() && std::fabs(VR().FirstPersonHeightDrop())<.06f &&
               g_bodySize.FitTorso(native,g_torsoSurface.low,g_torsoSurface.high,
                   eye.y-cameraOffset.y-VR().FirstPersonVerticalOffset()*scale)) {
                g_torsoPose.Reset();g_groundTorso.Reset();g_torsoClearance.Reset();
                LogF("firstperson: upright torso fit scale=%.3f fixed eye reserve=%.1fcm",
                    g_bodySize.factor,g_bodySize.eyeGap*100/scale);
            }
            const float bodyScale=Cfg().firstPersonBodyScale>0 ? Cfg().firstPersonBodyScale :
                g_bodySize.valid ? g_bodySize.factor : 1.f;
            pistolBodyScale=bodyScale;
            Frame sized[15]{};firstperson::ScaleBody(native,bodyScale,sized);
            Frame inverseHead{};Inverse(native[14],inverseHead);
            Vec sizedAnchor=Transform(sized[14],Transform(inverseHead,anchorInPalette));
            // Keep the automatic standing fit's eye-to-collar reserve in the
            // same landing reference used by the camera and supported body.
            if(landing && Cfg().firstPersonMovementStabilization && Cfg().firstPersonBodyScale==0 && g_bodySize.valid)
                sizedAnchor.y-=g_bodySize.eyeGap;
            // Preserve standing eye clearance above the actual pitched collar,
            // using the same native-pose reference as the landing camera.
            if(landing && Cfg().firstPersonMovementStabilization && anchorJoint==14 &&
               g_torsoSurface.valid && g_torsoSurface.owner==obj)
                sizedAnchor.y=std::min(sizedAnchor.y,g_torsoSurface.TopY(sized[7])-.25f*scale);
            Vec rootOffset=Add(Sub(Scale(g_bodyFollower.root,scale),nativeRoot),wallShift);rootOffset.y=0;
            const bool grounded=CanFitStandingBody(item) || CanUseCrouchCamera(item);
            const bool standing=ordinaryLanding || preparingJump || ((state==2 || state==12) && !UseLandingCamera(item));
            const float upright=standing ? firstperson::StandingPostureWeight(VisualBodyPostureDrop(item)) : 0;
            // The eyes lower around the neck while looking down. The standing
            // leg constraint already rejects this as crouch; moving and bent
            // poses must use the same posture height without moving the view.
            // Native impacts already contain their crouch and foot motion.
            // Exclude the standing chest reserve and added walking gait here;
            // keep hips/knees within the animated legs' support envelope.
            if(!firstperson::SolveFollowingBody(sized,sizedAnchor,Add(anchorInPalette,headDelta),
                locomotion::Wrap(heading-nativeHeading),headRotation,forward,scale,rootOffset,
                firstperson::BodyChestTwist(locomotion::Wrap(headYaw-heading),BodyControllersStationary() || g_bodyFollower.supportedHands),
                grounded,0,0,posed,upright,
                landing ? 0.f : (Cfg().firstPersonBodyScale==0 ? g_bodySize.eyeGap : 0.f)-
                std::max(0.f,VR().FirstPersonHeightDrop()-VisualBodyPostureDrop(item))*scale,landing ? Vec{} : Sub(postureEye,eye),landing)) return false;
        } else if(!firstperson::SolveBodyAtEye(native,joint,anchorInPalette,Add(anchorInPalette,headDelta),
            locomotion::Wrap(heading-nativeHeading),headRotation,forward,posed)) return false;
    }
    Frame filtered[15]{};
    for(int j=0;j<15;++j) { filtered[j]=posed[j];filtered[j].origin=Scale(posed[j].origin,1/scale); }
    const Basis referenceYaw=firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},g_heading.base));
    // Standing contacts follow intentional footprint travel and turns. The
    // follower already rejects subtle HMD motion; pinning this reference to
    // the simulation root would freeze a completed roomscale follow again.
    const Basis stanceYaw=firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},heading));
    const Vec stanceRoot=!grip && g_bodyFollower.valid ?
        Vec{g_bodyFollower.root.x*scale+wallShift.x,simulationRoot.y,g_bodyFollower.root.z*scale+wallShift.z} : simulationRoot;
    const Frame reference{stanceYaw,Scale(Sub(stanceRoot,cameraOffset),1/scale)};
    const Frame eyeReference{referenceYaw,Scale(Sub(eye,cameraOffset),1/scale)};
    const bool quiet=ordinaryLanding || preparingJump || ((state==2 || state==12) && !UseLandingCamera(item));
    const Vec animationRoot=Sub(simulationRoot,cameraOffset);
    const Vec contacts[2]={
        firstperson::YawVector(Scale(Sub(native[3].origin,animationRoot),1/scale),-nativeHeading),
        firstperson::YawVector(Scale(Sub(native[6].origin,animationRoot),1/scale),-nativeHeading)};
    const bool stanceChanging=g_stanceEye.transition && !CanUseCrouchCamera(item) && !g_physicalCrouchCamera;
    const bool plantedIdle=quiet && !stanceChanging;
    if(!g_torsoPose.Update(VR().PoseSerial(),TurnTime(),reference,eyeReference,plantedIdle,grip,filtered,forward,
        plantedIdle,VisualBodyPostureDrop(item),contacts,landing)) return false;

    for(int j=0;j<15;++j) { posed[j]=filtered[j];posed[j].origin=Scale(filtered[j].origin,scale); }
    if(!landing && Cfg().firstPersonMovementStabilization && g_groundEye.valid && CanFitStandingBody(item) &&
       !g_groundTorso.Apply(obj,posed,body,Sub(eye,cameraOffset),scale,VisualBodyPostureDrop(item),true)) return false;
    // Offset the visible body after posture filtering, before exact hand IK.
    // Camera, collision, calibration and the native physics palette stay fixed.
    const auto meshOffset=BodyMeshOffset(item);
    const auto placement=Add(FixedBodyPlacement(item,posed[0].origin,cameraOffset),{meshOffset.x,0,meshOffset.z});
    for(auto& joint:posed) joint.origin=Add(joint.origin,placement);
    if(!BlendJumpBody(item,obj,posed,cameraOffset,0,quiet)) return false;
    // Resolve torso/headset proximity after the configured body offset, while
    // the calibrated hips and planted feet are already final. Shoulders follow
    // the same rigid correction; exact tracked wrists are solved below.
    if(!grip && !landing && Cfg().firstPersonMovementStabilization && g_groundEye.valid && CanFitStandingBody(item)) {
        if(!g_torsoClearance.Apply(obj,posed,bind,Sub(eye,cameraOffset),heading,scale,
            VR().PoseSerial(),TurnTime(),mainBody,&g_torsoSurface,BodyControllersStationary() && !g_stanceEye.transition)) return false;
    } else if(mainBody) g_torsoClearance.Reset();
    const bool animatedSidearms=SidearmAnimationActive();
    Frame trackedBodyHands[2]{};
    if(!grip && !animatedSidearms) {
        for(int hand=0;hand<2;++hand) {
            motiongun::Basis controller{};
            if(!BuildControllerWrist(hand,trackedBodyHands[hand],controller)) return false;
            trackedBodyHands[hand].origin=Sub(trackedBodyHands[hand].origin,cameraOffset);
        }
        // Use the final, headset-cleared standing torso as the starting pose.
        // Native jumps, landings, climbing and holster animations keep their fit.
        if(!landing && !preparingJump && CanFitStandingBody(item)) {
            Frame arms[2][3]{};
            for(int hand=0;hand<2;++hand) {
                const int first=hand ? 8 : 11;
                for(int j=0;j<3;++j) arms[hand][j]=posed[first+j];
                const Frame armBind[3]={bind[first],bind[first+1],bind[first+2]};
                if(MotionReady() && CurrentMotionWeapon()==1 &&
                   !firstperson::PistolArmReference(posed[7],bind[7],armBind,pistolBodyScale,arms[hand])) return false;
            }
            firstperson::TorsoEnvelope envelope;
            bool haveEnvelope=true;
            if(g_torsoSurface.valid && g_torsoSurface.owner==obj) {
                envelope.centre=Scale(Add(g_torsoSurface.low,g_torsoSurface.high),.5f);
                envelope.radius=Scale(Sub(g_torsoSurface.high,g_torsoSurface.low),.5f);envelope.measured=true;
            } else haveEnvelope=envelope.Capture(bind);
            // Assistance is optional for unusual/partial model geometry. A
            // rejected fit leaves the pose intact and must not drop hand IK.
            if(haveEnvelope) firstperson::AssistTorsoReach(posed,arms,trackedBodyHands,scale,
                Cfg().firstPersonArmLengthPercent,envelope,Sub(eye,cameraOffset));
        }
    }
    if(mainBody && Cfg().firstPersonDriftLog) {
        static uint64_t nextPlacementTrace=0;
        const auto now=GetTickCount64();
        if(now>=nextPlacementTrace) {
            nextPlacementTrace=now+100;
            vr::HmdMatrix34_t h{},l{},r{};
            const bool ht=VR().HeadPose(h),lt=VR().ControllerPose(0,l),rt=VR().ControllerPose(1,r);
            LogF("body-placement: pose=%llu held=%d move=%d turn=%d tracking=%d state=%d yaw=%.4f posture=%.4f raw-posture=%.4f head=(%.4f,%.4f,%.4f) left=(%.4f,%.4f,%.4f) right=(%.4f,%.4f,%.4f) anchor=(%.4f,%.4f) scene=(%d,%d) hip=(%.3f,%.3f,%.3f) chest=(%.3f,%.3f,%.3f)",
                VR().PoseSerial(),g_controllerBodyAnchor.held,g_controllerBodyAnchor.translating,
                g_controllerBodyAnchor.rotating,int(ht)*4+int(lt)*2+int(rt),state,heading,VisualBodyPostureDrop(item),VR().FirstPersonPostureDrop(),
                h.m[0][3],h.m[1][3],h.m[2][3],l.m[0][3],l.m[1][3],l.m[2][3],r.m[0][3],r.m[1][3],r.m[2][3],
                g_controllerBodyAnchor.head.x,g_controllerBodyAnchor.head.z,g_scenePose.x_pos,g_scenePose.z_pos,
                posed[0].origin.x+cameraOffset.x,posed[0].origin.y+cameraOffset.y,posed[0].origin.z+cameraOffset.z,
                posed[7].origin.x+cameraOffset.x,posed[7].origin.y+cameraOffset.y,posed[7].origin.z+cameraOffset.z);
        }
    }
    static uint64_t nextStanceLog=0;
    if(g_bodySkinScope && Cfg().firstPersonDriftLog && GetTickCount64()>=nextStanceLog &&
       (*reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits)&0x49)==0x49) {
        nextStanceLog=GetTickCount64()+5000;
        const auto eyeInPalette=Sub(eye,cameraOffset);
        const auto hipLocal=firstperson::YawVector(Scale(Sub(posed[0].origin,eyeInPalette),100/scale),-heading);
        const auto chestLocal=firstperson::YawVector(Scale(Sub(posed[7].origin,eyeInPalette),100/scale),-heading);
        LogF("firstperson: fixed body state=%d offset=%.0fcm locked=%d hip=(%.2f,%.2f,%.2f)cm chest=(%.2f,%.2f,%.2f)cm",
            state,Cfg().firstPersonBodyForwardCm,g_groundTorso.valid,hipLocal.x,hipLocal.y,hipLocal.z,chestLocal.x,chestLocal.y,chestLocal.z);
        LogF("firstperson: body world held=%d hip=(%.2f,%.2f) chest=(%.2f,%.2f) anchor=(%.3f,%.3f)m",
            BodyControllersStationary(),posed[0].origin.x+cameraOffset.x,posed[0].origin.y+cameraOffset.y,posed[0].origin.z+cameraOffset.z,
            posed[7].origin.x+cameraOffset.x,posed[7].origin.z+cameraOffset.z,
            g_controllerBodyAnchor.offset.x,g_controllerBodyAnchor.offset.z);
        LogF("firstperson: torso clearance measured=%d bend=%.2fdeg before=%.3f after=%.3f (clear>=1)",
            g_torsoClearance.measured,g_torsoClearance.angle*57.2957795f,g_torsoClearance.before,g_torsoClearance.after);
        LogF("firstperson: body stance state=%d posture=%.3fm idle=%d recovery=%d hands=%d planted=%d follow=%.2f gait=%.2f knee-bend=(%.1f,%.1f)deg",
            state,VisualBodyPostureDrop(item),quiet,g_torsoPose.recovering,g_bodyFollower.supportedHands,g_torsoPose.planted,g_bodyFollower.stepWeight,
            roomscaleGait,
            firstperson::KneeBendDegrees(posed,1),firstperson::KneeBendDegrees(posed,4));
    }
    Frame reachReference[2][3]{};
    if(animatedSidearms) for(auto& arm:g_jumpArms) arm.Reset();
    if(animatedSidearms) for(auto& arm:g_traversalArms) arm.Reset();
    // Authored arms travel to/from the holsters on the stabilized body.
    for(int hand=0;!animatedSidearms && hand<2;++hand) {
        const int first=hand ? 8 : 11;
        Frame chain[3]={posed[first],posed[first+1],posed[first+2]},changes[3]{},target=native[first+2];
        if(!grip) {
            target=trackedBodyHands[hand];
            // All tracked hands share the torso/legs' actual render origin.
            // Animated integer wrist queries must not reintroduce frame noise
            // for unarmed hands or other equipped weapons.
        }
        const float side=hand ? 1.f : -1.f;
        Vec pole{side*.6f*std::cos(heading)-.25f*std::sin(heading),1.f,
                 -side*.6f*std::sin(heading)-.25f*std::cos(heading)};
        Frame armBind[3]={bind[first],bind[first+1],bind[first+2]};
        // Shotgun forend: the left wrist is the authored two-hand grip carried
        // by the tracked gun. Carry the authored elbow bend and forearm/upper
        // arm roll with it too; the generic free-hand pole and rest-pose roll
        // relation wind the arm when the palm is under the forend.
        if(!grip && hand==0 && g_shotgunGripSerial==VR().PoseSerial()) {
            Frame inverseRight{};Vec reach{};
            const Vec elbow=Sub(native[12].origin,native[11].origin);
            if(Inverse(shotgunRight,inverseRight) && firstperson::Unit(Sub(native[13].origin,native[11].origin),reach)) {
                const Vec bend=Sub(elbow,Scale(reach,Dot(elbow,reach)));
                const Vec carried=Transform(Multiply(trackedBodyHands[1].basis,inverseRight.basis),bend);
                if(std::isfinite(Dot(carried,carried)) && Dot(carried,carried)>1.e-6f) pole=carried;
                // Share the hold's wrist roll along the arm, or the skin pinches.
                Frame hold[3]={native[first],native[first+1],native[first+2]};
                firstperson::ShareWristTwist(hold,armBind);
                for(int i=0;i<3;++i) armBind[i]=hold[i];
            }
        }
        const Frame jumpReference{referenceYaw,Sub(eye,cameraOffset)};
        const Frame authored[3]={native[first],native[first+1],native[first+2]};
        if(grip) {
            Frame solved[3]{};
            if(!firstperson::SolveGripArm(authored,posed[first].origin,pole,solved,true)) return false;
            for(int i=0;i<3;++i) posed[first+i]=solved[i];
            // Remember the gripping wrist (eye-relative), so letting go blends
            // back to the controller instead of snapping.
            Frame gripWrist=solved[2];Vec gripPole=pole;
            if(g_traversalArms[hand].Prepare(item,VR().PoseSerial(),TurnTime(),true,
                jumpReference,authored,chain,gripWrist,gripPole))
                g_traversalArms[hand].Finish(jumpReference,solved);
            else g_traversalArms[hand].Reset();
            continue;
        }
        if(!PrepareJumpArm(item,hand,jumpReference,chain)) return false;
        const bool traversal=!MotionReady() && !FlareIKReady();
        if(traversal) {
            if(!g_traversalArms[hand].Prepare(item,VR().PoseSerial(),TurnTime(),false,
                jumpReference,authored,chain,target,pole)) return false;
        } else g_traversalArms[hand].Reset();
        if(!grip && MotionReady() && CurrentMotionWeapon()==1 &&
           !firstperson::PistolArmReference(posed[7],bind[7],armBind,pistolBodyScale,chain)) return false;
        for(int i=0;i<3;++i) reachReference[hand][i]=chain[i];
        auto roll=g_pistolBodyScope && SidearmWeapon() ? PistolRollSeed(hand,item) : firstperson::ArmRollContinuity{};
        if(!firstperson::SolveConnectedTrackedArm(chain,target,pole,armBind,changes,true,g_pistolBodyScope && SidearmWeapon() ? &roll : nullptr,Cfg().firstPersonArmLengthPercent)) return false;
        if(g_pistolBodyScope) {
            g_pistolRoll.current[hand]=roll;
            g_pistolRoll.minConfidence[hand]=std::min(g_pistolRoll.minConfidence[hand],roll.confidence);
        }
        for(int i=0;i<3;++i) posed[first+i]=Multiply(changes[i],chain[i]);
        if(traversal) {
            const Frame solvedArm[3]={posed[first],posed[first+1],posed[first+2]};
            g_traversalArms[hand].Finish(jumpReference,solvedArm);
        }
    }
    BlendSidearmPose(item,posed);
    if(mainBody && landing && Cfg().firstPersonDriftLog) {
        static uint64_t lastLandingPose=UINT64_MAX;
        if(lastLandingPose!=VR().PoseSerial()) {
            lastLandingPose=VR().PoseSerial();
            Frame inverseChest{};
            if(Inverse(native[7],inverseChest)) {
                const Frame connected=Multiply(Multiply(posed[7],inverseChest),native[14]);
                const float finalEye=eye.y-cameraOffset.y;
                LogF("landing-alignment: game=%d pose=%llu anim=%d eye=%.2f neck=%.2f below-neck=%.2fcm sceneY=%d trackedY=%.2f reserve=%.2fcm above-collar=%.2fcm",
                    BoundGame(),static_cast<unsigned long long>(VR().PoseSerial()),
                    *reinterpret_cast<const int16_t*>(item+off::item_anim_number),finalEye,connected.origin.y,
                    (finalEye-connected.origin.y)*100/scale,g_scenePose.y_pos,VR().FirstPersonVerticalOffset()*scale,
                    Cfg().firstPersonBodyScale==0 && g_bodySize.valid ? g_bodySize.eyeGap*100/scale : 0.f,
                    g_torsoSurface.valid && g_torsoSurface.owner==obj ? (g_torsoSurface.TopY(posed[7])-finalEye)*100/scale : -1.f);
            }
        }
    }
    // Add inferred steps only after the standing filters and tracked upper
    // body are final. Foot lift must never release or recalibrate the torso.
    if(!firstperson::ApplyRoomscaleLegMotion(posed,forward,scale,g_bodyFollower.phase,
        roomscaleGait,g_bodyFollower.stepDirection)) return false;
    // Validate every correction before touching a palette. Helpers sharing a
    // native joint receive the same transform, including nonidentity bindings.
    for(int joint=0;joint<15;++joint) {
        Frame inverse{};if(!Inverse(original[joint],inverse)) return false;
        correction[joint]=Multiply(posed[joint],inverse);
        if(!firstperson::Finite(correction[joint])) return false;
    }
    for(int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        if(joint>=0 && joint<15) WriteRows(Multiply(correction[joint],ReadRows(joints+i*12)),joints+i*12);
    }
    if(mainBody) for(int foot=0;foot<2;++foot) {
        const Frame& ankle=posed[foot ? 6 : 3];const Vec at=Add(ankle.origin,cameraOffset);
        g_drawnFeet.pose[foot]={{at.x,at.y,at.z},{ankle.basis.r[0][2],ankle.basis.r[1][2],ankle.basis.r[2][2]}};
        g_drawnFeet.tick=GetTickCount64();
    }
    if(!grip && !animatedSidearms) for(int hand=0;hand<2;++hand) {
        PublishConnectedWeaponReach(item,hand,reachReference[hand],cameraOffset);
    }
    if(g_pistolBodyScope) {
        for(int joint=8;joint<=13;++joint) g_pistolArmPose.joint[joint-8]=posed[joint];
        g_pistolArmPose.bindReference=true;
        g_pistolArmSolveReady=true;
    }
    return true;
}

bool ApplyArmIK(uint8_t* item, float* joints, int count, bool shadow=false) {
    const bool armed=MotionReady();
    if ((!armed && !UnarmedIKReadyForPass(shadow)) || count<15 || count>32) return false;
    auto meshOffset=shadow ? locomotion::Vec{} : BodyMeshOffset(item);
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if (object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if (bones>0 && (bones!=count || !mapping || !poses)) return false;
    if(!shadow && Cfg().firstPersonMovementStabilization && g_groundEye.valid && CanFitStandingBody(item)) {
        using namespace motiongun;
        Frame original[15]{},stable[15]{},correction[15]{};
        bool complete=true;
        for(int j=0;j<15;++j) {
            complete=ReadIKJoint(obj,joints,count,bones,mapping,poses,j,original[j]) && complete;
            stable[j]=original[j];
        }
        const float heading=g_bodyFollower.valid ? g_bodyFollower.WorldYaw(g_heading.base) : locomotion::Radians(reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot);
        const Basis yaw=firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},heading));
        locomotion::Vec trackedView{};VR().FirstPersonViewOffset(trackedView.x,trackedView.z);
        const float units=LiveWorldUnitsPerMetre();trackedView=locomotion::Rotate(trackedView,g_heading.base)*units;
        const motiongun::Vec trackedEye{g_scenePose.x_pos+trackedView.x,g_scenePose.y_pos+VR().FirstPersonVerticalOffset()*units,g_scenePose.z_pos+trackedView.z};
        if(complete && !g_groundTorso.Apply(obj,stable,yaw,Sub(trackedEye,BodyPaletteCameraOrigin(item,original[14])),
            units,VR().FirstPersonPostureDrop())) return false;
        if(complete) {
            for(int j=0;j<15;++j) {
                Frame inverse{};if(!Inverse(original[j],inverse)) return false;
                correction[j]=Multiply(stable[j],inverse);
            }
            for(int n=0;n<count;++n) {
                const int j=mapping ? mapping[n] : n;
                if(j>=0 && j<15) WriteRows(Multiply(correction[j],ReadRows(joints+n*12)),joints+n*12);
            }
        }
    }
    motiongun::Frame pelvis{};
    const auto* viewMatrix=g_boundDll->w2vMatrix ? Ptr<int32_t>(g_boundDll->w2vMatrix) : nullptr;
    if(!shadow && g_groundEye.valid && CanFitStandingBody(item) && viewMatrix &&
       (viewMatrix[0] || viewMatrix[5] || viewMatrix[10]) &&
       ReadIKJoint(obj,joints,count,bones,mapping,poses,0,pelvis)) {
        const auto placement=FixedBodyPlacement(item,pelvis.origin,{float(viewMatrix[3]),float(viewMatrix[7]),float(viewMatrix[11])});
        meshOffset=meshOffset+locomotion::Vec{placement.x,placement.z};
    }
    const bool shifted=meshOffset.x!=0 || meshOffset.z!=0;
    motiongun::Frame correction[6]{};
    motiongun::Frame solvedArms[6]{},nativeArms[6]{};
    const bool animatedSidearms=!shadow && SidearmAnimationActive();
    if(animatedSidearms) for(auto& arm:g_jumpArms) arm.Reset();
    bool solved[2]{};
    motiongun::Vec reachCamera[2]{};
    motiongun::Frame reachReference[2][3]{};
    bool bindReference[2]{};
    for (int hand=0;hand<2;++hand) {
        const int first=hand ? 8 : 11;
        motiongun::Frame native[3]{};
        bool present[3]{};int reference=-1;
        for (int segment=0;segment<3;++segment) {
            motiongun::Frame inverse{};
            present[segment]=ReadIKJoint(obj,joints,count,bones,mapping,poses,
                first+segment,native[segment]) && motiongun::Inverse(native[segment],inverse);
            if (present[segment]) reference=segment;
        }
        // Attachment palettes can contain only forearm/wrist bones. Body
        // palettes can omit the separate hands. Recover missing chain points
        // from native animation in the same camera-relative frame; never
        // require an unrelated mesh to contain a complete arm skeleton.
        if (reference<0) continue;
        if (!present[0] || !present[1] || !present[2]) {
            const auto worldReference=NativeJointPoint(item,first+reference);
            for(int segment=0;segment<3;++segment) if(!present[segment])
                native[segment]={firstperson::IdentityBasis(),Add(native[reference].origin,
                    Sub(NativeJointPoint(item,first+segment),worldReference))};
        }
        for(int segment=0;segment<3;++segment) nativeArms[first-8+segment]=native[segment];
        if(animatedSidearms) {
            for(int segment=0;segment<3;++segment) {
                solvedArms[first-8+segment]=native[segment];
                solvedArms[first-8+segment].origin=motiongun::Add(native[segment].origin,{meshOffset.x,0,meshOffset.z});
                correction[hand*3+segment]={firstperson::IdentityBasis(),{meshOffset.x,0,meshOffset.z}};
            }
            solved[hand]=true;continue;
        }
        motiongun::Frame target{}; motiongun::Basis controller{};
        if (!BuildControllerWrist(hand,target,controller)) {
            // Single weapons require only the right controller. Losing the
            // other controller must not detach the tracked right wrist.
            if (armed && hand==0 && !DualMotionWeapon(CurrentMotionWeapon())) continue;
            return false;
        }
        // Native palettes are camera-relative. Convert the shared gun world
        // target using the native wrist and undo the visible body's eye fit.
        const auto trackedOrigin=target.origin;
        const auto nativeWrist=NativeJointPoint(item,first+2);
        const auto& body=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
        if (std::fabs(nativeWrist.x-body.x_pos)>4096 ||
            std::fabs(nativeWrist.y-body.y_pos)>4096 ||
            std::fabs(nativeWrist.z-body.z_pos)>4096) return false;
        target.origin=Add(native[2].origin,Sub(target.origin,nativeWrist));
        if (!shadow && BodyVisualOffsetApplies(item)) {
            const auto offset=BodyRenderOffset();
            target.origin=Sub(target.origin,{offset.x,0,offset.z});
        }
        if(!shadow) {
            motiongun::Frame head{};
            if(ReadIKJoint(obj,joints,count,bones,mapping,poses,14,head)) {
                if(BodyVisualOffsetApplies(item)) {
                    const auto offset=BodyRenderOffset();
                    head.origin=Sub(head.origin,{offset.x,0,offset.z});
                }
                target.origin=motiongun::Sub(trackedOrigin,BodyPaletteCameraOrigin(item,head));
            }
        }
        if(!shadow && !armed && g_boundDll->w2vMatrix) {
            // Hand-only palettes can omit the head. They still share the
            // body's actual camera origin, never an interpolated gameplay wrist.
            const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
            if(w[0] || w[5] || w[10])
                target.origin=Sub(trackedOrigin,{float(w[3]),float(w[7]),float(w[11])});
        }
        const float heading=locomotion::Radians(reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot);
        const float side=hand ? 1.f : -1.f;
        motiongun::Vec pole{side*.6f*std::cos(heading)-.25f*std::sin(heading),
                          1.f,-side*.6f*std::sin(heading)-.25f*std::cos(heading)};
        motiongun::Frame bind[3]{};
        // Transport roll across the elbow using authored upper/forearm axes.
        // Forearm-only attachments need no absent upper-arm bind; their
        // forearm/wrist result remains identical to the complete body chain.
        for(int segment=present[0] ? 0 : 1;segment<3;++segment)
            if(!ReadIKBind(obj,count,bones,mapping,poses,first+segment,bind[segment])) return false;
        // Shotgun: solve from the quiet authored left arm while the native
        // recoil/pump clip plays; the palette keeps its real joints (actual).
        const motiongun::Frame actual[3]={native[0],native[1],native[2]};
        bool restArm=false;
        if(hand==0 && present[0] && present[1] && present[2]) {
            motiongun::Frame torso{};
            if(ReadIKJoint(obj,joints,count,bones,mapping,poses,7,torso))
                restArm=UseShotgunRestArm(shadow ? 2 : 1,obj,torso,native,nullptr);
        }
        // Shotgun forend grip: keep the authored two-hand elbow bend and arm
        // roll (see ApplyFullBodyIK) instead of the free-hand defaults.
        if(hand==0 && present[0] && present[1] && present[2] && g_shotgunGripSerial==VR().PoseSerial()) {
            motiongun::Vec reach{};
            const auto elbow=Sub(native[1].origin,native[0].origin);
            if(firstperson::Unit(Sub(native[2].origin,native[0].origin),reach)) {
                const auto bend=Sub(elbow,motiongun::Scale(reach,motiongun::Dot(elbow,reach)));
                if(std::isfinite(motiongun::Dot(bend,bend)) && motiongun::Dot(bend,bend)>1.e-6f) {
                    pole=bend;
                    motiongun::Frame hold[3]={native[0],native[1],native[2]};
                    firstperson::ShareWristTwist(hold,bind);
                    for(int i=0;i<3;++i) bind[i]=hold[i];
                }
            }
        }
        motiongun::Frame chain[3]={native[0],native[1],native[2]};
        if(armed && CurrentMotionWeapon()==1 && g_pistolBodyScope) {
            motiongun::Frame torso{},torsoBind{};
            if(ReadIKJoint(obj,joints,count,bones,mapping,poses,7,torso) &&
               ReadIKBind(obj,count,bones,mapping,poses,7,torsoBind)) {
                if(!ReadIKBind(obj,count,bones,mapping,poses,first,bind[0]) ||
                   !firstperson::PistolArmReference(torso,torsoBind,bind,shadow ? 1.f : AirborneBodyScale(item),chain)) return false;
                bindReference[hand]=true;
            }
        }
        for(auto& joint:chain) joint.origin=Add(joint.origin,{meshOffset.x,0,meshOffset.z});
        motiongun::Frame changes[3]{};
        motiongun::Frame traversalReference{};
        const bool unarmedView=!shadow && !armed && !FlareIKReady();
        const bool traversal=unarmedView && Cfg().firstPersonFullBodyIK;
        if(unarmedView) {
            const float scale=LiveWorldUnitsPerMetre();
            locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
            view=locomotion::Rotate(view,g_heading.base)*scale;
            const motiongun::Vec eye{float(g_scenePose.x_pos)+view.x,
                float(g_scenePose.y_pos)+VR().FirstPersonVerticalOffset()*scale,float(g_scenePose.z_pos)+view.z};
            const auto cameraOffset=Sub(trackedOrigin,target.origin);
            traversalReference={firstperson::RotationMatrix(firstperson::AxisRotation({0,1,0},g_heading.base)),Sub(eye,cameraOffset)};
            if(!PrepareJumpArm(item,hand,traversalReference,chain)) return false;
        }
        if(traversal) {
            if(!g_traversalArms[hand].Prepare(item,VR().PoseSerial(),TurnTime(),false,
                traversalReference,native,chain,target,pole)) return false;
        } else if(!shadow) g_traversalArms[hand].Reset();
        reachCamera[hand]=Sub(trackedOrigin,target.origin);
        for(int i=0;i<3;++i) reachReference[hand][i]=chain[i];
        auto roll=bindReference[hand] ? PistolRollSeed(hand,item) : firstperson::ArmRollContinuity{};
        if (!firstperson::SolveConnectedTrackedArm(chain,target,pole,bind,changes,present[0],bindReference[hand] ? &roll : nullptr,Cfg().firstPersonArmLengthPercent)) return false;
        if(traversal) {
            const motiongun::Frame posedArm[3]={Multiply(changes[0],chain[0]),Multiply(changes[1],chain[1]),Multiply(changes[2],chain[2])};
            g_traversalArms[hand].Finish(traversalReference,posedArm);
        }
        if(bindReference[hand]) {
            g_pistolRoll.current[hand]=roll;
            g_pistolRoll.minConfidence[hand]=std::min(g_pistolRoll.minConfidence[hand],roll.confidence);
        }
        for(int i=0;i<3;++i) {
            if(!bindReference[hand] && !unarmedView && !shifted && !restArm) {
                correction[hand*3+i]=changes[i];
                continue;
            }
            motiongun::Frame inverse{};if(!motiongun::Inverse(actual[i],inverse)) return false;
            correction[hand*3+i]=motiongun::Multiply(motiongun::Multiply(changes[i],chain[i]),inverse);
        }
        for(int i=0;i<3;++i) solvedArms[first-8+i]=motiongun::Multiply(correction[hand*3+i],actual[i]);
        solved[hand]=true;
    }
    // Commit only after both arms solve. Duplicate HD helper bones mapped to
    // a segment receive the same correction, preserving blended vertices.
    if(!solved[0] && !solved[1]) return false;
    if(!shadow && SidearmWeapon() && solved[0] && solved[1]) {
        motiongun::Frame posed[15]{};
        if(ReadIKJoint(obj,joints,count,bones,mapping,poses,7,posed[7])) {
            posed[7].origin=motiongun::Add(posed[7].origin,{meshOffset.x,0,meshOffset.z});
            for(int j=0;j<6;++j) posed[j+8]=solvedArms[j];
            const bool blended=BlendSidearmPose(item,posed);
            for(int hand=0;blended && hand<2;++hand) for(int segment=0;segment<3;++segment) {
                const int j=(hand ? 0 : 3)+segment;
                motiongun::Frame inverse{};if(!motiongun::Inverse(nativeArms[j],inverse)) return false;
                solvedArms[j]=posed[j+8];correction[hand*3+segment]=motiongun::Multiply(solvedArms[j],inverse);
            }
        }
    }

    for (int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        const int index=joint>=11 && joint<=13 ? joint-11 :
                        joint>=8 && joint<=10 ? joint-8+3 : -1;
        if (index>=0 && solved[index/3]) motiongun::WriteRows(motiongun::Multiply(correction[index],
            motiongun::ReadRows(joints+i*12)),joints+i*12);
        else if(shifted) stabilization::OffsetBodyPalette(joints+i*12,1,meshOffset);
    }
    if(!shadow && !animatedSidearms) for(int hand=0;hand<2;++hand) if(solved[hand]) {
        PublishConnectedWeaponReach(item,hand,reachReference[hand],reachCamera[hand]);
    }
    if(!shadow && g_pistolBodyScope && solved[0] && solved[1]) {
        for(int i=0;i<6;++i) g_pistolArmPose.joint[i]=solvedArms[i];
        g_pistolArmPose.bindReference=bindReference[0] && bindReference[1];
        g_pistolArmSolveReady=true;
    }
    return solved[0] || solved[1];
}

void ApplyTrackedShadowArms(uint8_t* item) {
    if (!g_active || !g_scenePoseValid || !g_haveHeading || !Gate() ||
        GameDllBound()!=g_boundDll || GameDllBase()!=g_boundBase ||
        !g_boundDll->joints || !g_boundDll->objects || !item || item!=g_headingItem ||
        item!=*Ptr<uint8_t*>(g_boundDll->laraItem) || InteractionAligning()) return;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    if (IsRollState(item) || IsLadder(item) || locomotion::IsLedgeArmsOnlyState(state,BoundGame())) return;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if (object<0) return;
    const auto* geom=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride+off::object_geom;
    const int bones=*reinterpret_cast<const int32_t*>(geom+28);
    const int count=bones>0 ? bones : 15;
    // DrawCreatureHD zeroes masked bones AFTER GetJoints. Preserve the complete
    // solved palette for mixed-weight attachment vertices; zero matrices shrink
    // their arms/guns. The shader trims visibility without deforming the seam.
    if(!ApplyArmIK(item,Ptr<float>(g_boundDll->joints),count,true) || !g_shadowSkinScope) return;
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    g_shadowSkinMask=firstperson::SkinJointMask(g_shadowMeshBits,mapping,count);
    g_shadowWristMask=0;
    for(int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        if(joint==10 || joint==13) g_shadowWristMask|=1u<<i;
    }
    std::memset(g_shadowSkinPalette,0,sizeof(g_shadowSkinPalette));
    std::memcpy(g_shadowSkinPalette,Ptr<float>(g_boundDll->joints),count*12*sizeof(float));
    g_shadowSkinReady=true;
}

// Ladder eyes use the short interaction anchor to stay outside the wall.
// Move only the upper body behind that eye; keep the pelvis/feet authored and
// reconnect both arms to their original rung grips, without controller IK.
bool ApplyLadderTorsoClearance(uint8_t* item,float* joints,int count) {
    using namespace motiongun;
    if (!IsLadder(item) ||
        (g_ladderTorsoOffset.x==0 && g_ladderTorsoOffset.z==0) || count<15 || count>32) return false;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=IKBones(geom);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones>0 && (bones!=count || !mapping || !poses)) return false;
    Frame native[15]{};
    bool present[15]{};int reference=-1;
    for(int joint=7;joint<15;++joint) {
        Frame inverse{};
        present[joint]=ReadIKJoint(obj,joints,count,bones,mapping,poses,joint,native[joint]) &&
            Inverse(native[joint],inverse);
        if(present[joint] && (reference<0 || (joint>=8 && joint<=13))) reference=joint;
    }
    if(reference<0) return false;
    // Separate arm attachments may omit a shoulder or the opposite arm.
    // Reconstruct missing origins in the same render frame so BOTH arms limit
    // the shared chest transform, even on a palette containing only one hand.
    Vec world{};bool queriedReference=false;
    for(int joint=8;joint<14;++joint) if(!present[joint]) {
        if(!queriedReference) { world=NativeJointPoint(item,reference);queriedReference=true; }
        native[joint]={firstperson::IdentityBasis(),Add(native[reference].origin,
            Sub(NativeJointPoint(item,joint),world))};
    }
    const Vec requested{g_ladderTorsoOffset.x,0,g_ladderTorsoOffset.z};
    const float fraction=firstperson::GripBodyFraction(native,requested,firstperson::IdentityBasis());
    const Frame shift{firstperson::IdentityBasis(),Scale(requested,fraction)};
    // A fully extended arm may permit no setback. Keep the exact animation
    // instead of re-solving its singular straight elbow for a sub-unit shift.
    if(firstperson::Length(shift.origin)<.001f) return false;
    Frame corrections[6]{};
    for(int hand=0;hand<2;++hand) {
        const int first=hand ? 8 : 11;
        Frame chain[3]{},changes[3]{};
        // Limit the chest AND sockets together, never individual shoulders.
        // The camera still retracts fully; native rung grips and limb lengths
        // take precedence over the requested visual chest setback.
        for(int i=0;i<3;++i) chain[i]=Multiply(shift,native[first+i]);
        if(!firstperson::SolveArm(chain,native[first+2],Sub(native[first+1].origin,native[first].origin),
                                 changes,nullptr,nullptr,false)) return false;
        for(int i=0;i<3;++i) corrections[hand*3+i]=Multiply(changes[i],shift);
    }
    for(int i=0;i<count;++i) {
        const int joint=mapping ? mapping[i] : i;
        if(joint<7 || joint>14) continue;
        const float* b=joints+i*12;
        if(b[0]==0 && b[1]==0 && b[2]==0 && b[4]==0 && b[5]==0 && b[6]==0 &&
           b[8]==0 && b[9]==0 && b[10]==0) continue;
        const Frame& correction=joint>=11 && joint<=13 ? corrections[joint-11] :
            joint>=8 && joint<=10 ? corrections[joint-8+3] : shift;
        WriteRows(Multiply(correction,ReadRows(joints+i*12)),joints+i*12);
    }
    return true;
}

// The corrected wrist palette is desired*inverseBind, so a mesh point p is
// drawn at desired*(inverseBind*p): inverseBind*p is that point in tracked
// wrist space, the frame BuildGunPose rebuilds for every shot.
// Classic meshes are in wrist space already and pass an identity bind.
void CaptureHeavyWeaponAim(const uint8_t* item,const motiongun::Frame& inverseBind,int hand,bool classic=false) {
    const int game=int(g_boundDll->module[4]-L'1'),weapon=CurrentMotionWeapon();
    auto& aim=g_heavyAim[hand];
    const auto* model=heavyweapon::Find(game,weapon,hand,classic);
    if (!model) { aim.item=nullptr; return; }
    const auto origin=motiongun::Transform(inverseBind,model->front);
    auto direction=motiongun::Transform(inverseBind.basis,model->axis);
    const float length=std::sqrt(motiongun::Dot(direction,direction));
    const float reach=std::sqrt(motiongun::Dot(origin,origin));
    // The bore must still point roughly along wrist +Y (the mesh tilts it
    // 4-15 degrees) and the muzzle must be within arm's length of the wrist.
    // Anything else means an unexpected bind; keep the generic wrist aim.
    const bool plausible=std::isfinite(length) && length>1e-4f &&
        direction.y/length>.866f && std::isfinite(reach) && reach<1024.f;
    static int rejectedWeapon=-1;
    if (!plausible) {
        if (rejectedWeapon!=(game*16+weapon)*2+hand) {
            rejectedWeapon=(game*16+weapon)*2+hand;
            LogF("firstperson: %s (hand %d) bore rejected (dir %.3f,%.3f,%.3f reach %.0f); firing along wrist forward",
                 model->name,hand,direction.x,direction.y,direction.z,reach);
        }
        aim.item=nullptr;
        return;
    }
    direction=motiongun::Scale(direction,1.f/length);
    const int level=AppFlag(drva::app_off::level);
    const bool same=aim.item==item && aim.base==g_boundBase &&
        aim.game==game && aim.weapon==weapon && aim.level==level;
    if (!same)
        LogF("firstperson: %s (hand %d) fires along its drawn barrel: muzzle %.0f,%.0f,%.0f, bore %.1f deg up %.1f deg right of wrist forward",
             model->name,hand,origin.x,origin.y,origin.z,
             std::atan2(direction.z,direction.y)*57.2958f,std::atan2(direction.x,direction.y)*57.2958f);
    HeavyAimBinding binding{item,g_boundBase,game,weapon,level,origin,direction};
    if (game==2 && weapon==5 && hand==1) {
        const auto& s=classic ? heavyweapon::classicMp5Scope : heavyweapon::mp5Scope;
        const auto axis=motiongun::Transform(inverseBind.basis,motiongun::Sub(s.objective,s.eyepiece));
        const auto unit=motiongun::Transform(inverseBind.basis,model->axis); // |unit| = bind scale
        const float axisLength=std::sqrt(motiongun::Dot(axis,axis));
        const float scale=std::sqrt(motiongun::Dot(unit,unit));
        if (std::isfinite(axisLength) && axisLength>1e-4f && std::isfinite(scale) && scale>1e-4f) {
            binding.scope=true;
            binding.scopeOrigin=motiongun::Transform(inverseBind,s.eyepiece);
            binding.scopeAxis=motiongun::Scale(axis,1.f/axisLength);
            binding.scopeRadius=s.radius*scale;
        }
    }
    aim=binding;
}

// Shared by the HD palette and the Classic skeleton.
bool SolveBodyPalette(uint8_t* item,float* joints,int count,bool solved) {
    if(!solved) solved=ApplyFullBodyIK(item,joints,count);
    if(!UnarmedIKReady()) for(auto& arm:g_jumpArms) arm.Reset();
    if(!solved && (MotionReady() || UnarmedIKReady())) solved=ApplyArmIK(item,joints,count);
    if(!solved) stabilization::OffsetBodyPalette(joints,count,BodyMeshOffset(item));
    return solved;
}
void __cdecl Detour_GetJoints(uint8_t* item) {
    g_renderWrist=-1;
    g_bodySkinReady=false;
    g_shadowSkinReady=false;
    g_hGetJoints.Original<Fn_GetJoints>()(item);
    if (DrawingNativeShadow()) {
        ApplyTrackedShadowArms(item);
        return;
    }
    if (g_renderArm>=0 && g_renderArm<2) ++g_motionJointCalls[g_renderArm];
    if (g_renderArm<0) {
        // Fit only Lara's ordinary HD body/attachments. Tracked gun hands
        // already have their own controller transform and must not inherit
        // this visual-only correction. GetJoints rebuilds the palette on each
        // draw, so the translation is never accumulated or applied to NPCs.
        if (g_active && g_scenePoseValid && g_boundDll && g_boundBase && g_boundDll->joints &&
            item && item==g_headingItem && item==*Ptr<uint8_t*>(g_boundDll->laraItem) &&
            BodyVisualOffsetApplies(item)) {
            float* palette=Ptr<float>(g_boundDll->joints);
            const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
            const int bones=object>=0 ? *reinterpret_cast<const int32_t*>(Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride+off::object_geom+28) : 0;
            if(!FitAirborneBodyPalette(item,palette,bones>0 ? bones : 15))
                stabilization::OffsetBodyPalette(palette,32,BodyRenderOffset());
        }
        // Save before DrawCreatureHD zeroes hidden bones. Mixed shoulder and
        // neck vertices must retain their native transforms; visibility is
        // trimmed in the shader instead of stretching them toward zero.
        if (g_bodySkinScope && g_active && g_boundDll && g_boundBase &&
            g_boundDll->joints && item && item==*Ptr<uint8_t*>(g_boundDll->laraItem)) {
            const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
            if(g_solvedClassic) { // shapes measured from the Classic model
                g_solvedClassic=false;g_torsoSurface.Reset();
            }
            if (object>=0) {
                const uint8_t* geom=Ptr<uint8_t>(g_boundDll->objects)+
                    object*off::object_stride+off::object_geom;
                const int bones=*reinterpret_cast<const int32_t*>(geom+28);
                const int count=bones>0 ? bones : 15;
                const auto* mapping=bones>0 ?
                    *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
                if (count>0 && count<=32 && (bones<=0 || mapping)) {
                    g_bodySkinMask=firstperson::SkinJointMask(
                        *reinterpret_cast<const uint32_t*>(item+off::item_mesh_bits),mapping,count);
                    g_bodyWristSeamMask=g_bodyWristSeamScope ?
                        firstperson::SkinJointMask(firstperson::HandMeshBits,mapping,count)&~g_bodySkinMask : 0;
                    if(g_bodyPaletteReuse && g_bodyPaletteFresh) {
                        std::memcpy(g_bodySkinPalette,g_holsterSkinPalette,sizeof(g_bodySkinPalette));
                        std::memcpy(g_bodyRenderPalette,g_holsterRenderPalette,sizeof(g_bodyRenderPalette));
                        g_bodySkinReady=true;return;
                    }
                    // Jiggle reads the complete skeleton with render placement,
                    // before controller arms and visibility masks are applied.
                    ApplyLadderTorsoClearance(item,Ptr<float>(g_boundDll->joints),count);
                    std::memset(g_bodySkinPalette,0,sizeof(g_bodySkinPalette));
                    std::memcpy(g_bodySkinPalette,Ptr<float>(g_boundDll->joints),count*12*sizeof(float));
                    std::memcpy(g_bodyRenderPalette,g_bodySkinPalette,sizeof(g_bodySkinPalette));
                    const int pass=g_boundDll->renderPass ? *Ptr<int32_t>(g_boundDll->renderPass) : 0;
                    if(g_pistolBodyScope) { g_pistolArmPose.valid=false;g_pistolArmSolveReady=false; }
                    bool solved=!NativeLandingAnimation(item) && g_pistolForearmScope && PistolBodyArmPose(item,g_bodyRenderPalette,count,pass,false);
                    solved=SolveBodyPalette(item,g_bodyRenderPalette,count,solved);
                    firstperson::StabilizeHiddenNeck(g_bodyRenderPalette,count,mapping,g_bodySkinMask);
                    if(solved) {
                        ++g_armIKSolved;
                        if(!NativeLandingAnimation(item) && g_pistolBodyScope) PistolBodyArmPose(item,g_bodyRenderPalette,count,pass,true);
                        TraceArmGlance(item,g_bodyRenderPalette,count,pass);
                    }
                    motiongun::Vec holsterCamera{};
                    if(HolsterCameraOffset(item,g_bodyRenderPalette,count,holsterCamera))
                        CaptureHolsterAnchors(item,g_bodyRenderPalette,count,holsterCamera);
                    g_bodySkinReady=true;
                    if(g_transitionHand>=0) {
                        const int nativeJoint=g_transitionHand ? 10 : 13;
                        const auto* obj=geom-off::object_geom;
                        const auto* poses=bones>0 ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
                        motiongun::Frame wrist{};
                        if(ReadIKJoint(obj,g_bodyRenderPalette,count,bones,mapping,poses,nativeJoint,wrist)) {
                            for(int i=0;i<count;++i) if((mapping ? mapping[i] : i)==nativeJoint) {
                                std::memcpy(g_handSkinPalette,g_bodyRenderPalette,sizeof(g_handSkinPalette));
                                g_handSkinCentre=wrist.origin;g_renderWrist=i;break;
                            }
                        }
                    }
                }
            }
        }
        return;
    }
    const bool unarmed=g_unarmedHandScope && UnarmedIKReady();
    if (!item || !g_boundDll || !g_boundDll->joints || (!unarmed && !MotionReady() && !FlareIKReady()) ||
        item!=*Ptr<uint8_t*>(g_boundDll->laraItem)) {
        if (g_renderArm>=0 && g_renderArm<2)
            g_motionPoseFailure[g_renderArm]="joint-pass-unavailable";
        return;
    }
    float* joints=Ptr<float>(g_boundDll->joints);
    GunPose gun{};
    if(unarmed) {
        motiongun::Frame wrist{};motiongun::Basis controller{};
        if(!BuildControllerWrist(g_renderArm,wrist,controller)) return;
        gun.basis=wrist.basis;gun.hand=wrist.origin;
        gun.nativeHand=NativeJointPoint(item,g_renderArm ? 10 : 13);
    } else if (!BuildGunPose(g_renderArm,gun)) return;
    const int nativeJoint=g_renderArm ? 10 : 13;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if (object<0) { g_motionPoseFailure[g_renderArm]="invalid-object"; return; }
    const uint8_t* obj=Ptr<uint8_t>(g_boundDll->objects)+
        object*off::object_stride;
    const uint8_t* geom=obj+off::object_geom;
    const int bones=*reinterpret_cast<const int32_t*>(geom+28);
    // The remaster's legacy path still fills Lara's 15 classic joint slots.
    const int count=bones>0 ? bones : 15;
    if (count<15 || count>32) {
        g_motionPoseFailure[g_renderArm]="bone-count-unavailable";
        return;
    }
    int pivot=nativeJoint;
    motiongun::Frame inverseBind{};
    if (bones>0) {
        const auto* mapping=*reinterpret_cast<const int32_t* const*>(geom+48);
        const auto* poses=*reinterpret_cast<const float* const*>(geom+72);
        if (!mapping || !poses) { g_motionPoseFailure[g_renderArm]="bind-pose-missing"; return; }
        pivot=-1;
        for (int i=0;i<count;++i)
            if (mapping[i]==nativeJoint) { pivot=i; break; }
        if (pivot<0) { g_motionPoseFailure[g_renderArm]="wrist-bone-missing"; return; }
        inverseBind=motiongun::HdInverseBind(
            motiongun::ReadRows(poses+pivot*12));
    } else {
        if (pivot>=count) { g_motionPoseFailure[g_renderArm]="legacy-bone-count"; return; }
        const float* bind=reinterpret_cast<const float*>(obj+192)+pivot*16;
        for (int row=0;row<3;++row)
            for (int col=0;col<3;++col)
                inverseBind.basis.r[row][col]=bind[col*4+row];
        inverseBind.origin={bind[12],bind[13],bind[14]};
    }
    const auto palette=motiongun::ReadRows(joints+pivot*12);
    motiongun::Frame bind{},correction{};
    if (!motiongun::Inverse(inverseBind,bind)) { g_motionPoseFailure[g_renderArm]="bind-inverse-invalid"; return; }
    const auto wrist=motiongun::Multiply(palette,bind);
    if (!unarmed && g_renderArm==1 && CurrentMotionWeapon()==4 && g_shotgunPump.chambered &&
        TurnTime()-g_shotgunLastShot>1.5) {
        // Record the authored two-hand hold while no native recoil/pump clip
        // is moving the left hand: left wrist relative to the right wrist.
        motiongun::Frame leftInverseBind{},leftBind{},rightInverse{};
        int leftPivot=13;
        bool haveLeft=false;
        if (bones>0) {
            const auto* mapping=*reinterpret_cast<const int32_t* const*>(geom+48);
            const auto* poses=*reinterpret_cast<const float* const*>(geom+72);
            leftPivot=-1;
            for (int i=0;mapping && i<count;++i) if (mapping[i]==13) { leftPivot=i; break; }
            if (leftPivot>=0 && poses) {
                leftInverseBind=motiongun::HdInverseBind(motiongun::ReadRows(poses+leftPivot*12));
                haveLeft=true;
            }
        } else if (leftPivot<count) {
            const float* leftBindMatrix=reinterpret_cast<const float*>(obj+192)+leftPivot*16;
            for (int row=0;row<3;++row)
                for (int col=0;col<3;++col)
                    leftInverseBind.basis.r[row][col]=leftBindMatrix[col*4+row];
            leftInverseBind.origin={leftBindMatrix[12],leftBindMatrix[13],leftBindMatrix[14]};
            haveLeft=true;
        }
        if (haveLeft && motiongun::Inverse(leftInverseBind,leftBind) && motiongun::Inverse(wrist,rightInverse)) {
            const auto left=motiongun::Multiply(motiongun::ReadRows(joints+leftPivot*12),leftBind);
            const auto grip=motiongun::Multiply(rightInverse,left);
            const auto travel=motiongun::Transform(rightInverse.basis,
                motiongun::Transform(palette.basis,{0,-kShotgunSlideTravel,0}));
            const float reach=std::sqrt(motiongun::Dot(grip.origin,grip.origin));
            if (std::isfinite(reach) && reach<LiveWorldUnitsPerMetre() &&
                motiongun::Dot(travel,travel)>1e-4f) {
                const int game=int(g_boundDll->module[4]),level=AppFlag(drva::app_off::level);
                const bool same=g_shotgunBinding.item==item && g_shotgunBinding.base==g_boundBase &&
                    g_shotgunBinding.game==game && g_shotgunBinding.level==level;
                if (!same)
                    LogF("firstperson: shotgun two-hand grip captured reach=%.0f travel=%.1f",
                         reach,std::sqrt(motiongun::Dot(travel,travel)));
                g_shotgunBinding={item,g_boundBase,game,level,grip,travel,
                    same ? g_shotgunBinding.since : VR().PoseSerial()};
            }
        }
    }
    motiongun::Frame desired{gun.basis,motiongun::Add(
        wrist.origin,motiongun::Sub(gun.hand,gun.nativeHand))};
    if(g_boundDll->w2vMatrix) {
        const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
        if(w[0] || w[5] || w[10]) desired.origin=motiongun::Sub(gun.hand,{float(w[3]),float(w[7]),float(w[11])});
    }
    const int pass=g_boundDll->renderPass ? *Ptr<int32_t>(g_boundDll->renderPass) : 0;
    if(!unarmed && PistolBodyPoseMatches(item,pass)) desired=g_pistolArmPose.joint[g_renderArm ? 2 : 5];
    if(!unarmed && g_boundDll->w2vMatrix && !FirstPersonShadowPass()) {
        const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
        if(w[0] || w[5] || w[10])
            g_drawnWristWorld[g_renderArm]={true,VR().PoseSerial(),{desired.basis,
                motiongun::Add(desired.origin,{float(w[3]),float(w[7]),float(w[11])})}};
    }
    if (!motiongun::PaletteCorrection(palette,inverseBind,desired,correction)) {
        g_motionPoseFailure[g_renderArm]="palette-correction-invalid"; return;
    }
    for (int joint=0;joint<count;++joint) {
        float* bone=joints+joint*12;
        motiongun::WriteRows(motiongun::Multiply(correction,
            motiongun::ReadRows(bone)),bone);
    }
    // DrawCreatureHD zeroes masked entries AFTER this hook. Preserve the
    // corrected palette for the rigid tracked-wrist shader and sealing rim.
    std::memcpy(g_handSkinPalette,joints,sizeof(g_handSkinPalette));
    g_handSkinCentre=desired.origin;
    g_renderWrist=pivot;
    if (!unarmed) CaptureHeavyWeaponAim(item,inverseBind,g_renderArm);
    ++g_motionCorrections[g_renderArm];
    g_motionPoseFailure[g_renderArm]="corrected";
    if (!g_loggedMotion) {
        g_loggedMotion=true;
        Log("firstperson: HD hand follows tracked controller with sealed wrist skin");
    }
}
#include "ClassicSkeleton.inl"

bool WeaponControlMode() {
    if (!g_boundDll || !g_boundBase || GameDllBound()!=g_boundDll ||
        GameDllBase()!=g_boundBase || !g_active || !Gate()) return false;
    int gun=*Ptr<int16_t>(g_boundDll->lara+4);
    if (!gun) gun=*Ptr<int16_t>(g_boundDll->lara+8);
    return MotionWeaponSupported(gun);
}

bool MotionTriggerMode() {
    if (!(Cfg().firstPersonMotionGuns && g_active && g_boundDll && g_boundBase &&
        GameDllBound()==g_boundDll && GameDllBase()==g_boundBase &&
        SolvedBodyRendering())) return false;
    if (!Cfg().positionalTracking || !Cfg().firstPersonHeadTranslation ||
        !g_hFireWeapon.installed() || !g_hGetTargetOnLOS.installed() ||
        !g_hAnimatePistols.installed()) return false;
    const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item || *reinterpret_cast<const int16_t*>(item+off::item_hit_points)<=0)
        return false;
    const int gun=*Ptr<int16_t>(g_boundDll->lara+4);
    const int last=*Ptr<int16_t>(g_boundDll->lara+8);
    // Keep input intent through temporary tracking loss. MotionReady pauses
    // shots, but must not reset equip intent or latch held RT off on recovery.
    return MotionWeaponSupported(gun ? gun : last);
}

// FireWeapon tests ONLY the supplied target's spheres. Its miss LOS handles
// scenery, not enemy damage. Acquire per hand even when Lara's head/body lock
// is empty, then leave spread, obstruction, ammo and damage to FireWeapon.
uint8_t* SelectGunTarget(const GunPose& gun, motiongun::Vec& ray) {
    using namespace motiongun;
    const auto& d=*g_boundDll;
    if (!d.nextItemActive || !d.getSpheres || !d.findTargetPoint || !d.los) return nullptr;
    auto* items=*Ptr<uint8_t*>(d.items);
    auto* lara=*Ptr<uint8_t*>(d.laraItem);
    if (!items || !lara) return nullptr;
    struct Sphere { int32_t x,y,z,r; };
    using Fn_Spheres=int32_t (__cdecl*)(uint8_t*,Sphere*,int32_t);
    using Fn_TargetPoint=void (__cdecl*)(uint8_t*,ShotVector*);
    using Fn_LOS=int32_t (__cdecl*)(ShotVector*,ShotVector*);
    using Fn_Floor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    ShotVector source{int32_t(std::lround(gun.muzzle.x)),
                      int32_t(std::lround(gun.muzzle.y)),
                      int32_t(std::lround(gun.muzzle.z)),
                      *reinterpret_cast<int16_t*>(lara+off::item_room_number),0};
    reinterpret_cast<Fn_Floor>(g_boundBase+d.getFloor)(source.x,source.y,source.z,&source.room);
    auto visible=[&](Vec point,int16_t room) {
        ShotVector start=source;
        ShotVector end{int32_t(std::lround(point.x)),int32_t(std::lround(point.y)),
                       int32_t(std::lround(point.z)),room,0};
        return reinterpret_cast<Fn_LOS>(g_boundBase+d.los)(&start,&end)!=0;
    };
    uint8_t* direct=nullptr;
    uint8_t* assisted=nullptr;
    Vec assistRay{};
    float nearest=20480.f, bestCos=-1.f, bestDistance=8192.f*8192.f;
    int index=*Ptr<int16_t>(d.nextItemActive);
    for (int visited=0; index>=0 && visited<4096; ++visited) {
        auto* item=items+index*off::item_stride;
        index=*reinterpret_cast<int16_t*>(item+off::item_next_active);
        if (item==lara || *reinterpret_cast<int16_t*>(item+off::item_hit_points)<=0) continue;
        const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
        const Vec delta=Sub({float(pos.x_pos),float(pos.y_pos),float(pos.z_pos)},gun.muzzle);
        if (Dot(delta,delta)>20480.f*20480.f) continue;
        const int object=*reinterpret_cast<int16_t*>(item+off::item_object_number);
        if (object<0) continue;
        const int meshes=*reinterpret_cast<int16_t*>(Ptr<uint8_t>(d.objects)+object*off::object_stride);
        Sphere spheres[256]{};
        if (meshes<=0 || meshes>256) continue;
        const int count=reinterpret_cast<Fn_Spheres>(g_boundBase+d.getSpheres)(item,spheres,1);
        if (count<=0 || count>256) continue;
        ShotVector targetPoint{};
        reinterpret_cast<Fn_TargetPoint>(g_boundBase+d.findTargetPoint)(item,&targetPoint);
        const Vec nativePoint{float(targetPoint.x),float(targetPoint.y),float(targetPoint.z)};
        Vec bodyPoint{};
        float bodyDistance=std::numeric_limits<float>::max();
        for (int i=0;i<count;++i) {
            const auto& sphere=spheres[i];
            if (sphere.r<=0) continue;
            const Vec centre{float(sphere.x),float(sphere.y),float(sphere.z)};
            float distance=0;
            if (ShotSphere(gun.muzzle,gun.direction,centre,float(sphere.r),distance) &&
                distance<nearest && visible(Add(gun.muzzle,Scale(gun.direction,distance)),targetPoint.room)) {
                direct=item;
                nearest=distance;
            }
            // Pick a real hit sphere near the native animated body target,
            // rather than an arbitrary height above the creature's origin.
            const Vec offset=Sub(centre,nativePoint);
            const float distance2=Dot(offset,offset);
            if (distance2<bodyDistance) { bodyDistance=distance2; bodyPoint=centre; }
        }
        Vec candidate{};
        if (bodyDistance==std::numeric_limits<float>::max() ||
            !AssistedDirection(gun.muzzle,gun.direction,bodyPoint,candidate,
                               Cfg().firstPersonAutoAimDegrees)) continue;
        const float cosine=Dot(candidate,gun.direction);
        const Vec offset=Sub(bodyPoint,gun.muzzle);
        const float distance2=Dot(offset,offset);
        if ((cosine>bestCos || (cosine==bestCos && distance2<bestDistance)) &&
            visible(bodyPoint,targetPoint.room)) {
            bestCos=cosine; bestDistance=distance2;
            assisted=item; assistRay=candidate;
        }
    }
    if (direct) return direct; // Direct barrel hits take priority over assistance.
    // As in TR4/5, a weapon zeroed to its drawn barrel is never steered: the
    // shot goes where the barrel (and the scope) points.
    if (gun.meshAligned) return nullptr;
    if (assisted) ray=assistRay;
    return assisted;
}

// One native LaraGun update may fire two guns or six shotgun pellets.
// Coalesce pellets into one burst per hand without changing shot cadence.
int g_shotHapticMask=-1;
void RecordGunShotHaptic(int hand) {
    if (g_shotHapticMask>=0) g_shotHapticMask|=1<<hand;
    else VR().GunShotHaptic(hand);
}
struct GunHapticScope {
    int previous=g_shotHapticMask;
    GunHapticScope() { g_shotHapticMask=0; }
    ~GunHapticScope() {
        const int fired=g_shotHapticMask;
        g_shotHapticMask=previous;
        for(int hand=0;hand<2;++hand)
            if(fired&(1<<hand)) RecordGunShotHaptic(hand);
    }
};

// Aim diagnostics: where each traced shot went relative to the player's eye,
// gaze and the drawn gun, so a sights-vs-impact error can be measured from the
// log instead of guessed. Read-only; changes no shot.
struct AimCheckShot {
    bool valid=false; double time=0; int hand=-1,weapon=0;
    motiongun::Vec eye{},gaze{},muzzle{},ray{};
} g_aimCheck;
float ElevationDegrees(motiongun::Vec v) {
    return std::atan2(-v.y,std::hypot(v.x,v.z))*57.2958f;
}
void RecordAimCheckShot(int hand,int weapon,const GunPose& gun,motiongun::Vec ray) {
    using namespace motiongun;
    vr::HmdMatrix34_t head{};
    if (!VR().HeadPose(head)) { g_aimCheck.valid=false; return; }
    const float units=LiveWorldUnitsPerMetre();
    locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
    view=locomotion::Rotate(view,g_heading.base)*units;
    const Vec eye{g_scenePose.x_pos+view.x,g_scenePose.y_pos+VR().FirstPersonVerticalOffset()*units,g_scenePose.z_pos+view.z};
    const Basis h=ControllerBasis(head.m,g_heading.base);
    const Vec gaze{h.r[0][2],h.r[1][2],h.r[2][2]};
    g_aimCheck={true,TurnTime(),hand,weapon,eye,gaze,gun.muzzle,ray};
    const Vec toMuzzle=Sub(gun.muzzle,eye);
    // Drawn wrist (what the player sees) against the wrist this shot used.
    char drawn[160]="drawn wrist unavailable";
    const auto& d=g_drawnWristWorld[hand];
    if (d.valid && VR().PoseSerial()-d.serial<=2) {
        const Vec off=Scale(Sub(d.frame.origin,gun.hand),100.f/units);
        const Vec drawnY{d.frame.basis.r[0][1],d.frame.basis.r[1][1],d.frame.basis.r[2][1]};
        const Vec shotY{gun.basis.r[0][1],gun.basis.r[1][1],gun.basis.r[2][1]};
        sprintf_s(drawn,"drawn-wrist offset (%.1f,%.1f,%.1f)cm, barrel elevation drawn %.2f vs pose %.2f deg",
                  off.x,off.y,off.z,ElevationDegrees(drawnY),ElevationDegrees(shotY));
    }
    LogF("aimcheck: shot hand=%d weapon=%d mesh=%d elevation shot %.2f eye-over-muzzle %.2f deg; "
         "muzzle %.1fcm below eye, %.1fcm ahead; %s",
         hand,weapon,int(gun.meshAligned),ElevationDegrees(ray),ElevationDegrees(toMuzzle),
         toMuzzle.y*100/units,
         std::hypot(toMuzzle.x,toMuzzle.z)*100/units,drawn);
}

int32_t FireWeaponForCaller(uint64_t caller,int32_t weapon,void* target,void* extra,
                            const int16_t* aim) {
    const auto original=g_hFireWeapon.Original<Fn_FireWeapon>();
    if (!MotionTriggerMode() || !aim || weapon!=*Ptr<int16_t>(g_boundDll->lara+4))
        return original(weapon,target,extra,aim);
    const int hand=weapon>=4 ? 1 :
        caller==g_boundDll->rightFireReturn && DualMotionWeapon(weapon) ? 1 :
        caller==g_boundDll->leftFireReturn ?
            (DualMotionWeapon(weapon) ? 0 : 1) : -1;
    if (hand<0) return original(weapon,target,extra,aim);
    if(PhysicalHolsterOwnsWeapon() && (!g_holsters.Has(hand) ||
       g_holsters.Transferring(hand) || g_holsters.hand[hand].blockTrigger)) return 0;
    if (weapon<=3 && g_gunTriggers.active && !g_gunTriggers.pending[hand])
        return 0;
    GunPose gun{};
    if (!BuildGunPose(hand,gun)) return 0; // Pose loss must not fire from Lara's head.
    if (weapon<=3 && g_gunTriggers.active) g_gunTriggers.Consume(hand);
    motiongun::Vec ray=gun.direction;
    const bool nativeTarget=target!=nullptr;
    target=SelectGunTarget(gun,ray);
    const bool trace=g_autoAimTraceShots++<100;
    const int hpBefore=target ? *reinterpret_cast<int16_t*>(
        static_cast<uint8_t*>(target)+off::item_hit_points) : 0;
    float yaw=0,pitch=0;
    if (!motiongun::DirectionAngles(ray,yaw,pitch)) return 0;
    if (trace) RecordAimCheckShot(hand,weapon,gun,ray);
    g_firingPose={};
    g_firingPose.x_pos=int32_t(std::lround(gun.muzzle.x));
    g_firingPose.y_pos=int32_t(std::lround(gun.muzzle.y));
    g_firingPose.z_pos=int32_t(std::lround(gun.muzzle.z));
    g_firingPose.y_rot=locomotion::Angle(yaw);
    g_firingPose.x_rot=locomotion::Angle(pitch);
    if (weapon>=4) {
        const auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
        const auto& body=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
        const auto* arm=Ptr<uint8_t>(g_boundDll->lara+off::lara_left_arm);
        g_firingBaseAim[0]=int16_t(body.y_rot+
            *reinterpret_cast<const int16_t*>(arm+off::arm_y_rot));
        g_firingBaseAim[1]=*reinterpret_cast<const int16_t*>(arm+off::arm_x_rot);
    } else {
        g_firingBaseAim[0]=aim[0];
        g_firingBaseAim[1]=aim[1];
    }
    const int prior=g_firingHand;
    g_firingHand=hand;
    const int32_t result=original(weapon,target,extra,aim);
    g_firingHand=prior;
    // Native miss is -1, hit is 1, and no ammunition is 0.
    if (result) { RecordGunShotHaptic(hand); HeadAudioShot(gun.muzzle.x,gun.muzzle.y,gun.muzzle.z); }
    // A shotgun volley that actually fired must be pumped before the next.
    if (result && weapon==4) { g_shotgunPump.Fired();g_shotgunLastShot=TurnTime(); }
    if (trace) {
        const int hpAfter=target ? *reinterpret_cast<int16_t*>(
            static_cast<uint8_t*>(target)+off::item_hit_points) : 0;
        LogF("firstperson: tracked shot hand=%d native-target=%d gun-target=%d "
             "assist=%d result=%d hp=%d->%d",hand,int(nativeTarget),int(target!=nullptr),
             int(motiongun::Dot(motiongun::Sub(ray,gun.direction),
                               motiongun::Sub(ray,gun.direction))>1e-8f),result,hpBefore,hpAfter);
    }
    return result;
}

int32_t __cdecl Detour_FireWeapon(int32_t weapon,void* target,void* extra,
                                  const int16_t* aim) {
    return FireWeaponForCaller(reinterpret_cast<uint64_t>(_ReturnAddress())-g_boundBase,
                               weapon,target,extra,aim);
}

void __cdecl Detour_AnimatePistols(int32_t weapon) {
    const auto original=g_hAnimatePistols.Original<void (__cdecl*)(int32_t)>();
    if (!MotionReady() || !g_gunTriggers.WantsShot() ||
        weapon!=*Ptr<int16_t>(g_boundDll->lara+4)) {
        original(weapon); return;
    }
    auto& target=*Ptr<void*>(g_boundDll->lara+off::lara_target);
    static uint64_t nextLog=0;
    if (target && GetTickCount64()>=nextLog) {
        const int left=*Ptr<int16_t>(g_boundDll->lara+off::lara_left_arm+off::arm_lock);
        const int right=*Ptr<int16_t>(g_boundDll->lara+off::lara_right_arm+off::arm_lock);
        if (!left || !right) {
            LogF("firstperson: controller free fire bypasses native target lock=%d/%d pending=%d/%d",
                 left,right,int(g_gunTriggers.pending[0]),int(g_gunTriggers.pending[1]));
            nextLog=GetTickCount64()+5000;
        }
    }
    motiongun::ScopedControllerAim aim(target,true);
    original(weapon);
}

int32_t __cdecl Detour_GetTargetOnLOS(ShotVector* source,ShotVector* dest,
                                      int32_t flags,int32_t mode) {
    const auto original=g_hGetTargetOnLOS.Original<Fn_GetTargetOnLOS>();
    // Bullet holes recover the exact wall point from the shot's real origin.
    if (source) BulletDecalShotSource(source->x,source->y,source->z);
    if (g_firingHand<0 || !source || !dest || !g_boundDll || !g_boundBase)
        return original(source,dest,flags,mode);
    const uint64_t caller=reinterpret_cast<uint64_t>(_ReturnAddress())-g_boundBase;
    const bool hit=caller==g_boundDll->hitLosReturn;
    if (!hit && caller!=g_boundDll->missLosReturn)
        return original(source,dest,flags,mode);
    const int32_t dx=g_firingPose.x_pos-source->x;
    const int32_t dy=g_firingPose.y_pos-source->y;
    const int32_t dz=g_firingPose.z_pos-source->z;
    source->x=g_firingPose.x_pos;
    source->y=g_firingPose.y_pos;
    source->z=g_firingPose.z_pos;
    source->room=*reinterpret_cast<int16_t*>(
        *Ptr<uint8_t*>(g_boundDll->laraItem)+off::item_room_number);
    using Fn_GetFloor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    reinterpret_cast<Fn_GetFloor>(g_boundBase+g_boundDll->getFloor)(
        source->x,source->y,source->z,&source->room);
    if (hit) {
        dest->x+=dx; dest->y+=dy; dest->z+=dz;
    } else {
        const auto endpoint=motiongun::Add(
            {float(source->x),float(source->y),float(source->z)},
            motiongun::Scale(g_firingDirection,20480.0f));
        dest->x=int32_t(std::lround(endpoint.x));
        dest->y=int32_t(std::lround(endpoint.y));
        dest->z=int32_t(std::lround(endpoint.z));
    }
    // TR3 only: GetTargetOnLOS places the wall ricochet (sparks, and so the
    // bullet hole) at the LOS end point's x/z but takes its HEIGHT from the
    // last argument, which FireWeapon fills with Lara's animated right-wrist
    // y (GetJointAbsPosition joint 10). With the tracked muzzle that wrist is
    // not the gun, so every impact sat at her native hand height: about a
    // foot above the sights when aiming down. Give it the real end height,
    // pulled back 1/32 toward the muzzle exactly as it does x and z (and as
    // TR1/TR2 do for y).
    if (g_boundDll->module[4]==L'3' && g_boundDll->los) {
        ShotVector start=*source,end=*dest;
        using Fn_LOS=int32_t (__cdecl*)(ShotVector*,ShotVector*);
        reinterpret_cast<Fn_LOS>(g_boundBase+g_boundDll->los)(&start,&end);
        const int32_t native=mode;
        mode=end.y-((end.y-source->y)>>5);
        static bool logged=false;
        if (!logged) {
            logged=true;
            LogF("firstperson: TR3 impact height taken from the muzzle ray (%d) instead of Lara's native wrist (%d)",
                 mode,native);
        }
    }
    BulletDecalShotSource(source->x,source->y,source->z);
    return original(source,dest,flags,mode);
}

// The harpoon, rocket and grenade bypass FireWeapon. They allocate a native
// ITEM_INFO and call AddActiveItem before returning, so real ammo, animation,
// effects and collision remain owned by the game. Retarget only that newly
// allocated missile, using the same tracked barrel and narrow native target
// assist as hitscan shots.
// What an item slot held before a native spawner reused it: its object and
// the angles its mesh matrices (+0x820, see RetargetProjectile) were built at.
struct ProjectileSlot { int16_t object=-1; int16_t x_rot=0,y_rot=0,z_rot=0; };
ProjectileSlot SnapshotProjectileSlot(int16_t index) {
    ProjectileSlot slot{};
    auto* items=*Ptr<uint8_t*>(g_boundDll->items);
    if (!items || index<0) return slot;
    const auto* m=items+size_t(index)*3664;
    const auto& p=*reinterpret_cast<const PHD_3DPOS*>(m+off::item_pos);
    slot={*reinterpret_cast<const int16_t*>(m+off::item_object_number),p.x_rot,p.y_rot,p.z_rot};
    return slot;
}

// Item rotation as phd_RotYXZ builds it (M = Ry*Rx*Rz; local +Z is forward).
void ItemRotation(int16_t x,int16_t y,int16_t z,double r[3][3]) {
    const double k=6.283185307179586/65536.0;
    const double cx=std::cos(x*k),sx=std::sin(x*k),cy=std::cos(y*k),sy=std::sin(y*k),
                 cz=std::cos(z*k),sz=std::sin(z*k);
    const double ry[3][3]={{cy,0,sy},{0,1,0},{-sy,0,cy}};
    const double rx[3][3]={{1,0,0},{0,cx,-sx},{0,sx,cx}};
    const double rz[3][3]={{cz,-sz,0},{sz,cz,0},{0,0,1}};
    double t[3][3]{};
    for (int i=0;i<3;++i) for (int j=0;j<3;++j) for (int n=0;n<3;++n) t[i][j]+=ry[i][n]*rx[n][j];
    for (int i=0;i<3;++i) for (int j=0;j<3;++j) { r[i][j]=0; for (int n=0;n<3;++n) r[i][j]+=t[i][n]*rz[n][j]; }
}

void RetargetProjectile(int16_t index,int weapon,int object,const GunPose& gun,const ProjectileSlot& before) {
    if (*Ptr<int16_t>(g_boundDll->nextItemFree)==index) return;
    auto* items=*Ptr<uint8_t*>(g_boundDll->items);
    if (!items) return;
    auto* missile=items+size_t(index)*3664;
    if (*reinterpret_cast<int16_t*>(missile+off::item_object_number)!=object)
        return;
    RecordGunShotHaptic(1); // The native weapon really allocated its projectile.
    HeadAudioShot(gun.muzzle.x,gun.muzzle.y,gun.muzzle.z);
    // TR3's HD harpoon bolt is modelled with its origin at the tip: the shaft
    // trails ~176 units behind the item position (its mesh matrix translation
    // is -176 along the flight axis; TR2's bolt is centred). FireHarpoon
    // therefore spawns it 373 units along the wrist, ~100 past the barrel
    // tip, so the shaft starts inside the barrel. Launching from the drawn
    // muzzle itself drew the shaft back through the gun and out behind it.
    motiongun::Vec start=gun.muzzle;
    if (weapon==8 && g_boundDll->module[4]==L'3')
        start=motiongun::Add(start,motiongun::Scale(gun.direction,104.f));
    int16_t room=*reinterpret_cast<int16_t*>(missile+off::item_room_number);
    const int16_t oldRoom=room;
    using Fn_GetFloor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    reinterpret_cast<Fn_GetFloor>(g_boundBase+g_boundDll->getFloor)(
        int32_t(std::lround(start.x)),
        int32_t(std::lround(start.y)),
        int32_t(std::lround(start.z)),&room);
    if (room<0 || room>=*Ptr<int16_t>(g_boundDll->numberRooms)) return;
    motiongun::Vec ray=gun.direction;
    auto* target=*Ptr<uint8_t*>(g_boundDll->lara+off::lara_target);
    // A projectile zeroed to the drawn barrel flies straight out of it.
    if (!gun.meshAligned && target && *reinterpret_cast<int16_t*>(target+off::item_hit_points)>0) {
        const auto& p=*reinterpret_cast<const PHD_3DPOS*>(target+off::item_pos);
        motiongun::Vec assisted{};
        if (motiongun::AssistedDirection(start,ray,
                {float(p.x_pos),float(p.y_pos-256),float(p.z_pos)},assisted,
                Cfg().firstPersonAutoAimDegrees))
            ray=assisted;
    }
    const float flat=std::hypot(ray.x,ray.z);
    if (!std::isfinite(flat) || flat<0.01f) return;
    auto& pos=*reinterpret_cast<PHD_3DPOS*>(missile+off::item_pos);
    pos.x_pos=int32_t(std::lround(start.x));
    pos.y_pos=int32_t(std::lround(start.y));
    pos.z_pos=int32_t(std::lround(start.z));
    pos.y_rot=locomotion::Angle(std::atan2(ray.x,ray.z));
    pos.x_rot=locomotion::Angle(std::atan2(-ray.y,flat));
    std::memcpy(missile+off::item_pos_prev,&pos,sizeof(pos));
    if ((weapon==7 && g_boundDll->module[4]==L'2') ||
        (weapon==8 && g_boundDll->module[4]==L'3')) {
        // FireHarpoon derives these two velocities from its launch pitch:
        // speed*cos and -speed*sin, speed 150 in TR2 but 256 in TR3
        // (tomb3 0x637CC/0x6377C shl 8). The bolt steers by pos.y_rot.
        const float speed=g_boundDll->module[4]==L'3' ? 256.f : 150.f;
        *reinterpret_cast<int16_t*>(missile+off::item_speed)=
            int16_t(std::lround(speed*flat));
        *reinterpret_cast<int16_t*>(missile+36)=
            int16_t(std::lround(speed*ray.y));
    } else if (weapon==7 && g_boundDll->module[4]==L'3') {
        // Grenade uses native speed 128 and derives vertical speed from pitch.
        *reinterpret_cast<int16_t*>(missile+36)=
            int16_t(std::lround(128*ray.y));
        // pos.x_rot/y_rot only tumble the TR3 grenade: FireGrenade copies its
        // launch pitch and heading into current/goal_anim_state (+0x12/+0x14,
        // tomb3 0x65516/0x6551D) and GrenadeControl moves along goal_anim_state
        // (0x6573E). Left alone, it flew along Lara's native aim, off to the
        // side of the drawn barrel.
        *reinterpret_cast<int16_t*>(missile+0x12)=pos.x_rot;
        *reinterpret_cast<int16_t*>(missile+0x14)=pos.y_rot;
    }
    if (room!=oldRoom)
        reinterpret_cast<void (__cdecl*)(int16_t,int16_t)>(
            g_boundBase+g_boundDll->itemNewRoom)(index,room);
    // The remaster draws an item's meshes blended from last tick's matrices
    // (+0x1f0) to this tick's (+0x820): 33 3x4 fixed-point matrices, the item
    // rotation times each mesh's local transform, rebuilt from the item angles
    // only when the game next processes it (tomb2 0x18430). A spawner without
    // an object +0x30 routine leaves both sets as the slot's previous occupant
    // drew them, so a new bolt was drawn at the old bolt's angle and then
    // swung round to ours: harpoons seeming to fly out of the back or side of
    // the gun, or into it. Rebuild them for the launch pose now.
    auto* matrices=reinterpret_cast<int32_t*>(missile+0x820);
    bool rebuilt=false;
    const char* how="cleared";
    if (g_boundDll->objects) {
        auto* info=reinterpret_cast<uint8_t*>(g_boundBase+g_boundDll->objects)+size_t(object)*0x900;
        const auto rebuild=*reinterpret_cast<void (__cdecl**)(uint8_t*)>(info+0x30);
        if (rebuild) { rebuild(missile); rebuilt=true; how="rebuilt natively"; }
    }
    if (!rebuilt && before.object==object) {
        // Same object, so the same meshes: turn the old matrices from the
        // previous occupant's angles to the launch angles (Q = Rnew * Rold^T).
        double rOld[3][3],rNew[3][3],q[3][3]{};
        ItemRotation(before.x_rot,before.y_rot,before.z_rot,rOld);
        ItemRotation(pos.x_rot,pos.y_rot,pos.z_rot,rNew);
        for (int i=0;i<3;++i) for (int j=0;j<3;++j) for (int n=0;n<3;++n) q[i][j]+=rNew[i][n]*rOld[j][n];
        for (int m=0;m<33;++m) {
            int32_t* mx=matrices+m*12;
            double out[3][4]{};
            for (int i=0;i<3;++i) for (int c=0;c<4;++c) for (int n=0;n<3;++n) out[i][c]+=q[i][n]*mx[n*4+c];
            for (int i=0;i<3;++i) for (int c=0;c<4;++c) mx[i*4+c]=int32_t(std::lround(out[i][c]));
        }
        rebuilt=true;
        how="turned to the launch pose";
    }
    // Anything else would draw another object's meshes: draw nothing until
    // the game rebuilds them (a zero matrix collapses the mesh to a point).
    if (!rebuilt) std::memset(matrices,0,0x630);
    std::memcpy(missile+0x1f0,missile+0x820,0x630);
    static int logged=0;
    if (logged<8) {
        ++logged;
        LogF("firstperson: projectile %d (object %d) launch matrices %s (slot held object %d at y_rot %d)",
             weapon,object,how,
             before.object,before.y_rot);
    }
}

void FireProjectile(hook::InlineHook& hook,int weapon,int object) {
    const auto original=hook.Original<void (__cdecl*)()>();
    if (!g_boundDll || !g_boundBase || !g_boundDll->nextItemFree ||
        !g_boundDll->items || !g_boundDll->itemNewRoom || !MotionReady() ||
        *Ptr<int16_t>(g_boundDll->lara+4)!=weapon) {
        original(); return;
    }
    GunPose gun{};
    const int16_t index=*Ptr<int16_t>(g_boundDll->nextItemFree);
    if (index<0 || !BuildGunPose(1,gun)) { original(); return; }
    const ProjectileSlot before=SnapshotProjectileSlot(index);
    original();
    RetargetProjectile(index,weapon,object,gun,before);
}

void __cdecl Detour_FireHarpoon() {
    FireProjectile(g_hFireHarpoon,g_boundDll && g_boundDll->module[4]==L'2' ? 7 : 8,
                   g_boundDll && g_boundDll->module[4]==L'2' ? 0xF9 : 0x136);
}
void __cdecl Detour_FireRocket() { FireProjectile(g_hFireRocket,6,0x135); }
void __cdecl Detour_FireGrenade() { FireProjectile(g_hFireGrenade,7,0x137); }
void __cdecl Detour_AnimateShotgun(int weapon) {
    const auto original=g_hAnimateShotgun.Original<void (__cdecl*)(int)>();
    if (weapon!=6 || !g_boundDll || g_boundDll->module[4]!=L'2' ||
        !g_boundDll->nextItemFree || !g_boundDll->items ||
        !g_boundDll->itemNewRoom || !MotionReady()) {
        original(weapon); return;
    }
    GunPose gun{};
    const int16_t index=*Ptr<int16_t>(g_boundDll->nextItemFree);
    if (index<0 || !BuildGunPose(1,gun)) { original(weapon); return; }
    const ProjectileSlot before=SnapshotProjectileSlot(index);
    original(weapon);
    RetargetProjectile(index,6,0xF8,gun,before);
}

// Observe the actual native roll turn at its animation boundary, before the
// next input/simulation update can realign Lara to the old VR heading.
void SkipFirstPersonJumpPreparation(uint8_t* item);
void AdvanceLaraAnimation(uint8_t* item) {
    using namespace locomotion;
    const bool observe=item && item==g_headingItem && g_active && g_haveHeading && Gate();
    const int beforeState=observe ? *reinterpret_cast<const int16_t*>(item+off::item_anim_state) : -1;
    const int beforeAnimation=observe ? *reinterpret_cast<const int16_t*>(item+off::item_anim_number) : -1;
    const int jumpRollGame=observe && LaraWaterStatus()==0 ? int(g_boundDll->module[4]-L'0') : 0;
    const int16_t beforeYaw=observe ? reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot : 0;
    SkipFirstPersonJumpPreparation(item);
    g_hAnimateLara.Original<Fn_AnimateLara>()(item);
    if (!observe || !Gate()) return;
    const int afterState=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const int afterAnimation=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
    const int16_t afterYaw=reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot;
    const float turn=NativeRollTurn(beforeState,afterState,beforeAnimation,afterAnimation,
        beforeYaw,afterYaw,LaraWaterStatus()==0 ? jumpRollGame : 0);
    if (turn==0) return;
    // Lara has already turned. Rotate only the separate VR frame, using the
    // same tracking pivot as artificial stick turns; do not recenter the HMD.
    g_heading.Turn(turn);
    VR().PivotHeadFloorOffset(turn);
    g_manualWorld=Rotate(g_manualWorld,turn);
    g_lastHeadWorld=g_heading.World(VR().HeadYawRadians());
    g_lastBodyYaw=Radians(afterYaw);
    auto* analog=Ptr<int16_t>(g_boundDll->analogInput);
    analog[2]=analog[3]=Angle(g_lastHeadWorld);
    g_rootMotion.Reset();
    g_renderTurn.Reset();
    LogF("firstperson: native roll turn 180 degrees state=%d->%d anim=%d->%d head=%.1f body=%.1f",
         beforeState,afterState,beforeAnimation,afterAnimation,g_lastHeadWorld*180/Pi,g_lastBodyYaw*180/Pi);
}

// Pulling up from a ledge into a crawlspace (TR3 lara_col_hang) queues required
// DUCK, but native Lara code never consumes or clears it: AnimateLara ignores
// the item field, and savegames restore it. After that exit it reads 71 for
// good, so treating it as a pending interaction refused every spliced jump and
// landing. Real crouches use the state/goal, which callers check separately.
// Any other required state, and 71 in TR1/2 (no crouch there), is honoured.
bool RequiredStatePending(const uint8_t* item) {
    const int required=*reinterpret_cast<const int16_t*>(item+off::item_required_state);
    return required!=0 && !(BoundGame()==3 && required==71);
}

bool GroundGaitQueueAvailable(const uint8_t* item) {
    const int required=*reinterpret_cast<const int16_t*>(item+off::item_required_state);
    if(!required) return true;
    // TR3 can retain required DUCK after standing. As in TR4/5, that queue
    // must not disable immediate ordinary gait entry or fast backpedal starts.
    // Keep the queue intact and let native standing control check clearance.
    // State 71 is not native crouching in TR1/2. An actual TR3 crouch request,
    // including its Modern Controls toggle, must still own the transition.
    if(!g_active || BoundGame()!=3 || required!=71 || !GroundBodyAvailable(item) ||
       !CanModifyGroundMotion(item) || g_heightCrouch.active ||
       (*Ptr<uint32_t>(g_boundDll->input)&firstperson::PhysicalCrouchInputScope::Duck)) return false;
    return !(NewControls() && AppFlag(drva::app_off::level_type)!=3 &&
        (*Ptr<uint32_t>(g_boundDll->lara+0x40)&firstperson::PhysicalCrouchInputScope::Latch));
}

void AccelerateBackpedalStart(uint8_t* item,uint32_t action) {
    // Animation 41 holds a slow 2-unit step for 16 frames before the normal
    // 10-unit backward loop. Shorten that command-free startup, rather than
    // boosting persistent velocity or borrowing another gait's displacement.
    if ((action&locomotion::Directions)!=locomotion::Back || !g_boundDll->anims ||
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state)!=16 ||
        *reinterpret_cast<const int16_t*>(item+off::item_goal_state)!=16 ||
        *reinterpret_cast<const int16_t*>(item+off::item_anim_number)!=41 ||
        !GroundGaitQueueAvailable(item)) return;
    const auto* anims=*Ptr<const uint8_t*>(g_boundDll->anims);
    if (!anims) return;
    const auto* start=anims+41*off::anim_stride;
    const int16_t first=*reinterpret_cast<const int16_t*>(start+off::anim_frame_base);
    const int16_t last=*reinterpret_cast<const int16_t*>(start+off::anim_frame_end);
    auto& frame=*reinterpret_cast<int16_t*>(item+off::item_frame_number);
    if (*reinterpret_cast<const int16_t*>(start+off::anim_state)!=16 ||
        *reinterpret_cast<const int16_t*>(start+off::anim_commands)!=0 ||
        first<0 || last<=first || frame<first || frame>last) return;
    // Native AnimateLara still runs once, adds its own frame and performs the
    // normal transition to the backward loop, including its native velocity.
    frame=int16_t(std::min(int(frame)+3,int(last)));
}

// Classic sidestep/backpedal root motion advances at walking speed. Keep one
// skeletal update and scale only its horizontal collision-tested displacement.
void __cdecl Detour_AnimateLara(uint8_t* item) {
    auto original = &AdvanceLaraAnimation;
    // Gravity/goal changes can precede current_anim_state. Check both sides
    // of AnimateLara: a grounded tick can execute a jump or relocation command.
    const bool groundMotion=item && item==g_headingItem && CanModifyGroundMotion(item);
    const uint32_t action=groundMotion ? g_groundMoveAction : 0;
    const bool stabilize=g_stabilizeRoot && groundMotion;
    const bool hardStop=g_hardStopRoot && groundMotion;
    if (!action && !stabilize && !hardStop) {
        if (g_stabilizeRoot) g_rootMotion.Reset();
        const bool crawl=g_crouchDrive && item==g_headingItem && CanSteerCrouch(item);
        PHD_3DPOS before{};
        if (crawl) before=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos);
        ApplyCrouchTravelHeading(item);
        original(item);
        if (crawl && CanSteerCrouch(item)) {
            auto& pos=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos);
            const double distance=std::hypot(double(pos.x_pos)-before.x_pos,double(pos.z_pos)-before.z_pos);
            // Correct actual native displacement, including negative-speed stopping clips.
            // Collision still runs afterwards; leave authored relocations and Y untouched.
            if (distance>0 && distance<=128 && g_crouchGaitChange) {
                // The stick reversed: don't coast the old way while it stops.
                pos.x_pos=before.x_pos;pos.z_pos=before.z_pos;
            } else if (distance>0 && distance<=128) {
                pos.x_pos=before.x_pos+int32_t(std::lround(std::sin(g_crouchTravelYaw)*distance));
                pos.z_pos=before.z_pos+int32_t(std::lround(std::cos(g_crouchTravelYaw)*distance));
            }
        }
        ApplyCrouchTravelHeading(item);
        return;
    }
    auto& pos = *reinterpret_cast<PHD_3DPOS*>(item + off::item_pos);
    const int32_t oldX = pos.x_pos, oldZ = pos.z_pos;
    if (action) AccelerateBackpedalStart(item,action);
    original(item);
    const double distance=std::hypot(double(pos.x_pos)-oldX,double(pos.z_pos)-oldZ);
    if (!CanModifyGroundMotion(item) || distance>256) {
        // Leave native jumps, falls, interactions and authored relocations
        // untouched. Validate BEFORE applying the directional multiplier.
        g_rootMotion.Reset();
        return;
    }
    const bool changingGait=action && !locomotion::GroundGaitMatchesAction(
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state),action,BoundGame());
    if (hardStop || changingGait) {
        // Keep the stopping animation, Y/gravity and subsequent collision.
        // Room-scale drag already happened BEFORE this snapshot, so only the
        // animation's residual horizontal movement is canceled, not real steps.
        pos.x_pos=oldX; pos.z_pos=oldZ;
        *reinterpret_cast<int16_t*>(item+off::item_speed)=0;
        g_rootMotion.Reset();
        return;
    }
    // Input may ask for side/back while the native run is still stopping.
    // Only the resulting, matching gait supplies the directional velocity.
    // Cancel outgoing movement above, before its collision routine runs, and
    // start the new gait on the very tick AnimateLara transitions into it.
    const int scale=locomotion::DirectionalRootScale(action,false);
    if (distance*scale>256) { g_rootMotion.Reset(); return; }
    pos.x_pos = oldX + (pos.x_pos - oldX) * scale;
    pos.z_pos = oldZ + (pos.z_pos - oldZ) * scale;
    // Scale this displacement only. Native gravity animation reuses item_speed
    // from the previous tick; writing our boosted/filtered speed back can feed
    // it into a fall and multiply it again while a ground state is still set.
    // Native animation has run exactly once; its collision routine has NOT.
    // Never straighten a collision-resolved position or touch vertical motion.
    if (stabilize) {
        locomotion::Vec step;
        if (g_rootMotion.Step({float(pos.x_pos-oldX),float(pos.z_pos-oldZ)},
            g_stabilizeDirection,*reinterpret_cast<int16_t*>(item+off::item_anim_state),
            g_stabilizeAction,step)) {
            pos.x_pos=oldX+int32_t(step.x); pos.z_pos=oldZ+int32_t(step.z);
        }
    }
}

void __cdecl Detour_LaraGun() {
    if (g_crouchWeaponScope) g_crouchWeaponScope->Finish();
    CommitPhysicalFlareThrow();
    bool injected=false;
    bool observed=false;
    uint32_t beforeInput=0;
    int beforeStatus=-1;
    if (g_active && g_haveHeading && Gate() && g_boundDll &&
        g_boundBase && GameDllBound()==g_boundDll &&
        GameDllBase()==g_boundBase &&
        *Ptr<uint8_t*>(g_boundDll->laraItem)==g_headingItem) {
        auto& input=*Ptr<uint32_t>(g_boundDll->input);
        observed=true;
        beforeInput=input;
        beforeStatus=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
        if (g_nativeEquipRequested &&
            (beforeStatus==g_nativeEquipStatus ||
             (g_nativeEquipHoldMode &&
              (beforeStatus==0 || beforeStatus==2 || beforeStatus==4))) &&
            !(input&0x20u)) {
            // Animation and collision handlers run between LaraAboveWater's
            // entry and LaraGun. Set the Draw Guns bit at its actual consumer.
            input|=0x20u;
            injected=true;
        }
    }
    {
        GunHapticScope shots;
        auto* item=g_boundDll && g_boundBase ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
        const bool crouch=CrouchWeaponsEligible(item);
        const int16_t state=crouch ? *reinterpret_cast<int16_t*>(item+off::item_anim_state) : 0;
        // Only the weapon dispatcher sees standing; animation, root and collision stay crouched.
        if (crouch) *reinterpret_cast<int16_t*>(item+off::item_anim_state)=2;
        g_hLaraGun.Original<Fn_LaraGun>()();
        if (crouch) *reinterpret_cast<int16_t*>(item+off::item_anim_state)=state;
    }
    if (observed && g_boundDll) {
        const int afterStatus=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
        if ((injected && beforeStatus==0) || beforeStatus!=afterStatus ||
            beforeStatus!=g_lastGunTraceStatus)
            LogF("firstperson: LaraGun status %d -> %d input=%08X applied=%08X LT=%u hp=%d state=%d",
                 beforeStatus,afterStatus,beforeInput,
                 beforeInput|(injected ? 0x20u : 0u),unsigned(g_lastRawLT),
                 int(*reinterpret_cast<const int16_t*>(g_headingItem+off::item_hit_points)),
                 int(*reinterpret_cast<const int16_t*>(g_headingItem+off::item_anim_state)));
        g_lastGunTraceStatus=afterStatus;
        if (injected) *Ptr<uint32_t>(g_boundDll->input)&=~0x20u;
    }
}

bool OrdinaryGroundAnimation(const uint8_t* item) {
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const int animation=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
    return (state==1 && (animation==0 || animation==6 || animation==8 || animation==10)) ||
        (state==0 && ((animation>=1 && animation<=5) || animation==7 || animation==9 || animation==20 || animation==21)) ||
        (state==2 && (animation==11 || animation==103)) ||
        (state==16 && animation>=38 && animation<=41) ||
        (state==22 && (animation==65 || animation==66)) ||
        (state==21 && (animation==67 || animation==68));
}

bool GroundJumpControlsAvailable() {
    if(!g_boundDll || !g_boundBase || InCutscene() || AppFlag(drva::app_off::level_type)==3) return false;
    // TR1-3 has no TR4/5 bDisableLaraControl/spot-camera flags. Native
    // cinematic levels, cinematic camera and TR3 extra-animation sequences
    // own control. Playable fixed/heavy cameras only own presentation.
    if(BoundGame()==3 && (*Ptr<uint16_t>(g_boundDll->lara+60)&4u)) return false;
    const int camera=*Ptr<int32_t>(g_boundDll->camera+off::camera_type);
    return camera>=0 && camera<=5 && camera!=kCamCinematic;
}
bool GroundJumpReady(const uint8_t* item) {
    // Jump priority is a VR gameplay input feature in either camera mode.
    // First-person heading/calibration may legitimately be absent in third person.
    if (!item || !g_boundDll || !g_boundBase || !Cfg().enabled || !VR().active() ||
        !VR().poseValid() || g_shifted || InInventory() || InTitle() || InCutscene() ||
        item!=*Ptr<uint8_t*>(g_boundDll->laraItem) || !CanWalk(item) ||
        (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u) ||
        RequiredStatePending(item) ||
        !OrdinaryGroundAnimation(item)) return false;
    if (g_boundDll->module[4]==L'3' && (*Ptr<uint16_t>(g_boundDll->lara+60)&4u)) return false;
    if(!GroundJumpControlsAvailable()) return false;
    const int goal=*reinterpret_cast<const int16_t*>(item+off::item_goal_state);
    // A goal is only a request: keep the tap until current state actually
    // enters compression/takeoff, even across the final stop-to-idle frame.
    return locomotion::IsGroundLocomotionState(goal,BoundGame()) || goal==15 || goal==3;
}

void UpdateGroundJumpCameraContext(const uint8_t* item) {
    // This runs on every non-first-person scene render, including both eyes.
    // Losing a head-camera anchor must not discard a third-person jump tap.
    g_groundJump.Bind(item,AppFlag(drva::app_off::level));
    if (!GroundJumpReady(item)) g_groundJump.Cancel();
}

bool EnterGroundIdle(uint8_t* item) {
    if (!g_boundDll->anims) return false;
    const auto* anims=*Ptr<const uint8_t*>(g_boundDll->anims);
    if (!anims) return false;
    const auto* idle=anims+11*off::anim_stride;
    const int16_t first=*reinterpret_cast<const int16_t*>(idle+off::anim_frame_base);
    const int16_t last=*reinterpret_cast<const int16_t*>(idle+off::anim_frame_end);
    // TR1/2 standing entry has a single frame (base == end). GetChange
    // checks base+1 before the end-of-animation jump to the idle loop.
    if (*reinterpret_cast<const int16_t*>(idle+off::anim_state)!=2 ||
        *reinterpret_cast<const int16_t*>(idle+off::anim_commands)!=0 ||
        first<0 || last<first) return false;
    *reinterpret_cast<int16_t*>(item+off::item_anim_number)=11;
    *reinterpret_cast<int16_t*>(item+off::item_frame_number)=first;
    *reinterpret_cast<int16_t*>(item+off::item_anim_state)=2;
    *reinterpret_cast<int16_t*>(item+off::item_goal_state)=2;
    *reinterpret_cast<int16_t*>(item+off::item_speed)=0;
    g_rootMotion.Reset();
    return true;
}

void PrepareGroundDirection(uint8_t* item,uint32_t action) {
    using namespace locomotion;
    // Shorten ordinary forward/side/back gait handoffs. Let native lara_as_stop
    // perform its floor/ceiling checks and choose the target animation itself.
    // Never splice a landing, step-up/down, jump or interaction animation.
    if (!g_boundDll->anims || !CanModifyGroundMotion(item) ||
        (*Ptr<uint32_t>(g_boundDll->input)&(0x10|0x40|0x100|0x1000)) ||
        !GroundGaitQueueAvailable(item)) return;
    const auto direction=action&Directions;
    if (direction!=StepLeft && direction!=StepRight && direction!=Back && direction!=Forward) return;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const int animation=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
    const int goal=*reinterpret_cast<const int16_t*>(item+off::item_goal_state);
    const bool stopping=animation==38 || animation==39 || animation==66 || animation==68;
    if (GroundGaitMatchesAction(state,action,BoundGame()) && !stopping && goal==state) return;
    if (OrdinaryGroundAnimation(item)) EnterGroundIdle(item);
}

// Native run -> jump clips 16/18 each move forward for seven grounded frames
// before their end command enables gravity. Their state-3 collision
// (lara_col_forwardjump) has no run-off-the-edge test while gravity is off, so
// a jump accepted on the last supported running stride glides over the drop
// for the whole run-up -- the original game's late-press maximum-distance
// jump. Hold Jump until the NEXT stride would leave the floor. Releasing it
// earlier, to finish the run-up at the edge, took off up to eight strides
// short and missed the widest gaps. Every stride frame dispatches state 3
// (verify_jump_priority.py), so the last stride is always accepted.
int RunningJumpLookahead() {
    if (!g_boundDll->anims || !g_boundDll->getFloor || !g_boundDll->getHeight) return 0;
    const auto* anims=*Ptr<const uint8_t*>(g_boundDll->anims);
    if (!anims) return 0;
    for (int clip:{16,18}) {
        const auto* a=anims+clip*off::anim_stride;
        const int frames=*reinterpret_cast<const int16_t*>(a+off::anim_frame_end)-*reinterpret_cast<const int16_t*>(a+off::anim_frame_base)+1;
        const int speed=*reinterpret_cast<const int32_t*>(a+12)>>16;
        if (*reinterpret_cast<const int16_t*>(a+10)!=3 || frames!=7 || speed!=47 ||
            *reinterpret_cast<const int32_t*>(a+16)!=0) return 0;
    }
    return 47; // one running stride
}

bool RunningJumpEdgeAhead(const uint8_t* item,int distance) {
    using Fn_GetFloor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    using Fn_GetHeight=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);
    const auto& p=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const float yaw=locomotion::Radians(p.y_rot);
    // Match AnimateLara's signed 14-bit sin/cos displacement, including its
    // per-tick truncation. Rounding a single long ray can mistime diagonals.
    const int dx=(int(std::sin(yaw)*16384.f)*47)>>14;
    const int dz=(int(std::cos(yaw)*16384.f)*47)>>14;
    int floorY=p.y_pos;
    // Sample the whole run-up, not just its endpoint: a narrow gap can have
    // solid ground on its far side. Query local room copies; never move Lara.
    for (int step=0;step<=distance;step+=47) {
        int16_t room=*reinterpret_cast<const int16_t*>(item+off::item_room_number);
        const int x=p.x_pos+dx*(step/47),z=p.z_pos+dz*(step/47);
        void* floor=reinterpret_cast<Fn_GetFloor>(g_boundBase+g_boundDll->getFloor)(x,floorY-381,z,&room);
        if (!floor) return false; // Missing geometry is not a verified ledge.
        const int height=reinterpret_cast<Fn_GetHeight>(g_boundBase+g_boundDll->getHeight)(floor,x,floorY-381,z);
        if (height==-32512 || height-floorY>384) return step>0;
        if (height-floorY < -384) return false; // Wall/up-step, not a drop.
        floorY=height;
    }
    return false;
}

// Held forward Jump waits for the native running-jump run-up at a ledge.
// Native control/collision still own compression, takeoff and clearance.
struct GroundJumpInputScope {
    uint8_t* item;
    uint32_t* input=nullptr;
    bool injected=false;
    bool suppressed=false,waiting=false,withheld=false;
    int lookahead=0;
    explicit GroundJumpInputScope(uint8_t* target,double now):item(target) {
        g_groundJump.Bind(item,AppFlag(drva::app_off::level));
        if (!GroundJumpReady(item)) { g_groundJump.Cancel(); return; }
        input=Ptr<uint32_t>(g_boundDll->input);
        if (*input&(0x100u|0x1000u)) { g_groundJump.Cancel();input=nullptr;return; }
        const bool forward=(g_active && g_haveHeading && g_haveManualInput)
            ? locomotion::MovementAction(g_manualLocal)==locomotion::Forward
            : (*input&locomotion::Directions)==locomotion::Forward;
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        // First-person VR already forces Modern Controls. Classic controls
        // have a separate stride-readiness gate; keep their native timing.
        const bool runIntent=NewControls() && forward && !(*input&locomotion::Walk) && (state==0 || state==1 || state==2);
        if (Cfg().runningLedgeJump && g_groundJump.held && !g_groundJump.edgeBlocked && runIntent &&
            (g_groundJump.edgeWaiting || g_groundJump.Wants(now)) && (lookahead=RunningJumpLookahead())) {
            waiting=g_groundJump.edgeWaiting=true;
        } else if (g_groundJump.edgeWaiting) g_groundJump.Cancel();
        if (waiting || (g_groundJump.edgeBlocked && g_groundJump.held)) {
            withheld=true;suppressed=(*input&0x10u)!=0; *input&=~uint32_t(0x10u); return;
        }
        if (g_groundJump.Wants(now) && !(*input&0x10u)) { *input|=0x10u;injected=true; }
    }
    void Prepare() {
        if (waiting) {
            if (!GroundJumpReady(item)) { g_groundJump.Cancel(); return; }
            // Startup gaits must reach the real run loop before dispatching.
            if (*reinterpret_cast<const int16_t*>(item+off::item_anim_state)==1 &&
                *reinterpret_cast<const int16_t*>(item+off::item_anim_number)==0 &&
                RunningJumpEdgeAhead(item,lookahead)) {
                *input|=0x10u; injected=!suppressed;
                // Consume only after native simulation actually accepts it.
                // A collision/clearance rejection may leave Lara running.
                g_groundMoveAction=0; g_stabilizeRoot=false; g_rootMotion.Reset();
            }
            return;
        }
        if (!input || !(*input&0x10u) || !GroundJumpReady(item)) return;
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        const int animation=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
        // Preserve running momentum and the idle loop's always-open dispatch.
        if ((state==1 && animation==0) || (state==2 && animation==103)) return;
        // Walk/start/stop gaits have no immediate jump dispatch. Restart the
        // verified idle entry even on its last frame (185+1 misses compression).
        EnterGroundIdle(item);
    }
    ~GroundJumpInputScope() {
        if (!input) return;
        // A requested goal isn't proof of takeoff; wait for the actual state.
        if (!GroundJumpReady(item)) g_groundJump.Cancel();
        if (injected) *input&=~uint32_t(0x10u);
        if (suppressed) *input|=0x10u;
    }
};


// Inject only within the native above-water tick: LaraHangTest and
// lara_col_hang retain grab, clearance, animation and collision ownership.
struct LedgePullInputScope {
    uint32_t* input=nullptr;
    uint32_t directions=0;
    int16_t* heading=nullptr;int16_t savedHeading=0;
    explicit LedgePullInputScope(uint8_t* item,double now) {
        bool eligible=item && item==g_headingItem && g_active && g_haveHeading &&
            Cfg().gamepadEnabled && !g_shifted && Gate() && !InteractionAligning() &&
            item==*Ptr<uint8_t*>(g_boundDll->laraItem) &&
            g_headingLevel==AppFlag(drva::app_off::level) && LaraWaterStatus()==0 &&
            *reinterpret_cast<const int16_t*>(item+off::item_anim_state)==10 &&
            *reinterpret_cast<const int16_t*>(item+off::item_goal_state)==10 &&
            *reinterpret_cast<const int16_t*>(item+off::item_anim_number)==96 &&
            !(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) &&
            (!g_haveManualInput || locomotion::Length(g_manualLocal)<.0001f);
        auto* nativeInput=eligible ? Ptr<uint32_t>(g_boundDll->input) : nullptr;
        // Retain TR1-3 native grab/drop rules: modern uses the grab latch;
        // tank controls require held Action. Explicit movement always wins.
        const bool autoGrab=NewControls() && AppFlag(drva::app_off::level_type)!=3;
        eligible=eligible && (autoGrab ? (*Ptr<uint16_t>(g_boundDll->lara+60)&0x8000u)!=0 :
            (*nativeInput&0x40u)!=0) &&
            !(*nativeInput&(locomotion::Directions|0x10u|0x100u|0x1000u));
        vr::HmdMatrix34_t head{},left{},right{};
        eligible=eligible && VR().HeadPose(head) && VR().ControllerPose(0,left) && VR().ControllerPose(1,right);
        if (g_ledgePull.Update(eligible,uint64_t(std::max(0.,now)*1000),head.m[1][3],left.m[1][3],right.m[1][3])) {
            input=nativeInput;directions=*input&locomotion::Directions;
            *input=(*input&~locomotion::Directions)|locomotion::Forward;
            // Native modern hang remaps Forward by camTurn. Aim this request
            // into the ledge without rotating Lara or persisting a camera yaw.
            heading=Ptr<int16_t>(g_boundDll->analogInput)+2;savedHeading=*heading;
            *heading=reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot;
        }
    }
    ~LedgePullInputScope() {
        if (input) *input=(*input&~locomotion::Directions)|directions;
        if (heading) *heading=savedHeading;
    }
};

bool CanObserveLedgeCatch(const uint8_t* item) {
    return item && g_boundDll && g_boundBase && Cfg().enabled && VR().active() &&
        VR().poseValid() && !InInventory() && !InTitle() && !InCutscene() &&
        item==*Ptr<uint8_t*>(g_boundDll->laraItem) && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0;
}
struct LedgeCatchScope {
    uint8_t* item;
    explicit LedgeCatchScope(uint8_t* target):item(target) {
        if (!CanObserveLedgeCatch(item)) { g_ledgeCatch.Reset();return; }
        const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
        g_ledgeCatch.Before(true,item,AppFlag(drva::app_off::level),
            *reinterpret_cast<const int16_t*>(item+off::item_anim_state),
            (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)!=0,
            pos.x_pos,pos.y_pos,pos.z_pos);
    }
    ~LedgeCatchScope() {
        if (!CanObserveLedgeCatch(item)) { g_ledgeCatch.Reset();return; }
        const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
        if (g_ledgeCatch.After(true,*reinterpret_cast<const int16_t*>(item+off::item_anim_state),
                (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)!=0,
                pos.x_pos,pos.y_pos,pos.z_pos)) VR().LedgeCatchHaptic();
    }
};

// Stationary full-body tracking retains yaw slack instead of asking native
// armed controls to turn Lara toward every small head movement.
struct IdleTrackedGunHeadingScope {
    int16_t* heading=nullptr;int16_t saved=0;
    explicit IdleTrackedGunHeadingScope(uint8_t* item) {
        if(!item || item!=g_headingItem || !Cfg().firstPersonFullBodyIK ||
           !MotionReady() || !NewControls() || !CanModifyGroundMotion(item) ||
           g_shifted || g_jumpPressed || UseLandingCamera(item) ||
           (g_haveManualInput && locomotion::Length(g_manualLocal)>.0001f)) return;
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        if(state!=2 && state!=6 && state!=7 && state!=20) return;
        if(*Ptr<uint32_t>(g_boundDll->input)&(locomotion::Directions|0x10u|0x100u|0x1000u)) return;
        auto* analog=Ptr<int16_t>(g_boundDll->analogInput);
        if(analog[0] || analog[1]) return;
        heading=analog+2;saved=*heading;
        *heading=reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot;
    }
    ~IdleTrackedGunHeadingScope() { if(heading) *heading=saved; }
};

// Native modern compress rotates toward the analog stick before selecting
// the digital side/back jump. The VR hook already supplied head-relative
// facing and direction, so that second rotation would skew the launch.
struct DirectionalJumpAxesScope {
    int16_t* axes=nullptr;int16_t saved[4]{};
    bool lockHeading=false;
    explicit DirectionalJumpAxesScope(uint8_t* item) {
        if(!item || item!=g_headingItem || !g_active || !g_haveHeading || !Gate() ||
           !Cfg().gamepadEnabled || !NewControls() || !g_haveManualInput || g_shifted ||
           AppFlag(drva::app_off::level_type)==3 || LaraWaterStatus()!=0 ||
           *reinterpret_cast<const int16_t*>(item+off::item_hit_points)<=0) return;
        const auto direction=locomotion::MovementAction(g_manualLocal,true)&locomotion::Directions;
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        if(direction==0 || direction==locomotion::Forward) {
            const uint32_t input=*Ptr<uint32_t>(g_boundDll->input);
            if(state!=15 && (state!=2 || !(input&0x10u))) return;
            // Neutral tracked sticks must not erase keyboard/D-pad movement.
            if(direction==0 && (input&locomotion::Directions)) return;
            // ModernControlsGunRotation calls atan2 even for (0,0), then
            // adds camTurn. Physical body-follow yaw slack can therefore
            // inject Left/Right into a neutral jump. We already selected the
            // digital jump direction and body heading above; keep native
            // STOP/compression in that same frame, including forward jumps.
            lockHeading=true;
        } else if(direction!=locomotion::Left && direction!=locomotion::Right && direction!=locomotion::Back) return;
        const int status=*Ptr<int16_t>(g_boundDll->lara+2),weapon=CurrentMotionWeapon();
        const int game=g_boundDll->module[4]-L'0';
        // Verified ModernControlsTankyGuns rules: TR1 has no flare; TR2's
        // flare is 8 and TR3's is 9. Their ready/draw branches differ from TR4/5.
        // Armed STOP injects turn bits toward the stick before compression;
        // those bits take priority over Back in native jump selection.
        const bool armed=status==4 || (status==2 && (game==1 || weapon!=(game==2 ? 8 : 9)));
        if(!lockHeading) {
            if(state==15) { if(armed) return; }
            else if(!armed || !CanWalk(item) || !(*Ptr<uint32_t>(g_boundDll->input)&0x10u)) return;
        }
        axes=Ptr<int16_t>(g_boundDll->analogInput);
        for(int i=0;i<4;++i) saved[i]=axes[i];
        axes[0]=axes[1]=0;
        if(lockHeading) axes[2]=axes[3]=reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot;
    }
    ~DirectionalJumpAxesScope() {
        if(axes) {
            axes[0]=saved[0];axes[1]=saved[1];
            if(lockHeading) { axes[2]=saved[2];axes[3]=saved[3]; }
        }
    }
};

#include "JumpParity.inl"

void ObserveJumpLanding(uint8_t* item) {
    const bool eligible=item && g_active && Cfg().firstPersonMovementStabilization && Gate() &&
        item==*Ptr<uint8_t*>(g_boundDll->laraItem) && LaraWaterStatus()==0 && !InteractionAligning() &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0;
    if(!eligible) { g_jumpLanding.Reset();return; }
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const int animation=*reinterpret_cast<const int16_t*>(item+off::item_anim_number);
    g_jumpLanding.Observe(item,AppFlag(drva::app_off::level),true,state,animation,
        reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_pos,
        (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8)!=0,CanWalk(item),
        locomotion::IsLandingAnimation(state,animation),(*Ptr<uint32_t>(g_boundDll->input)&0x10u)!=0);
}

bool PhysicalPostureEligible(const uint8_t* item) {
    return Cfg().firstPersonPhysicalCrouch && Cfg().firstPersonFullBodyIK &&
        Cfg().positionalTracking && Cfg().firstPersonHeadTranslation &&
        g_boundDll && g_boundBase && BoundGame()>=1 && BoundGame()<=3 &&
        g_active && g_haveHeading && Gate() && VR().poseValid() && !InInventory() &&
        item && item==g_headingItem && item==*Ptr<uint8_t*>(g_boundDll->laraItem) &&
        LaraWaterStatus()==0 && !InteractionAligning() &&
        (CanWalk(item) || CanUseCrouchCamera(item));
}
bool PhysicalCrouchEligible(const uint8_t* item) {
    return BoundGame()==3 && PhysicalPostureEligible(item);
}

#include "ThirdPersonBackHop.inl"

void __cdecl Detour_LaraAboveWater(uint8_t* item, void* nativeCollision) {
    using namespace locomotion;
    FinishFirstPersonLanding(item);
    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;
    LedgeCatchScope catchImpact(item);
    GroundJumpInputScope jumpInput(item,TurnTime());
    g_dragPrevious = g_dragCurrent;
    g_groundMoveAction = 0;
    g_stabilizeRoot = g_hardStopRoot = false;
    if (item && item == g_headingItem && g_active && g_haveHeading && Gate() && !InteractionAligning()) {
        const int state = *reinterpret_cast<int16_t*>(item + off::item_anim_state);
        const bool ground = CanWalk(item);
        const bool jump = IsJumpSteeringState(state) && LaraWaterStatus() == 0 &&
            *reinterpret_cast<int16_t*>(item + off::item_hit_points) > 0;
        const float head = g_heading.World(VR().HeadYawRadians());
        auto& pos = *reinterpret_cast<PHD_3DPOS*>(item + off::item_pos);
        auto* analog = Ptr<int16_t>(g_boundDll->analogInput);
        auto& input = *Ptr<uint32_t>(g_boundDll->input);
        if (CanSteerCrouch(item) && g_haveManualInput && !g_shifted && Length(g_manualLocal)>0) {
            const Vec world=Cfg().firstPersonMoveWithHead ? Rotate(g_manualLocal,head) : g_manualWorld;
            g_crouchDrive=true;g_crouchTravelYaw=std::atan2(world.x,world.z);
            // LS back is a native crawl-back, feet first. Turning Lara round to
            // crawl forward instead left her head at a vent's ledge, where the
            // native crawl-to-hang (Back + Fire, drop BEHIND her) can't start.
            // Once backing up, a wider sector keeps diagonals from flickering.
            g_crouchBack=g_manualLocal.z<0 &&
                -g_manualLocal.z>std::fabs(g_manualLocal.x)*(state==86 ? .5f : .9f);
            g_crouchGaitChange=g_crouchBack ? state==81 : state==86;
            ApplyCrouchTravelHeading(item);
            const Vec decoded=SimulationStick(world,head,std::min(32767.f,Length(g_manualLocal)*32767.f));
            analog[0]=int16_t(std::round(decoded.x));analog[1]=int16_t(std::round(decoded.z));
            analog[2]=analog[3]=Angle(head);
            input=(input&~Directions)|(g_crouchBack ? Back : Forward);
        }
        if (CanSteerMonkeyBars(item) && g_haveManualInput && !g_shifted && Length(g_manualLocal)>0) {
            // Native monkey controls read camTurn even though the rendered VR
            // camera is decoupled from it. Rebuild their inputs AFTER native
            // conversion, from the original LS intent and current VR heading.
            const Vec world=Cfg().firstPersonMoveWithHead ? Rotate(g_manualLocal,head) : g_manualWorld;
            const float magnitude=std::min(32767.f,std::hypot(float(analog[0]),float(analog[1])));
            const Vec decoded=SimulationStick(world,head,magnitude);
            analog[0]=int16_t(std::round(decoded.x));analog[1]=int16_t(std::round(decoded.z));
            analog[2]=analog[3]=Angle(head);
            // Modern hang2/swing use Forward to request traversal and steer
            // toward atan2(axes)+camTurn. Tank mode selects native body-local
            // traverse/half-turn animations; StepLeft/Right are not turn bits.
            const uint32_t action=NewControls() ? Forward :
                (MovementAction(Rotate(world,-Radians(pos.y_rot)))&Directions);
            input=(input&~Directions)|action;
            // Do not set Lara yaw, move_angle, speed or ground gait: her native
            // animation and ceiling collision retain ownership of the grip.
        }
        const bool wade = CanWade(item);
        if ((ground || jump || wade) && g_haveManualInput) {
            g_hardStopRoot = ground && CanModifyGroundMotion(item) &&
                !g_shifted && !(g_jumpPressed && !jumpInput.withheld) &&
                Length(g_manualLocal) <= 0.0001f &&
                !(input & (Directions | 0x10u | 0x100u));
            // This runs AFTER inputGet's axial deadzones and LaraControl's
            // direction-bit conversion. Keep a single heading through stop,
            // compression and forward-jump; neither old camera yaw nor the
            // per-axis deadzone may rotate the requested direction.
            analog[2] = analog[3] = Angle(head); // camTurn, oldCamTurn
            if (Length(g_manualWorld) > 0 && !g_shifted) {
                const Vec directionalWorld = MovementWorld(g_manualLocal, head);
                const float magnitude = std::sqrt(float(analog[0]) * analog[0] +
                                                   float(analog[1]) * analog[1]);
                if (magnitude > 0) {
                    // Native ground gaits are cardinal relative to Lara/HMD.
                    // Cardinalising the analog vector as well as its action
                    // bit prevents ModernControlsRotation from turning a
                    // forward-dominant diagonal away from the headset.
                    const Vec steeringWorld = (ground || wade || state == 15)
                        ? directionalWorld : g_manualWorld;
                    const Vec decoded = SimulationStick(steeringWorld, head, magnitude);
                    analog[0] = static_cast<int16_t>(std::round(decoded.x));
                    analog[1] = static_cast<int16_t>(std::round(decoded.z));
                }
                // Keep Lara facing the HMD and choose a native animation for
                // the direction relative to it. Ground-left/right are real
                // sidesteps; during compression they become native side-jump
                // directions. The airborne forward-jump path keeps the launch
                // heading established here.
                if (ground || wade || state == 15) {
                    const bool preparingJump = (ground && !jumpInput.withheld && (g_jumpPressed || (input&0x10u))) || state == 15;
                    const uint32_t action = MovementAction(g_manualLocal, preparingJump);
                    pos.y_rot = Angle(head);
                    *Ptr<int16_t>(g_boundDll->lara + 252) = 0; // turn_rate
                    // AnimateLara consumes move_angle before the native
                    // collision routine gets a chance to set it. Publishing
                    // the selected direction here prevents side/back gaits
                    // from taking one slow forward step every frame.
                    *Ptr<int16_t>(g_boundDll->lara + 254) =
                        Angle(MovementYaw(g_manualLocal, head));
                    input = (input & ~Directions) | action;
                    if (ground && !preparingJump)
                        g_groundMoveAction = action;
                    if (ground && !preparingJump &&
                        Cfg().firstPersonMovementStabilization) {
                        g_stabilizeRoot = true;
                        g_stabilizeDirection = directionalWorld;
                        g_stabilizeAction = action;
                    }
                }
            }
        }
        if (!g_stabilizeRoot) g_rootMotion.Reset();
        const Vec dragged = DragBody(item);
        if (Cfg().firstPersonDriftLog) {
            static uint64_t last = 0;
            static int lastState = -1;
            const uint64_t now = GetTickCount64();
            if (now - last >= 500 || (jump && state != lastState)) {
                last = now;
                Vec pending;
                VR().HeadFloorOffset(pending.x, pending.z);
                LogF("locomotion: state=%d head=%.1f body=%.1f cam=%.1f "
                     "manual=(%+.2f,%+.2f) pending=(%+.3f,%+.3f)m "
                     "drag=(%+.3f,%+.3f)m input=%08X",
                     state, head * 180 / Pi, Radians(pos.y_rot) * 180 / Pi,
                     Radians(analog[2]) * 180 / Pi, g_manualWorld.x, g_manualWorld.z,
                     pending.x, pending.z, dragged.x, dragged.z, input);
            }
            lastState = state;
        }
    }
    TurnUprightJump(item);
    jumpInput.Prepare();
    ObserveJumpLanding(item);
    if (g_groundMoveAction) PrepareGroundDirection(item,g_groundMoveAction);
    const bool airborneBefore=item && (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u);
    const int fallBefore=airborneBefore ? *reinterpret_cast<const int16_t*>(item+36) : 0;
    {
        // Keep posture ownership through crawl -> duck -> stand, including
        // native transition frames that cannot accept crawl steering.
        const bool physicalDuck=g_physicalCrouchCamera && PhysicalCrouchEligible(item);
        firstperson::PhysicalCrouchInputScope physicalCrouch(
            physicalDuck ? Ptr<uint32_t>(g_boundDll->input) : nullptr,
            physicalDuck ? Ptr<uint32_t>(g_boundDll->lara+0x40) : nullptr,
            physicalDuck && NewControls() && AppFlag(drva::app_off::level_type)!=3,g_heightCrouch.active);
        LedgePullInputScope pull(item,TurnTime());
        CrouchWeaponScope crouchWeapons(item);
        IdleTrackedGunHeadingScope idleGunHeading(item);
        DirectionalJumpAxesScope jumpAxes(item);
        RoomscaleCollisionScope roomscaleCollision(item);
        ThirdPersonBackHopScope backHop(item);
        g_hLaraAboveWater.Original<Fn_LaraAboveWater>()(item, nativeCollision);
    }
    AdvancePhysicalSwitch(item,nativeCollision,GetTickCount64());
    ObserveJumpLanding(item);
    FinishFirstPersonLanding(item,airborneBefore);
    // Soft landings keep the stabilized eye (hard ones play the native
    // crouch-and-rise via UseLandingCamera); give them a short weighted dip.
    if(airborneBefore && item && g_active && item==g_headingItem && Cfg().firstPersonMovementStabilization &&
       !(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u) && LaraWaterStatus()==0 &&
       CanWalk(item) && !UseLandingCamera(item))
        g_landingDip.Trigger(TurnTime(),fallBefore,Cfg().firstPersonLandingDip);
    g_groundMoveAction = 0;
    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;
    g_stabilizeRoot = g_hardStopRoot = false;
    AdvancePhysicalButton(item,nativeCollision,GetTickCount64());
}

// Diagnostic for "cannot get close to walls until a view toggle": where the
// rendered camera eye sits relative to Lara's collision root, in her facing
// frame (forward/side, game units), plus the stored standing-eye offset.
void LogEyeRoot(const uint8_t* item,const char* why) {
    static uint64_t next=0;
    const uint64_t now=GetTickCount64();
    const bool toggle=why[0]=='t';
    if(!item || !g_scenePoseValid || (!toggle && (now<next || !Cfg().firstPersonDriftLog || !(CanWalk(item))))) return;
    next=now+1000;
    const auto& root=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const float yaw=locomotion::Radians(root.y_rot);
    float vx=0,vz=0;VR().FirstPersonViewOffset(vx,vz);
    const auto view=locomotion::Rotate(locomotion::Vec{vx,vz},g_heading.base)*LiveWorldUnitsPerMetre();
    const float sx=float(g_scenePose.x_pos-root.x_pos),sz=float(g_scenePose.z_pos-root.z_pos);
    const float dx=sx+view.x,dz=sz+view.z;
    LogF("eye-root %s: forward=%.0f side=%.0f scene-forward=%.0f view=(%.3f,%.3f)m local=(%.0f,%.0f,%.0f) eye=%d "
         "base=%.1f lara=%.1f follower=%.1f state=%d",
         why,dx*std::sin(yaw)+dz*std::cos(yaw),dx*std::cos(yaw)-dz*std::sin(yaw),sx*std::sin(yaw)+sz*std::cos(yaw),
         vx,vz,g_groundEye.local.x,g_groundEye.local.y,g_groundEye.local.z,int(g_groundEye.valid),
         g_heading.base*57.2958f,yaw*57.2958f,g_bodyFollower.valid ? g_bodyFollower.TrackingYaw()*57.2958f : -999.f,
         int(*reinterpret_cast<const int16_t*>(item+off::item_anim_state)));
}

void PivotBodyAroundEye(float oldHeading,float newHeading);
void UpdateLocomotion(PHD_3DPOS& pose) {
    using namespace locomotion;
    g_bodyVisualOffset={};
    g_bodyWallOffset={};
    auto* item = *Ptr<uint8_t*>(g_boundDll->laraItem);
    const int state = *reinterpret_cast<const int16_t*>(item + off::item_anim_state);
    const int nativeEyeY = pose.y_pos;
    const auto& pos = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos);
    const auto& prev = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos_prev);
    const int frac = std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac), 0, 256);
    const Vec body{static_cast<float>(Lerp(prev.x_pos, pos.x_pos, frac)),
                   static_cast<float>(Lerp(prev.z_pos, pos.z_pos, frac))};
    const float scale = LiveWorldUnitsPerMetre();
    const int level=AppFlag(drva::app_off::level);
    const bool sameBody=g_headingItem==item && g_headingLevel==level;
    const bool relocated = Length(body - g_previousBody) > std::max(1024.0f, scale * 2);
    if (g_haveHeading && sameBody && !relocated) {
        // Consume only roomscale displacement actually visible this frame.
        // Native stick movement is absent from these counters. Applying the
        // same interpolation as the body keeps both body and view smooth.
        const Vec shown = g_dragPrevious + (g_dragCurrent - g_dragPrevious) * (frac / 256.0f);
        const Vec used = Rotate(shown - g_dragShown, -g_heading.base);
        VR().ConsumeHeadFloorOffset(used.x, used.z);
        g_dragShown = shown;
    }
    if (!g_haveHeading || !sameBody || relocated) {
        ResetPhysicalHolsters();
        ResetBodyFollower();
        g_rootMotion.Reset();
        g_mountBodyTransition.Reset();
        g_mountRootHeight.Reset();
        g_ledgePull.Reset();
        if(!sameBody || relocated) g_groundJump.Reset();
        g_lastClimbCameraState=-1;
        g_blockCamera.Suspend();
        if (!sameBody || relocated) { g_unarmedArmVisibility={}; g_unarmedTwist[0]={}; g_unarmedTwist[1]={}; }
        const float oldBase=g_heading.base;
        const float bodyTurn=sameBody ? Wrap(Radians(pos.y_rot)-g_lastBodyYaw) : 0;
        const float facing = sameBody && !relocated
            ? Wrap(g_lastHeadWorld+bodyTurn) : Radians(pos.y_rot);
        g_heading.Align(facing, VR().HeadYawRadians());
        g_groundEye.Resume(sameBody,oldBase,g_heading.base,bodyTurn);
        g_stanceEye.Reset();
        g_haveHeading = true;
        g_headingItem = item;
        g_headingLevel = level;
        g_haveManualInput = false;
        g_dragPrevious = g_dragCurrent = g_dragShown = {};
        g_renderTurn.Reset();
        g_bodyTime = {};
        ResetPhysicalSwitch(); ResetPhysicalFlareThrow(); VR().RecenterHead();
        // First person just engaged or resumed (view toggle, water exit, any
        // camera interruption). This frame's eye may still be easing in from
        // the chase camera and the player may not be upright: fitting Lara's
        // size or standing height now can make her a giant with the camera
        // at her chest. Use the same delayed standing calibration as a level
        // load: stand still, head level, then height and body size are fitted.
        FirstPersonRequestStandingCalibration("first person engaged/resumed");
        LogF("locomotion: aligned base=%.1f body=%.1f controls=%s",
             g_heading.base * 180 / Pi, Radians(pos.y_rot) * 180 / Pi,
             NewControls() ? "modern" : "tank");
    }
    g_previousBody = body;
    const float turn = g_renderTurn.Step(TurnTime());
    if (turn != 0) {
        const float oldHeading=g_heading.base;
        g_heading.Turn(turn);
        PivotBodyAroundEye(oldHeading,g_heading.base);
        VR().PivotHeadFloorOffset(turn);
    }
    const bool crouch=CanUseCrouchCamera(item);
    if (Cfg().firstPersonMovementStabilization && (state==3 || state==9 || (state>=25 && state<=28)) &&
        LaraWaterStatus()==0 && g_groundEye.valid) {
        // Keep the calibrated eye through takeoff and the whole ordinary jump,
        // including the reach before ledge contact. Their interpolated neck can still carry
        // the crouched takeoff pose after the state becomes airborne. Follow
        // the collision arc, as for TR4/5's directional jumps; HMD motion is
        // applied separately, without filtering native ascent or descent.
        const Vec flat=Rotate({g_groundEye.local.x,g_groundEye.local.z},g_heading.base);
        pose.x_pos=int32_t(std::lround(body.x+flat.x));
        pose.y_pos=Lerp(prev.y_pos,pos.y_pos,frac)+int32_t(std::lround(g_groundEye.local.y));
        pose.z_pos=int32_t(std::lround(body.z+flat.z));
        g_mountRootHeight.Reset();
    } else if (crouch && Cfg().firstPersonMovementStabilization) {
        const Vec flat=Rotate(g_groundEye.valid ? Vec{g_groundEye.local.x,g_groundEye.local.z} :
            Vec{float(Cfg().firstPersonAnchorX),float(Cfg().firstPersonAnchorZ)},g_heading.base);
        pose.x_pos=int32_t(std::lround(body.x+flat.x));
        pose.y_pos=Lerp(prev.y_pos,pos.y_pos,frac)-336;
        pose.z_pos=int32_t(std::lround(body.z+flat.z));
        g_mountRootHeight.Reset();
    } else if (CanFitStandingBody(item) && !UseLandingCamera(item)) {
        // A mount can finish with a one-tick root step while the native head
        // is already at the new height. Hold that destination across every
        // render of this root pair; g_lastClimbCameraState advances per render,
        // so using it alone jumped back toward the old height on frame two.
        const float nativeHeight=float(nativeEyeY-pos.y_pos);
        const bool mountFinished=IsLedgeMountState(g_lastClimbCameraState,BoundGame()) &&
            nativeHeight>=-950.0f && nativeHeight<=-500.0f;
        if (mountFinished) g_mountRootHeight.Begin(prev.y_pos,pos.y_pos);
        const float bodyY=float(g_mountRootHeight.Apply(prev.y_pos,pos.y_pos,
            Lerp(prev.y_pos,pos.y_pos,frac)));
        const auto eye = g_groundEye.Apply(
            {body.x, bodyY, body.z}, g_heading.base,
            {float(pose.x_pos), float(pose.y_pos), float(pose.z_pos)},
            Radians(prev.y_rot)+Wrap(Radians(pos.y_rot)-Radians(prev.y_rot))*(frac/256.f),
            !CanWalk(item) && !StandingJumpPreparation(item),float(Cfg().firstPersonAnchorX));
        pose.x_pos = static_cast<int32_t>(std::lround(eye.x));
        pose.y_pos = static_cast<int32_t>(std::lround(eye.y));
        pose.z_pos = static_cast<int32_t>(std::lround(eye.z));
    } else g_mountRootHeight.Reset();
    if (Cfg().firstPersonMovementStabilization &&
        (crouch || (CanWalk(item) && !UseLandingCamera(item)))) {
        const int32_t bodyY=g_mountRootHeight.Apply(prev.y_pos,pos.y_pos,Lerp(prev.y_pos,pos.y_pos,frac));
        pose.y_pos=bodyY+int32_t(std::lround(g_stanceEye.Apply(float(pose.y_pos-bodyY),crouch,TurnTime())));
    } else g_stanceEye.Reset();
    if(Cfg().firstPersonPhysicalCrouch && g_groundEye.valid && g_physicalCrouchCamera &&
       (CanWalk(item) || crouch)) {
        // Head tracking already supplies the physical height change.
        pose.y_pos=Lerp(prev.y_pos,pos.y_pos,frac)+int32_t(std::lround(g_groundEye.local.y));
        if(!g_heightCrouch.active && !crouch) g_physicalCrouchCamera=false;
    }
    if (g_active) LogEyeRoot(item,"walk");
    // Soft-landing dip. Keep it through an immediate re-jump so the view
    // never snaps; anything else (ledge, water, hard landing) cancels it.
    if (Cfg().firstPersonMovementStabilization && LaraWaterStatus()==0 &&
        ((CanWalk(item) && !UseLandingCamera(item)) || crouch ||
         state==3 || state==9 || (state>=25 && state<=28)))
        pose.y_pos+=int32_t(std::lround(g_landingDip.Metres(TurnTime())*LiveWorldUnitsPerMetre()));
    else g_landingDip.Reset();
    if (state != g_lastClimbCameraState &&
        (IsLedgeMountState(state,BoundGame()) || IsLedgeMountState(g_lastClimbCameraState,BoundGame()))) {
        LogF("firstperson: pull-up state=%d anim=%d rootY=%d nativeEyeY=%d "
             "viewY=%d standingEye=%d storedHeight=%.0f",
             state, *reinterpret_cast<const int16_t*>(item + off::item_anim_number),
             pos.y_pos, nativeEyeY, pose.y_pos, g_groundEye.valid ? 1 : 0,
             g_groundEye.local.y);
    }
    g_lastClimbCameraState = state;
    if (!CanWalk(item) && !Cfg().firstPersonMovementStabilization) {
        // Physical movement during an interaction must not queue a walk when
        // the animation releases control. Height remains tracked.
        Vec pending;
        VR().HeadFloorOffset(pending.x, pending.z);
        VR().ConsumeHeadFloorOffset(pending.x, pending.z);
    }
    TurnBodyToHead(item, Elapsed(g_bodyTime));
    g_lastBodyYaw=Radians(pos.y_rot);
    pose.y_rot = Angle(g_heading.base);
    g_lastHeadWorld = g_heading.World(VR().HeadYawRadians());
}

// Joint 7 is Lara's torso in all three native skeletons. Read its translation
// before any rendering/physics deformation, with the same interpolation as the
// visible body. Head rotation and its forward anchor must not add vertical bob.
bool BlockTorsoY(const uint8_t* item,int frac,float& y) {
    const auto* a=reinterpret_cast<const int32_t*>(item+off::item_joints_prev+7*off::joint_stride);
    const auto* b=reinterpret_cast<const int32_t*>(item+off::item_joints_cur+7*off::joint_stride);
    const float height=Lerp(a[7],b[7],frac)/16384.f;
    if (height < -1200 || height > -100) return false; // incomplete skeleton
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    y=float(Lerp(prev.y_pos,pos.y_pos,frac))+height;
    return true;
}

void UpdateBlockCamera(const uint8_t* item,PHD_3DPOS& pose,double now) {
    using namespace locomotion;
    auto& camera=g_blockCamera;
    camera.collision=false;
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const int frac=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256);
    if (camera.owner!=item || camera.level!=AppFlag(drva::app_off::level) ||
        !g_boundDll->items || camera.items!=*Ptr<uint8_t*>(g_boundDll->items) || camera.index<0 ||
        LaraWaterStatus()!=0 || *reinterpret_cast<const int16_t*>(item+off::item_hit_points)<=0) {
        camera.Reset(); return;
    }
    const auto* block=camera.items+size_t(camera.index)*off::item_stride;
    const auto centre=RenderedBlockCentre(block,frac);
    const auto& blockPos=*reinterpret_cast<const PHD_3DPOS*>(block+off::item_pos);
    if (Length(centre-Vec{float(pos.x_pos),float(pos.z_pos)})>2048 ||
        std::abs(blockPos.y_pos-pos.y_pos)>512) { camera.Reset(); return; }
    if (IsBlockCameraState(state) && (!camera.following || camera.exiting)) {
        const Vec side{camera.facing.z,-camera.facing.x};
        camera.lateral=std::clamp((pos.x_pos-centre.x)*side.x+(pos.z_pos-centre.z)*side.z,-256.f,256.f);
    }
    const Vec stance=centre-camera.facing*612.f+
        Vec{camera.facing.z,-camera.facing.x}*camera.lateral;
    if (IsBlockCameraState(state)) {
        const bool starting=!camera.following || camera.exiting;
        float torsoY=0;
        const bool haveTorso=BlockTorsoY(item,frac,torsoY);
        if (starting) {
            camera.height=g_groundEye.valid ? g_groundEye.local.y : -701.f;
            // Fit once to the native eye, including entry halfway through a
            // kneel. Keep that vertical separation as the torso drops/rises.
            camera.torsoEyeOffset=pose.y_pos-torsoY;
            camera.torsoEyeValid=haveTorso && camera.torsoEyeOffset>=-600 && camera.torsoEyeOffset<=128;
            camera.blendStart=now;
        }
        // Keep the eye at most 36 units ahead of Lara's interaction stance:
        // 100 units to the face minus 64 for the eyes/near plane. Follow the
        // torso vertically while the block supplies steady horizontal motion.
        const Vec flat=stance+camera.facing*36.f;
        const float eyeY=camera.torsoEyeValid && haveTorso ? torsoY+camera.torsoEyeOffset :
            camera.torsoEyeValid ? camera.lastEye.y : blockPos.y_pos+camera.height;
        const stabilization::Point target{flat.x,eyeY,flat.z};
        if (starting) {
            const auto& source=g_scenePoseValid ? g_scenePose : pose;
            camera.blend={source.x_pos-target.x,source.y_pos-target.y,source.z_pos-target.z};
            camera.following=true; camera.exiting=false;
        }
        const float t=float(std::clamp((now-camera.blendStart)/.15,0.0,1.0));
        const float weight=1-t*t*(3-2*t);
        pose.x_pos=int32_t(std::lround(target.x+camera.blend.x*weight));
        pose.y_pos=int32_t(std::lround(target.y+camera.blend.y*weight));
        pose.z_pos=int32_t(std::lround(target.z+camera.blend.z*weight));
        camera.root={stance.x,float(blockPos.y_pos),stance.z};
        camera.centre=centre;
        camera.collision=true;
    } else if (camera.following && CanWalk(item)) {
        // Native push/pull ends with a tile-sized origin advance. On that tick
        // GroundEye's interpolated item origin is obsolete; the block and its
        // rendered joints already reached the destination. Correct only that
        // transition, then release the eye offset over 150 ms while walking.
        const bool rootStep=std::hypot(float(pos.x_pos-prev.x_pos),float(pos.z_pos-prev.z_pos))>512;
        const Vec root=rootStep ? Vec{float(pos.x_pos),float(pos.z_pos)} :
            Vec{float(Lerp(prev.x_pos,pos.x_pos,frac)),float(Lerp(prev.z_pos,pos.z_pos,frac))};
        if (rootStep) {
            pose.x_pos+=pos.x_pos-Lerp(prev.x_pos,pos.x_pos,frac);
            pose.z_pos+=pos.z_pos-Lerp(prev.z_pos,pos.z_pos,frac);
        }
        if (!camera.exiting) {
            camera.blend={camera.lastEye.x-pose.x_pos,camera.lastEye.y-pose.y_pos,camera.lastEye.z-pose.z_pos};
            camera.blendStart=now; camera.exiting=true;
        }
        const float t=float(std::clamp((now-camera.blendStart)/.15,0.0,1.0));
        const float weight=1-t*t*(3-2*t);
        pose.x_pos+=int32_t(std::lround(camera.blend.x*weight));
        pose.y_pos+=int32_t(std::lround(camera.blend.y*weight));
        pose.z_pos+=int32_t(std::lround(camera.blend.z*weight));
        camera.root={root.x,float(pos.y_pos),root.z};
        camera.centre=centre;
        camera.collision=true;
        if (t>=1) camera.following=false;
    } else {
        camera.Reset(); return;
    }
    camera.lastEye={float(pose.x_pos),float(pose.y_pos),float(pose.z_pos)};
}

void ClampRenderedHeadToCollision(const uint8_t* item, PHD_3DPOS& pose) {
    const bool ground = CanWalk(item);
    const bool crouch=CanUseCrouchCamera(item);
    const int capsuleHeight=crouch ? 400 : 762;
    const int state = *reinterpret_cast<const int16_t*>(item + off::item_anim_state);
    // Forward/standing jump, compression, wall impact, side/back jumps and
    // their falling transitions need a clear eye after ground walking stops.
    const bool jump = LaraWaterStatus() == 0 &&
        *reinterpret_cast<const int16_t*>(item + off::item_hit_points) > 0 &&
        (state == 3 || state == 9 || state == 12 || state == 15 ||
         (state >= 25 && state <= 29));
    // Wall climbing can briefly place the head joint beyond the contact wall.
    // Pull-up and hanging retain their native animated eye and retracted anchor.
    const bool climb=locomotion::IsClimbingCameraState(state,BoundGame());
    if (!ground && !jump && !climb && !crouch && !g_blockCamera.collision && !UseGroundRollCamera(item)) return;

    const auto& pos = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos);
    const auto& prev = *reinterpret_cast<const PHD_3DPOS*>(item + off::item_pos_prev);
    const int frac = std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac), 0, 256);
    int32_t body[3] = {Lerp(prev.x_pos, pos.x_pos, frac),
        g_mountRootHeight.Apply(prev.y_pos,pos.y_pos,Lerp(prev.y_pos,pos.y_pos,frac)),
        Lerp(prev.z_pos, pos.z_pos, frac)};

    locomotion::Vec tracked{};
    if (Cfg().positionalTracking && Cfg().firstPersonHeadTranslation) {
        VR().FirstPersonViewOffset(tracked.x, tracked.z);
        tracked = locomotion::Rotate(tracked, g_heading.base) * LiveWorldUnitsPerMetre();
    }
    // Free leaning excludes only head movement relative to the body. A
    // retained room-scale/body offset is also carried by stick movement; if
    // added after this sweep it can put the final view through one wall face.
    locomotion::Vec protectedTracking=Cfg().firstPersonWallCollision ? tracked : locomotion::Vec{};
    if(!Cfg().firstPersonWallCollision && Cfg().positionalTracking && Cfg().firstPersonHeadTranslation &&
       Cfg().firstPersonMovementStabilization && Cfg().firstPersonFullBodyIK && HasControllerBodyAnchor()) {
        BodyTrackingOffset(protectedTracking.x,protectedTracking.z);
        protectedTracking=locomotion::Rotate(protectedTracking,g_heading.base)*LiveWorldUnitsPerMetre();
    }
    if (!std::isfinite(protectedTracking.x) || !std::isfinite(protectedTracking.z) ||
        !std::isfinite(tracked.x) || !std::isfinite(tracked.z) ||
        std::fabs(tracked.x)>4096 || std::fabs(tracked.z)>4096 ||
        std::fabs(protectedTracking.x)>4096 || std::fabs(protectedTracking.z)>4096) return;
    // Always protect the base camera; optional tracked clearance adds the
    // physical lean to this sweep instead of bypassing collision altogether.
    const bool collideTracking=Cfg().firstPersonWallCollision;
    const int32_t offsetX = static_cast<int32_t>(std::lround(protectedTracking.x));
    const int32_t offsetZ = static_cast<int32_t>(std::lround(protectedTracking.z));
    int32_t renderedHead[3] = {pose.x_pos + offsetX, pose.y_pos,
                               pose.z_pos + offsetZ};
    double eyeY = pose.y_pos;
    if (Cfg().positionalTracking && Cfg().firstPersonHeadTranslation)
        eyeY -= VR().HeadVerticalOffset() * LiveWorldUnitsPerMetre();
    if (!std::isfinite(eyeY) || std::fabs(eyeY - pose.y_pos) > 4096) return;
    if (g_blockCamera.collision) {
        const auto& camera=g_blockCamera;
        body[0]=int32_t(std::lround(camera.root.x));
        body[1]=int32_t(std::lround(camera.root.y));
        body[2]=int32_t(std::lround(camera.root.z));
        // Native moving blocks temporarily remove their floor collision. Test
        // their visible near face explicitly; include HMD lean only if enabled.
        const float depth=(renderedHead[0]-camera.centre.x)*camera.facing.x+
                          (renderedHead[2]-camera.centre.z)*camera.facing.z;
        if (depth>-576) {
            renderedHead[0]-=int32_t(std::lround((depth+576)*camera.facing.x));
            renderedHead[2]-=int32_t(std::lround((depth+576)*camera.facing.z));
        }
    }
    auto clampVertical=[&](int32_t x,int32_t z) {
        RoomCollision coll{};
        coll.radius=64;coll.badPos=4096;coll.badNeg=-4096;
        coll.old[0]=x;coll.old[1]=body[1];coll.old[2]=z;
        coll.facing=locomotion::Angle(g_lastHeadWorld);
        const int16_t room=*reinterpret_cast<const int16_t*>(item+off::item_room_number);
        reinterpret_cast<Fn_GetCollisionInfo>(g_boundBase+g_boundDll->getCollisionInfo)(
            &coll,x,body[1],z,room,capsuleHeight);
        if (coll.floorSamples[0]!=-32512 && coll.floorSamples[1]!=-32512) {
            const double floor=double(body[1])+coll.floorSamples[0];
            const double ceiling=double(body[1])-capsuleHeight+coll.floorSamples[1];
            if (floor>ceiling) {
                const double margin=std::min(65.0,(floor-ceiling)*.5);
                const double corrected=std::clamp(eyeY,ceiling+margin,floor-margin);
                const double anchor=pose.y_pos+corrected-eyeY;
                if (anchor>=INT32_MIN && anchor<=INT32_MAX) {
                    pose.y_pos=int32_t(std::lround(anchor));eyeY=corrected;
                }
            }
        }
    };
    // Lower a rising/transitioning eye under a crawlspace ceiling before sweeping
    // horizontally, avoiding a repeated retract-and-pop against that ceiling.
    if (crouch) clampVertical(body[0],body[2]);
    if(!collideTracking && !crouch && (UseGroundRollCamera(item) || UseLandingCamera(item)))
        clampVertical(body[0],body[2]);
    ClampHeadToCollision(item, body, renderedHead, collideTracking ? eyeY : double(pose.y_pos),capsuleHeight);
    if (collideTracking && crouch) clampVertical(renderedHead[0],renderedHead[2]);
    // Undo protected body tracking; stereo adds full tracking later, including
    // the independent head-only lean which remains free.
    if(Cfg().firstPersonDriftLog && (renderedHead[0]-offsetX!=pose.x_pos || renderedHead[2]-offsetZ!=pose.z_pos)) {
        static uint64_t nextWallLog=0;const auto now=GetTickCount64();
        if(now>=nextWallLog) {
            nextWallLog=now+500;
            LogF("fp-wall: state=%d tracked=(%.1f,%.1f) protected=(%.1f,%.1f) free-lean=(%.1f,%.1f) correction=(%.1f,%.1f)",
                state,tracked.x,tracked.z,protectedTracking.x,protectedTracking.z,
                tracked.x-protectedTracking.x,tracked.z-protectedTracking.z,
                double(renderedHead[0])-offsetX-pose.x_pos,double(renderedHead[2])-offsetZ-pose.z_pos);
        }
    }
    pose.x_pos = renderedHead[0] - offsetX;
    pose.z_pos = renderedHead[2] - offsetZ;
    if (g_blockCamera.collision)
        g_blockCamera.lastEye={float(pose.x_pos),float(pose.y_pos),float(pose.z_pos)};
}

void ClampLowAnimationCameraToFloor(const uint8_t* item,PHD_3DPOS& pose) {
    if (!UseGroundRollCamera(item) && !UseLandingCamera(item)) return;
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const int frac=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256);
    const int32_t bodyY=Lerp(prev.y_pos,pos.y_pos,frac);
    locomotion::Vec tracked{};
    double rise=0;
    if (Cfg().positionalTracking && Cfg().firstPersonHeadTranslation) {
        VR().FirstPersonViewOffset(tracked.x,tracked.z);
        tracked=locomotion::Rotate(tracked,g_heading.base)*LiveWorldUnitsPerMetre();
        rise=VR().HeadVerticalOffset()*LiveWorldUnitsPerMetre();
    }
    if (!std::isfinite(tracked.x) || !std::isfinite(tracked.z) || !std::isfinite(rise)) return;
    // Sample under the resolved eye, including physical leaning. Query at
    // Lara's root height so a skull already below the floor cannot select a
    // lower stacked room. Keep the animation everywhere above the clearance.
    const int32_t x=pose.x_pos+int32_t(std::lround(tracked.x));
    const int32_t z=pose.z_pos+int32_t(std::lround(tracked.z));
    RoomCollision coll{};
    coll.radius=64; coll.badPos=32767; coll.badNeg=-32767;
    coll.old[0]=x; coll.old[1]=bodyY; coll.old[2]=z;
    const int16_t room=*reinterpret_cast<const int16_t*>(item+off::item_room_number);
    reinterpret_cast<Fn_GetCollisionInfo>(g_boundBase+g_boundDll->getCollisionInfo)(
        &coll,x,bodyY,z,room,762);
    const int32_t animatedY=pose.y_pos;
    pose.y_pos=int32_t(std::floor(firstperson::RollEyeAboveFloor(
        animatedY,rise,bodyY,coll.floorSamples[0])));
    static uint64_t nextLog=0;
    if (pose.y_pos!=animatedY && Cfg().firstPersonDriftLog && GetTickCount64()>=nextLog) {
        nextLog=GetTickCount64()+1000;
        LogF("firstperson: roll/landing floor clearance animatedY=%d viewY=%d floorDelta=%d trackedRise=%.1f",
             animatedY,pose.y_pos,coll.floorSamples[0],rise);
    }
}

void FitBodyToRenderedEye(const uint8_t* item,const PHD_3DPOS& pose,
                          const PHD_3DPOS& animatedHead) {
    using namespace locomotion;
    g_bodyVisualOffset={};
    g_bodyWallOffset={};
    if (UseLandingCamera(item)) { g_mountBodyTransition.Reset(); return; }
    const bool airborne=CanFitAirborneBody(item);
    if (!CanFitStandingBody(item) && !airborne) {
        const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
        if (IsLedgeMountState(state,BoundGame())) g_mountBodyTransition.Begin();
        else g_mountBodyTransition.Reset();
        return;
    }
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto& prev=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos_prev);
    const int frac=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256);
    Vec view{},floor{};
    if (Cfg().positionalTracking && Cfg().firstPersonHeadTranslation) {
        BodyTrackingOffset(view.x,view.z);
        VR().HeadFloorOffset(floor.x,floor.z);
    }
    // Grounded full-body IK adds the residual tracking displacement itself.
    // Airborne frames bypass that solver, so carry it in the shared palette
    // placement instead. Recompute from the live eye/root every render: no
    // stale takeoff offset, accumulation between eyes, or physical recenter.
    if(airborne) floor={};
    floor=firstperson::RenderFitFloor(SolvedBodyRendering(),floor);
    const float bodyYaw=Radians(prev.y_rot)+Wrap(Radians(pos.y_rot)-Radians(prev.y_rot))*(frac/256.f);
    const Vec eyeFromRoot{float(pose.x_pos-Lerp(prev.x_pos,pos.x_pos,frac)),
                          float(pose.z_pos-Lerp(prev.z_pos,pos.z_pos,frac))};
    g_bodyVisualOffset=g_groundEye.BodyOffsetAtEye(g_heading.base,airborne ? BodyPlacementHeading(item) : bodyYaw,
        view,floor,LiveWorldUnitsPerMetre(),eyeFromRoot);
    if (!airborne && Cfg().firstPersonMovementStabilization && g_groundEye.valid) {
        // The state/root can become grounded before the interpolated skeleton.
        // Fit that residual pose without changing the persistent standing eye.
        const Vec animatedFromRoot{
            float(animatedHead.x_pos-Lerp(prev.x_pos,pos.x_pos,frac)),
            float(animatedHead.z_pos-Lerp(prev.z_pos,pos.z_pos,frac))};
        const Vec expected=Rotate(g_groundEye.bodyLocal,bodyYaw);
        const float height=float(animatedHead.y_pos-Lerp(prev.y_pos,pos.y_pos,frac));
        g_bodyVisualOffset=g_bodyVisualOffset-g_mountBodyTransition.Correction(
            animatedFromRoot-expected,height,GetTickCount64()/1000.0);
    } else g_mountBodyTransition.Reset();
    static uint64_t nextFitLog=0;
    if (Cfg().firstPersonDriftLog && GetTickCount64()>=nextFitLog) {
        nextFitLog=GetTickCount64()+5000;
        LogF("firstperson: resolved body fit yaw=%.1f base=%.1f offset=(%.1f,%.1f) pending=(%.3f,%.3f)m",
             bodyYaw*180/Pi,g_heading.base*180/Pi,g_bodyVisualOffset.x,g_bodyVisualOffset.z,floor.x,floor.z);
    }
}

void UpdateInventorySceneCamera(PHD_3DPOS& pose) {
    if(InInventory()) {
        if(InventorySceneDrawing() && InventorySceneCameraReady()) pose=g_inventoryScenePose;
    } else if(!InTitle() && !InCutscene()) {
        // Keep the actual rendered camera, including third person. The ring's
        // own native camera must never become the paused scenery's camera.
        g_inventoryScenePose=pose;
        g_inventorySceneLevel=AppFlag(drva::app_off::level);
        g_inventoryScenePoseValid=true;
    }
}
void UpdateMountCamera(const uint8_t* item,PHD_3DPOS& pose,double now) {
    if(!Cfg().firstPersonMovementStabilization || !g_active || !g_haveHeading ||
       !Gate() || !item || item!=g_headingItem || !GroundBodyAvailable(item) ||
       (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)) {
        g_mountCamera.Reset();return;
    }
    const int state=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
    const auto result=g_mountCamera.Apply(item,AppFlag(drva::app_off::level),
        locomotion::IsLedgeMountState(state,BoundGame()),
        g_groundEye.valid && CanWalk(item) && !UseLandingCamera(item),
        {float(pose.x_pos),float(pose.y_pos),float(pose.z_pos)},now,
        Cfg().firstPersonMountSmoothingSeconds,LiveWorldUnitsPerMetre());
    pose.x_pos=int32_t(std::lround(result.x));pose.y_pos=int32_t(std::lround(result.y));pose.z_pos=int32_t(std::lround(result.z));
}
void __cdecl Detour_GenerateW2V(PHD_3DPOS* pose) {
    const void* caller=_ReturnAddress();
    if(pose && IsSceneCall(caller) && InInventory() && WorldInventoryActive()) {
        g_mountCamera.Reset();
        UpdateInventorySceneCamera(*pose);
        g_hGenerateW2V.Original<Fn_GenerateW2V>()(pose);
        // The paused world behind the ring: its camera drives parallax, water
        // reflections and bullet holes, as in play. Never the ring's own camera.
        if (InventorySceneDrawing() && g_boundDll->w2vMatrix)
            SceneCameraCapture(Ptr<int32_t>(g_boundDll->w2vMatrix));
        return;
    }
    if (pose && IsSceneCall(caller)) {
        const PHD_3DPOS nativeShadowOrigin=*pose;
        if(Cfg().firstPersonFullBodyIK && g_boundDll && g_boundBase &&
           g_autoBodyCalibration.Observe(AppFlag(drva::app_off::level),LaraWaterStatus())) {
            ResetBodyFollower();g_groundEye.Reset();g_stanceEye.Reset();
            ResetPhysicalFlareThrow(); VR().RecenterHead();
        }
        const bool wasActive = g_active;
        auto* item = g_boundDll && g_boundBase
            ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
        if (Gate() && Anchor(*pose)) {
            g_active = true;
            ++g_anchored;
        } else {
            g_active = false;
            ++g_skipped;
        }
        FirstPersonControlModeUpdate();
        // Physical turning in first person turns Lara, not the chase camera's
        // forward. Handing over to a chase/scripted camera (water, cutscenes)
        // re-levels the shared yaw like the System button, so Lara stays in view.
        if (wasActive && !g_active) { ResetPhysicalSwitch(); ResetPhysicalFlareThrow(); VR().RecenterView(); }
        // Roll visibility belongs only to the active first-person gameplay
        // scene. The title, inventory and other UI scenes reuse this camera
        // path and Lara's last animation state, so evaluating the state before
        // Gate() could leak a zero mesh mask into their visual passes.
        // WHEN THE NEUTRAL IS TAKEN.
        //
        // Not at the first pose the runtime produces -- that is usually while
        // the headset is on a desk or before the player has straightened up,
        // and everything positional is measured from it, so standing up
        // afterwards floats the camera above Lara's head. Taken when first
        // person actually engages, the player is in position and looking at the
        // game. The recenter key re-takes it whenever they like.
        if (g_active && !g_neutralTaken) {
            g_neutralTaken = true;
            ResetPhysicalSwitch(); ResetPhysicalFlareThrow(); VR().RecenterHead();
            Log("firstperson: taking the neutral head position now that first "
                "person is live -- press the recenter key to set it again");
        }

        // Once per frame, before anything is drawn.
        if (g_active) {
            vr::HmdMatrix34_t head{};
            const bool standing=item && g_groundEye.valid && CanWalk(item) &&
                *reinterpret_cast<const int16_t*>(item+off::item_anim_state)==2 &&
                !UseLandingCamera(item) && !g_mountBodyTransition.active && !g_stanceEye.transition && VR().HeadPose(head);
            bool calibrateNow=false;
            {
                // A level head held 10 cm+ above the measured standing height for half
                // a second (runtime origin shift, player stood up) means that height
                // is stale: measure it again from a verified standing pose.
                static double highSince=-1;
                const bool levelGaze=std::fabs(head.m[1][2])<firstperson::kLevelGaze;
                const bool high=standing && levelGaze && VR().FirstPersonHeightDrop()<-.10f;
                if(!high) highSince=-1;
                else if(highSince<0 || TurnTime()<highSince) highSince=TurnTime();
                else if(TurnTime()-highSince>.5) { highSince=-1;calibrateNow=true;Log("firstperson: head 10cm+ above standing height (tracking origin drift?); recalibrating now"); }
                // The mirror case: standing still, gaze level, yet the head sits a few
                // cm below the stored standing height. That height was taken too high
                // (a calibration while looking down over-corrects), and Lara's straight
                // legs leave the camera sunk to her chest. Re-measure from this pose so
                // the eye returns just above her neck. A real crouch is deeper than this
                // band, and the head must hold still for a full second.
                static double lowSince=-1;
                static float lowSample=0;
                const float lowDrop=VR().FirstPersonHeightDrop();
                const bool low=standing && levelGaze && lowDrop>.035f && lowDrop<.15f && !g_autoBodyCalibration.pending;
                if(!low) lowSince=-1;
                else if(lowSince<0 || TurnTime()<lowSince || std::fabs(lowDrop-lowSample)>.02f) { lowSince=TurnTime();lowSample=lowDrop; }
                else if(TurnTime()-lowSince>1.0) {
                    lowSince=-1;calibrateNow=true;
                    LogF("firstperson: level head %.1fcm below standing height while upright (calibrated looking down?); recalibrating now",lowDrop*100);
                }
                static double nextWaitLog=0;
                if(!g_autoBodyCalibration.pending) nextWaitLog=TurnTime()+2;
                else if(TurnTime()>=nextWaitLog) {
                    nextWaitLog=TurnTime()+2;
                    LogF("firstperson: standing calibration waiting: standing=%d state=%d ground-eye=%d mount=%d stance=%d landing=%d head-pitch-y=%.2f drop=%.3fm",
                        int(standing),item ? int(*reinterpret_cast<const int16_t*>(item+off::item_anim_state)) : -1,int(g_groundEye.valid),
                        int(g_mountBodyTransition.active),int(g_stanceEye.transition),item ? int(UseLandingCamera(item)) : 0,
                        -head.m[1][2],VR().FirstPersonHeightDrop());
                }
            }
            if(calibrateNow || g_autoBodyCalibration.Ready(standing,{head.m[0][3],head.m[1][3],head.m[2][3]},TurnTime(),
                {-head.m[0][2],-head.m[1][2],head.m[2][2]})) {
                // Delayed standing-height fitting must not re-zero physical
                // walking or discard the established horizontal camera/pivot.
                locomotion::Vec horizontal{};VR().FirstPersonViewOffset(horizontal.x,horizontal.z);
                const auto bodyAnchor=g_controllerBodyAnchor;
                g_autoBodyCalibration.pending=g_autoBodyCalibration.waiting=false;
                ResetBodyFollower();ResetPhysicalHolsters();g_stanceEye.Reset();
                ResetPhysicalFlareThrow(); VR().RecenterHead(true);
                VR().ConsumeHeadFloorOffset(-horizontal.x,-horizontal.z);
                g_controllerBodyAnchor=bodyAnchor;
                // Keep g_groundEye's established horizontal fit and the drag
                // counters: interpolation may still owe accepted movement.
                Log("firstperson: standing body recalibrated after level/water transition");
            }
            const PHD_3DPOS animatedHead=*pose;
            UpdateLocomotion(*pose);
            const int gripState=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
            // Standing body fitting follows the retained tracking origin; native
            // hanging hands cannot. Rebase that body-origin residual once on contact,
            // preserving head-only lean and all new physical movement after the grab.
            // Keep the correction in world space through scripted ledge half-turns.
            if(Cfg().firstPersonMovementStabilization && Cfg().positionalTracking && Cfg().firstPersonHeadTranslation) {
                const bool entering=(locomotion::IsLedgeHangState(gripState) && (gripState<75 || BoundGame()==3)) || (BoundGame()==3 && locomotion::IsMonkeyBarState(gripState)) || locomotion::IsLadderState(BoundGame(),gripState);
                const bool contact=entering || (g_gripEye.active && locomotion::IsLedgeMountState(gripState,BoundGame()));
                locomotion::Vec bodyOffset{};
                if(contact && !g_gripEye.active) BodyTrackingOffset(bodyOffset.x,bodyOffset.z);
                const auto consumed=g_gripEye.Consume(contact,entering,locomotion::Rotate(bodyOffset,g_heading.base),TurnTime());
                const auto local=locomotion::Rotate(consumed,-g_heading.base);
                VR().ConsumeHeadFloorOffset(local.x,local.z);
            } else g_gripEye.Reset();

            UpdateBlockCamera(item,*pose,TurnTime());
            const double mountCameraTime=TurnTime();
            UpdateMountCamera(item,*pose,mountCameraTime);
            FitBodyToRenderedEye(item, *pose, animatedHead);
            const locomotion::Vec unclampedEye{float(pose->x_pos),float(pose->z_pos)};
            ClampRenderedHeadToCollision(item, *pose);
            ApplyBodyWallClearance(item,locomotion::Vec{float(pose->x_pos),float(pose->z_pos)}-unclampedEye);
            ClampLowAnimationCameraToFloor(item, *pose);
            g_mountCamera.Presented({float(pose->x_pos),float(pose->y_pos),float(pose->z_pos)},mountCameraTime);
            g_scenePose=*pose;
            g_scenePoseValid=true;
        }
        else {
            g_mountCamera.Reset();
            g_gunTriggers.Reset(); g_gunEquip.Reset();
            g_unarmedTwist[0]={}; g_unarmedTwist[1]={};
            g_scenePoseValid=false;
            g_ladderTorsoOffset={};
            g_stanceEye.Reset();g_gripEye.Reset();
            g_bodyVisualOffset={};
    g_bodyWallOffset={};
            g_mountBodyTransition.Reset();
            g_blockCamera.Suspend();
            g_haveHeading = false;
            g_ledgePull.Reset();
            UpdateGroundJumpCameraContext(item);
            g_haveManualInput = false;
            g_rootMotion.Reset();
            g_renderTurn.Reset();
            // Retain the calibrated body-relative eye through fixed cameras,
            // inventory and scripted sequences. Resume rebases its yaw; a
            // different Lara/level invalidates it before it can be applied.
            g_lastClimbCameraState = -1;
            g_mountRootHeight.Reset();
            g_dragPrevious = g_dragCurrent = g_dragShown = {};
            g_neutralTaken = false;
        }
        if (wasActive!=g_active) {
            const int type=*Ptr<int32_t>(g_boundDll->camera+off::camera_type);
            LogF("firstperson: camera handoff %s type=%d level=%d standing-eye=%d offset=(%.1f,%.1f,%.1f)",
                 g_active ? "resumed" : "suspended",type,AppFlag(drva::app_off::level),
                 int(g_groundEye.valid),g_groundEye.local.x,g_groundEye.local.y,g_groundEye.local.z);
        }
        const int state = item
            ? *reinterpret_cast<const int16_t*>(item + off::item_anim_state) : -1;
        SetMeshVisibility(g_active && (Cfg().firstPersonHideHead ||
                          UseLandingCamera(item) || locomotion::IsJumpOrFallState(state)),
                          g_active && IsRollState(item),
                          g_active && IsCrouchState(item),
                          g_active && FirstPersonBodyMask(item)==firstperson::ArmMeshBits,
                          HideUnarmedArms(item));
        // One line per jump distinguishes missed VR frames from a camera that
        // advances in coarse vertical steps. It also runs in third person.
        struct JumpViewTrace {
            bool live=false;
            int frames=0, repeatedY=0, lateFrames=0, maxStepY=0;
            int lastY=0, level=-1, firstPerson=0;
            uint64_t lastMs=0;
        };
        static JumpViewTrace jumpTrace;
        const bool jumping=state==3 || state==9 || state==15 ||
            (state>=25 && state<=29);
        const int level=AppFlag(drva::app_off::level);
        const uint64_t nowMs=GetTickCount64();
        if (jumpTrace.live && (!jumping || jumpTrace.level!=level ||
                               jumpTrace.firstPerson!=int(g_active))) {
            LogF("firstperson: jump view level=%d first=%d frames=%d "
                 "repeatedY=%d lateFrames=%d maxStepY=%d",
                 jumpTrace.level,jumpTrace.firstPerson,jumpTrace.frames,
                 jumpTrace.repeatedY,jumpTrace.lateFrames,jumpTrace.maxStepY);
            jumpTrace={};
        }
        if (jumping && item && pose) {
            if (!jumpTrace.live) {
                jumpTrace.live=true;
                jumpTrace.level=level;
                jumpTrace.firstPerson=int(g_active);
            } else {
                const int step=std::abs(pose->y_pos-jumpTrace.lastY);
                if (step==0) ++jumpTrace.repeatedY;
                jumpTrace.maxStepY=std::max(jumpTrace.maxStepY,step);
                if (nowMs-jumpTrace.lastMs>28) ++jumpTrace.lateFrames;
            }
            ++jumpTrace.frames;
            jumpTrace.lastY=pose->y_pos;
            jumpTrace.lastMs=nowMs;
        }
        UpdateInventorySceneCamera(*pose);
        RebaseShadowReceiver(nativeShadowOrigin,*pose);
    }
    if (pose && g_firingHand>=0 && g_boundDll && g_boundBase &&
        reinterpret_cast<uint64_t>(caller)==
            g_boundBase+g_boundDll->fireW2VReturn) {
        const int16_t spreadYaw=int16_t(pose->y_rot-g_firingBaseAim[0]);
        const int16_t spreadPitch=int16_t(pose->x_rot-g_firingBaseAim[1]);
        pose->x_pos=g_firingPose.x_pos;
        pose->y_pos=g_firingPose.y_pos;
        pose->z_pos=g_firingPose.z_pos;
        pose->y_rot=int16_t(g_firingPose.y_rot+spreadYaw);
        pose->x_rot=int16_t(g_firingPose.x_rot+spreadPitch);
        g_firingDirection=motiongun::ShotForward(
            locomotion::Radians(pose->y_rot),locomotion::Radians(pose->x_rot));
    }
    g_hGenerateW2V.Original<Fn_GenerateW2V>()(pose);
    if (pose && IsSceneCall(caller) && g_boundDll->w2vMatrix)
        SceneCameraCapture(Ptr<int32_t>(g_boundDll->w2vMatrix));
}

bool Install(const GameDllLayout& d, uint64_t base) {
    g_nativeLaraCollision=nullptr;
    g_nativeJumpCompression=nullptr;
    for(const auto& jump:kJumpDlls) if(jump.timestamp==d.timestamp &&
        !std::memcmp(reinterpret_cast<const void*>(base+jump.compress),jump.signature,sizeof(jump.signature)))
        g_nativeJumpCompression=reinterpret_cast<Fn_LaraAboveWater>(base+jump.compress);
    if(!g_nativeJumpCompression) Log("firstperson: instant jump unavailable; native preparation retained");
    if (d.phdGenerateW2V == 0 || d.w2vSceneReturn == 0 ||
        d.frameFrac == 0 || d.laraItem == 0 || d.analogInput == 0 ||
        !d.input || !d.laraAboveWater || !d.laraGun || !d.animateLara ||
        !d.getCollisionInfo || !d.updateLaraRoom ||
        !d.calculateLaraMatrices || !d.items || !d.movableBlockCollision || !d.drawToShadow)
        return false;
    const uint8_t movementPrologue[] = {0x48, 0x89, 0x5C, 0x24,
        static_cast<uint8_t>(d.module[4] == L'1' ? 0x08 : d.module[4] == L'2' ? 0x10 : 0x18)};
    g_nativeLaraCollision=ResolveNativeLaraCollision(
        reinterpret_cast<const uint8_t*>(base+d.laraAboveWater),d.module[4]-L'0');
    if(!g_nativeLaraCollision) {
        Log("firstperson: native Lara collision record could not be verified");
        return false;
    }
    if (!g_hLaraAboveWater.Install(reinterpret_cast<void*>(base + d.laraAboveWater),
            reinterpret_cast<void*>(&Detour_LaraAboveWater), 5,
            movementPrologue, sizeof(movementPrologue), "LaraAboveWater")) return false;
    if (!g_hGetCollisionInfo.Install(reinterpret_cast<void*>(base+d.getCollisionInfo),
            reinterpret_cast<void*>(&Detour_GetCollisionInfo),5,
            kGetCollisionInfoPrologue,sizeof(kGetCollisionInfoPrologue),"RoomscaleGetCollisionInfo")) return false;
    if (!g_hDrawToShadow.Install(reinterpret_cast<void*>(base+d.drawToShadow),
            reinterpret_cast<void*>(&Detour_DrawToShadow),9,
            kDrawToShadowPrologue,sizeof(kDrawToShadowPrologue),"DrawToShadow")) return false;
    bool gunInstalled=false;
    if (d.module[4]==L'1')
        gunInstalled=g_hLaraGun.Install(reinterpret_cast<void*>(base+d.laraGun),
            reinterpret_cast<void*>(&Detour_LaraGun),6,
            kLaraGunTR1Prologue,sizeof(kLaraGunTR1Prologue),"LaraGun");
    if (d.module[4]==L'2')
        gunInstalled=g_hLaraGun.Install(reinterpret_cast<void*>(base+d.laraGun),
            reinterpret_cast<void*>(&Detour_LaraGun),5,
            kLaraGunTR2Prologue,sizeof(kLaraGunTR2Prologue),"LaraGun");
    if (d.module[4]==L'3')
        gunInstalled=g_hLaraGun.Install(reinterpret_cast<void*>(base+d.laraGun),
            reinterpret_cast<void*>(&Detour_LaraGun),8,
            kLaraGunTR3Prologue,sizeof(kLaraGunTR3Prologue),"LaraGun");
    if (!gunInstalled) return false;
    if (!d.drawLara) return false;
    if (d.module[4]==L'1' && !g_hCrouchDraw.Install(
            reinterpret_cast<void*>(base+d.drawLara),reinterpret_cast<void*>(&Detour_CrouchDraw),
            8,kBodyDrawTR1Prologue,sizeof(kBodyDrawTR1Prologue),"FirstPersonBodyDraw")) return false;
    if (d.module[4]==L'2' && !g_hCrouchDraw.Install(
            reinterpret_cast<void*>(base+d.drawLara),reinterpret_cast<void*>(&Detour_CrouchDraw),
            8,kBodyDrawTR2Prologue,sizeof(kBodyDrawTR2Prologue),"FirstPersonBodyDraw")) return false;
    if (d.module[4]==L'3' && !g_hCrouchDraw.Install(
            reinterpret_cast<void*>(base+d.drawLara),reinterpret_cast<void*>(&Detour_CrouchDraw),
            6,kCrouchDrawPrologue,sizeof(kCrouchDrawPrologue),"FirstPersonBodyDraw")) return false;
    if(!InstallClassicBody(d,base)) return false;
    InstallClassicSkeleton(d,base);
    bool blockInstalled=false;
    if (d.module[4]==L'1')
        blockInstalled=g_hBlockCollision.Install(reinterpret_cast<void*>(base+d.movableBlockCollision),
            reinterpret_cast<void*>(&Detour_BlockCollision),5,
            kBlockCollisionTR1Prologue,sizeof(kBlockCollisionTR1Prologue),"MovableBlockCollision");
    if (d.module[4]==L'2')
        blockInstalled=g_hBlockCollision.Install(reinterpret_cast<void*>(base+d.movableBlockCollision),
            reinterpret_cast<void*>(&Detour_BlockCollision),6,
            kBlockCollisionTR2Prologue,sizeof(kBlockCollisionTR2Prologue),"MovableBlockCollision");
    if (d.module[4]==L'3')
        blockInstalled=g_hBlockCollision.Install(reinterpret_cast<void*>(base+d.movableBlockCollision),
            reinterpret_cast<void*>(&Detour_BlockCollision),5,
            kBlockCollisionTR3Prologue,sizeof(kBlockCollisionTR3Prologue),"MovableBlockCollision");
    if (!blockInstalled) return false;
    const uint8_t animate1[] = {0x48, 0x89, 0x7C, 0x24, 0x20};
    const uint8_t animate2[] = {0x57, 0x41, 0x54, 0x41, 0x57};
    const uint8_t animate3[] = {0x57, 0x41, 0x54, 0x41, 0x55};
    const uint8_t animate2Retail[] = {0x40, 0x57, 0x41, 0x54, 0x41, 0x57};
    const uint8_t animate3Retail[] = {0x40, 0x57, 0x41, 0x54, 0x41, 0x55};
    const bool stock = d.timestamp == 0x6A4B48FF || d.timestamp == 0x6A4B4915 ||
                       d.timestamp == 0x6A4B490D;
    const uint8_t* animatePrologue = d.module[4] == L'1' ? animate1 :
        d.module[4] == L'2' ? (stock ? animate2 : animate2Retail) :
                              (stock ? animate3 : animate3Retail);
    const size_t animateBytes = d.module[4] == L'1' || stock ? 5 : 6;
    if (!g_hAnimateLara.Install(reinterpret_cast<void*>(base + d.animateLara),
            reinterpret_cast<void*>(&Detour_AnimateLara), animateBytes,
            animatePrologue, animateBytes, "AnimateLara")) return false;
    if (d.module[4] == L'1') {
        if (!g_hCalculateLaraMatrices.Install(
                reinterpret_cast<void*>(base + d.calculateLaraMatrices),
                reinterpret_cast<void*>(&Detour_CalculateLaraMatrices), 5,
                kLaraMatricesTR1Prologue, sizeof(kLaraMatricesTR1Prologue),
                "CalculateLaraMatrices")) return false;
    } else {
        if (!g_hCalculateLaraMatrices.Install(
                reinterpret_cast<void*>(base + d.calculateLaraMatrices),
                reinterpret_cast<void*>(&Detour_CalculateLaraMatrices), 5,
                kLaraMatricesTR23Prologue, sizeof(kLaraMatricesTR23Prologue),
                "CalculateLaraMatrices")) return false;
    }
    if (d.drawActionIndicators && d.nActionIndicator && d.actionIndicator &&
        d.phdPersp && d.phdCenterX && d.phdCenterY && d.phdZNear && d.phdZFar &&
        !g_hDrawActionIndicators.Install(
            reinterpret_cast<void*>(base + d.drawActionIndicators),
            reinterpret_cast<void*>(&Detour_DrawActionIndicators), 6,
            kActionIndicatorsPrologue, sizeof(kActionIndicatorsPrologue),
            "DrawActionIndicators"))
        Log("firstperson: Action icon draw hook unavailable");
    if (!g_hGenerateW2V.Install(
            reinterpret_cast<void*>(base + d.phdGenerateW2V),
            reinterpret_cast<void*>(&Detour_GenerateW2V),
            5, kGenerateW2VPrologue, sizeof(kGenerateW2VPrologue),
            "phd_GenerateW2V"))
        return false;

    // Head hiding is optional: if this one will not install, first person still
    // works, so it is reported rather than fatal.
    if (d.drawCreatureHD != 0 &&
        !g_hDrawCreatureHD.Install(
            reinterpret_cast<void*>(base + d.drawCreatureHD),
            reinterpret_cast<void*>(&Detour_DrawCreatureHD),
            5, kDrawCreatureHDPrologue, sizeof(kDrawCreatureHDPrologue),
            "DrawCreatureHD"))
        Log("firstperson: DrawCreatureHD could not be hooked -- the head will "
            "still be hidden in the classic renderer but not in the HD one.");
    if (d.drawInventoryItemHD && !g_hDrawInventoryItemHD.Install(
            reinterpret_cast<void*>(base+d.drawInventoryItemHD),
            reinterpret_cast<void*>(&Detour_DrawInventoryItemHD),7,
            kDrawInventoryItemHDPrologue,sizeof(kDrawInventoryItemHDPrologue),"DrawInventoryItemHD"))
        Log("firstperson: inventory item hook unavailable; the passport keeps parallax");
    if (d.getJoints && !g_hGetJoints.Install(
            reinterpret_cast<void*>(base+d.getJoints),
            reinterpret_cast<void*>(&Detour_GetJoints),7,
            kGetJointsPrologue,sizeof(kGetJointsPrologue),"GetJoints"))
        Log("firstperson: tracked-hand joint hook unavailable");
    bool fireInstalled=false;
    if (d.fireWeapon && d.module[4]==L'1')
        fireInstalled=g_hFireWeapon.Install(
            reinterpret_cast<void*>(base+d.fireWeapon),
            reinterpret_cast<void*>(&Detour_FireWeapon),
            6,kFireWeaponTR1Prologue,sizeof(kFireWeaponTR1Prologue),"FireWeapon");
    if (d.fireWeapon && d.module[4]==L'2')
        fireInstalled=g_hFireWeapon.Install(
            reinterpret_cast<void*>(base+d.fireWeapon),
            reinterpret_cast<void*>(&Detour_FireWeapon),
            5,kFireWeaponTR2Prologue,sizeof(kFireWeaponTR2Prologue),"FireWeapon");
    if (d.fireWeapon && d.module[4]==L'3')
        fireInstalled=g_hFireWeapon.Install(
            reinterpret_cast<void*>(base+d.fireWeapon),
            reinterpret_cast<void*>(&Detour_FireWeapon),
            5,kFireWeaponTR3Prologue,sizeof(kFireWeaponTR3Prologue),"FireWeapon");
    if (!fireInstalled)
        Log("firstperson: tracked-gun firing hook unavailable");
    bool flashInstalled=false;
    if (d.drawGunFlash) {
        if (d.module[4]==L'1')
            flashInstalled=g_hDrawGunFlash.Install(
                reinterpret_cast<void*>(base+d.drawGunFlash),
                reinterpret_cast<void*>(&Detour_DrawGunFlash),
                11,kDrawGunFlashTR1Prologue,sizeof(kDrawGunFlashTR1Prologue),
                "DrawGunFlash",kDrawGunFlashTR1RipFixups,1);
        else
            flashInstalled=g_hDrawGunFlash.Install(
                reinterpret_cast<void*>(base+d.drawGunFlash),
                reinterpret_cast<void*>(&Detour_DrawGunFlash),
                10,kDrawGunFlashTR23Prologue,sizeof(kDrawGunFlashTR23Prologue),
                "DrawGunFlash");
    }
    if (!flashInstalled) Log("firstperson: tracked-gun flash hook unavailable");
    if (d.getJointAbsPosition && !g_hShotgunEffectJoint.Install(
            reinterpret_cast<void*>(base+d.getJointAbsPosition),
            reinterpret_cast<void*>(&Detour_ShotgunEffectJoint),
            5,kShotgunEffectJointPrologue,sizeof(kShotgunEffectJointPrologue),
            "shotgun effect wrist position"))
        Log("firstperson: tracked shotgun particle hook unavailable");
    bool losInstalled=false;
    if (d.getTargetOnLOS && d.module[4]!=L'3')
        losInstalled=g_hGetTargetOnLOS.Install(
            reinterpret_cast<void*>(base+d.getTargetOnLOS),
            reinterpret_cast<void*>(&Detour_GetTargetOnLOS),
            5,kTargetLOSTR12Prologue,sizeof(kTargetLOSTR12Prologue),"GetTargetOnLOS");
    if (d.getTargetOnLOS && d.module[4]==L'3')
        losInstalled=g_hGetTargetOnLOS.Install(
            reinterpret_cast<void*>(base+d.getTargetOnLOS),
            reinterpret_cast<void*>(&Detour_GetTargetOnLOS),
            5,kTargetLOSTR3Prologue,sizeof(kTargetLOSTR3Prologue),"GetTargetOnLOS");
    if (!losInstalled)
        Log("firstperson: tracked-gun LOS hook unavailable");
    bool harpoonInstalled=false;
    if (d.fireHarpoon && (d.timestamp==0x6A4B4915 ||
                          d.timestamp==0x6A4B490D))
        harpoonInstalled=g_hFireHarpoon.Install(
            reinterpret_cast<void*>(base+d.fireHarpoon),
            reinterpret_cast<void*>(&Detour_FireHarpoon),11,
            kFireHarpoonStockPrologue,sizeof(kFireHarpoonStockPrologue),
            "FireHarpoon",kFireHarpoonStockRipFixups,1);
    else if (d.fireHarpoon)
        harpoonInstalled=g_hFireHarpoon.Install(
            reinterpret_cast<void*>(base+d.fireHarpoon),
            reinterpret_cast<void*>(&Detour_FireHarpoon),11,
            kFireHarpoonRetailPrologue,sizeof(kFireHarpoonRetailPrologue),
            "FireHarpoon",kFireHarpoonRetailRipFixups,1);
    if (d.fireHarpoon && !harpoonInstalled)
        Log("firstperson: tracked harpoon hook unavailable");
    if (d.fireRocket && !g_hFireRocket.Install(
            reinterpret_cast<void*>(base+d.fireRocket),
            reinterpret_cast<void*>(&Detour_FireRocket),10,
            kFireExplosivePrologue,sizeof(kFireExplosivePrologue),"FireRocket"))
        Log("firstperson: tracked rocket hook unavailable");
    if (d.fireGrenade && !g_hFireGrenade.Install(
            reinterpret_cast<void*>(base+d.fireGrenade),
            reinterpret_cast<void*>(&Detour_FireGrenade),10,
            kFireGrenadePrologue,sizeof(kFireGrenadePrologue),"FireGrenade"))
        Log("firstperson: tracked grenade hook unavailable");
    if (d.module[4]==L'2' && d.animateShotgun &&
        !g_hAnimateShotgun.Install(
            reinterpret_cast<void*>(base+d.animateShotgun),
            reinterpret_cast<void*>(&Detour_AnimateShotgun),5,
            kAnimateShotgunPrologue,sizeof(kAnimateShotgunPrologue),
            "AnimateShotgun"))
        Log("firstperson: tracked TR2 grenade hook unavailable");
    if (!d.animatePistols || !g_hAnimatePistols.Install(
            reinterpret_cast<void*>(base+d.animatePistols),
            reinterpret_cast<void*>(&Detour_AnimatePistols),5,
            kAnimatePistolsPrologue,sizeof(kAnimatePistolsPrologue),"AnimatePistols"))
        Log("firstperson: controller free-fire hook unavailable");

    if (d.drawHair != 0 &&
        !g_hDrawHair.Install(
            reinterpret_cast<void*>(base + d.drawHair),
            reinterpret_cast<void*>(&Detour_DrawHair),
            11, kDrawHairPrologue, sizeof(kDrawHairPrologue),
            "DrawHair", kDrawHairRipFixups,
            sizeof(kDrawHairRipFixups) / sizeof(kDrawHairRipFixups[0])))
        Log("firstperson: DrawHair could not be hooked -- the braid will still "
            "sweep through the view.");
    InstallPhysicalFlareThrow(d.timestamp,d.module[4]!=L'1' && g_hShotgunEffectJoint.installed() && g_hLaraGun.installed());
    InstallPhysicalSwitches(d,base);
    return true;
}

void Remove() {
    ResetPhysicalFlareThrow();g_flareThrowDll=nullptr;
    g_nativeJumpCompression=nullptr;
    ResetBodyFollower();ResetPhysicalHolsters();g_autoBodyCalibration={};
    RemovePhysicalSwitches();
    UpdateControlMode(false);
    SetMeshVisibility(false, false); // give her complete mesh back before letting go
    g_calibrationActive=false;
    g_hLaraAboveWater.Remove();
    g_hGetCollisionInfo.Remove();
    g_nativeLaraCollision=nullptr;
    g_roomscaleNativeCollision=nullptr;g_roomscaleNativeItem=nullptr;
    g_hLaraGun.Remove();
    g_hAnimateLara.Remove();
    g_hBlockCollision.Remove();
    g_blockCamera.Reset();
    g_hCalculateLaraMatrices.Remove();
    g_hDrawActionIndicators.Remove();
    g_hDrawHair.Remove();
    g_hDrawCreatureHD.Remove();
    g_hDrawInventoryItemHD.Remove();
    RemoveClassicSkeleton();
    g_hClassicItemMatrix.Remove();g_classicBodyDll=nullptr;
    g_hCrouchDraw.Remove();
    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;g_crouchWeaponScope=nullptr;
    g_hGetJoints.Remove();
    g_hGetTargetOnLOS.Remove();
    g_hFireHarpoon.Remove();
    g_hFireRocket.Remove();
    g_hFireGrenade.Remove();
    g_hAnimateShotgun.Remove();
    g_hAnimatePistols.Remove();
    g_hFireWeapon.Remove();
    g_hDrawGunFlash.Remove();
    g_hShotgunEffectJoint.Remove();
    RestoreShadowReceiver();g_shadowReceiver=nullptr;
    g_shadowDepthScope=g_loggedShadowReceiver=false;
    g_hDrawToShadow.Remove();
    g_hGenerateW2V.Remove();
    g_active     = false;
    g_scenePoseValid=false;
    g_inventoryScenePoseValid=false;
    g_renderArm=g_firingHand=-1;
    g_gunTriggers.Reset();
    g_gunEquip.Reset();
    g_unarmedArmVisibility={};
    g_unarmedTwist[0]={}; g_unarmedTwist[1]={};
    g_triggerWeapon=0;
    g_nativeEquipRequested=false;
    g_nativeEquipStatus=-1;
    g_nativeEquipHoldMode=false;
    g_lastRawLT=0;
    g_lastGunTraceStatus=-1;
    g_haveHeading = false;
    g_ledgePull.Reset(); g_groundJump.Reset(); g_ledgeCatch.Reset();
    g_headingItem = nullptr;
    g_headingLevel = -1;
    g_groundEye.Reset(); g_stanceEye.Reset();
    g_mountRootHeight.Reset();
    g_lastClimbCameraState=-1;
    g_blockCamera.Suspend();
    g_mountBodyTransition.Reset();
    g_bodyVisualOffset={};
            g_bodyWallOffset={};
    g_haveManualInput = false;
    g_groundMoveAction = 0;
    g_rootMotion.Reset();
    g_dragPrevious = g_dragCurrent = g_dragShown = {};
    g_neutralTaken = false;
    g_boundDll   = nullptr;
    g_boundBase  = 0;
}

} // namespace

void FirstPersonControlModeUpdate() {
    // Frame/input boundaries only. DrawLara temporarily clears this same bit
    // to bypass proximity hiding; never enforce it from a render-state getter.
    const bool enabled=g_runtimeEnabled && g_boundDll && g_boundBase && Cfg().enabled && VR().active();
    bool playableOverride=false;
    if(enabled && g_controlModeOwned && VR().poseValid() && LaraWaterStatus()==0 &&
       !InInventory() && !InTitle() && GroundJumpControlsAvailable()) {
        const int camera=*Ptr<int32_t>(g_boundDll->camera+off::camera_type);
        playableOverride=camera==kCamFixed || camera==5;
    }
    UpdateControlMode(enabled && (g_active || playableOverride));
}

void FirstPersonUpdate() {
    FirstPersonControlModeUpdate();
    PollMotionGunCalibration();
    if (!g_runtimeInitialized) {
        g_runtimeEnabled = false;
        g_runtimeInitialized = true;
        Log("firstperson: startup view is always third person; press Y+LT to switch views");
    }

    // Re-take the neutral head position on request. Edge triggered: held down,
    // it would re-capture every frame while the head drifts.
    if (Cfg().firstPersonRecenterKey) {
        static bool held = false;
        const bool down = (GetAsyncKeyState(Cfg().firstPersonRecenterKey) & 0x8000) != 0;
        if (down && !held) {
            const bool preserveFit=g_active && g_scenePoseValid && g_groundTorso.valid &&
                std::fabs(g_groundTorso.units-LiveWorldUnitsPerMetre())<.01f;
            ResetBodyFollower(preserveFit);ResetPhysicalHolsters();
            g_autoBodyCalibration.pending=g_autoBodyCalibration.waiting=false;
            ResetPhysicalSwitch(); ResetPhysicalFlareThrow(); VR().RecenterHead(true);
            g_dragPrevious = g_dragCurrent = g_dragShown = {};
            Log("firstperson: head position recentered; world heading preserved");
        }
        held = down;
    }

    const GameDllLayout* d = GameDllBound();
    const uint64_t base = GameDllBase();

    // Keep the detours installed while third person is selected so Y+LT can
    // engage first person without patching live code at the moment of input.
    // Gate() makes every detour a pass-through until the runtime mode is on.
    const bool want = Cfg().enabled && d && base
                   && d->phdGenerateW2V != 0;

    if (g_boundDll && (!want || d != g_boundDll || base != g_boundBase)) {
        LogF("firstperson: unhooking %S (anchored %u frames, stood down %u, "
             "%u mesh_bits draws, %u face/glasses skipped, %u braid skipped)",
             g_boundDll->module, g_anchored, g_skipped, g_headDraws,
             g_headSkips, g_hairSkips);
        Remove();
    }
    if (!want || g_boundDll) return;
    if (base == g_failedBase) return;

    g_boundDll  = d;
    g_boundBase = base;
    if (!Install(*d, base)) {
        LogF("firstperson: phd_GenerateW2V could not be hooked in %S -- the "
             "camera stays third person. A prologue mismatch here means the "
             "game was patched; re-run tools\\verify_addresses.py.", d->module);
        Remove();
        g_failedBase = base;
        return;
    }
    LogF("firstperson: hooked %S (%s) -- runtime camera switch ready (Y+LT, "
         "startup third person, joint %d). Fixed and cinematic cameras keep "
         "their own framing.", d->module, d->name, Cfg().firstPersonJoint);
}

void FirstPersonRequestStandingCalibration(const char* why) {
    if(!g_autoBodyCalibration.pending) LogF("firstperson: standing calibration requested (%s)",why);
    g_autoBodyCalibration.pending=true;g_autoBodyCalibration.waiting=false;
}

void FirstPersonTrackingOriginChanged(float yawCorrection) {
    // Tracking origins change coordinates, not the established model fit.
    const bool preserveFit=g_active && g_scenePoseValid && g_groundTorso.valid &&
        std::fabs(g_groundTorso.units-LiveWorldUnitsPerMetre())<.01f;
    ResetBodyFollower(preserveFit);ResetPhysicalHolsters();
    ResetPhysicalSwitch();
    const float oldBase=g_heading.base;
    g_heading.base=locomotion::Wrap(oldBase+yawCorrection);
    g_groundEye.Resume(true,oldBase,g_heading.base,0);
    ResetPhysicalFlareThrow(); VR().RecenterHead();
    g_dragPrevious=g_dragCurrent=g_dragShown={};
    g_ledgePull.Reset();g_groundJump.Reset();g_ledgeCatch.Reset();
    g_renderTurn.Reset();g_rootMotion.Reset();
    g_lastHeadWorld=g_heading.World(VR().HeadYawRadians());
}

bool FirstPersonSwitchGrip(bool down,bool allowed) {
    return UpdatePhysicalSwitchGrip(down,allowed,GetTickCount64());
}

unsigned FirstPersonInteract(const float grip[2],const float trigger[2],unsigned eligible) {
    auto& s=g_handInteraction;
    const unsigned pressed=s.presses.Update(grip,trigger)&eligible;
    const auto now=GetTickCount64();
    if(s.owner>=0) {
        const unsigned bit=1u<<s.owner;
        if(!FirstPersonSwitchGrip((s.presses.down&bit)!=0,(eligible&bit)!=0)) s.owner=-1;
    } else {
        const bool ready=PhysicalSwitchReady();
        // The left hand cannot grab while it is carrying a flare.
        const int flare=BoundGame()==2 ? 8 : BoundGame()==3 ? 9 : -1;
        for(int i=0;i<4 && s.owner<0 && ready;++i) if(pressed&(1u<<i)) {
            if(!(i&1) && CurrentMotionWeapon()==flare) continue;
            g_interactHand=i&1;
            FirstPersonSwitchGrip(false,true); // each attempt is a fresh press
            if(FirstPersonSwitchGrip(true,true)) {
                s.owner=i;s.presses.consumed|=1u<<i;
                LogF("vr-interact: grabbed with %s %s",i&1 ? "right" : "left",i<2 ? "grip" : "trigger");
            }
        }
        if(s.owner<0) {
            FirstPersonSwitchGrip(false,eligible!=0);
            // Native crawling marks empty hands busy (1) but still allows pickups.
            auto* lara=ready || PhysicalHandsReady(1) ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
            if(!ready && !IsCrouchState(lara)) lara=nullptr;
            for(int i=0;i<4 && lara;++i) if(pressed&(1u<<i)) {
                if(ready && SqueezeButton(i&1,lara,now)) s.presses.consumed|=1u<<i;
                else if(HandAtActionIcon(i&1,lara,now)) {
                    s.presses.consumed|=1u<<i;s.action=i;
                    LogF("vr-interact: native Action from %s %s",i&1 ? "right" : "left",i<2 ? "grip" : "trigger");
                } else continue;
                break;
            }
        }
    }
    if(s.action>=0 && !(s.presses.down&eligible&(1u<<s.action))) s.action=-1;
    // The holding hand's other button must not draw, fire or walk either.
    return s.presses.consumed | (s.owner>=0 ? 5u<<(s.owner&1) : 0u);
}
bool FirstPersonCrouched() {
    return g_active && g_boundDll && g_boundBase && Gate() && CanUseCrouchCamera(*Ptr<uint8_t*>(g_boundDll->laraItem));
}
bool FirstPersonInteractAction() { return g_handInteraction.action>=0; }

unsigned FirstPersonHolsterGrips(bool left,bool right,bool leftValid,bool rightValid,bool allowed) {
    return UpdatePhysicalHolsterGrips(left,right,leftValid,rightValid,allowed,GetTickCount64());
}
int FirstPersonDrawLara(void* item,void* app,int (__fastcall* draw)(void*)) {
    HolsterRenderScope scope(static_cast<uint8_t*>(item),static_cast<uint8_t*>(app));
    g_bodyPaletteFresh=false;
    const int drawn=draw(item);
    g_bodyPaletteFresh=false;
    return drawn;
}
bool FirstPersonFlareTip(int32_t (&tip)[3]) {
    if(!FlareIKReady()) return false;
    motiongun::Frame wrist{};motiongun::Basis basis{};
    if(!BuildControllerWrist(0,wrist,basis)) return false;
    LimitConnectedWeaponWrist(*Ptr<uint8_t*>(g_boundDll->laraItem),0,wrist);
    const auto point=motiongun::Transform(wrist,{11,-64,41});
    if(!firstperson::Finite({firstperson::IdentityBasis(),point})) return false;
    tip[0]=int32_t(std::lround(point.x));tip[1]=int32_t(std::lround(point.y));tip[2]=int32_t(std::lround(point.z));
    return true;
}

firstperson::PhysicalJump g_physicalJump;
bool FirstPersonPhysicalJump(bool allowed) {
    auto* item=g_boundDll && g_boundBase ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
    const bool fp=allowed && Cfg().firstPersonPhysicalJump && g_active && Gate() &&
        Cfg().positionalTracking && Cfg().firstPersonHeadTranslation && VR().poseValid() &&
        item && item==g_headingItem;
    const bool ready=fp && !g_heightCrouch.active && GroundJumpReady(item);
    auto& j=g_physicalJump;
    const bool press=j.Update(ready,VR().FirstPersonNeckDrop(),TurnTime());
    const int state=item ? *reinterpret_cast<const int16_t*>(item+off::item_anim_state) : -1;
    if(j.detected) LogF("firstperson: physical jump detected rise=%.3fm peak=%.2fm/s state=%d %s",
        j.rise,j.peak,state,ready ? "ready" : fp ? "waiting for Lara" : "first person not active");
    if(j.fired && !j.detected) LogF("firstperson: physical jump delivered state=%d",state);
    if(j.expired) LogF("firstperson: physical jump dropped: Lara could not jump (state=%d crouch=%d fp=%d)",
        state,int(g_heightCrouch.active),int(fp));
    if(j.nearMiss) LogF("firstperson: physical jump near miss rise=%.3fm (need %.2f) peak=%.2fm/s (need %.2f)",
        j.rise,j.kRise,j.peak,j.kSpeed);
    return press;
}

bool FirstPersonPhysicalDuck(bool allowed,bool stand) {
    const bool enabled=allowed && PhysicalPostureEligible(g_headingItem);
    // Match leg IK: looking down around the neck is not a physical squat.
    const bool native=BoundGame()==3;
    const bool crouched=g_heightCrouch.Update(enabled,VR().FirstPersonPostureDrop(),!native && stand);
    if(crouched && native) g_physicalCrouchCamera=true;
    return crouched && native;
}

void FirstPersonToggle() {
    if (g_active && g_boundDll && g_boundBase) LogEyeRoot(*Ptr<uint8_t*>(g_boundDll->laraItem),"toggle");
    ResetPhysicalFlareThrow();
    ResetPhysicalHolsters();
    ResetBodyFollower();
    ResetPhysicalSwitch();
    RestoreShadowReceiver();
    g_calibrationActive=false;
    if (!g_runtimeInitialized) {
        g_runtimeEnabled = false;
        g_runtimeInitialized = true;
    }

    g_runtimeEnabled = !g_runtimeEnabled;
    // A view change starts with a clean heading and roomscale neutral. This is
    // also the immediate stand-down path: no simulation tick between the chord
    // and the next camera draw can inherit first-person steering.
    SetMeshVisibility(false, false);
    g_active = false;
    UpdateControlMode(false);
    g_scenePoseValid=false;
    g_inventoryScenePoseValid=false;
    g_renderArm=g_firingHand=-1;
    g_gunTriggers.Reset();
    g_gunEquip.Reset();
    g_unarmedArmVisibility={};
    g_unarmedTwist[0]={}; g_unarmedTwist[1]={};
    g_triggerWeapon=0;
    g_nativeEquipRequested=false;
    g_nativeEquipStatus=-1;
    VR().RecenterView();
    g_haveHeading = false;
    g_ledgePull.Reset(); g_groundJump.Reset();
    g_headingItem = nullptr;
    g_haveManualInput = false;
    g_shifted = false;
    g_jumpPressed = g_thirdPersonBackHopPressed = false;
    g_groundMoveAction = 0;
    g_rootMotion.Reset();
    g_dragPrevious = g_dragCurrent = g_dragShown = {};
    g_renderTurn.Reset();
    g_groundEye.Reset(); g_stanceEye.Reset();
    g_mountRootHeight.Reset();
    g_lastClimbCameraState=-1;
    g_blockCamera.Suspend();
    g_mountBodyTransition.Reset();
    g_bodyVisualOffset={};
    g_bodyWallOffset={};
    g_bodyTime = {};
    g_neutralTaken = false;
    LogF("firstperson: Y+LT switched to %s",
         g_runtimeEnabled ? "FIRST PERSON" : "third person");
}

void FirstPersonFlareMotion(bool allowed) {PhysicalFlareMotion(allowed);}

void FirstPersonShutdown() {
    g_calibrationActive=false;
    if (g_calibrationMessageHook) UnhookWindowsHookEx(g_calibrationMessageHook);
    g_calibrationMessageHook=nullptr;
    g_calibrationWindow=nullptr;
    g_calibrationKeys={};
    g_calibrationCommandCount=0;
    if (g_boundDll) Remove();
    g_loggedFirst = false;
    g_loggedVisibleGunAim = false;
    g_loggedActionIcon = false;
    g_loggedMotion = false;
    g_loggedLost  = false;
    g_neutralTaken = false;
    g_failedBase  = 0;
    g_anchored    = 0;
    g_skipped     = 0;
    g_headDraws   = 0;
    g_headSkips   = 0;
    g_hairSkips   = 0;
    g_runtimeEnabled = false;
    g_runtimeInitialized = false;
}

bool FirstPersonActive() { return g_active; }
bool FirstPersonShadowPass() { return g_shadowDepthScope; }
const float* FirstPersonShadowSkin(uint32_t& visibleJoints,uint32_t& wristJoints) {
    visibleJoints=g_shadowSkinMask;wristJoints=g_shadowWristMask;
    return g_shadowSkinScope && g_shadowSkinReady && DrawingNativeShadow() ? g_shadowSkinPalette : nullptr;
}
const float* FirstPersonNativeBodySkin() {
    return g_bodySkinScope && g_bodySkinReady && g_renderArm<0 && !DrawingNativeShadow()
        ? g_bodySkinPalette : nullptr;
}

// Measure only the first-person main body's actual torso palette slots.
bool FirstPersonTorsoMeasureInfo(float inverse[12],uint64_t& mask,bool& measured) {
    if(!g_active || !g_bodySkinScope || !g_bodySkinReady || g_renderArm>=0 ||
       !Cfg().firstPersonFullBodyIK || !g_headingItem || !g_boundDll ||
       DrawingNativeShadow() || g_transitionHand>=0) return false;
    const int object=*reinterpret_cast<const int16_t*>(g_headingItem+off::item_object_number);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    const auto* geom=obj+off::object_geom;
    const int bones=*reinterpret_cast<const int32_t*>(geom+28);
    if(bones<0 || bones>32) return false;
    const auto* mapping=bones ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    const auto* poses=bones ? *reinterpret_cast<const float* const*>(geom+72) : nullptr;
    if(bones && (!mapping || !poses)) return false;
    motiongun::Frame bind{},inv{};
    if(!ReadIKBind(obj,bones ? bones : 15,bones,mapping,poses,7,bind) || !motiongun::Inverse(bind,inv)) return false;
    motiongun::WriteRows(inv,inverse);
    mask=firstperson::SkinJointMask(1u<<7,mapping,bones ? bones : 15);
    if(g_torsoSurface.owner!=obj) { g_torsoSurface.Reset();g_torsoSurface.owner=obj; }
    measured=g_torsoSurface.valid;return mask!=0;
}
bool FirstPersonTorsoBufferKnown(unsigned buffer) { return g_torsoSurface.Known(buffer); }
void FirstPersonTorsoMeasure(unsigned buffer,const float low[3],const float high[3],unsigned vertices) {
    g_torsoSurface.Add(g_torsoSurface.owner,buffer,{low[0],low[1],low[2]},{high[0],high[1],high[2]},vertices);
    if(vertices>=8) LogF("firstperson: measured torso buffer=%u vertices=%u local bounds=(%.1f,%.1f,%.1f)..(%.1f,%.1f,%.1f)",
        buffer,vertices,low[0],low[1],low[2],high[0],high[1],high[2]);
}

bool FirstPersonWetSkin(float out[36]) {
    std::fill(out,out+36,0.f);
    if(!g_wetSkinItem || DrawingNativeShadow() || !g_boundDll || !g_boundBase) return false;
    float levels[15]{};
    if(!WetSkinLevels(levels)) return false;
    const int object=*reinterpret_cast<const int16_t*>(g_wetSkinItem+off::item_object_number);
    static int diag=0;
    if(diag<3) { ++diag;LogF("wetskin: Lara is wet (object %d, torso %.2f, legs %.2f)",object,levels[7],levels[1]); }
    if(object<0) return false;
    const auto* geom=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride+off::object_geom;
    const int bones=*reinterpret_cast<const int32_t*>(geom+28);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    if(bones>0 && !mapping) return false;
    const int count=std::min(bones>0 ? bones : 15,36);
    bool any=false;
    for(int i=0;i<count;++i) {
        const int mesh=mapping ? mapping[i] : i;
        if(mesh>=0 && mesh<15) { out[i]=levels[mesh];any|=out[i]>0; }
    }
    if(diag<6) { ++diag;LogF("wetskin: palette bones=%d mapped=%d any=%d",bones,mapping ? 1 : 0,any ? 1 : 0); }
    return any;
}

bool FirstPersonTrackedHandWorld(int hand,float out[3]) {
    if(!g_active || !g_scenePoseValid || ControllerTrackingBlockedReason()) return false;
    motiongun::Frame wrist{};motiongun::Basis controller{};
    if(!TrackedControllerWrist(hand,wrist,controller)) return false;
    out[0]=wrist.origin.x;out[1]=wrist.origin.y;out[2]=wrist.origin.z;
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

bool FirstPersonBodyClearance(float out[4],uint64_t& mask) {
    std::fill(out,out+4,0.f);mask=0;
    if(!g_active || !g_scenePoseValid || !g_bodySkinScope || !g_bodySkinReady ||
       g_renderArm>=0 || DrawingNativeShadow() || g_transitionHand>=0 || !g_boundDll || !g_boundBase || !g_headingItem) return false;
    const auto* item=g_headingItem;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0) return false;
    const auto* geom=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride+off::object_geom;
    const int bones=*reinterpret_cast<const int32_t*>(geom+28);
    const auto* mapping=bones>0 ? *reinterpret_cast<const int32_t* const*>(geom+48) : nullptr;
    if(bones>32 || (bones>0 && !mapping)) return false;
    if(!g_boundDll->w2vMatrix) return false;
    const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
    if(!w[0] && !w[5] && !w[10]) return false;
    const motiongun::Vec camera{float(w[3]),float(w[7]),float(w[11])};
    locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
    const float units=LiveWorldUnitsPerMetre();view=locomotion::Rotate(view,g_heading.base)*units;
    const motiongun::Vec centre{g_scenePose.x_pos+view.x-camera.x,
        g_scenePose.y_pos+VR().FirstPersonVerticalOffset()*units-camera.y,g_scenePose.z_pos+view.z-camera.z};
    if(!firstperson::Finite({firstperson::IdentityBasis(),centre}) || !std::isfinite(units) || units<=1) return false;
    // With pose-based clearance, retain only a small last-resort near-eye
    // trim. The previous 20 cm cutout would remove the corrected torso again.
    const float radius=Cfg().firstPersonFullBodyIK && g_torsoClearance.valid ? .03f : .20f;
    out[0]=centre.x;out[1]=centre.y;out[2]=centre.z;out[3]=units*radius;
    mask=firstperson::SkinJointMask(0x40ffu,mapping,bones>0 ? bones : 15);
    return true;
}
uint32_t FirstPersonBodyWristSeamMask() {
    return g_bodyWristSeamScope && g_bodySkinScope && g_bodySkinReady && g_renderArm<0 ? g_bodyWristSeamMask : 0;
}
const float* FirstPersonBodySkin(uint32_t& visibleJoints) {
    visibleJoints=g_bodySkinMask;
    return g_bodySkinScope && g_bodySkinReady && g_renderArm<0 && g_transitionHand<0 ? g_bodyRenderPalette : nullptr;
}
bool FirstPersonShotgunSlide(float offset[4]) {
    offset[0]=offset[1]=offset[2]=offset[3]=0;
    if (g_renderArm!=1 || FirstPersonShadowPass() || !g_boundDll || !g_boundBase ||
        CurrentMotionWeapon()!=4 || !Cfg().firstPersonShotgunPump || !MotionReady()) return false;
    offset[1]=-kShotgunSlideTravel*(g_shotgunSlide.gripped ? g_shotgunSlide.travel : 0.f);
    // offset[3]: yellow "pump first" flash strength, 0..1. It ends early once pumped.
    if (g_shotgunPumpGlowStart && !g_shotgunPump.chambered)
        offset[3]=motiongun::PumpGlow(GetTickCount64()-g_shotgunPumpGlowStart);
    return true;
}
const float* FirstPersonHandSkin(int& wristJoint) {
    wristJoint=g_renderWrist;
    return (g_renderArm>=0 || g_transitionHand>=0) && g_renderWrist>=0 ? g_handSkinPalette : nullptr;
}
bool FirstPersonWristCentre(float out[3]) {
    if ((g_renderArm<0 && g_transitionHand<0) || g_renderWrist<0) return false;
    out[0]=g_handSkinCentre.x; out[1]=g_handSkinCentre.y; out[2]=g_handSkinCentre.z;
    return true;
}
// Where a new bullet hole sits relative to the last traced shot's eye, gaze
// and drawn muzzle (aim diagnostics; first 60 holes).
bool LaraFeet(FootPose out[2],bool& drawn) {
    using namespace motiongun;
    if(!g_boundDll || !g_boundBase || g_boundDll!=GameDllBound() || g_boundBase!=GameDllBase()) return false;
    auto* item=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if(!item || LaraWaterStatus()!=0 || (BoundGame()!=1 && *Ptr<int16_t>(g_boundDll->lara+40)>=0)) return false;
    drawn=GetTickCount64()-g_drawnFeet.tick<100;
    for(int foot=0;foot<2;++foot) {
        if(drawn) { out[foot]=g_drawnFeet.pose[foot];continue; }
        const int joint=foot ? 6 : 3;
        const int frac=std::clamp(*Ptr<int32_t>(g_boundDll->frameFrac),0,256);
        const auto* prev=reinterpret_cast<const int32_t*>(item+off::item_joints_prev+joint*off::joint_stride);
        const auto* cur=reinterpret_cast<const int32_t*>(item+off::item_joints_cur+joint*off::joint_stride);
        const Vec at=NativeJointPoint(item,joint),toe{float(Lerp(prev[2],cur[2],frac)),float(Lerp(prev[6],cur[6],frac)),float(Lerp(prev[10],cur[10],frac))};
        out[foot]={{at.x,at.y,at.z},{toe.x,toe.y,toe.z}};
    }
    return true;
}
void FirstPersonAimCheckHole(const float point[3]) {
    using namespace motiongun;
    static int logged=0;
    if (!g_aimCheck.valid || TurnTime()-g_aimCheck.time>.5 || logged>=60) return;
    ++logged;
    const float units=LiveWorldUnitsPerMetre();
    const Vec p{point[0],point[1],point[2]};
    const Vec fromEye=Sub(p,g_aimCheck.eye),fromMuzzle=Sub(p,g_aimCheck.muzzle);
    const float along=Dot(fromMuzzle,g_aimCheck.ray);
    const Vec miss=Sub(fromMuzzle,Scale(g_aimCheck.ray,along));
    const Vec toMuzzle=Sub(g_aimCheck.muzzle,g_aimCheck.eye);
    LogF("aimcheck: hole %.2fm away: %.2f deg above eye-over-muzzle line; "
         "off the shot ray by %.1fcm (vertical %.1fcm up)",
         std::sqrt(Dot(fromEye,fromEye))/units,
         ElevationDegrees(fromEye)-ElevationDegrees(toMuzzle),
         std::sqrt(Dot(miss,miss))*100/units,-miss.y*100/units);
}
bool FirstPersonDrawingTrackedArms() { return g_renderArm>=0 || g_transitionHand>=0; }
bool FirstPersonDrawingLara() { return g_wetSkinItem!=nullptr || g_drawingLaraHair; }
bool FirstPersonRifleScopePose(motiongun::Frame& lens,motiongun::Frame& camera,float* radiusMetres) {
    using namespace motiongun;
    if (!Cfg().firstPersonRifleScope || !g_boundDll || g_boundDll->module[4]!=L'3' ||
        CurrentMotionWeapon()!=5 || !MotionReady() ||
        Cfg().monoTracking || !Cfg().duplicateDraws || Cfg().eyeOffsetMode!=3 ||
        !Cfg().perEyeView || Cfg().perEyeProjection!=1) return false;
    if (PhysicalHolsterOwnsWeapon() && !g_holsters.Has(1)) return false;
    GunPose gun{};
    // meshAligned also proves this frame's binding is the drawn MP5's.
    if (!BuildGunPose(1,gun) || !gun.meshAligned || !g_heavyAim[1].scope) return false;
    const float scale=LiveWorldUnitsPerMetre();
    const float radius=g_heavyAim[1].scopeRadius/scale;
    if (!std::isfinite(radius) || radius<.001f || radius>.15f) return false;
    const Vec right{gun.basis.r[0][0],gun.basis.r[1][0],gun.basis.r[2][0]};
    // Both frames keep the wrist's right axis for roll.
    const auto frame=[&](Vec y,Vec origin,Frame& out) {
        Vec z=Cross(right,y);
        const float length=std::sqrt(Dot(z,z));
        if (!std::isfinite(length) || length<.001f) return false;
        z=Scale(z,1/length);
        const Vec x=Cross(y,z);
        out={{{{x.x,y.x,z.x},{x.y,y.y,z.y},{x.z,y.z,z.z}}},origin};
        return std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z);
    };
    // The optical axis is the shot ray itself, from the muzzle: the scope
    // tube sits ~40 mesh units above the bore, so looking along it from the
    // eyepiece would put every hole below the crosshair (TR4/5 HK lesson).
    if (!frame(Transform(gun.basis,g_heavyAim[1].scopeAxis),
               Transform(Frame{gun.basis,gun.hand},g_heavyAim[1].scopeOrigin),lens) ||
        !frame(gun.direction,gun.muzzle,camera)) return false;
    if (radiusMetres) *radiusMetres=radius;
    return true;
}
bool FirstPersonCalibrationKeyReserved(int key) {
    if (!g_calibrationMessageHook || key<VK_F1 || key>VK_F7) return false;
    if (g_calibrationKeys.captured[key-VK_F1]) return true;
    return g_calibrationActive && CalibrationFocused() &&
        (GetAsyncKeyState(VK_CONTROL)&0x8000) &&
        !(GetAsyncKeyState(VK_MENU)&0x8000);
}
bool InventorySceneCameraReady() {
    return g_inventoryScenePoseValid && g_inventorySceneLevel==AppFlag(drva::app_off::level);
}
bool FirstPersonSceneEye(int32_t out[3]) {
    if (!out || !g_active || !g_scenePoseValid) return false;
    out[0]=g_scenePose.x_pos;
    out[1]=g_scenePose.y_pos;
    out[2]=g_scenePose.z_pos;
    return true;
}

bool NativeGunHoldMode() { return NewControls() && AppFlag(drva::app_off::level_type)!=3; }
// The game's own hold-LT weapon mode, outside first-person gun control. While
// the LT of a view switch is still down it keeps drawn guns out, as it would by
// itself. Toggle mode must not see that LT: a press there puts the guns away.
bool NativeHoldKeepsGuns() {
    if(!g_boundDll || !g_boundBase || GameDllBound()!=g_boundDll || GameDllBase()!=g_boundBase ||
       InInventory() || InTitle()) return false;
    const int status=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
    return NativeGunHoldMode() && (status==2 || status==4);
}

bool FirstPersonGunTriggers(uint8_t& left,uint8_t& right,bool chordConsumed,bool y,bool chordLeftHeld) {
    g_lastRawLT=left;
    g_nativeEquipRequested=false;
    g_nativeEquipStatus=-1;
    g_nativeEquipHoldMode=false;
    DWORD process=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&process);
    // SteamVR continues polling even when its desktop mirror loses focus.
    // Preserve the synthetic native hold until an explicit holster request.
    // A view or graphics switch keeps running this, with its buttons removed:
    // dropping the held draw request for one poll would holster the guns.
    const bool enabled=motiongun::VrGunInputEnabled(
        WeaponControlMode(),process==GetCurrentProcessId());
    const uint64_t now=GetTickCount64();
    static uint64_t nextMotionLog=0;
    if (Cfg().firstPersonMotionGuns && g_active && g_boundDll &&
        now>=nextMotionLog) {
        nextMotionLog=now+5000;
        const auto* lara=Ptr<uint8_t>(g_boundDll->lara);
        vr::HmdMatrix34_t pose{};
        LogF("firstperson: motion state enabled=%d blocked=%s status=%d gun=%d last=%d HD=%d controllers=%d/%d foreground=%d LT=%u RT=%u",
            int(enabled),MotionBlockedReason() ? MotionBlockedReason() : "none",
            int(*reinterpret_cast<const int16_t*>(lara+off::lara_gun_status)),
            int(*reinterpret_cast<const int16_t*>(lara+4)),
            int(*reinterpret_cast<const int16_t*>(lara+8)),
            int(AppFlag(drva::app_off::cfg_flags)&1),
            int(VR().ControllerPose(0,pose)),int(VR().ControllerPose(1,pose)),
            int(process==GetCurrentProcessId()),unsigned(left),unsigned(right));
        LogF("firstperson: tracked hands mask=%08X passes=%u/%u joints=%u/%u corrected=%u/%u reason=%s/%s",
             g_motionLastMask,g_motionHandPasses[0],g_motionHandPasses[1],
             g_motionJointCalls[0],g_motionJointCalls[1],
             g_motionCorrections[0],g_motionCorrections[1],
             g_motionPoseFailure[0],g_motionPoseFailure[1]);
        LogF("firstperson: trigger state pending=%d/%d press=%d/%d held=%d/%d",
             int(g_gunTriggers.pending[0]),int(g_gunTriggers.pending[1]),
             int(g_gunTriggers.pressPending[0]),int(g_gunTriggers.pressPending[1]),
             int(g_gunTriggers.held[0]),int(g_gunTriggers.held[1]));
        g_motionHandPasses[0]=g_motionHandPasses[1]=0;
        LogF("firstperson: arm IK palettes solved=%u failed=%u unarmed-enabled=%d",
             g_armIKSolved,g_armIKFailed,Cfg().firstPersonUnarmedIK ? 1 : 0);
        g_armIKSolved=g_armIKFailed=0;
        g_motionJointCalls[0]=g_motionJointCalls[1]=0;
        g_motionCorrections[0]=g_motionCorrections[1]=0;
    }
    if (!enabled) {
        if(chordLeftHeld && NativeHoldKeepsGuns()) left=255;
        g_gunTriggers.Reset();
        g_gunEquip.Reset();
        g_triggerWeapon=0;
        return false;
    }
    int weapon=*Ptr<int16_t>(g_boundDll->lara+4);
    if (!weapon) weapon=*Ptr<int16_t>(g_boundDll->lara+8);
    if (weapon!=g_triggerWeapon) {
        // Drawing/inventory can change the selected weapon. Keep equip intent,
        // but never carry a queued shot into that new weapon.
        if (MotionWeaponSupported(g_triggerWeapon) && MotionWeaponSupported(weapon)) {
            g_gunTriggers.Clear(0); g_gunTriggers.Clear(1);
        } else g_gunTriggers.Reset();
        g_triggerWeapon=weapon;
    }
    const int status=*Ptr<int16_t>(g_boundDll->lara+off::lara_gun_status);
    const bool holdMode=NativeGunHoldMode();
    const bool rawLeft=left>30;
    if(g_gunEquip.HolsterTap(y,chordConsumed) || (status==0 && rawLeft && !g_gunEquip.leftHeld)) ResetPhysicalHolsters();
    if(g_holsters.active) {
        if((status==4 && weapon!=g_holsters.weapon) ||
           (g_holsterWasReady && status==0 && g_holsters.mask) ||
           (g_holsterRequestTime && now-g_holsterRequestTime>3000 && status!=4 && g_holsters.mask)) {
            ResetPhysicalHolsters();
        } else {
            if(status==4) g_holsterWasReady=true;
            if(!g_holsters.mask && status==0) g_holsterWasReady=false;
            // The timeout guards only an outstanding request: once native has
            // reached the requested state, a later grab starts a fresh clock.
            if(g_holsters.mask ? status==4 : status==0) g_holsterRequestTime=0;
            if(g_holsters.request) {
                if(g_holsters.mask) *Ptr<int16_t>(g_boundDll->lara+6)=int16_t(g_holsters.weapon);
                g_gunEquip.desiredArmed=g_holsters.mask!=0;g_gunEquip.pending=true;
                g_holsters.request=false;g_holsterRequestTime=now;
            }
        }
    }
    g_nativeEquipRequested=g_gunEquip.Update(holdMode,status,rawLeft,y,chordConsumed);
    g_nativeEquipStatus=status;
    g_nativeEquipHoldMode=holdMode;
    const bool motion=MotionTriggerMode();
    g_gunTriggers.Update(motion,motion && status==4 && MotionReady() &&
        g_gunEquip.desiredArmed && !g_gunEquip.consumeY,
        rawLeft && !g_gunEquip.blockLeft,right>30,now);
    if (chordConsumed) { g_gunTriggers.Clear(0); g_gunTriggers.Clear(1); } // No queued shot survives a switch.
    if (!DualMotionWeapon(weapon)) g_gunTriggers.Clear(0);
    // Physical pump: Lara's left hand racks the shotgun between shots.
    // Without a left-controller pose, keep native firing rather than lock out.
    bool shotgunUnpumped=false;
    if (weapon==4 && motion && Cfg().firstPersonShotgunPump && status==4) {
        vr::HmdMatrix34_t l{},r{};
        const bool poses=VR().ControllerPose(0,l) && VR().ControllerPose(1,r);
        const float distance=poses ? std::sqrt(
            (l.m[0][3]-r.m[0][3])*(l.m[0][3]-r.m[0][3])+(l.m[1][3]-r.m[1][3])*(l.m[1][3]-r.m[1][3])+
            (l.m[2][3]-r.m[2][3])*(l.m[2][3]-r.m[2][3])) : NAN;
        if (!g_shotgunSlide.gripped && g_shotgunPump.Sample(poses,distance)) VR().GunShotHaptic(0);
        shotgunUnpumped=poses && !g_shotgunPump.chambered;
        if (shotgunUnpumped) g_gunTriggers.Clear(1);
        else g_shotgunPumpGlowStart=0; // pumped: a quick next shot must not resume the old flash
        // Not pumped yet: a trigger pull buzzes the pump hand and flashes the
        // slide yellow so the player knows to rack it.
        if (g_shotgunPumpReminder.Update(right>30,shotgunUnpumped,now)) {
            VR().PumpReminderHaptic(0);
            g_shotgunPumpGlowStart=now;
        }
    } else {
        g_shotgunPumpReminder.Reset();
        if (weapon!=4 || status==0 || !Cfg().firstPersonShotgunPump) g_shotgunPump.Reset();
    }
    if(g_holsters.active) {
        if(!g_holsters.CanFire(0,rawLeft)) g_gunTriggers.Clear(0);
        if(!g_holsters.CanFire(1,right>30)) g_gunTriggers.Clear(1);
    }
    // TR1-3 requires the draw bit at LaraGun, after animation/collision have
    // processed input. Do not also send a native LT toggle from XInput.
    left=0;
    if (status==4 && motion && weapon<=3)
        right=g_gunTriggers.WantsShot() ? 255 : 0;
    // Long guns pass RT through as native Action; hold it until pumped.
    if (shotgunUnpumped) right=0;
    // Unarmed/busy RT is also native grab/Action; preserve it in those states.
    if (status==4 && (!g_gunEquip.desiredArmed || g_gunEquip.consumeY)) right=0;
    return g_gunEquip.consumeY;
}

void FirstPersonInput(float& leftX, float& leftY, float& rightX, bool shifted,
                      bool jumpPressed, bool walkPressed) {
    using namespace locomotion;
    g_haveManualInput = false;
    g_shifted = shifted;
    g_jumpPressed = jumpPressed;
    g_lateStick = {};
    // Record the untransformed chord even when the first-person view is off.
    // A suspended first-person camera must not enable a third-person shortcut.
    g_thirdPersonBackHopPressed=Cfg().hybridModernTankControls && walkPressed && !shifted && !jumpPressed &&
        leftY < -.20f && std::fabs(leftY)>=std::fabs(leftX);
    const auto* jumpItem=(g_boundDll && g_boundBase) ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
    g_groundJump.Bind(jumpItem,AppFlag(drva::app_off::level));
    g_groundJump.Observe(jumpPressed,GroundJumpReady(jumpItem),TurnTime());
    const float snapDegrees=Cfg().firstPersonSnapTurnDegrees;
    const float snapFlick=g_snapTurn.Update(rightX,Cfg().firstPersonTurnDeadzone);
    if (!g_active || !g_haveHeading || !Gate()) {
        g_renderTurn.Reset();
        return;
    }
    auto* item = *Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!item || item != g_headingItem || InteractionAligning()) { g_renderTurn.Reset(); return; }
    const float dead = std::clamp(Cfg().firstPersonTurnDeadzone, 0.0f, 0.95f);
    const float magnitude = std::min(1.0f, std::fabs(rightX));
    float turnRate = 0;
    if (snapDegrees<=0 && magnitude > dead) {
        const float strength = (magnitude - dead) / (1.0f - dead);
        turnRate = std::copysign(strength, rightX) *
            std::clamp(Cfg().firstPersonTurnDegreesPerSecond, 0.0f, 720.0f) *
            (Pi / 180.0f);
    }
    const float headWorld = g_heading.World(VR().HeadYawRadians());
    g_lastHeadWorld = headWorld;
    const int state = *reinterpret_cast<const int16_t*>(item + off::item_anim_state);
    const bool ground = CanWalk(item);
    const bool jump = IsJumpSteeringState(state) && LaraWaterStatus() == 0
        && *reinterpret_cast<const int16_t*>(item + off::item_hit_points) > 0;
    if (state==28 && !shifted && Length(Vec{leftX,leftY})>=0.20f) g_lateStick={leftX,leftY};
    const bool wade = CanWade(item);
    if (!ground && !jump && !wade && !CanSteerMonkeyBars(item) && !CanSteerCrouch(item)) { g_renderTurn.Reset(); return; }
    if (snapDegrees>0 && snapFlick!=0) {
        g_renderTurn.Snap(snapFlick*snapDegrees*(Pi/180.0f),TurnTime());
        LogF("firstperson: snap turn %.0f degrees",snapFlick*snapDegrees);
    } else g_renderTurn.Sample(turnRate, TurnTime());
    rightX = 0;
    Vec manual{leftX, leftY};
    if (Length(manual) < 0.20f || shifted) manual = {};
    g_manualLocal = manual;
    const float inputYaw = Radians(*Ptr<int16_t>(g_boundDll->analogInput + 4));
    g_manualWorld = Rotate(manual, Cfg().firstPersonMoveWithHead ? headWorld : inputYaw);
    g_haveManualInput = true;
    if (NewControls()) {
        const Vec result = Limit(Rotate(g_manualWorld, -inputYaw));
        leftX = result.x;
        leftY = result.z;
    } else {
        leftX = manual.x;
        leftY = manual.z;
    }
    // Physical displacement never enters XInput. The simulation hook moves
    // Lara through native collision queries independently of this stick.
    return;
}

} // namespace tr
