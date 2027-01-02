#include "WaterSplash.h"
#include "BigSplash.h"
#include "Config.h"
#include "Engine.h"
#include "GameDll.h"
#include "InlineHook.h"
#include "Log.h"
#include <windows.h>
#include <cstring>

namespace tr {
namespace {
using namespace splash;

// SetupSplash: every splash in the game starts here, from a filled-in
// SPLASH_SETUP. Only the one under Lara is changed, and only for the call.
struct Build { uint32_t stamp,setupSplash; };
constexpr Build builds[]={
    {0x6A4B48FF,0x86100}, // tomb1 PDB
    {0x6A4B4915,0xB1630}, // tomb2 PDB
    {0x6A4B490D,0xFD990}, // tomb3 PDB
    {0x6A4B7C28,0x86170}, // tomb1 gold
    {0x6A4B7C3F,0xB0F40}, // tomb2 gold
    {0x6A4B7C37,0xFF1A0}, // tomb3 gold
    {0x6AA1567E,0x86C20}, // tomb1 October retail
    {0x6AA15696,0xB0DB0}, // tomb2 October retail
    {0x6AA1568D,0xFFEA0}, // tomb3 October retail
};
// push rbx; sub rsp,30h; mov [rsp+48h],rsi; mov rbx,rcx
constexpr uint8_t kPrologue[]={0x40,0x53,0x48,0x83,0xec,0x30,0x48,0x89,0x74,0x24,0x48,0x48,0x8b,0xd9};
constexpr size_t kSteal=6,kSetupSize=48,kInnerUp=20;
constexpr size_t kUp[]={20,34};                  // Inner/MiddleYvel
constexpr size_t kOut[]={18,32,44};              // Inner/Middle/OuterXZvel
constexpr Peak kPeak=kPeakTR123;
bool Recognised(const uint8_t* at) { return !std::memcmp(at,kPrologue,sizeof(kPrologue)); }
constexpr size_t kPos=88,kFallSpeed=0x24;     // ITEM_INFO

hook::InlineHook g_hook;
uint64_t g_base=0,g_failed=0;
const GameDllLayout* g_dll=nullptr;
FallTracker g_fall;
float g_spread=1;

uint8_t* Lara() { return g_dll ? *reinterpret_cast<uint8_t**>(g_base+g_dll->laraItem) : nullptr; }

using Fn_SetupSplash=void (__cdecl*)(uint8_t*);
void __cdecl Detour_SetupSplash(uint8_t* argument) {
    const auto original=g_hook.Original<Fn_SetupSplash>();
    uint8_t* const setup=argument;
    const auto* lara=Lara();
    if(!lara || !setup || std::memcmp(setup,lara+kPos,4) || std::memcmp(setup+8,lara+kPos+8,4)) { original(argument);return; }
    int32_t waterY=0;std::memcpy(&waterY,setup+4,4);
    const float drop=g_fall.Drop(float(waterY));
    const auto field=[&](size_t at) -> int16_t& { return *reinterpret_cast<int16_t*>(setup+at); };
    const Scale s=ScaleFor(field(kInnerUp),drop,Cfg().bigSplash,kPeak);
    if(s.up<=1) { original(argument);return; }
    uint8_t saved[kSetupSize];std::memcpy(saved,setup,sizeof(saved));
    for(const size_t at:kUp) field(at)=Times(field(at),s.up);
    for(const size_t at:kOut) field(at)=Times(field(at),s.out);
    original(argument);
    std::memcpy(setup,saved,sizeof(saved));
    g_spread=s.out;
    LogF("splash: Lara fell %.1f blocks into water; crown x%.2f up, x%.2f out",drop/kBlock,s.up,s.out);
}

bool InstallAt(uint8_t* at) {
    return g_hook.Install(at,reinterpret_cast<void*>(&Detour_SetupSplash),kSteal,kPrologue,kSteal,"BigSplash");
}

void UnbindHook() {
    if(g_hook.installed()) {
        HMODULE module=nullptr;
        const bool loaded=GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(g_base),&module) && reinterpret_cast<uint64_t>(module)==g_base;
        if(loaded) g_hook.Remove();else g_hook.Abandon();
    }
    g_dll=nullptr;g_base=0;g_spread=1;g_fall.Reset();
}

bool BindHook() {
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && Cfg().bigSplash>0 && dll && base && dll->laraItem;
    if(g_dll && (!want || dll!=g_dll || base!=g_base)) UnbindHook();
    if(!want) return false;
    if(g_dll) return true;
    if(base==g_failed) return false;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) {
        const auto* at=reinterpret_cast<const uint8_t*>(base+b.setupSplash);
        if(!Recognised(at)) break;
        g_dll=dll;g_base=base;
        if(InstallAt(const_cast<uint8_t*>(at))) { Log("splash: big-fall splash ready");return true; }
        g_dll=nullptr;g_base=0;
        break;
    }
    g_failed=base;
    Log("splash: unsupported game build; splashes stay as they are");
    return false;
}
} // namespace

void WaterSplashUpdate() {
    if(!BindHook()) return;
    const auto* lara=Lara();
    if(!lara || InTitle()) { g_fall.Reset();return; }
    const int status=LaraWaterStatus();
    int32_t y=0;int16_t speed=0;
    std::memcpy(&y,lara+kPos+4,4);std::memcpy(&speed,lara+kFallSpeed,2);
    g_fall.Update(float(y),speed,status==1 || status==2);
}

void WaterSplashShutdown() { UnbindHook();g_failed=0; }

float WaterSplashTakeSpread() { const float s=g_spread;g_spread=1;return s; }
} // namespace tr
