#include "HeadAudio.h"
#include "SceneCamera.h"
#include "GameDll.h"
#include "Config.h"
#include "Engine.h"
#include "VRSystem.h"
#include "InlineHook.h"
#include "Log.h"
#include "FirstPerson.h"
#include <cmath>
#include <cstring>

// Head-relative sound panning.
//
// Every positional sound in TR1-3 goes through the game DLL's SoundEffect,
// which pans and attenuates it from the camera:
//
//   d     = sound - camera.mike_pos           (distance, range cull, volume)
//   pan   = phd_atan(d.z, d.x) - camera.actual_angle
//
// Looping sounds re-run it every frame. Neither field knows about the
// headset, so turning your head never moves a sound, and in first person the
// "microphone" sits back where the third-person camera would be.
//
// For the duration of each SoundEffect call this writes the head's world
// position into mike_pos and the head's facing into actual_angle, then puts
// the game's values back, so camera logic never sees them. The head pose is the
// one the stereo views use: HeadView * scene camera (SceneCamera.h).
//
// camera_info is identical in all three DLLs: actual_angle int16 at +74,
// mike_pos PHD_VECTOR at +112 (tools\typedump.py PDB\tomb1.dll camera_info).

namespace tr {
namespace headaudio {

struct Build { uint32_t stamp,soundEffect; };
// PDB rows by name; gold and October retail rows located as the one function
// that subtracts camera+0x4A, +0x70 and +0x78 (tools\verify_head_audio.py).
constexpr Build builds[]={
    {0x6A4B48FF,0x87960},{0x6A4B4915,0xA7050},{0x6A4B490D,0xF0070}, // PDB
    {0x6A4B7C28,0x879D0},{0x6A4B7C3F,0xA6F70},{0x6A4B7C37,0xF1DF0}, // gold
    {0x6AA1567E,0x88480},{0x6AA15696,0xA6DD0},{0x6AA1568D,0xF2AD0}, // October retail
};
constexpr uint8_t kPrologue[]={0x48,0x89,0x5c,0x24,0x10}; // mov [rsp+10h],rbx
constexpr uint32_t kActualAngle=74,kMikePos=112;

hook::InlineHook g_hook;
const GameDllLayout* g_dll=nullptr;
uint64_t g_base=0,g_failedBase=0;
struct Listener { bool valid=false;int32_t x=0,y=0,z=0;int16_t angle=0;uint64_t tick=0; } g_listener;
int g_logged=0,g_loggedShots=0;uint64_t g_nextLog=0;
// The tracked muzzle of the last shot that really fired, consumed by the next
// sound played at Lara's position (see LaraSoundSource).
struct Shot { bool pending=false;int32_t x=0,y=0,z=0;uint64_t tick=0; } g_shot;
constexpr uint32_t kItemPos=88; // ITEM_INFO::pos

using Fn_SoundEffect=int64_t (__cdecl*)(int64_t,const int32_t*,int64_t);

// Lara's own sounds (gunshots, footsteps, voice, reloads) are all played at
// lara_item->pos -- her feet. With the ears in her head in first person that
// point sits almost under the listener, so its left/right is noise. A shot
// fired this frame is placed at its tracked muzzle instead; everything else of
// hers is centred a little ahead of the face. PHD_3DPOS is 20 bytes.
bool LaraSoundSource(const int32_t* pos,int32_t out[5]) {
    if(!FirstPersonActive()) return false;
    const auto* item=*reinterpret_cast<uint8_t* const*>(g_base+g_dll->laraItem);
    if(!item || reinterpret_cast<const uint8_t*>(pos)!=item+kItemPos) return false;
    std::memcpy(out,pos,20);
    if(g_shot.pending && GetTickCount64()-g_shot.tick<150) {
        g_shot.pending=false;
        out[0]=g_shot.x;out[1]=g_shot.y;out[2]=g_shot.z;
        if(g_loggedShots<4) {
            ++g_loggedShots;
            LogF("headaudio: shot sound from muzzle (%d,%d,%d), ears (%d,%d,%d) yaw %d",
                 out[0],out[1],out[2],g_listener.x,g_listener.y,g_listener.z,int(g_listener.angle));
        }
        return true;
    }
    const float a=float(g_listener.angle)*3.14159265f/32768.f;
    out[0]=g_listener.x+int32_t(std::lround(64.f*std::sin(a)));
    out[1]=g_listener.y;
    out[2]=g_listener.z+int32_t(std::lround(64.f*std::cos(a)));
    return true;
}

int64_t __cdecl Detour_SoundEffect(int64_t sfx,const int32_t* pos,int64_t flags) {
    const auto original=g_hook.Original<Fn_SoundEffect>();
    if(!pos || !g_listener.valid || !g_dll || GetTickCount64()-g_listener.tick>250) return original(sfx,pos,flags);
    int32_t lara[5];
    if(g_dll->laraItem && LaraSoundSource(pos,lara)) pos=lara;
    auto* camera=reinterpret_cast<uint8_t*>(g_base+g_dll->camera);
    int16_t& angle=*reinterpret_cast<int16_t*>(camera+kActualAngle);
    int32_t* mike=reinterpret_cast<int32_t*>(camera+kMikePos);
    const int16_t savedAngle=angle;int32_t savedMike[3];std::memcpy(savedMike,mike,sizeof(savedMike));
    angle=g_listener.angle;mike[0]=g_listener.x;mike[1]=g_listener.y;mike[2]=g_listener.z;
    const int64_t result=original(sfx,pos,flags);
    angle=savedAngle;std::memcpy(mike,savedMike,sizeof(savedMike));
    return result;
}

void Unbind() { g_hook.Remove();g_dll=nullptr;g_base=0;g_listener.valid=false; }

bool BindHook() {
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && Cfg().headRelativeAudio && dll && base && dll->camera;
    if(g_dll && (!want || dll!=g_dll || base!=g_base)) Unbind();
    if(!want) return false;
    if(g_dll) return true;
    if(base==g_failedBase) return false;
    const Build* build=nullptr;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) build=&b;
    if(!build || !g_hook.Install(reinterpret_cast<void*>(base+build->soundEffect),
            reinterpret_cast<void*>(&Detour_SoundEffect),5,kPrologue,sizeof(kPrologue),"SoundEffect")) {
        LogF("headaudio: unsupported %S build 0x%08X; native sound panning kept",dll->module,dll->timestamp);
        g_failedBase=base;return false;
    }
    g_dll=dll;g_base=base;
    LogF("headaudio: head-relative sound panning ready in %S",dll->module);
    return true;
}

} // namespace headaudio

void HeadAudioUpdate() {
    using namespace headaudio;
    g_listener.valid=false;
    if(!BindHook()) return;
    Affine scene{};
    if(!VR().active() || !VR().poseValid() || InInventory() || InTitle() || !SceneCameraView(scene)) return;
    // The same head-translation rule the scene's per-eye views use.
    const bool headTranslation=!FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    const Affine view=Mul(VR().HeadView(headTranslation),scene);
    // Head position in the world: -R^T t.
    float p[3];
    for(int j=0;j<3;++j) p[j]=-(view.r[0][j]*view.r[0][3]+view.r[1][j]*view.r[1][3]+view.r[2][j]*view.r[2][3]);
    // Facing from the ears: TR yaw 0 faces +z and 90 degrees faces +x, so the
    // right ear points along (cos a, 0, -sin a). Row 0 is view +x in the world.
    const float rx=view.r[0][0],rz=view.r[0][2];
    if(!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]) || rx*rx+rz*rz<1e-4f) return;
    const float yaw=std::atan2(-rz,rx);
    g_listener.x=int32_t(std::lround(p[0]));g_listener.y=int32_t(std::lround(p[1]));g_listener.z=int32_t(std::lround(p[2]));
    g_listener.angle=int16_t(int32_t(std::lround(yaw*32768.f/3.14159265f)));
    g_listener.valid=true;g_listener.tick=GetTickCount64();
    // A few samples against the game's own camera, to confirm the convention.
    const uint64_t now=GetTickCount64();
    if(g_logged<6 && now>=g_nextLog) {
        ++g_logged;g_nextLog=now+10000;
        const auto* camera=reinterpret_cast<const uint8_t*>(g_base+g_dll->camera);
        const auto* mike=reinterpret_cast<const int32_t*>(camera+kMikePos);
        LogF("headaudio: listener yaw %d (game camera %d), ears at (%d,%d,%d), game mike (%d,%d,%d)",
             int(g_listener.angle),int(*reinterpret_cast<const int16_t*>(camera+kActualAngle)),
             g_listener.x,g_listener.y,g_listener.z,mike[0],mike[1],mike[2]);
    }
}

void HeadAudioShot(float x,float y,float z) {
    using namespace headaudio;
    if(!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    g_shot.x=int32_t(std::lround(x));g_shot.y=int32_t(std::lround(y));g_shot.z=int32_t(std::lround(z));
    g_shot.tick=GetTickCount64();g_shot.pending=true;
}

void HeadAudioShutdown() {
    using namespace headaudio;
    Unbind();g_failedBase=0;
}

} // namespace tr
