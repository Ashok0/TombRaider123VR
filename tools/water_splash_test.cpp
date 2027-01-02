// Runs src/WaterSplash.cpp against a real game DLL: the game's own SetupSplash
// and UpdateSplashes throw the water, with and without the mod. No game process.
// Usage: water_splash_test <tombN.dll> <lara_item rva hex> <UpdateSplashes rva hex>
#include "../src/WaterSplash.cpp"
#include <cstdarg>
#include <cstdio>
#include <vector>
namespace tr {
Config config;GameDllLayout layoutRow{};uint64_t base=0;int water=0;
const Config& Cfg() { return config; }
const GameDllLayout* GameDllBound() { return &layoutRow; }
uint64_t GameDllBase() { return base; }
int LaraWaterStatus() { return water; }
int32_t AppFlag(uint32_t) { return 0; }
}
int logged=0;
void Log(const char* s) { std::printf("  log: %s\n",s); }
void LogF(const char* f,...) { ++logged;va_list a;va_start(a,f);std::printf("  log: ");std::vprintf(f,a);va_end(a);std::puts(""); }
using namespace tr;
int checks=0,failures=0;
void Check(bool ok,const char* what) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",what); } }
LONG WINAPI Crash(EXCEPTION_POINTERS* e) { std::printf("crash at rva %llx\n",(unsigned long long)(e->ContextRecord->Rip-base));ExitProcess(9); }
int64_t __cdecl One() { return 1; }
uint8_t item[0x4000];void* app[2048];uint8_t* splashes=nullptr;uint8_t* setup=nullptr;
uint8_t own[48];
void (__cdecl* nativeSetup)(uint8_t*)=nullptr;void (__cdecl* nativeUpdate)()=nullptr;
int32_t& I32(uint8_t* p,size_t o) { return *reinterpret_cast<int32_t*>(p+o); }
int16_t& I16(uint8_t* p,size_t o) { return *reinterpret_cast<int16_t*>(p+o); }
uint8_t* Rip(uint8_t* at,int field) { return at+field+4+*reinterpret_cast<int32_t*>(at+field); }
constexpr bool kOld=true;
constexpr size_t kTotal=kOld ? 4*11536 : 4*100;
float lowTop=0,hdTop=0;
struct Shape { float height=0,width=0;int ticks=0; };
// What LaraControl writes for a given fall speed after entry.
void Fill(int speed,int x,int z) {
    std::memset(setup,0,kSetupSize);I32(setup,0)=x;I32(setup,4)=1000;I32(setup,8)=z;
    if(kOld) { const int16_t v[]={32,8,-128,320,int16_t(-40*speed),160,7,48,32,-64,480,int16_t(-20*speed),96,8,32,128,544,9};std::memcpy(setup+12,v,sizeof(v)); }
    else { const int16_t v[]={32,8,320,int16_t(-40*speed),0,48,32,480,int16_t(-20*speed),0,32,128,544,0};std::memcpy(setup+12,v,sizeof(v)); }
}
Shape Run(int speed,int x=5000,int z=7000) {
    std::memset(splashes,0,kTotal);Fill(speed,x,z);
    uint8_t before[48];std::memcpy(before,setup,kSetupSize);
    nativeSetup(setup);
    Check(!std::memcmp(before,setup,kSetupSize),"the game's setup block is handed back unchanged");
    Shape s;
    for(;s.ticks<200;++s.ticks) {
        if(kOld) { if(!(splashes[12]&1)) break;
            for(int v=0;v<240;++v) { auto* p=splashes+16+v*48;s.height=std::max(s.height,float(-I32(p,4)));const float unit=v<48 ? 16.f : 512.f;  // the HD mesh keeps 32x finer x/z
                s.width=std::max(s.width,std::hypot(I32(p,0)/unit,I32(p,8)/unit));(v<48 ? lowTop : hdTop)=std::max(v<48 ? lowTop : hdTop,float(-I32(p,4))); } }
        else { if(!(splashes[64]&1)) break;
            s.height=std::max(s.height,-I32(splashes,28)/8.f);s.width=std::max(s.width,2.f*(I32(splashes,52)+I32(splashes,56))); }
        nativeUpdate();
    }
    return s;
}
// A fall of `drop` units at the game's own gravity, seen once per tick.
int Fall(float drop) {
    water=0;I16(item,kFallSpeed)=0;I32(item,kPos+4)=int(1000-drop);WaterSplashUpdate();
    int v=0;float y=1000-drop;
    while(y<1000) { v+=v<128 ? 6 : 1;y+=v;if(y>=1000) break;I16(item,kFallSpeed)=int16_t(v);I32(item,kPos+4)=int(y);WaterSplashUpdate(); }
    return v*3/2;
}
int main(int c,char** v) {
    setvbuf(stdout,nullptr,_IONBF,0);AddVectoredExceptionHandler(1,Crash);
    if(c<4) return 2;
    base=reinterpret_cast<uint64_t>(LoadLibraryA(v[1]));if(!base) { std::printf("cannot load %s\n",v[1]);return 2; }
    auto* image=reinterpret_cast<uint8_t*>(base);
    layoutRow.timestamp=reinterpret_cast<IMAGE_NT_HEADERS64*>(image+reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew)->FileHeader.TimeDateStamp;
    layoutRow.laraItem=uint32_t(std::strtoul(v[2],nullptr,16));
    uint8_t* at=nullptr;for(const auto& b:builds) if(b.stamp==layoutRow.timestamp) at=image+b.setupSplash;
    if(!at || !Recognised(at)) { std::puts("unknown build");return 2; }
    auto* update=image+std::strtoul(v[3],nullptr,16);
    nativeSetup=reinterpret_cast<decltype(nativeSetup)>(at);nativeUpdate=reinterpret_cast<decltype(nativeUpdate)>(update);
    for(auto& p:app) p=reinterpret_cast<void*>(&One);
    if(kOld) {
        setup=own;splashes=Rip(update,0x1f)-12;
        int found=0;for(int i=0x1400;i<0x1480;++i) if(at[i]==0x48 && at[i+1]==0x8b && at[i+2]==0x05 && at[i+7]==0xff && at[i+8]==0x50 && at[i+9]==0x18) { *reinterpret_cast<void**>(Rip(at+i,3))=app;++found; }
        Check(found==1,"app pointer found");
    } else {
        setup=Rip(at+0x26,2);splashes=Rip(at,3);
        uint8_t* sound=nullptr;for(int i=0x100;i<0x118;++i) if(at[i]==0xe9) sound=Rip(at+i,1);
        Check(sound!=nullptr,"sound call found");DWORD old;VirtualProtect(sound,1,PAGE_EXECUTE_READWRITE,&old);*sound=0xc3; // silent
    }
    *reinterpret_cast<uint8_t**>(base+layoutRow.laraItem)=item;I32(item,kPos)=5000;I32(item,kPos+8)=7000;
    config.enabled=true;config.bigSplash=1;

    std::puts("drop (blocks)   native height/radius  with mod height/radius (metres)   ticks");
    const float blocks[]={.5f,1,1.5f,2,3,4,6,8,12,20};
    std::vector<Shape> plain,big;std::vector<int> speeds;
    config.bigSplash=0;WaterSplashUpdate();Check(!g_hook.installed(),"0 switches it off");
    for(float b:blocks) { speeds.push_back(Fall(b*1024));plain.push_back(Run(speeds.back())); }
    config.bigSplash=1;
    for(size_t i=0;i<plain.size();++i) { Fall(blocks[i]*1024);Check(g_hook.installed(),"hook installed");big.push_back(Run(speeds[i]));
        std::printf("%5.1f  v=%3d     %5.2f / %4.2f          %5.2f / %4.2f        %d -> %d\n",blocks[i],speeds[i],plain[i].height/423,plain[i].width/423,big[i].height/423,big[i].width/423,plain[i].ticks,big[i].ticks); }
    for(size_t i=0;i<plain.size();++i) {
        const float want=splash::CrownHeight(blocks[i]*1024,1);
        if(blocks[i]<=1.5f) Check(big[i].height==plain[i].height && big[i].width==plain[i].width,"a short hop keeps the native splash exactly");
        else if(want>plain[i].height) Check(std::fabs(big[i].height/want-1)<.05f,"the crown reaches the intended height");
        Check(big[i].height>=plain[i].height*.99f && big[i].width>=plain[i].width*.99f,"never smaller than native");
        if(i) Check(big[i].height>=big[i-1].height*.99f,"higher falls never splash lower");
        Check(big[i].ticks>0 && big[i].ticks<200,"the splash ends");
    }
    Check(big[7].height>plain[7].height*1.5f,"eight blocks is clearly bigger");
    Fall(8*1024);auto other=Run(speeds[7],5001,7000);Check(other.height==plain[7].height,"splashes that are not Lara's are untouched");
    Fall(8*1024);water=2;WaterSplashUpdate();auto swim=Run(speeds[7]);Check(swim.height==plain[7].height,"swimming clears the fall");
    config.bigSplash=3;Fall(20*1024);auto max=Run(speeds[9]);std::printf("amount 3, 20 blocks: %.2f m\n",max.height/423);
    Check(max.height<=3000*1.1f && max.height>=big[9].height,"the largest setting stays capped and upward");
    config.bigSplash=1;Fall(8*1024);WaterSplashTakeSpread();Run(speeds[7]);Check(WaterSplashTakeSpread()>1.2f && WaterSplashTakeSpread()==1,"ring spread is reported once");
    if(kOld) { std::printf("tallest classic mesh %.2f m, HD mesh %.2f m\n",lowTop/423,hdTop/423);Check(std::fabs(lowTop/hdTop-1)<.05f,"classic and HD meshes agree"); }
    WaterSplashShutdown();Check(!g_hook.installed(),"shutdown unhooks");
    Check(Run(speeds[7]).height==plain[7].height,"native again after shutdown");
    std::printf("%s: %d checks, %d failures\n",failures ? "FAILED" : "PASS",checks,failures);return failures!=0;
}
