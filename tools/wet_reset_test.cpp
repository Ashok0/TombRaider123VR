// Loading a save must dry Lara even when the level keeps its room array.
#include "../src/WetDrips.cpp"
#include <cstdio>
#include <cstdarg>
void Log(const char*) {} void LogF(const char*,...) {}
namespace tr {
Config config;const Config& Cfg() { return config; }
alignas(16) uint8_t memory[1<<16];GameDllLayout layout{};bool inventory=false;int water=0;
const GameDllLayout* GameDllBound() { return &layout; } uint64_t GameDllBase() { return reinterpret_cast<uint64_t>(memory); }
int LaraWaterStatus() { return water; }
bool classicMode=false;int32_t AppFlag(uint32_t o) { return o==drva::app_off::cfg_flags ? !classicMode : inventory && o==drva::app_off::InInv; }
}
using namespace tr;
int main() {
    setvbuf(stdout,nullptr,_IONBF,0);
    int n=0,bad=0;const auto check=[&](bool ok,const char* why) { ++n;if(!ok) { ++bad;std::printf("FAIL: %s\n",why); } };
    layout.lara=0x100;layout.laraItem=0x200;layout.room=0x300;
    *reinterpret_cast<uint64_t*>(memory+0x300)=0x1234;static uint8_t item[8192]{};*reinterpret_cast<uint8_t**>(memory+0x200)=item;
    config.enabled=true;config.wetDrips=false;config.wetSkin=1;config.monoTracking=true;
    float level[15]{};const auto soak=[] { std::fill(std::begin(g_wet),std::end(g_wet),1.f); };
    WetDripsPresent(false);soak();WetDripsPresent(false);
    check(WetSkinLevels(level) && level[7]>.9f,"she stays wet while play goes on");
    WetDripsReset();check(!WetSkinLevels(level),"loading a save dries her at once");
    inventory=true;soak();WetDripsPresent(false);inventory=false;WetDripsPresent(false);
    check(!WetSkinLevels(level),"and nothing from the loading screen wets her again");
    soak();WetDripsPresent(false);check(WetSkinLevels(level),"the reset happens once");
    {
        const auto put=[&](size_t at,float v) { std::memcpy(item+at,&v,4); };
        const auto room=[&](float cube) { for(int i=0;i<6;++i) for(int c=0;c<3;++c) put(kItemCube+i*16+c*4,cube); };
        const auto light=[&] { return LightOnLara(layout,GameDllBase()); };
        int32_t pos[3]={40000,-2000,70000};std::memcpy(item+kItemPos,pos,12);
        layout.module=L"tomb1.dll";
        room(.5f);check(light()==1.f,"daylight: drips as before");
        room(.02f);const float dark=light();check(dark<.05f,"dark room: drips nearly gone");
        const float lamp[7]={40100,-2500,70000,1,1.5f,1.5f,1.5f};std::memcpy(item+kItemLights+40+8,lamp,28);
        check(light()==1.f,"a lamp right beside her brings them back");
        const float far_[1]={60000};std::memcpy(item+kItemLights+40+8,far_,4);check(light()<dark+.02f,"a distant lamp does not");
        room(NAN);check(light()==1.f,"bad data: drips as before");room(0);
        classicMode=true;static uint8_t rooms[168*3]{};static uint8_t lamps[36]{};uint8_t* own=rooms+2*168;const uint8_t* kept=*reinterpret_cast<uint8_t**>(memory+0x300);
        *reinterpret_cast<uint8_t**>(memory+0x300)=rooms;*reinterpret_cast<int16_t*>(item+28)=2;const uint8_t* list=lamps;std::memcpy(own+24,&list,8);
        for(const wchar_t* name:{L"tomb1.dll",L"tomb2.dll",L"tomb3.dll"}) { layout.module=name;const bool tr3=name[4]==L'3';std::memset(lamps,0,36);own[70]=0;
            const auto shade=[&](int v) { *reinterpret_cast<int16_t*>(own+64)=int16_t(v); };
            shade(0x1000);check(light()==1.f,"Classic: a normally lit room, drips as before");
            shade(0x1f00);const float black=light();check(black<.1f,"Classic: a dark room");
            own[70]=1;const int32_t beside[3]={40300,-2500,70000};std::memcpy(lamps,beside,12);
            if(tr3) { *reinterpret_cast<int32_t*>(lamps+28)=0x1fff;*reinterpret_cast<int32_t*>(lamps+32)=1024; }
            else { *reinterpret_cast<int16_t*>(lamps+12)=0x1fff;*reinterpret_cast<int32_t*>(lamps+16)=2048; }
            check(light()>black+.3f,"Classic: a lamp beside her");
            *reinterpret_cast<int32_t*>(lamps)=90000;check(light()<black+.05f,"Classic: a distant lamp does not count"); }
        *reinterpret_cast<const uint8_t**>(memory+0x300)=kept;*reinterpret_cast<int16_t*>(item+28)=0;classicMode=false;
    }
    WetDripsReset();water=1;WetDripsPresent(false);water=0;check(WetSkinLevels(level),"a save made while swimming leaves her wet");
    *reinterpret_cast<uint64_t*>(memory+0x300)=0x5678;WetDripsPresent(false);check(!WetSkinLevels(level),"a new level still dries her");
    std::printf("%s: %d/%d wet reset checks\n",bad?"FAIL":"PASS",n-bad,n);ExitProcess(bad?1:0);
}
