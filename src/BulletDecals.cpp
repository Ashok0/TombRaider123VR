#include "BulletDecals.h"
#include "BulletDecalMath.h"
#include "Footprints.h"
#include "BloodStore.h"
#include "GameDll.h"
#include "Config.h"
#include "Engine.h"
#include "StereoMath.h"
#include "GL.h"
#include "VRSystem.h"
#include "StereoRenderer.h"
#include "InlineHook.h"
#include "Log.h"
#include "FirstPerson.h"
#include "SceneCamera.h"
#include "RifleScope.h"
#include <intrin.h>
#include <cstring>
#include <algorithm>
#include <initializer_list>

// Bullet holes, ported from the TR4-5 mod. The placement maths
// (BulletDecalMath.h) and the deferred renderer are the same; what differs is
// where the wall hit comes from and how the scene camera is read.
//
// THE WALL HIT. Lara's shots go FireWeapon -> GetTargetOnLOS. When LOS stops at
// room geometry and ObjectOnLOS2 finds no item or static (999), GetTargetOnLOS
// pulls the stop point back by 1/32 of the shot and makes sparks there: TR1 and
// TR2 call Richochet(GAME_VECTOR*), TR3 calls TriggerRicochetSpark(GAME_VECTOR*,
// angle, size). Those functions have other callers (enemy shots, darts, items),
// so only the call that returns into GetTargetOnLOS's wall branch counts.
//
// THE CAMERA. SceneCamera.h: the scene's w2v_matrix as captured right after
// phd_GenerateW2V built it, since later callers (muzzle flash, shadows)
// overwrite the global during the frame.

namespace tr {
namespace bulletdecals {

// stamp, ricochet function, return address of its wall-branch call inside
// GetTargetOnLOS, GetCeiling. PDB rows by name from PDB\; the gold and October
// retail rows matched by function shape and re-checked by
// tools\verify_bullet_decals.py against the installed DLLs.
struct Build { uint32_t stamp,ricochet,wallReturn,getCeiling; };
constexpr Build builds[]={
    {0x6A4B48FF,0x13FF0,0x28F7F,0x0AAD0}, // tomb1 PDB
    {0x6A4B4915,0x1E030,0x4CCF4,0x0F4A0}, // tomb2 PDB
    {0x6A4B490D,0xF7600,0x6AAA5,0x240D0}, // tomb3 PDB
    {0x6A4B7C28,0x14020,0x2911F,0x0AB00}, // tomb1 gold
    {0x6A4B7C3F,0x1E060,0x4CD24,0x0F4B0}, // tomb2 gold
    {0x6A4B7C37,0xF93D0,0x6ADA7,0x24160}, // tomb3 gold
    {0x6AA1567E,0x14280,0x293AF,0x0AD00}, // tomb1 October retail
    {0x6AA15696,0x1DB90,0x4C9C4,0x0EF50}, // tomb2 October retail
    {0x6AA1568D,0xFA0D0,0x6B297,0x24210}, // tomb3 October retail
};
// mov [rsp+8],rbx (Richochet) / mov [rsp+18h],rbx (TriggerRicochetSpark):
// position independent, identical across builds of the same game.
constexpr uint8_t kRicochetPrologue12[]={0x48,0x89,0x5c,0x24,0x08};
constexpr uint8_t kRicochetPrologue3[]={0x48,0x89,0x5c,0x24,0x18};
constexpr uint8_t kCeilingPrologue12[]={0x40,0x53,0x55,0x56,0x41,0x57};
constexpr uint8_t kCeilingPrologue3[]={0x40,0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x55};

// DoBloodSplat(x,y,z,speed,direction,room): every spray of blood goes through
// it. The particles it makes never touch the world, so the stains are placed
// here, by following the spray to the surfaces around it.
struct BloodBuild { uint32_t stamp,doBloodSplat; };
constexpr BloodBuild bloodBuilds[]={
    {0x6A4B48FF,0x13AF0}, // tomb1 PDB
    {0x6A4B4915,0x1DBD0}, // tomb2 PDB
    {0x6A4B490D,0x36930}, // tomb3 PDB
    {0x6A4B7C28,0x13B20}, // tomb1 gold
    {0x6A4B7C3F,0x1DC00}, // tomb2 gold
    {0x6A4B7C37,0x36A30}, // tomb3 gold
    {0x6AA1567E,0x13D80}, // tomb1 October retail
    {0x6AA15696,0x1D730}, // tomb2 October retail
    {0x6AA1568D,0x36B40}, // tomb3 October retail
};
// mov [rsp+8],rbx (TR1/2) / push rbx; sub rsp,30h (TR3).
constexpr uint8_t kBloodPrologues[][6]={{0x48,0x89,0x5c,0x24,0x08,0},{0x40,0x53,0x48,0x83,0xec,0x30}};
constexpr size_t kBloodSteal[]={5,6};
// TR3's own prints: small, and gone in seconds. Lara's are replaced in snow; on
// mud, sand and the rest they stay. AddFootprint(ITEM_INFO*), FootPrint[32].
struct PrintBuild { uint32_t stamp,addFootprint,prints; };
constexpr PrintBuild printBuilds[]={
    {0x6A4B490D,0x3C270,0x4823C0}, // tomb3 PDB
    {0x6A4B7C37,0x3C380,0x485300}, // tomb3 gold
    {0x6AA1568D,0x3C490,0x4870A0}, // tomb3 October retail
};
constexpr uint8_t kPrintPrologue[]={0x48,0x89,0x4C,0x24,0x08,0x53,0x55,0x56,0x57};
constexpr size_t kPrintSteal=5,kPrintActive=84;
constexpr size_t kRoomStride=0xA8,kRoomFlags=0x66;
constexpr int kCapacity=256;
constexpr int16_t kNoHeight=-32512;
constexpr uint32_t kItemPos=88;   // ITEM_INFO::pos (PHD_3DPOS), x/y/z int32

#include "SnowMap.inl"
struct GameVector { int32_t x,y,z;int16_t room,box; };
struct Pending { Vec3 pulled,source;int16_t room; };

hook::InlineHook g_hook;
const Build* g_build=nullptr;
const GameDllLayout* g_dll=nullptr;
uint64_t g_base=0,g_failedBase=0;
uint64_t g_roomArray=0;
Pending g_pending[24];int g_pendingCount=0;
Vec3 g_source{};uint64_t g_sourceTick=0;bool g_sourceValid=false;
DecalRing<kCapacity> g_decals;
uint32_t g_seed=1;int g_validateCursor=0;
hook::InlineHook g_bloodHook;
struct Splash { Vec3 at,forward;int16_t room;uint64_t tick; };
Splash g_splashes[32];int g_splashCount=0;      // waiting to be traced
Splash g_bled[32];int g_bledNext=0;             // recent, for pools under bodies
Splash g_pools[16];int g_poolCount=0;
DecalRing<kCapacity> g_blood;int g_bloodCursor=0;
bool g_loggedBlood=false;
BloodStore g_store;
// Shoe prints in snow. Their clock stops with the game.
hook::InlineHook g_printHook;
PrintTrail g_prints;FootStep g_feet[2];
double g_printClock=0,g_printTime=0;bool g_feetDrawn=false,g_loggedPrint=false;
uint64_t g_printsShown=0;     // when the mod last drew prints, or would have
// Stains and bullet holes read with a save, until the level they belong to is on screen.
struct Loaded { bool waiting=false;uint64_t rooms=0;std::vector<StainRecord> stains; } g_loaded;
uint64_t g_bloodSettled=0;      // doors and blocks may still be moving into place until then
bool g_loggedFirst=false,g_loggedDraw=false;

// One signature for both: Richochet reads only the first argument and
// TriggerRicochetSpark the first three; the rest pass through untouched.
using Fn_Ricochet=void (__cdecl*)(GameVector*,int64_t,int64_t,int64_t);
using Fn_Floor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
using Fn_Height=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);

void __cdecl Detour_Ricochet(GameVector* pos,int64_t a,int64_t b,int64_t c) {
    const uint64_t caller=reinterpret_cast<uint64_t>(_ReturnAddress());
    g_hook.Original<Fn_Ricochet>()(pos,a,b,c);
    if(!pos || !g_build || caller-g_base!=g_build->wallReturn) return;
    if(!Cfg().bulletHoles || g_pendingCount>=int(sizeof(g_pending)/sizeof(g_pending[0]))) return;
    Pending p;p.pulled={float(pos->x),float(pos->y),float(pos->z)};p.room=pos->room;
    if(g_sourceValid && GetTickCount64()-g_sourceTick<250) p.source=g_source;
    else {
        // No muzzle recorded (tracked-gun hook unavailable): FireWeapon's own
        // origin, 650 units above Lara's feet.
        auto* item=*reinterpret_cast<uint8_t**>(g_base+g_dll->laraItem);
        if(!item) return;
        const auto* xyz=reinterpret_cast<const int32_t*>(item+kItemPos);
        p.source={float(xyz[0]),float(xyz[1]-650),float(xyz[2])};
    }
    g_pending[g_pendingCount++]=p;
}

using Fn_BloodSplat=int64_t (__cdecl*)(int32_t,int32_t,int32_t,int64_t,int64_t,int64_t);
int64_t __cdecl Detour_BloodSplat(int32_t x,int32_t y,int32_t z,int64_t speed,int64_t direction,int64_t room) {
    if(Cfg().bloodStains && g_splashCount<int(sizeof(g_splashes)/sizeof(g_splashes[0]))) {
        Splash s;s.at={float(x),float(y),float(z)};s.room=int16_t(room);s.tick=GetTickCount64();
        // Lara's shot carries the blood on past the target. For anything else
        // the game's own spray direction is all there is.
        Vec3 shot=s.at-g_source;
        if(g_sourceValid && s.tick-g_sourceTick<250 && Length(shot)>160 && Normalize(shot)) s.forward=shot;
        else {
            const float yaw=float(int16_t(direction))*(3.14159265f/32768.f);
            s.forward={std::sin(yaw),0,std::cos(yaw)};
        }
        g_splashes[g_splashCount++]=s;
        g_bled[g_bledNext]=s;g_bledNext=(g_bledNext+1)%int(sizeof(g_bled)/sizeof(g_bled[0]));
    }
    return g_bloodHook.Original<Fn_BloodSplat>()(x,y,z,speed,direction,room);
}

uint64_t RoomArray() { return *reinterpret_cast<const uint64_t*>(g_base+g_dll->room); }
int RoomCount() { return *reinterpret_cast<const int16_t*>(g_base+g_dll->numberRooms); }
bool Solid(Vec3 p,int16_t room,int16_t* outRoom=nullptr) {
    const int32_t x=int32_t(std::lround(p.x)),y=int32_t(std::lround(p.y)),z=int32_t(std::lround(p.z));
    int16_t r=room;
    void* floor=reinterpret_cast<Fn_Floor>(g_base+g_dll->getFloor)(x,y,z,&r);
    if(!floor) return true;
    const int32_t h=reinterpret_cast<Fn_Height>(g_base+g_dll->getHeight)(floor,x,y,z);
    if(h==kNoHeight || y>=h) return true;
    const int32_t c=reinterpret_cast<Fn_Height>(g_base+g_build->getCeiling)(floor,x,y,z);
    if(c==kNoHeight || y<=c) return true;
    if(outRoom) *outRoom=r;
    return false;
}

void ClearPrints() { g_prints.Clear();for(auto& f:g_feet) f={}; }
// TR3 and later mark each floor sector with what it is made of: 1 is snow.
bool MarkedSnow(Vec3 p,int16_t room) {
    int16_t r=room;
    const auto* floor=static_cast<const uint8_t*>(reinterpret_cast<Fn_Floor>(g_base+g_dll->getFloor)(
        int32_t(std::lround(p.x)),int32_t(std::lround(p.y))-8,int32_t(std::lround(p.z)),&r));
    return floor && *reinterpret_cast<const uint16_t*>(floor+2)==1;
}
// TR1 and TR2 mark nothing; SnowMap.inl has their snow, from the floor textures.
const SnowLevel* g_snowLevel=nullptr;
void FindSnowLevel(uint64_t rooms) {
    g_snowLevel=nullptr;
    if(!rooms || g_dll->module[4]==L'3' || InTitle()) return;
    const int count=RoomCount();uint32_t total=0;
    for(int i=0;i<count;++i) {
        const auto* r=reinterpret_cast<const uint8_t*>(rooms+uint64_t(i)*kRoomStride);
        const uint32_t v[4]={*reinterpret_cast<const uint32_t*>(r+40),*reinterpret_cast<const uint32_t*>(r+48),
            uint32_t(*reinterpret_cast<const int16_t*>(r+60)),uint32_t(*reinterpret_cast<const int16_t*>(r+62))};
        uint32_t h=2166136261u;for(uint32_t x:v) h=(h^x)*16777619u;
        total+=h;
    }
    for(const auto& l:kSnowLevels) if(l.signature==total && l.rooms==count) g_snowLevel=&l;
    LogF("footprints: %d rooms, signature %08x: %s",count,total,g_snowLevel ? "a level with snow" : "no snow here");
}
bool MappedSnow(Vec3 p) {
    if(!g_snowLevel || p.x<0 || p.z<0) return false;
    return SnowAt(kSnowTiles+g_snowLevel->first,g_snowLevel->count,kSnowMasks,p);
}
bool Snowy(Vec3 p,int16_t room) { return g_dll->module[4]==L'3' ? MarkedSnow(p,room) : MappedSnow(p); }
const PrintBuild* g_printBuild=nullptr;
using Fn_AddFootprint=void (__cdecl*)(uint8_t*);
void __cdecl Detour_AddFootprint(uint8_t* item) {
    g_printHook.Original<Fn_AddFootprint>()(item);
    if(!g_printBuild || !item || GetTickCount64()-g_printsShown>1000 ||
       item!=*reinterpret_cast<uint8_t**>(g_base+g_dll->laraItem)) return;
    const auto* at=reinterpret_cast<const int32_t*>(item+kItemPos);
    if(!Snowy({float(at[0]),float(at[1]),float(at[2])},*reinterpret_cast<const int16_t*>(item+28))) return;
    for(int i=0;i<32;++i) {
        auto& active=*reinterpret_cast<int16_t*>(g_base+g_printBuild->prints+i*88+kPrintActive);
        if(active==0x200) active=0; // the one just made
    }
}
void ClearBlood() {
    g_blood.Clear();g_splashCount=g_poolCount=0;
    for(auto& b:g_bled) b={};
}

bool OpenStore() {
    wchar_t path[MAX_PATH]{};HMODULE self=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<const wchar_t*>(&OpenStore),&self)) return false;
    const DWORD n=GetModuleFileNameW(self,path,MAX_PATH);
    if(!n || n>=MAX_PATH) return false;
    std::wstring file(path);file.resize(file.find_last_of(L"\\/")+1);
    g_store.Open(file+L"TombRaiderVR.blood");
    return true;
}
// Once the loaded level is the one being shown, its stains and bullet holes go back.
void RestoreBlood(uint64_t rooms) {
    if(!g_loaded.waiting || !rooms || InTitle()) return;
    g_loaded.waiting=false;
    if(rooms!=g_loaded.rooms) { Log("blood: another level came up; the save's stains are dropped");return; }
    const uint64_t now=GetTickCount64();
    ClearBlood();
    if(Cfg().bloodStains) UnpackStains(g_loaded.stains,RoomCount(),Cfg().bloodStainLimit,now,g_blood);
    if(Cfg().bulletHoles) UnpackStains(g_loaded.stains,RoomCount(),Cfg().bulletHoleLimit,now,g_decals,true);
    g_bloodSettled=now+2000;
    if(g_blood.count || g_decals.count) LogF("blood: %d stains and %d bullet holes are back from the save",g_blood.count,g_decals.count);
}

void Unbind() {
    g_hook.Remove();g_bloodHook.Remove();g_printHook.Remove();ClearPrints();ClearBlood();g_loaded={};g_build=nullptr;g_dll=nullptr;g_base=0;
    g_pendingCount=0;g_decals.Clear();g_sourceValid=false;
}

bool BindHook() {
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && (Cfg().bulletHoles || Cfg().bloodStains || Cfg().snowFootprintSeconds>0) && dll && base &&
        dll->getFloor && dll->getHeight && dll->laraItem && dll->room && dll->w2vMatrix;
    if(g_dll && (!want || dll!=g_dll || base!=g_base)) Unbind();
    if(!want) return false;
    if(g_dll) return true;
    if(base==g_failedBase) return false;
    const Build* build=nullptr;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) build=&b;
    const bool tr3=dll->module[4]==L'3';
    const uint8_t* ricochetPrologue=tr3 ? kRicochetPrologue3 : kRicochetPrologue12;
    const uint8_t* ceilingPrologue=tr3 ? kCeilingPrologue3 : kCeilingPrologue12;
    const size_t ceilingSize=tr3 ? sizeof(kCeilingPrologue3) : sizeof(kCeilingPrologue12);
    const auto* image=reinterpret_cast<const uint8_t*>(base);
    // The wall-hit call must still be a direct call to the ricochet function.
    bool ok=build && std::memcmp(image+build->getCeiling,ceilingPrologue,ceilingSize)==0;
    if(ok) {
        const auto* call=image+build->wallReturn-5;int32_t delta=0;std::memcpy(&delta,call+1,4);
        ok=call[0]==0xe8 && int64_t(build->wallReturn)+delta==int64_t(build->ricochet);
    }
    g_build=build;g_dll=dll;g_base=base;
    if(ok) ok=g_hook.Install(reinterpret_cast<void*>(base+build->ricochet),reinterpret_cast<void*>(&Detour_Ricochet),
        5,ricochetPrologue,5,"BulletHoleRicochet");
    if(!ok) {
        LogF("bulletholes: unsupported %S build 0x%08X; bullet holes disabled",dll->module,dll->timestamp);
        g_build=nullptr;g_dll=nullptr;g_base=0;g_failedBase=base;return false;
    }
    g_roomArray=0;
    LogF("bulletholes: wall-impact hook ready in %S",dll->module);
    const BloodBuild* blood=nullptr;
    for(const auto& b:bloodBuilds) if(b.stamp==dll->timestamp) blood=&b;
    const int kind=(dll->module[4]==L'3' ? 1 : 0);
    const bool bloodReady=blood && g_bloodHook.Install(reinterpret_cast<void*>(base+blood->doBloodSplat),
        reinterpret_cast<void*>(&Detour_BloodSplat),kBloodSteal[kind],kBloodPrologues[kind],kBloodSteal[kind],"BloodStains");
    Log(bloodReady ? "blood: stain hook ready" : "blood: unsupported game build; blood leaves no stains");
    g_printBuild=nullptr;
    for(const auto& b:printBuilds) if(b.stamp==dll->timestamp) g_printBuild=&b;
    if(g_printBuild && !(Cfg().snowFootprintSeconds>0 && g_printHook.Install(reinterpret_cast<void*>(base+g_printBuild->addFootprint),
        reinterpret_cast<void*>(&Detour_AddFootprint),kPrintSteal,kPrintPrologue,sizeof(kPrintPrologue),"SnowFootprints"))) g_printBuild=nullptr;
    return true;
}

void ProcessPending() {
    const float units=LiveWorldUnitsPerMetre();
    const float radius=std::clamp(.035f*units,4.f,64.f);
    for(int i=0;i<g_pendingCount;++i) {
        const auto& p=g_pending[i];
        Surface s{};
        if(!LocateSurface(p.pulled,p.source,[&](Vec3 q){ return Solid(q,p.room); },s)) continue;
        int16_t room=p.room;
        if(Solid(s.point+s.normal*8.f,p.room,&room)) continue;
        g_seed=g_seed*1664525u+1013904223u;
        g_decals.Add(MakeDecal(s,radius,room,g_seed>>8),Cfg().bulletHoleLimit);
        { const float hole[3]={s.point.x,s.point.y,s.point.z};FirstPersonAimCheckHole(hole); }
        if(!g_loggedFirst) {
            g_loggedFirst=true;
            LogF("bulletholes: first hole at (%.0f,%.0f,%.0f) normal (%.2f,%.2f,%.2f) room %d",
                 s.point.x,s.point.y,s.point.z,s.normal.x,s.normal.y,s.normal.z,int(room));
        }
    }
    g_pendingCount=0;
}

float Random() { g_seed=g_seed*1664525u+1013904223u;return float((g_seed>>8)&0xffffu)/65535.f; }
bool Flooded(int16_t room) {
    const auto* rooms=*reinterpret_cast<const uint8_t* const*>(g_base+g_dll->room);
    const int count=*reinterpret_cast<const int16_t*>(g_base+g_dll->numberRooms);
    return !rooms || room<0 || room>=count || (rooms[size_t(room)*kRoomStride+kRoomFlags]&1);
}
extern bool failed;
// Where Lara's feet come down in snow, as she is drawn.
void ProcessPrints() {
    const float seconds=Cfg().snowFootprintSeconds;
    const double now=double(GetTickCount64())*.001;
    g_printClock+=std::clamp(now-g_printTime,0.,.1);g_printTime=now;
    if(seconds<=0) { ClearPrints();return; }
    if(!failed) g_printsShown=GetTickCount64();
    g_prints.Expire(g_printClock,seconds);
    FootPose feet[2];bool drawn=false;
    if(!LaraFeet(feet,drawn)) { for(auto& f:g_feet) f.Interrupt();return; }
    if(drawn!=g_feetDrawn) { g_feetDrawn=drawn;for(auto& f:g_feet) f.Interrupt(); }
    const auto* item=*reinterpret_cast<uint8_t**>(g_base+g_dll->laraItem);
    const int16_t start=*reinterpret_cast<const int16_t*>(item+28);
    const float units=LiveWorldUnitsPerMetre();
    for(int i=0;i<2;++i) {
        const Vec3 ankle{feet[i].ankle[0],feet[i].ankle[1],feet[i].ankle[2]};
        Vec3 toe{feet[i].toe[0],0,feet[i].toe[2]};
        Surface s{};
        // Too high for a step, or pointing straight down: in the air.
        if(!Finite(ankle) || !Normalize(toe) || !LocateAlong(ankle+Vec3{0,-32,0},{0,1,0},192,[&](Vec3 q){ return Solid(q,start); },s)) {
            g_feet[i].Update(ankle,{0,0,1},1000,g_printClock,units);continue;
        }
        if(!g_feet[i].Update(ankle,toe,s.point.y-ankle.y,g_printClock,units)) continue;
        int16_t room=start;Print p;
        if(Solid(s.point+s.normal*8.f,start,&room) || Flooded(room) || !MakePrint(s,toe,i==0,room,g_printClock,p) ||
           !Snowy(p.surface.point,room)) continue;
        g_prints.Add(p);
        if(!g_loggedPrint) {
            g_loggedPrint=true;
            LogF("footprints: first print at (%.0f,%.0f,%.0f) room %d, %s feet",s.point.x,s.point.y,s.point.z,int(room),drawn ? "tracked" : "animated");
        }
    }
}
bool AddBlood(Vec3 from,Vec3 dir,float range,int16_t start,float radius,Stain stain) {
    Surface s{};
    if(!LocateAlong(from,dir,range,[&](Vec3 q){ return Solid(q,start); },s)) return false;
    int16_t room=start;
    if(Solid(s.point+s.normal*8.f,start,&room) || Flooded(room)) return false;
    if(stain==kPool ? s.normal.y>-.7f : JoinStain(g_blood,s,radius)) return false;
    Random();
    Decal d=MakeDecal(s,radius,room,g_seed>>8);
    d.stain=stain==kPool ? kPool : s.normal.y<-.7f ? kFloorStain : kWallStain;
    d.born=GetTickCount64();
    g_blood.Add(d,Cfg().bloodStainLimit);
    return true;
}
// Each hit sprays on to whatever is behind the target and drips below it. A
// few per frame keeps a burst of automatic fire from costing a frame.
void ProcessBlood() {
    const float units=LiveWorldUnitsPerMetre();
    const int splashes=std::min(g_splashCount,6);
    for(int i=0;i<splashes;++i) {
        const Splash& b=g_splashes[i];
        int16_t room=b.room;
        // A joint can sit inside geometry; its blood then starts nowhere.
        if(Solid(b.at,b.room,&room) || Flooded(room)) continue;
        for(int r=0;r<kBloodRays;++r) {
            const BloodRay ray=BloodSpray(r,b.forward,[](int){ return Random(); });
            const float radius=(r==0 ? .09f+.10f*Random() : .05f+.08f*Random())*units;
            if(AddBlood(b.at,ray.dir,ray.range,room,std::clamp(radius,8.f,160.f),kFloorStain) && !g_loggedBlood) {
                g_loggedBlood=true;
                LogF("blood: first stain, from (%.0f,%.0f,%.0f) room %d",b.at.x,b.at.y,b.at.z,int(room));
            }
        }
    }
    g_splashCount-=splashes;
    for(int i=0;i<g_splashCount;++i) g_splashes[i]=g_splashes[i+splashes];
    for(int i=0;i<g_poolCount;++i)
        AddBlood(g_pools[i].at+Vec3{0,-64,0},{0,1,0},640,g_pools[i].room,
            std::clamp((.42f+.18f*Random())*units,32.f,400.f),kPool);
    g_poolCount=0;
    for(int n=0;n<4 && g_blood.count>0 && GetTickCount64()>=g_bloodSettled;++n) {
        g_bloodCursor%=g_blood.count;
        const auto& d=g_blood.items[g_bloodCursor];
        if(!StillAttached(d.surface,[&](Vec3 q){ return Solid(q,d.room); })) g_blood.RemoveAt(g_bloodCursor);
        else ++g_bloodCursor;
    }
}

void Validate() {
    // A few per frame: opened doors, flipmaps and moved blocks drop holes.
    for(int n=0;n<4 && g_decals.count>0 && GetTickCount64()>=g_bloodSettled;++n) {
        g_validateCursor%=g_decals.count;
        const auto& d=g_decals.items[g_validateCursor];
        if(!StillAttached(d.surface,[&](Vec3 q){ return Solid(q,d.room); })) g_decals.RemoveAt(g_validateCursor);
        else ++g_validateCursor;
    }
}

// --- rendering -------------------------------------------------------------
//
// Deferred decals. The HD room meshes do not sit exactly on the collision
// surfaces the hole was placed from, so a flat quad floats in front of (or
// sinks behind) the visible wall. Instead each hole is a thin box around the
// collision point; the fragment shader reconstructs the ACTUAL rendered
// surface from the scene depth and paints the hole onto it.
constexpr float kThickness=64.f;        // world units either side of the plane
constexpr GLenum kDepthComponent=0x1902; // GL_DEPTH_COMPONENT
constexpr GLenum kSamplerBinding=0x8919; // GL_SAMPLER_BINDING
constexpr GLenum kCompareMode=0x884C;    // GL_TEXTURE_COMPARE_MODE
constexpr int kUnit=7;
GLuint program=0,vao=0,vbo=0;
GLint projectionUniform=-1,inverseUniform=-1,viewportUniform=-1,depthUniform=-1;
// Scene depth copies: both eyes (double-wide), and the MP5 scope lens.
struct DepthCopy { GLuint tex=0,fbo=0;uint32_t w=0,h=0; } g_eyesDepth,g_lensDepth;
bool failed=false;
void (APIENTRY* BindSampler)(GLuint,GLuint)=nullptr;
struct Vertex { float px,py,pz,cx,cy,cz,ux,uy,uz,vx,vy,vz,nx,ny,nz,seed; };
Vertex g_vertices[kCapacity*18];

GLuint Shader(GLenum kind,const char* source) {
    const auto s=gl::CreateShader(kind);gl::ShaderSource(s,1,&source,nullptr);gl::CompileShader(s);
    GLint ok=0;gl::GetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok) { char info[1024]{};gl::GetShaderInfoLog(s,sizeof(info)-1,nullptr,info);LogF("bulletholes: shader failed: %s",info);gl::DeleteShader(s);return 0; }
    return s;
}
void DeleteDepth(DepthCopy& d) {
    if(d.fbo) gl::DeleteFramebuffers(1,&d.fbo);
    if(d.tex) glDeleteTextures(1,&d.tex);
    d={};
}
void DeleteDepth() { DeleteDepth(g_eyesDepth);DeleteDepth(g_lensDepth); }
void Delete() {
    if(vbo) gl::DeleteBuffers(1,&vbo);
    if(vao) gl::DeleteVertexArrays(1,&vao);
    if(program) gl::DeleteProgram(program);
    vbo=vao=program=0;DeleteDepth();
}
bool Create() {
    if(program) return true;
    if(failed) return false;
    if(!BindSampler) BindSampler=reinterpret_cast<void (APIENTRY*)(GLuint,GLuint)>(wglGetProcAddress("glBindSampler"));
    if(!gl::LoadedShaderApi() || !gl::Uniform4fv || !BindSampler) {
        failed=true;Log("bulletholes: GL entry points missing; renderer unavailable");return false;
    }
    const char* vs="#version 150\n"
        "in vec3 point;in vec3 center;in vec3 axisU;in vec3 axisV;in vec3 axisN;in float seed;\n"
        "flat out vec3 vC;flat out vec3 vU;flat out vec3 vV;flat out vec3 vN;flat out float vSeed;\n"
        "uniform mat4 projection;\n"
        "void main(){vC=center;vU=axisU;vV=axisV;vN=axisN;vSeed=seed;gl_Position=projection*vec4(point,1);}";
    // A procedural hole: a near-black core with a jagged edge, a chipped rim
    // and a soft scorch, all darkening whatever the wall is lit as.
    const char* fs="#version 150\n"
        "flat in vec3 vC;flat in vec3 vU;flat in vec3 vV;flat in vec3 vN;flat in float vSeed;\n"
        "uniform sampler2D sceneDepth;uniform mat4 inverseProjection;uniform vec4 eyeViewport;\n"
        "out vec4 color;\n"
        "void main(){\n"
        " float d=texelFetch(sceneDepth,ivec2(gl_FragCoord.xy),0).r;\n"
        " vec2 ndc=(gl_FragCoord.xy-eyeViewport.xy)/eyeViewport.zw*2.0-1.0;\n"
        " vec4 h=inverseProjection*vec4(ndc,d*2.0-1.0,1.0);vec3 P=h.xyz/h.w;\n"
        // Derivatives before any discard, while all neighbours are live.
        " vec3 sn=cross(dFdx(P),dFdy(P));float sl=length(sn);\n"
        " if(d>=1.0)discard;\n"
        " vec3 rel=P-vC;\n"
        " float above=dot(rel,vN);if(abs(above)>64.0)discard;\n"
        " if(sl>0.0 && abs(dot(sn/sl,vN))<0.5)discard;\n"
        " vec2 uv=vec2(dot(rel,vU)/dot(vU,vU),dot(rel,vV)/dot(vV,vV));\n"
        " float r=length(uv);if(r>1.0)discard;\n"
        // Blood (seed = 10*stain + 0..1) multiplies the surface, so it is as
        // dark as its surroundings. On floors it must stay off the feet and
        // bodies resting on it, so it ends just above the surface.
        // A boot print in snow (seed 40..50, see PrintSeed): a shallow dent with
        // tread bars, lit from one side, and a rim pushed up around it. The blend
        // is 2*source*surface, so 0.5 leaves the snow alone.
        " if(vSeed>=40.0){\n"
        "  float q=(vSeed-40.0)*6.5,turn=floor(q)*6.2832/64.0,fade=clamp((q-floor(q)-0.01)/0.98,0.0,1.0);\n"
        "  if(above>24.0)discard;\n"
        "  float soft=0.10+0.14*(1.0-fade),h[3];float fine=1.0-smoothstep(1.5,5.0,length(dFdx(P))+length(dFdy(P)));\n"
        "  for(int i=0;i<3;++i){\n"
        "   vec2 p=uv+vec2(i==1?0.05:0.0,i==2?0.035:0.0);float Y=p.y/0.8,X=p.x*0.88;\n"
        "   float cap=sqrt(max(0.0,1.0-Y*Y*Y*Y*Y*Y));\n"
        "   float w=cap*(0.30+0.13*smoothstep(-0.25,0.45,Y)-0.07*exp(-(Y+0.22)*(Y+0.22)*22.0));\n"
        "   float e=min(w-abs(X+0.05*Y-0.02),(1.0-abs(Y))*0.8);\n"
        "   float dent=smoothstep(-soft*0.5,soft,e);\n"
        "   float arch=smoothstep(0.0,0.07,abs(Y+0.24)-0.06);\n"
        "   float bars=smoothstep(-0.35,0.35,sin(Y*27.0+(Y<-0.24?1.2:0.0)));\n"
        "   float rim=smoothstep(-0.20,-0.03,e)*(1.0-smoothstep(-0.03,0.05,e))*(1.0-smoothstep(0.94,1.05,abs(Y)));\n"
        "   h[i]=-dent*(0.45+0.55*arch)*(1.0-0.35*bars*fine*fade)+0.22*rim;\n"
        "  }\n"
        "  vec2 g=vec2(h[1]-h[0],h[2]-h[0]);float lit=clamp(dot(g,vec2(cos(turn),sin(turn)))*-1.1,-0.38,0.15);\n"
        "  float shade=min(h[0],0.0)*0.30+max(h[0],0.0)*0.10;\n"
        "  vec3 f=vec3(1.0)+(vec3(shade)*vec3(1.12,1.0,0.80)+vec3(lit))*fade;\n"
        "  color=vec4(clamp(f*0.5,0.0,1.0),1.0);return;}\n"
        " if(vSeed>=10.0){\n"
        "  float kind=floor(vSeed*0.1),s=(vSeed-kind*10.0)*97.0,a=atan(uv.y,uv.x),al=0.0;\n"
        "  if(kind>1.5&&above>24.0)discard;\n"
        "  float low=kind>1.5?1.0-smoothstep(10.0,24.0,above):1.0;\n"
        "  if(kind>2.5){\n"
        "   float jag=0.10*sin(a*2.0+s)+0.06*sin(a*3.0+s*1.7)+0.03*sin(a*7.0+s*2.3);\n"
        "   al=1.0-smoothstep(0.70,0.78,r*(1.0+jag));\n"
        "  }else{\n"
        "   float jag=0.20*sin(a*5.0+s)+0.13*sin(a*9.0+s*1.7)+0.08*sin(a*17.0+s*2.3);\n"
        "   al=1.0-smoothstep(0.36,0.43,r*(1.0-jag));\n"
        "   for(int i=0;i<8;++i){\n"
        "    float f=float(i),t=6.2832*fract(sin(s+f*12.9898)*4375.85);\n"
        "    float q=0.45+0.44*fract(sin(s*1.3+f*78.233)*1254.31),w=0.03+0.07*fract(sin(s*2.1+f*37.7)*963.17);\n"
        "    al=max(al,1.0-smoothstep(w*0.7,w,length(uv-q*vec2(cos(t),sin(t)))));\n"
        "   }\n"
        "  }\n"
        "  al*=low*0.94;if(al<0.004)discard;\n"
        "  vec3 tint=mix(vec3(0.46,0.035,0.03),vec3(0.27,0.018,0.016),1.0-smoothstep(0.1,0.7,r));\n"
        "  color=vec4(mix(vec3(1.0),tint,al),1.0);return;}\n"
        " float a=atan(uv.y,uv.x),s=vSeed*97.0;\n"
        " float jag=0.10*sin(a*5.0+s)+0.06*sin(a*11.0+s*1.7)+0.04*sin(a*23.0+s*2.3);\n"
        " float rr=r*(1.0-jag);\n"
        " float core=1.0-smoothstep(0.20,0.26,rr);\n"
        " float rim=smoothstep(0.22,0.30,rr)*(1.0-smoothstep(0.32,0.44,rr));\n"
        " float scorch=1.0-smoothstep(0.28,1.0,rr+0.12*sin(a*3.0+s*0.5));\n"
        " float alpha=max(core*0.97,max(rim*0.65,scorch*0.5));\n"
        " vec3 c=mix(vec3(0.045,0.04,0.035),vec3(0.008),core);\n"
        " color=vec4(c*alpha,alpha);}";
    const auto vertex=Shader(GL_VERTEX_SHADER,vs),fragment=Shader(GL_FRAGMENT_SHADER,fs);
    GLint ok=0;
    if(vertex && fragment) {
        program=gl::CreateProgram();gl::AttachShader(program,vertex);gl::AttachShader(program,fragment);gl::LinkProgram(program);
        gl::GetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok) { char info[1024]{};gl::GetProgramInfoLog(program,sizeof(info)-1,nullptr,info);LogF("bulletholes: link failed: %s",info); }
    }
    if(vertex) gl::DeleteShader(vertex);
    if(fragment) gl::DeleteShader(fragment);
    if(ok) {
        const char* names[]={"point","center","axisU","axisV","axisN","seed"};
        GLint loc[6];for(int i=0;i<6;++i) loc[i]=gl::GetAttribLocation(program,names[i]);
        projectionUniform=gl::GetUniformLocation(program,"projection");
        inverseUniform=gl::GetUniformLocation(program,"inverseProjection");
        viewportUniform=gl::GetUniformLocation(program,"eyeViewport");
        depthUniform=gl::GetUniformLocation(program,"sceneDepth");
        for(GLint l:loc) ok&=l>=0;
        ok&=projectionUniform>=0 && inverseUniform>=0 && viewportUniform>=0 && depthUniform>=0;
        if(ok) {
            gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);gl::GenBuffers(1,&vbo);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
            gl::BufferData(GL_ARRAY_BUFFER,sizeof(g_vertices),nullptr,GL_STATIC_DRAW);
            const int sizes[6]={3,3,3,3,3,1};int offset=0;
            for(int i=0;i<6;++i) {
                gl::EnableVertexAttribArray(loc[i]);
                gl::VertexAttribPointer(loc[i],sizes[i],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(size_t(offset)*sizeof(float)));
                offset+=sizes[i];
            }
        }
    }
    if(!ok) { Delete();failed=true;Log("bulletholes: renderer unavailable"); }
    else Log("bulletholes: deferred decal renderer ready");
    return ok!=0;
}
// Copy a target's scene depth so the shader can find the real surface.
bool CopyDepth(DepthCopy& d,GLuint source,uint32_t w,uint32_t h) {
    if(!w || !h) return false;
    if(!d.tex || d.w!=w || d.h!=h) {
        DeleteDepth(d);
        glGenTextures(1,&d.tex);glBindTexture(GL_TEXTURE_2D,d.tex);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,GLsizei(w),GLsizei(h),0,kDepthComponent,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,kCompareMode,GL_NONE);
        gl::GenFramebuffers(1,&d.fbo);gl::BindFramebuffer(GL_FRAMEBUFFER,d.fbo);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,d.tex,0);
        glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
        const GLenum status=gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
        if(status!=GL_FRAMEBUFFER_COMPLETE) {
            LogF("bulletholes: depth copy target incomplete (0x%04X)",status);DeleteDepth(d);failed=true;return false;
        }
        d.w=w;d.h=h;
    }
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER,source);gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,d.fbo);
    glDisable(GL_SCISSOR_TEST);
    gl::BlitFramebuffer(0,0,GLint(w),GLint(h),0,0,GLint(w),GLint(h),GL_DEPTH_BUFFER_BIT,GL_NEAREST);
    return true;
}
Vec3 ToView(const Affine& view,Vec3 p) {
    return {view.r[0][0]*p.x+view.r[0][1]*p.y+view.r[0][2]*p.z+view.r[0][3],
            view.r[1][0]*p.x+view.r[1][1]*p.y+view.r[1][2]*p.z+view.r[1][3],
            view.r[2][0]*p.x+view.r[2][1]*p.y+view.r[2][2]*p.z+view.r[2][3]};
}
Vec3 ToViewDir(const Affine& view,Vec3 p) {
    return {view.r[0][0]*p.x+view.r[0][1]*p.y+view.r[0][2]*p.z,
            view.r[1][0]*p.x+view.r[1][1]*p.y+view.r[1][2]*p.z,
            view.r[2][0]*p.x+view.r[2][1]*p.y+view.r[2][2]*p.z};
}
bool Invert(const float m[16],float out[16]) {
    float inv[16];
    inv[0]=m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4]=-m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8]=m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12]=-m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1]=-m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5]=m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9]=-m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13]=m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2]=m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6]=-m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10]=m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14]=-m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3]=-m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7]=m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11]=-m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15]=m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    const float det=m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
    if(!std::isfinite(det) || std::fabs(det)<1e-20f) return false;
    for(int i=0;i<16;++i) out[i]=inv[i]/det;
    return true;
}
struct State {
    GLint read,draw,viewport[4],scissor[4],program,vao,buffer,depthFunc,src,dst,active,texture,sampler;
    GLboolean scissorOn,depth,blend,cull,depthWrite,mask[4];
    State() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
        glGetIntegerv(GL_BLEND_SRC,&src);glGetIntegerv(GL_BLEND_DST,&dst);
        glGetIntegerv(GL_ACTIVE_TEXTURE,&active);gl::ActiveTexture(GL_TEXTURE0+kUnit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(kSamplerBinding,&sampler);
        gl::ActiveTexture(GLenum(active));
        scissorOn=glIsEnabled(GL_SCISSOR_TEST);depth=glIsEnabled(GL_DEPTH_TEST);blend=glIsEnabled(GL_BLEND);cull=glIsEnabled(GL_CULL_FACE);
    }
    ~State() {
        gl::ActiveTexture(GL_TEXTURE0+kUnit);glBindTexture(GL_TEXTURE_2D,GLuint(texture));
        if(BindSampler) BindSampler(kUnit,GLuint(sampler));
        gl::ActiveTexture(GLenum(active));
        gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,buffer);gl::UseProgram(program);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER,read);gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
        glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);
        glDepthFunc(depthFunc);glDepthMask(depthWrite);glColorMask(mask[0],mask[1],mask[2],mask[3]);
        glBlendFunc(src,dst);
        Set(GL_SCISSOR_TEST,scissorOn);Set(GL_DEPTH_TEST,depth);Set(GL_BLEND,blend);Set(GL_CULL_FACE,cull);
    }
    static void Set(GLenum key,bool value) { if(value) glEnable(key);else glDisable(key); }
};
bool RoomDrawn(int16_t room,const int16_t* list,int count) {
    if(!list || count<=0 || count>200) return true;
    for(int i=0;i<count;++i) if(list[i]==room) return true;
    return false;
}
// The faces of the decal box that face away from the eye: each covered pixel
// is shaded once, and the eye may be inside the box.
int BackFaces(Vec3 c,Vec3 u,Vec3 v,Vec3 n,const Vertex& tmpl,Vertex* out) {
    const Vec3 axes[3]={u,v,n};int count=0;
    for(int a=0;a<3;++a) for(float sign:{-1.f,1.f}) {
        const Vec3 f=axes[a]*sign,p=axes[(a+1)%3],q=axes[(a+2)%3];
        const Vec3 fc=c+f;
        if(Dot(fc,f)<=0) continue; // front-facing
        const Vec3 corners[4]={fc-p-q,fc+p-q,fc-p+q,fc+p+q};
        const int order[6]={0,1,2,2,1,3};
        for(int k=0;k<6;++k) { Vertex w=tmpl;w.px=corners[order[k]].x;w.py=corners[order[k]].y;w.pz=corners[order[k]].z;out[count++]=w; }
    }
    return count;
}
// Every stored hole (or blood stain) in a drawn room, as decal boxes in the
// given view space.
int BuildVertices(const Affine& view,const int16_t* list,int count,bool blood) {
    int n=0;
    const auto& ring=blood ? g_blood : g_decals;
    const uint64_t now=GetTickCount64();
    for(int i=0;i<ring.count;++i) {
        const auto& d=ring.items[i];
        if(!RoomDrawn(d.room,list,count)) continue;
        Vertex tmpl{};
        const float size=d.stain==kPool ? PoolSpread(now-d.born) : d.size;
        const Vec3 c=ToView(view,d.surface.point),u=ToViewDir(view,d.u*size),v=ToViewDir(view,d.v*size);
        Vec3 nrm=ToViewDir(view,d.surface.normal);Normalize(nrm);
        if(c.z>2*std::max(kThickness,Length(u))) continue; // wholly behind the eye
        tmpl.cx=c.x;tmpl.cy=c.y;tmpl.cz=c.z;tmpl.ux=u.x;tmpl.uy=u.y;tmpl.uz=u.z;
        tmpl.vx=v.x;tmpl.vy=v.y;tmpl.vz=v.z;tmpl.nx=nrm.x;tmpl.ny=nrm.y;tmpl.nz=nrm.z;
        tmpl.seed=float(d.stain)*10.f+float(d.seed%1000u)*.001f;
        n+=BackFaces(c,u,v,nrm*kThickness,tmpl,g_vertices+n);
    }
    return n;
}
int BuildPrints(const Affine& view,const int16_t* list,int count) {
    int n=0;
    for(int i=0;i<int(g_prints.items.size());++i) {
        const Print& p=g_prints.items[size_t(i)];
        const float strength=g_prints.Strength(i,g_printClock,Cfg().snowFootprintSeconds);
        if(strength<=0 || !RoomDrawn(p.room,list,count)) continue;
        Vertex tmpl{};
        const Vec3 c=ToView(view,p.surface.point),u=ToViewDir(view,p.u),v=ToViewDir(view,p.v);
        Vec3 nrm=ToViewDir(view,p.surface.normal);Normalize(nrm);
        if(c.z>2*std::max(kThickness,Length(v))) continue; // wholly behind the eye
        tmpl.cx=c.x;tmpl.cy=c.y;tmpl.cz=c.z;tmpl.ux=u.x;tmpl.uy=u.y;tmpl.uz=u.z;
        tmpl.vx=v.x;tmpl.vy=v.y;tmpl.vz=v.z;tmpl.nx=nrm.x;tmpl.ny=nrm.y;tmpl.nz=nrm.z;
        tmpl.seed=PrintSeed(p,strength);
        n+=BackFaces(c,u,v,nrm*kThickness,tmpl,g_vertices+n);
    }
    return n;
}
bool Submit(int n,const mat4& projection,const float viewport[4]) {
    mat4 inverse{};
    if(!n || !Invert(projection.m,inverse.m)) return false;
    gl::UniformMatrix4fv(projectionUniform,1,GL_FALSE,projection.m);
    gl::UniformMatrix4fv(inverseUniform,1,GL_FALSE,inverse.m);
    gl::Uniform4fv(viewportUniform,1,viewport);
    gl::BufferData(GL_ARRAY_BUFFER,n*sizeof(Vertex),g_vertices,GL_STATIC_DRAW);glDrawArrays(GL_TRIANGLES,0,n);
    return true;
}

// Blood first, darkening what is there; bullet holes on top of it.
int DrawDecals(const Affine& view,const int16_t* list,int count,const mat4& projection,const float viewport[4]) {
    int drawn=0;
    if(const int n=BuildPrints(view,list,count)) {
        glBlendFunc(GL_DST_COLOR,GL_SRC_COLOR);
        if(Submit(n,projection,viewport)) drawn+=n;
    }
    for(const bool blood:{true,false}) {
        const int n=BuildVertices(view,list,count,blood);
        if(!n) continue;
        if(blood) glBlendFunc(GL_ZERO,GL_SRC_COLOR);else glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        if(Submit(n,projection,viewport)) drawn+=n;
    }
    return drawn;
}

unsigned g_lensDraws=0;
void Draw() {
    if(!g_decals.count && !g_blood.count && g_prints.items.empty()) return;
    Affine world{};
    if(!SceneCameraView(world) &&
       !SceneViewFromW2V(reinterpret_cast<const int32_t*>(g_base+g_dll->w2vMatrix),world)) return;
    const State saved;
    if(!Create()) return;
    float zn=16,zf=32768;ExtractNearFar(Proj()[1],zn,zf);
    if(Cfg().nearClip>0) zn=Cfg().nearClip;
    if(Cfg().farClip>0) zf=Cfg().farClip;
    const int count=*reinterpret_cast<const int32_t*>(g_base+g_dll->numberDrawRooms);
    const auto* list=reinterpret_cast<const int16_t*>(g_base+g_dll->drawRooms);
    // The MP5 scope lens is its own render of the same scene from the scope
    // camera: capture its depth too, before anything is drawn.
    unsigned lensFbo=0;int lensSize=0;Affine lensDelta{};mat4 lensProjection{};
    const bool lens=RifleScopeDecalTarget(lensFbo,lensSize,lensDelta,zn,zf,lensProjection) &&
        CopyDepth(g_lensDepth,lensFbo,uint32_t(lensSize),uint32_t(lensSize));
    if(!CopyDepth(g_eyesDepth,Stereo().fbo(),Stereo().eyeWidth()*2,Stereo().eyeHeight())) return;
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glEnable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
    gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
    gl::ActiveTexture(GL_TEXTURE0+kUnit);BindSampler(kUnit,0);
    gl::Uniform1i(depthUniform,kUnit);
    if(lens) {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,lensFbo);glBindTexture(GL_TEXTURE_2D,g_lensDepth.tex);
        glViewport(0,0,lensSize,lensSize);glScissor(0,0,lensSize,lensSize);
        const float viewport[4]={0,0,float(lensSize),float(lensSize)};
        if(DrawDecals(Mul(lensDelta,world),list,count,lensProjection,viewport) && ++g_lensDraws==1)
            Log("bulletholes: drawn in the MP5 scope lens");
    }
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,Stereo().fbo());glBindTexture(GL_TEXTURE_2D,g_eyesDepth.tex);
    const float eyeW=float(Stereo().eyeWidth()),eyeH=float(Stereo().eyeHeight());
    // The same head-translation rule the scene's per-eye views use.
    const bool headTranslation=!FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    int drawn=0;
    for(int eye=0;eye<2;++eye) {
        const Eye e=eye ? Eye::Right : Eye::Left;
        mat4 projection{};VR().EyeProjection(e,zn,zf,projection);
        Stereo().SetEyeViewport(eye);
        const float viewport[4]={eye*eyeW,0,eyeW,eyeH};
        drawn+=DrawDecals(Mul(VR().EyeView(e,headTranslation),world),list,count,projection,viewport);
    }
    if(drawn && !g_loggedDraw) {
        g_loggedDraw=true;
        LogF("bulletholes: first composite, %d hole(s), %d blood stain(s), near/far %.1f/%.0f",g_decals.count,g_blood.count,zn,zf);
    }
}

} // namespace bulletdecals

void BulletDecalShotSource(int32_t x,int32_t y,int32_t z) {
    bulletdecals::g_source={float(x),float(y),float(z)};
    bulletdecals::g_sourceTick=GetTickCount64();bulletdecals::g_sourceValid=true;
}

void BulletDecalsPresent(bool videoOnScreen) {
    using namespace bulletdecals;
    if(!BindHook()) return;
    // A new level (or a reloaded one) reallocates the room array.
    const uint64_t rooms=*reinterpret_cast<const uint64_t*>(g_base+g_dll->room);
    if(rooms!=g_roomArray || InTitle()) { g_roomArray=rooms;g_decals.Clear();ClearPrints();FindSnowLevel(InTitle() ? 0 : rooms);ClearBlood();g_pendingCount=0; }
    if(!rooms) return;
    RestoreBlood(rooms);
    ProcessPending();
    Validate();
    if(Cfg().bloodStains) ProcessBlood();
    else if(g_blood.count || g_splashCount) ClearBlood();
    if(!Cfg().duplicateDraws || !Cfg().perEyeView || Cfg().perEyeProjection!=1 ||
       !VR().active() || !VR().poseValid() || !Stereo().valid() ||
       InInventory() || InTitle() || videoOnScreen) return;
    ProcessPrints();
    Draw();
}

void BulletDecalsShutdown() {
    using namespace bulletdecals;
    if(wglGetCurrentContext() && gl::Loaded()) Delete();
    failed=false;Unbind();g_failedBase=0;
}

void BloodPoolUnderBody(int32_t x,int32_t y,int32_t z,int16_t room) {
    using namespace bulletdecals;
    if(!Cfg().bloodStains || !g_dll || g_poolCount>=int(sizeof(g_pools)/sizeof(g_pools[0]))) return;
    const Vec3 at{float(x),float(y),float(z)};
    const uint64_t now=GetTickCount64();
    for(const auto& b:g_bled) {
        // Robots and the like spark instead of bleeding, and get no pool.
        if(!b.tick || now-b.tick>15000 || Length(b.at-at)>1400) continue;
        g_pools[g_poolCount].at=at;g_pools[g_poolCount++].room=room;return;
    }
}

void BloodStainsSaved(const uint8_t* data,int size) {
    using namespace bulletdecals;
    if(!(Cfg().bloodStains || Cfg().bulletHoles) || !g_dll) return;
    // Stains from a level just left are not this level's.
    std::vector<StainRecord> stains;
    if(g_loaded.waiting) { if(g_loaded.rooms==RoomArray()) stains=g_loaded.stains; }
    else if(g_roomArray==RoomArray()) {
        const uint64_t now=GetTickCount64();
        stains=PackStains(g_decals,Cfg().bulletHoleLimit,now);
        const auto blood=PackStains(g_blood,Cfg().bloodStainLimit,now);
        stains.insert(stains.end(),blood.begin(),blood.end());
    }
    const int count=int(stains.size());
    const int holes=int(std::count_if(stains.begin(),stains.end(),[](const StainRecord& r) { return r.stain==kHole; }));
    const bool ok=OpenStore() && g_store.Put(data,size,std::move(stains));
    if(!ok) Log("blood: could not write TombRaiderVR.blood; this save will load without its stains and bullet holes");
    else if(count) LogF("blood: %d stains and %d bullet holes kept with the save",count-holes,holes);
}

void BloodStainsLoaded(const uint8_t* data,int available) {
    using namespace bulletdecals;
    if(!(Cfg().bloodStains || Cfg().bulletHoles) || !g_dll) return;
    // With nothing on record this still clears what was there before the load.
    ClearBlood();ClearPrints();g_decals.Clear();g_pendingCount=0;
    g_loaded={};g_loaded.waiting=true;g_loaded.rooms=RoomArray();
    const auto* entry=OpenStore() ? g_store.Find(data,available) : nullptr;
    if(entry) g_loaded.stains=entry->stains;
    LogF("blood: save loaded, %d stains and bullet holes on record",int(g_loaded.stains.size()));
}

} // namespace tr
