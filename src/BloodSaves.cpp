#include "BloodSaves.h"
#include "BulletDecals.h"
#include "WetDrips.h"
#include "GameDll.h"
#include "InlineHook.h"
#include "Config.h"
#include "Log.h"

namespace tr {
namespace bloodsaves {

// CreateSaveGameInfo(0) writes the level's state into `savegame` before it goes
// to a slot; ExtractSaveGameInfo(0) reads it back once the level is loaded. Any
// other argument is a recorded demo. Both leave SGpoint at the buffer, whose
// level state starts at `start`; SGcount is then where it ends.
struct Build { uint32_t stamp,create,extract,point,count,start; };
// PDB rows by name; the others found by their "DEMO" mark. All are checked, and
// run, by tools\verify_enemy_bodies.py.
constexpr Build builds[]={
    {0x6A4B48FF,0x3BE60,0x3C7A0,0x37B330,0x3E7228,0x6F0}, // tomb1 PDB
    {0x6A4B4915,0x68790,0x69270,0x3B7870,0x4286A8,0x6BC}, // tomb2 PDB
    {0x6A4B490D,0xA2030,0xA2C40,0x411768,0x47A228,0x998}, // tomb3 PDB
    {0x6A4B7C28,0x3C0F0,0x3CA60,0x37C270,0x3E8168,0x6F0}, // tomb1 gold
    {0x6A4B7C3F,0x68130,0x68C40,0x3B77B0,0x4285E8,0x6BC}, // tomb2 gold
    {0x6A4B7C37,0xA37F0,0xA4430,0x4146A8,0x47D168,0x998}, // tomb3 gold
    {0x6AA1567E,0x3C3C0,0x3CD30,0x37E010,0x3E9F08,0x6F0}, // tomb1 October retail
    {0x6AA15696,0x67F00,0x68A10,0x3B9530,0x42A368,0x6BC}, // tomb2 October retail
    {0x6AA1568D,0xA3EC0,0xA4B00,0x416448,0x47EF08,0x998}, // tomb3 October retail
};
constexpr int kDataSize=0x6800;     // the level state part of `savegame`, TR1-3
struct Prologue { uint8_t size,bytes[10]; };
constexpr Prologue kCreate[]={  // whole, position-independent instructions
    {10,{0x4c,0x8b,0xdc,0x48,0x81,0xec,0xc8,0,0,0}},
    {10,{0x4c,0x8b,0xdc,0x48,0x81,0xec,0xc8,0,0,0}},
    {6,{0x48,0x8b,0xc4,0x89,0x48,0x08}},
};
constexpr Prologue kExtract[]={
    {7,{0x48,0x81,0xec,0xd8,0,0,0}},
    {9,{0x41,0x55,0x48,0x81,0xec,0xc0,0,0,0}},
    {7,{0x48,0x81,0xec,0xc8,0,0,0}},
};

hook::InlineHook g_createHook,g_extractHook;
const Build* g_build=nullptr;
uint64_t g_base=0,g_failedBase=0;

using Fn_Info=void(__cdecl*)(int);
const uint8_t* LevelState() {
    const auto* buffer=*reinterpret_cast<const uint8_t* const*>(g_base+g_build->point);
    return buffer ? buffer+g_build->start : nullptr;
}
void __cdecl Detour_Create(int demo) {
    g_createHook.Original<Fn_Info>()(demo);
    if(demo || !g_build) return;
    const int size=*reinterpret_cast<const int32_t*>(g_base+g_build->count)-int(g_build->start);
    if(size>0 && size<=kDataSize) BloodStainsSaved(LevelState(),size);
}
void __cdecl Detour_Extract(int demo) {
    g_extractHook.Original<Fn_Info>()(demo);
    if(demo || !g_build) return;
    BloodStainsLoaded(LevelState(),kDataSize);
    WetDripsReset();
}

void Unbind() { g_createHook.Remove();g_extractHook.Remove();g_build=nullptr;g_base=0; }

} // namespace bloodsaves

void BloodSavesUpdate() {
    using namespace bloodsaves;
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && (Cfg().bloodStains || Cfg().bulletHoles || Cfg().wetDrips || Cfg().wetSkin>0) && dll && base;
    if(g_build && (!want || base!=g_base || g_build->stamp!=dll->timestamp)) Unbind();
    if(!want || g_build || base==g_failedBase) return;
    const Build* build=nullptr;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) build=&b;
    const int game=dll->module[4]-L'1';
    bool ok=build && game>=0 && game<3;
    if(ok) {
        g_build=build;g_base=base;
        ok=g_createHook.Install(reinterpret_cast<void*>(base+build->create),reinterpret_cast<void*>(&Detour_Create),
                kCreate[game].size,kCreate[game].bytes,kCreate[game].size,"BloodSave") &&
            g_extractHook.Install(reinterpret_cast<void*>(base+build->extract),reinterpret_cast<void*>(&Detour_Extract),
                kExtract[game].size,kExtract[game].bytes,kExtract[game].size,"BloodLoad");
    }
    if(!ok) { Unbind();g_failedBase=base; }
    Log(ok ? "blood: save hooks ready" : "blood: save hooks unavailable; stains and bullet holes will not survive loading a save");
}

void BloodSavesShutdown() { bloodsaves::Unbind();bloodsaves::g_failedBase=0; }

} // namespace tr
