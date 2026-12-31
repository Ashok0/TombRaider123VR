#include "HeadAudio.h"
#include "SceneCamera.h"
#include "GameDll.h"
#include "Config.h"
#include "Engine.h"
#include "VRSystem.h"
#include "InlineHook.h"
#include "Log.h"
#include "FirstPerson.h"
#include <windows.h>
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

struct Build { uint32_t stamp,soundEffect,soundPlay,stopSoundEffect,laSlot; };
// PDB rows by name; gold and October retail rows located as the one function
// that subtracts camera+0x4A, +0x70 and +0x78 (tools\verify_head_audio.py).
// S_SoundPlay is the function SoundEffect calls twice; StopSoundEffect is the
// one function that loops the 32 LaSlots calling APP sampleStop; LaSlot is
// the table both use (PDB symbols S_SoundPlay, StopSoundEffect, LaSlot).
constexpr Build builds[]={
    {0x6A4B48FF,0x87960,0x54A80,0x88380,0x12AE70},{0x6A4B4915,0xA7050,0x87090,0xA7A70,0x165430},{0x6A4B490D,0xF0070,0xCE050,0xF0A90,0x1BAF60}, // PDB
    {0x6A4B7C28,0x879D0,0x54A30,0x883D0,0x12BDB0},{0x6A4B7C3F,0xA6F70,0x86B10,0xA7970,0x165370},{0x6A4B7C37,0xF1DF0,0xCF990,0xF27F0,0x1BDEA0}, // gold
    {0x6AA1567E,0x88480,0x552E0,0x88E80,0x12CB30},{0x6AA15696,0xA6DD0,0x86800,0xA77D0,0x1660D0},{0x6AA1568D,0xF2AD0,0xD0630,0xF34D0,0x1BEC20}, // October retail
};
constexpr uint8_t kPrologue[]={0x48,0x89,0x5c,0x24,0x10}; // mov [rsp+10h],rbx
constexpr uint8_t kPlayPrologue[]={0x48,0x89,0x5c,0x24,0x08}; // mov [rsp+8],rbx
constexpr uint8_t kStopPrologue[]={0x40,0x56,0x48,0x83,0xec,0x20}; // push rsi; sub rsp,20h
constexpr uint32_t kActualAngle=74,kMikePos=112;
// LaSlot: 32 voices of 16 bytes: volume +0, pan +4, sample +8 (-1 = free), pitch +12.
constexpr int kSlots=32;constexpr uint32_t kSlotSize=16,kSlotVolume=0,kSlotSample=8;
// APP (tomb123.exe) sample functions; voice index == LaSlot index.
constexpr uint32_t kAppSampleIsPlaying=0x260,kAppSampleStop=0x268;
using Fn_SampleStop=void (__cdecl*)(int32_t);
using Fn_SampleIsPlaying=int32_t (__cdecl*)(int32_t);

hook::InlineHook g_hook,g_playHook,g_stopHook;
const GameDllLayout* g_dll=nullptr;
const Build* g_build=nullptr;
uint64_t g_base=0,g_failedBase=0;
struct Listener { bool valid=false;int32_t x=0,y=0,z=0;int16_t angle=0;uint64_t tick=0; } g_listener;
int g_logged=0,g_loggedShots=0,g_loggedResults=0,g_loggedStops=0;uint64_t g_nextLog=0;
constexpr uint32_t kItemPos=88; // ITEM_INFO::pos

// The tracked muzzle of the last shot that really fired. Lara's sounds in
// the next kShotWindowMs are that shot's; the first of hers within
// kShotLateMs is too (the gun sound can follow a frame later).
struct Shot { bool valid=false,pending=false;int32_t x=0,y=0,z=0;double ms=0; } g_shot;
constexpr double kShotWindowMs=30,kShotLateMs=150;
// Sound IDs found at a shot twice are gunshots wherever they play.
struct Learned { int64_t sfx;int hits; };
Learned g_learned[16];int g_learnedCount=0;
// A gunshot voice plays its sample once, to the end: a gun's own
// StopSoundEffect (burst ended) does not cut a shot younger than
// kShotProtectMs, a "wait" sound still ringing is restarted for a new shot,
// and a looping-type sample is played once and kept alive until it ends
// (SOUND_EndScene stops a looping voice whose volume was not renewed).
int64_t g_slotSfx[kSlots];
double g_shotStart[kSlots];
bool g_shotHeld[kSlots]{};
int32_t g_shotVolume[kSlots]{};
constexpr double kShotProtectMs=1500;
double g_tailUntil=0; // sounds right after a gunshot is stopped are its tail
bool g_inShot=false;int64_t g_currentSfx=-1;bool g_inLara=false;

using Fn_SoundEffect=int64_t (__cdecl*)(int64_t,const int32_t*,int64_t);
using Fn_SoundPlay=int32_t (__cdecl*)(int32_t,uint32_t,int32_t,int32_t,int32_t);
using Fn_StopSoundEffect=void (__cdecl*)(int32_t);

double NowMs() {
    static const double perMs=[] { LARGE_INTEGER f;QueryPerformanceFrequency(&f);return double(f.QuadPart)/1000.0; }();
    LARGE_INTEGER t;QueryPerformanceCounter(&t);return double(t.QuadPart)/perMs;
}
uint8_t* Slot(int i) { return reinterpret_cast<uint8_t*>(g_base+g_build->laSlot+uint64_t(i)*kSlotSize); }
int32_t& SlotSample(int i) { return *reinterpret_cast<int32_t*>(Slot(i)+kSlotSample); }
Fn_SampleStop AppStop() { return *reinterpret_cast<Fn_SampleStop const*>(Base()+L().app+kAppSampleStop); }
Fn_SampleIsPlaying AppIsPlaying() { return *reinterpret_cast<Fn_SampleIsPlaying const*>(Base()+L().app+kAppSampleIsPlaying); }

// In first person the game's mike (where the third-person camera would be)
// is never a usable microphone: keep the last head pose through a brief
// tracking or scene-camera gap instead of falling back to it.
bool ListenerFresh() {
    if(!g_listener.valid || !g_dll) return false;
    const uint64_t age=GetTickCount64()-g_listener.tick;
    return age<=250 || (FirstPersonActive() && age<=5000);
}
bool LearnedShot(int64_t sfx) {
    for(int i=0;i<g_learnedCount;++i) if(g_learned[i].sfx==sfx) return g_learned[i].hits>=2;
    return false;
}
void CountShotSfx(int64_t sfx) {
    for(int i=0;i<g_learnedCount;++i) if(g_learned[i].sfx==sfx) {
        if(++g_learned[i].hits==2) LogF("headaudio: sound %lld learned as a gunshot",static_cast<long long>(sfx));
        return;
    }
    if(g_learnedCount<16) g_learned[g_learnedCount++]={sfx,1};
}
bool AtLara(const int32_t* pos) {
    if(!pos || !g_dll->laraItem) return false;
    const auto* item=*reinterpret_cast<uint8_t* const*>(g_base+g_dll->laraItem);
    return item && reinterpret_cast<const uint8_t*>(pos)==item+kItemPos;
}

// Lara's own sounds (gunshots, footsteps, voice, reloads) are all played at
// lara_item->pos -- her feet. With the ears in her head in first person that
// point sits almost under the listener, so its left/right is noise. A shot's
// sounds are placed at its tracked muzzle instead; everything else of hers
// is centred a little ahead of the face. PHD_3DPOS is 20 bytes.
void LaraSoundSource(const int32_t* pos,bool shot,int32_t out[5]) {
    if(pos) std::memcpy(out,pos,20); else std::memset(out,0,20);
    if(shot && g_shot.valid && NowMs()-g_shot.ms<2000) {
        out[0]=g_shot.x;out[1]=g_shot.y;out[2]=g_shot.z;
        if(g_loggedShots<4) {
            ++g_loggedShots;
            LogF("headaudio: shot sound from muzzle (%d,%d,%d), ears (%d,%d,%d) yaw %d",
                 out[0],out[1],out[2],g_listener.x,g_listener.y,g_listener.z,int(g_listener.angle));
        }
        return;
    }
    const float a=float(g_listener.angle)*3.14159265f/32768.f;
    out[0]=g_listener.x+int32_t(std::lround(64.f*std::sin(a)));
    out[1]=g_listener.y;
    out[2]=g_listener.z+int32_t(std::lround(64.f*std::cos(a)));
}

int64_t __cdecl Detour_SoundEffect(int64_t sfx,const int32_t* pos,int64_t flags) {
    const auto original=g_hook.Original<Fn_SoundEffect>();
    if(!g_dll || !g_build) return original(sfx,pos,flags);
    const double now=NowMs();
    const bool window=g_shot.valid && now-g_shot.ms<kShotWindowMs;
    const bool late=g_shot.pending && now-g_shot.ms<kShotLateMs;
    const bool tail=now<g_tailUntil;
    // A null position is a deliberately centred sound (menus); one right at
    // a shot, or one learned as a gunshot, is that shot's.
    const bool lara=AtLara(pos) || (!pos && (window || LearnedShot(sfx)));
    const bool shot=lara && FirstPersonActive() && (window || late || tail || LearnedShot(sfx));
    if(shot && (window || late) && !tail) { CountShotSfx(sfx);g_shot.pending=false; }
    const bool fresh=ListenerFresh();
    int32_t moved[5];
    if(fresh && lara && FirstPersonActive()) { LaraSoundSource(pos,shot,moved);pos=moved; }
    const bool savedShot=g_inShot,savedLara=g_inLara;const int64_t savedSfx=g_currentSfx;
    g_inShot=shot;g_inLara=lara;g_currentSfx=sfx;
    const auto play=[&] {
        if(!fresh) return original(sfx,pos,flags);
        auto* camera=reinterpret_cast<uint8_t*>(g_base+g_dll->camera);
        int16_t& angle=*reinterpret_cast<int16_t*>(camera+kActualAngle);
        int32_t* mike=reinterpret_cast<int32_t*>(camera+kMikePos);
        const int16_t savedAngle=angle;int32_t savedMike[3];std::memcpy(savedMike,mike,sizeof(savedMike));
        angle=g_listener.angle;mike[0]=g_listener.x;mike[1]=g_listener.y;mike[2]=g_listener.z;
        const int64_t r=original(sfx,pos,flags);
        angle=savedAngle;std::memcpy(mike,savedMike,sizeof(savedMike));
        return r;
    };
    int64_t result=play();
    int stopped=0;
    if(shot && !result) {
        // Refused: a "wait" sound does not start while its previous copy
        // still rings. A shot Lara really fired always plays.
        const auto stop=AppStop();
        for(int i=0;i<kSlots && stop;++i) {
            if(g_slotSfx[i]!=sfx || SlotSample(i)<0) continue;
            stop(i);SlotSample(i)=-1;g_slotSfx[i]=-1;g_shotStart[i]=0;g_shotHeld[i]=false;++stopped;
        }
        if(stopped) result=play();
    }
    if(shot && g_loggedResults<1000) {
        ++g_loggedResults;
        LogF("headaudio: gunshot sound %lld %s%s (listener %s)",static_cast<long long>(sfx),
             result ? "played" : "REFUSED by the game",stopped ? " after stopping its previous copy" : "",
             fresh ? (GetTickCount64()-g_listener.tick<=250 ? "head" : "held head") : "game mike");
    }
    g_inShot=savedShot;g_inLara=savedLara;g_currentSfx=savedSfx;
    return result;
}

int32_t __cdecl Detour_SoundPlay(int32_t sample,uint32_t volume,int32_t pitch,int32_t pan,int32_t looped) {
    const auto original=g_playHook.Original<Fn_SoundPlay>();
    const bool once=g_inShot && looped;
    const int32_t slot=original(sample,volume,pitch,pan,once ? 0 : looped);
    if(g_dll && g_build && slot>=0 && slot<kSlots) {
        g_slotSfx[slot]=g_inLara ? g_currentSfx : -1;
        g_shotStart[slot]=g_inShot ? NowMs() : 0;
        g_shotHeld[slot]=once;g_shotVolume[slot]=int32_t(volume);
        if(once && g_loggedStops<40) {
            ++g_loggedStops;
            LogF("headaudio: gunshot sound %lld is a looping sample; playing it once in slot %d",static_cast<long long>(g_currentSfx),slot);
        }
    }
    return slot;
}

void __cdecl Detour_StopSoundEffect(int32_t sfx) {
    const auto original=g_stopHook.Original<Fn_StopSoundEffect>();
    if(!g_dll || !g_build) { original(sfx);return; }
    // Hide young gunshot voices of this sound from the stop.
    int32_t hidden[kSlots];int count=0;bool gunshot=false;
    const double now=NowMs();
    for(int i=0;i<kSlots;++i) {
        hidden[i]=-2;
        if(g_slotSfx[i]!=sfx || SlotSample(i)<0) continue;
        if(g_shotStart[i]>0) gunshot=true;
        if(g_shotStart[i]>0 && now-g_shotStart[i]<kShotProtectMs) { hidden[i]=SlotSample(i);SlotSample(i)=-1;++count; }
    }
    original(sfx);
    for(int i=0;i<kSlots;++i) if(hidden[i]!=-2) SlotSample(i)=hidden[i];
    if(gunshot) g_tailUntil=now+20;
    if(gunshot && g_loggedStops<40) {
        ++g_loggedStops;
        LogF("headaudio: game stopped gunshot sound %d; %d young copy(ies) kept playing",int(sfx),count);
    }
}

void RemoveAll() { g_hook.Remove();g_playHook.Remove();g_stopHook.Remove(); }

void Unbind() {
    RemoveAll();g_dll=nullptr;g_build=nullptr;g_base=0;g_listener.valid=false;g_shot={};
}

bool BindHook() {
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && Cfg().headRelativeAudio && dll && base && dll->camera;
    if(g_dll && (!want || dll!=g_dll || base!=g_base)) Unbind();
    if(!want) return false;
    if(g_dll) return true;
    if(base==g_failedBase) return false;
    const Build* build=nullptr;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) build=&b;
    const bool ok=build &&
        g_hook.Install(reinterpret_cast<void*>(base+build->soundEffect),
            reinterpret_cast<void*>(&Detour_SoundEffect),5,kPrologue,sizeof(kPrologue),"SoundEffect") &&
        g_playHook.Install(reinterpret_cast<void*>(base+build->soundPlay),
            reinterpret_cast<void*>(&Detour_SoundPlay),5,kPlayPrologue,sizeof(kPlayPrologue),"S_SoundPlay") &&
        g_stopHook.Install(reinterpret_cast<void*>(base+build->stopSoundEffect),
            reinterpret_cast<void*>(&Detour_StopSoundEffect),6,kStopPrologue,sizeof(kStopPrologue),"StopSoundEffect");
    if(!ok) {
        RemoveAll();
        LogF("headaudio: unsupported %S build 0x%08X; native sound panning kept",dll->module,dll->timestamp);
        g_failedBase=base;return false;
    }
    g_dll=dll;g_build=build;g_base=base;
    for(int i=0;i<kSlots;++i) { g_slotSfx[i]=-1;g_shotStart[i]=0;g_shotHeld[i]=false; }
    LogF("headaudio: head-relative sound panning ready in %S",dll->module);
    return true;
}

} // namespace headaudio

void HeadAudioUpdate() {
    using namespace headaudio;
    if(!BindHook()) { g_listener.valid=false;return; }
    // Keep looping-type gunshots alive until their single play ends.
    if(const auto playing=AppIsPlaying()) for(int i=0;i<kSlots;++i) {
        if(!g_shotHeld[i]) continue;
        if(SlotSample(i)<0 || !playing(i) || NowMs()-g_shotStart[i]>5000) { g_shotHeld[i]=false;continue; }
        auto& volume=*reinterpret_cast<int32_t*>(Slot(i)+kSlotVolume);
        if(volume<g_shotVolume[i]) volume=g_shotVolume[i];
    }
    if(GetTickCount64()-g_listener.tick>5000) g_listener.valid=false;
    if(InInventory() || InTitle()) { g_listener.valid=false;return; }
    Affine scene{};
    if(!VR().active() || !VR().poseValid() || !SceneCameraView(scene)) return;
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
    g_shot.ms=NowMs();g_shot.valid=g_shot.pending=true;
}

void HeadAudioShutdown() {
    using namespace headaudio;
    Unbind();g_failedBase=0;
}

} // namespace tr
