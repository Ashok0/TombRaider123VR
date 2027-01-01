#include "EnemyBodies.h"
#include "EnemyBodyMath.h"
#include "BulletDecals.h"
#include "GameDll.h"
#include "Config.h"
#include "Engine.h"
#include "Log.h"
#include <windows.h>
#include <algorithm>

namespace tr {
namespace bodies {

// How TR1-3 remove a body: ControlItems kills an item whose death timer reached
// 32 and whose clear-body bit is set, once it is out of view; and CreatureDie
// adds such an item to body_bag, which a level trigger empties. Only bodies the
// level marks have that bit, and TR1 never starts the timer, so TR1 bodies
// already stay. Keeping a body means clearing the bit on the dead item and
// taking it off the list. The bit comes from the level file, not the save, so
// saves are unaffected.
struct Build { uint32_t stamp,items,levelItems,bodyBag; };
// items, level_items, body_bag. PDB rows by name; the others matched by
// function shape and re-checked by tools\verify_enemy_bodies.py.
constexpr Build builds[]={
    {0x6A4B48FF,0x41E098,0x3ED9E8,0x000000}, // tomb1 PDB
    {0x6A4B4915,0x530A40,0x433074,0x43312A}, // tomb2 PDB
    {0x6A4B490D,0x4BC048,0x4911D4,0x4911C0}, // tomb3 PDB
    {0x6A4B7C28,0x41EFD8,0x3EE928,0x000000}, // tomb1 gold
    {0x6A4B7C3F,0x530980,0x432FB4,0x43306A}, // tomb2 gold
    {0x6A4B7C37,0x4BEF88,0x494114,0x494100}, // tomb3 gold
    {0x6AA1567E,0x420D78,0x3F06C8,0x000000}, // tomb1 October retail
    {0x6AA15696,0x532700,0x434D34,0x434DEA}, // tomb2 October retail
    {0x6AA1568D,0x4C0D28,0x495EB4,0x495EA0}, // tomb3 October retail
};

constexpr int kCapacity=2048;            // more than any level's item count
constexpr int kObjectCount=376;
Keeper<kCapacity> g_keeper;
const Build* g_build=nullptr;
uint64_t g_base=0,g_failedBase=0;
uint8_t* g_items=nullptr;
bool g_logged=false;

constexpr size_t kItemStride=0xE50,kObjectStride=0x900,kObjectFlags=0x56;
constexpr size_t kRoom=0x1C,kNext=0x20,kHitPoints=0x26,kDeathTimer=0x34,kPosition=0x58,kStatus=0x1E4;
constexpr uint16_t kClearBody=0x100;

uint32_t Status(const uint8_t* item) { return *reinterpret_cast<const uint16_t*>(item+kStatus); }
bool Removable(const uint8_t* item) { return g_build->bodyBag && (Status(item)&kClearBody)!=0; }
void Hold(uint8_t* item) { *reinterpret_cast<uint16_t*>(item+kStatus)&=uint16_t(~kClearBody); }
void Release(uint8_t* item) {
    // The game removes it as soon as it is out of view.
    *reinterpret_cast<uint16_t*>(item+kStatus)|=kClearBody;
    *reinterpret_cast<int16_t*>(item+kDeathTimer)=32;
}
void AfterScan(uint8_t* items,int count) {
    if(!g_build->bodyBag) return;
    UnlinkBodies(*reinterpret_cast<int16_t*>(g_base+g_build->bodyBag),count,
        [&](int i) -> int16_t& { return *reinterpret_cast<int16_t*>(items+size_t(i)*kItemStride+kNext); },
        [&](int i) { return i<kCapacity && g_keeper.state[i]==decltype(g_keeper)::Held; });
}

constexpr size_t kRoomStride=0xA8,kRoomItems=0x60,kNextInRoom=0x1E;
constexpr uint8_t kIntelligent=2;       // object flag: an enemy or animal
constexpr int16_t kDeadHitPoints=-16384; // set when the creature is finished
constexpr uint32_t kActive=1,kStateMask=6,kDeactivated=4;

bool DeadCreature(const uint8_t* item,const uint8_t* objects) {
    if(*reinterpret_cast<const int16_t*>(item+kHitPoints)!=kDeadHitPoints) return false;
    const uint32_t status=Status(item);
    if((status&kActive) || (status&kStateMask)!=kDeactivated) return false;
    const int16_t object=*reinterpret_cast<const int16_t*>(item+0x10);
    return object>0 && object<kObjectCount && (objects[size_t(object)*kObjectStride+kObjectFlags]&kIntelligent);
}

// An item the game has removed (an exploded enemy, or one already cleaned up)
// keeps its dead state but is no longer in any room.
bool InItsRoom(const uint8_t* items,int i,int count,const uint8_t* rooms,int roomCount) {
    const int room=*reinterpret_cast<const int16_t*>(items+size_t(i)*kItemStride+kRoom);
    if(room<0 || room>=roomCount) return false;
    int k=*reinterpret_cast<const int16_t*>(rooms+size_t(room)*kRoomStride+kRoomItems);
    for(int guard=0;k>=0 && guard<kCapacity;++guard) {
        if(k==i) return true;
        k=*reinterpret_cast<const int16_t*>(items+size_t(k)*kItemStride+kNextInRoom);
    }
    return false;
}

struct Level { uint8_t* items;int count;const uint8_t* rooms;int roomCount;const uint8_t* objects;const uint8_t* lara; };

void Scan(const Level& level,int limit) {
    uint8_t* items=level.items;const int count=level.count;
    for(int i=0;i<count;++i) {
        uint8_t* item=items+size_t(i)*kItemStride;
        const bool dead=item!=level.lara && DeadCreature(item,level.objects) &&
            InItsRoom(items,i,count,level.rooms,level.roomCount);
        bool isNew=false;
        if(g_keeper.Visit(i,dead,dead && Removable(item),isNew)==Action::Hold) Hold(item);
        if(isNew) {
            const auto* p=reinterpret_cast<const int32_t*>(item+kPosition);
            BloodPoolUnderBody(p[0],p[1],p[2],*reinterpret_cast<const int16_t*>(item+kRoom));
        }
    }
    AfterScan(items,count);
    for(int i;(i=g_keeper.ReleaseOldest(limit))>=0;) Release(items+size_t(i)*kItemStride);
}

// Level changes free the item array while frames are still presented.
bool GuardedScan(const Level& level,int limit) {
    __try { Scan(level,limit);return true; }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return false; }
}

void Unbind() { g_keeper.Clear();g_build=nullptr;g_base=0;g_items=nullptr;g_logged=false; }

} // namespace bodies

void EnemyBodiesUpdate() {
    using namespace bodies;
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && Cfg().keepEnemyBodies && dll && base && dll->objects && dll->laraItem && dll->room;
    if(g_build && (!want || base!=g_base || g_build->stamp!=dll->timestamp)) Unbind();
    if(!want) return;
    if(!g_build) {
        if(base==g_failedBase) return;
        for(const auto& b:builds) if(b.stamp==dll->timestamp) g_build=&b;
        if(!g_build) {
            LogF("bodies: unsupported game build 0x%08X; defeated enemies are not kept",dll->timestamp);
            g_failedBase=base;return;
        }
        g_base=base;
        LogF("bodies: keeping up to %d defeated enemies",Cfg().enemyBodyLimit);
    }
    auto* items=*reinterpret_cast<uint8_t**>(base+g_build->items);
    const auto* lara=*reinterpret_cast<uint8_t**>(base+dll->laraItem);
    const int count=*reinterpret_cast<const int32_t*>(base+g_build->levelItems);
    if(items!=g_items || InTitle()) { g_items=items;g_keeper.Clear(); }
    const auto* rooms=*reinterpret_cast<const uint8_t* const*>(base+dll->room);
    const int roomCount=*reinterpret_cast<const int16_t*>(base+dll->numberRooms);
    if(InTitle() || !items || !lara || !rooms || roomCount<=0 || count<=0 || count>kCapacity) return;
    if(!GuardedScan({items,count,rooms,roomCount,reinterpret_cast<const uint8_t*>(base+dll->objects),lara},Cfg().enemyBodyLimit)) {
        g_keeper.Clear();return;
    }
    if(g_keeper.held && !g_logged) { g_logged=true;Log("bodies: first defeated enemy kept"); }
}

void EnemyBodiesShutdown() { bodies::Unbind();bodies::g_failedBase=0; }

} // namespace tr
