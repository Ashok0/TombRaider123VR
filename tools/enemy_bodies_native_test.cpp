// Runs src/EnemyBodies.cpp against a real game DLL: the game's own ControlItems
// does the counting and removing, with and without the mod. No game process.
// Define TR123 for TR1-3. Built and driven by tools/verify_enemy_bodies.py --native.
#include "../src/EnemyBodies.cpp"
#include "../src/BloodSaves.cpp"
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <vector>
namespace tr {
Config config;GameDllLayout dll{};uint64_t base=0;int pools=0;
const Config& Cfg() { return config; }
const GameDllLayout* GameDllBound() { return &dll; }
uint64_t GameDllBase() { return base; }
void BloodPoolUnderBody(int32_t,int32_t,int32_t,int16_t) { ++pools; }
std::vector<uint8_t> savedLevel;int saves=0,loads=0;bool sameLevel=false;
void BloodStainsSaved(const uint8_t* data,int size) { ++saves;savedLevel.assign(data,data+size); }
int dried=0;
void WetDripsReset() { ++dried; }
void BloodStainsLoaded(const uint8_t* data,int available) { ++loads;
    sameLevel=!savedLevel.empty() && available>=int(savedLevel.size()) && !std::memcmp(data,savedLevel.data(),savedLevel.size()); }
alignas(16) uint8_t engine[1<<25]{};
uint64_t Base() { return reinterpret_cast<uint64_t>(engine); }
#ifdef TR123
int32_t AppFlag(uint32_t) { return 0; }
#else
static Layout layout{};
const Layout& L() { return layout; }
#endif
}
void Log(const char* s) { std::printf("  log: %s\n",s); }
void LogF(const char* f,...) { va_list a;va_start(a,f);std::printf("  log: ");std::vprintf(f,a);va_end(a);std::puts(""); }
using namespace tr;using namespace tr::bodies;
static int checks=0,failures=0;
static void Check(bool ok,const char* what) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",what); } }
static int __cdecl InGame() { return 2; }
static LONG WINAPI Crash(EXCEPTION_POINTERS* e) {
    std::printf("crash at rva %llx\n",(unsigned long long)(e->ContextRecord->Rip-base));std::fflush(stdout);ExitProcess(9);
}
template<class T> T& At(uint64_t rva) { return *reinterpret_cast<T*>(base+rva); }
constexpr int N=64;
static std::vector<uint8_t> items,rooms;static uint8_t app[65536];
static const Build* g_rows=nullptr;
static uint64_t aWibble,aControl,aRooms,aRoom,aActive,aApp,aObjects,roomStride,roomItem;
template<class T> T& I(int i,size_t o) { return *reinterpret_cast<T*>(items.data()+i*kItemStride+o); }
static void Status(int i,uint32_t s) { if(kItemStride>0x1000) I<uint32_t>(i,kStatus)=s;else I<uint16_t>(i,kStatus)=uint16_t(s); }
static bool InRoom(int i) { for(int k=*reinterpret_cast<int16_t*>(rooms.data()+roomItem),g=0;k>=0 && g<N;k=I<int16_t>(k,0x1e),++g) if(k==i) return true;return false; }
static void Reset() {
    std::fill(items.begin(),items.end(),uint8_t(0));std::fill(rooms.begin(),rooms.end(),uint8_t(0));
    for(int r=0;r<4;++r) *reinterpret_cast<int16_t*>(rooms.data()+r*roomStride+roomItem)=-1;
    for(int i=0;i<N;++i) { I<int16_t>(i,0x1e)=int16_t(i+1<N?i+1:-1);I<int16_t>(i,0x20)=-1;I<int16_t>(i,0x10)=5;I<int16_t>(i,kHitPoints)=100;Status(i,2);I<int32_t>(i,kPosition)=i*100;
        if(kItemStride<0x1000) I<int16_t>(i,0x32)=-1; }
    *reinterpret_cast<int16_t*>(rooms.data()+roomItem)=0;
    I<int16_t>(0,0x10)=0;
    At<int16_t>(aActive)=-1;At<int16_t>(aRooms)=4;At<void*>(aRoom)=rooms.data();At<void*>(g_rows->items)=items.data();
    At<int32_t>(g_rows->levelItems)=N;At<void*>(dll.laraItem)=items.data();At<void*>(aApp)=app;
    for(size_t k=0;k<sizeof(app)/8;++k) reinterpret_cast<void**>(app)[k]=reinterpret_cast<void*>(&InGame);
    auto* o=&At<uint8_t>(aObjects);o[5*kObjectStride+kObjectFlags]=3;o[6*kObjectStride+kObjectFlags]=1;
}
static const bool kLate=kItemStride>0x1000;
// What AnimateItem and CreatureDie leave behind when a creature finishes dying.
static void Die(int i,bool marked) {
    I<int16_t>(i,kHitPoints)=-16384;
    Status(i,4u|(!kLate && marked ? 0x100u : 0u));
    if(kLate || dll.module[4]==L'3') I<int16_t>(i,kDeathTimer)=1;
}
static void Run(int ticks,bool mod) { for(int t=0;t<ticks;++t) { if(mod) EnemyBodiesUpdate();reinterpret_cast<void(__cdecl*)()>(base+aControl)();
    if(aWibble) At<int32_t>(aWibble)+=1; if(mod) EnemyBodiesUpdate(); } }
int main(int c,char** v) {
    setvbuf(stdout,nullptr,_IONBF,0);AddVectoredExceptionHandler(1,Crash);
    auto a=[&](int i) { return std::strtoull(v[i],nullptr,16); };
    base=reinterpret_cast<uint64_t>(LoadLibraryExA(v[1],nullptr,0));if(!base) { std::printf("cannot load %s (%lu)\n",v[1],GetLastError());return 2; }
    aControl=a(3);aRooms=a(4);aRoom=a(5);aActive=a(6);aApp=a(7);aObjects=a(8);dll.laraItem=uint32_t(a(9));
    dll.timestamp=uint32_t(a(2));dll.objects=uint32_t(aObjects);dll.room=uint32_t(aRoom);dll.numberRooms=uint32_t(aRooms);
    static wchar_t name[]=L"tomb0.dll";name[4]=wchar_t(v[10][0]);dll.module=name;
    aWibble=a(11);roomStride=kLate?0x130:0xa8;roomItem=kLate?0x64:0x60;items.resize(1100*kItemStride);rooms.resize(8*roomStride);
    for(const auto& b:builds) if(b.stamp==dll.timestamp) g_rows=&b;
    if(!g_rows) { std::puts("no row");return 2; }
    const bool one=name[4]==L'1',three=name[4]==L'3';
    // The game alone.
    Reset();Die(1,true);Run(600,false);
    Check(InRoom(1)==(one || name[4]==L'2'),"native: TR3-5 remove the body, TR1-2 do not on a timer");
    if(!kLate && !one) { Reset();Die(1,true);I<int16_t>(1,kDeathTimer)=32;Run(2,false);Check(!InRoom(1),"native: an expired marked body is removed"); }
    // With the mod.
    Reset();Die(1,true);
    Die(2,true);Status(2,4u|1u|(kLate?0u:0x100u));if(kLate) { I<int16_t>(2,kDeathTimer)=1;At<int16_t>(aActive)=2; } // runs its own removal
    Die(4,true);I<int16_t>(4,0x10)=6;if(kLate || three) I<int16_t>(4,kDeathTimer)=1;                     // not a creature
    config.enabled=config.keepEnemyBodies=true;config.enemyBodyLimit=32;pools=0;
    Run(700,true);
    Check(InRoom(1),"mod: the body stays");Check(InRoom(3) && I<int16_t>(3,kHitPoints)==100,"mod: living enemies untouched");
    if(kLate) { Check(I<int16_t>(1,kDeathTimer)==0,"mod: no fade");Check(!InRoom(2),"mod: an enemy that removes itself still goes");Check(!InRoom(4),"mod: other objects still go"); }
    if(three) Check(!InRoom(4),"mod: other marked objects still go");
    Check(pools==1,"mod: one pool, under the kept body");Check(I<int32_t>(1,kPosition)==100,"mod: the body did not move");
    // An enemy the game already removed is not a body, whatever its state says.
    Reset();EnemyBodiesShutdown();pools=0;Die(1,true);I<int16_t>(0,0x1e)=2;EnemyBodiesUpdate();
    Check(pools==0 && g_keeper.held==0,"mod: a removed enemy leaves nothing behind");
    // Body bag: held bodies leave the list, everything else stays on it.
#ifdef TR123
    if(!one) {
        Reset();EnemyBodiesShutdown();Die(1,true);Die(7,true);I<int16_t>(9,0x10)=6;Status(9,0x104);
        At<int16_t>(g_rows->bodyBag)=7;I<int16_t>(7,0x20)=9;I<int16_t>(9,0x20)=1;I<int16_t>(1,0x20)=-1;
        EnemyBodiesUpdate();
        Check(At<int16_t>(g_rows->bodyBag)==9 && I<int16_t>(9,0x20)==-1,"mod: body bag keeps only what the mod does not hold");
        At<int16_t>(g_rows->bodyBag)=-1;
    }
#endif
    // The limit: the longest-dead go back to the game.
    Reset();EnemyBodiesShutdown();
    for(int i=1;i<=40;++i) { Die(i,true);Run(1,true); }
    Run(700,true);
    int kept=0;for(int i=1;i<=40;++i) kept+=InRoom(i);
    Check(kept==(one?40:32),"limit: 32 bodies stay");
    if(!one) Check(!InRoom(1) && !InRoom(8) && InRoom(9) && InRoom(40),"limit: the oldest eight went");
    // A respawned enemy is alive again, and is kept again when it next dies.
    Reset();EnemyBodiesShutdown();Die(5,true);Run(3,true);I<int16_t>(5,kHitPoints)=100;Status(5,2);Run(1,true);
    Check(g_keeper.state[5]==0 && g_keeper.held==0,"respawn: forgotten while alive");Die(5,true);Run(600,true);Check(InRoom(5),"respawn: kept the second time");
    // Off: native again.
    if(kLate || three) { Reset();EnemyBodiesShutdown();config.keepEnemyBodies=false;Die(1,true);Run(600,true);Check(!InRoom(1),"off: native removal"); }
    // Saves, through the game's own CreateSaveGameInfo and ExtractSaveGameInfo.
    {
        const bloodsaves::Build* row=nullptr;for(const auto& b:bloodsaves::builds) if(b.stamp==dll.timestamp) row=&b;
        if(!row) { std::puts("no save row");return 2; }
        auto fill=[] { Reset();At<uint8_t>(aObjects+5*kObjectStride+kObjectFlags)=0xff;Die(1,true);I<int32_t>(5,kPosition)=777; };
        auto create=[&] { reinterpret_cast<void(__cdecl*)(int)>(base+row->create)(0);
            const auto* d=At<uint8_t*>(row->point)+row->start;return std::vector<uint8_t>(d,d+At<int32_t>(row->count)-row->start); };
        auto extract=[&] { reinterpret_cast<void(__cdecl*)(int)>(base+row->extract)(0); };
        config.keepEnemyBodies=true;config.bloodStains=true;
        // Loading also dresses Lara, which needs a whole level: left out here.
        DWORD was=0;VirtualProtect(&At<uint8_t>(a(12)),1,PAGE_EXECUTE_READWRITE,&was);At<uint8_t>(a(12))=0xc3;
        // The game writes leftover stack bytes for creatures without AI data, so
        // two saves of one state differ there by themselves.
        fill();const auto f0=create();fill();const auto f1=create();fill();const auto f2=create();
        fill();const auto native=create();std::printf("  save: %d bytes\n",int(native.size()));
        Check(native.size()>200 && native.size()<=bloodsaves::kDataSize && saves==0,"save: the game's own save runs");
        BloodSavesUpdate();fill();const auto with=create();
        int stable=0;bool same=with.size()==native.size() && f0.size()==native.size();
        for(size_t k=0;same && k<native.size();++k) if(f0[k]==f1[k] && f1[k]==f2[k] && f2[k]==native[k]) { ++stable;same=with[k]==native[k]; }
        std::printf("  save: %d of %d bytes are the same every time\n",stable,int(native.size()));
        Check(same && stable>int(native.size())/2,"save: unchanged by the hook");Check(saves==1 && savedLevel==with,"blood: told of the save");
        Reset();At<uint8_t>(aObjects+5*kObjectStride+kObjectFlags)=0xff;I<int32_t>(5,kPosition)=1;extract();
        Check(loads==1 && dried==1 && sameLevel,"blood: given the same bytes back on a load");
        Check(I<int32_t>(5,kPosition)==777 && I<int16_t>(1,kHitPoints)==-16384 && InRoom(1),"load: the game's own load runs, and the body is there");
        Run(600,true);Check(InRoom(1),"load: it stays");
        config.bloodStains=false;config.bulletHoles=true;BloodSavesUpdate();fill();create();Check(saves==2,"holes only: still told of the save");
        config.bulletHoles=false;config.wetDrips=false;config.wetSkin=0;BloodSavesUpdate();fill();create();Check(saves==2,"off: nothing hooked");BloodSavesShutdown();
    }
    std::printf("%s: %d/%d checks\n",failures?"FAIL":"PASS",checks-failures,checks);return failures?1:0;
}
