// Isolated native menu input and INI persistence checks; no game/VR runtime.
#include "../src/Config.cpp"
#include "../src/Engine.h"
#include "../src/VRMenuModel.h"
#include "../src/VRNativeMenuModel.h"
#include <fstream>
#include <limits>
#include <cstdio>
namespace tr {
uint64_t Base() { return 0; }
int AppFlag(uint32_t) { return 0; }
const Layout& L() { static Layout layout{};return layout; }
}
int main() {
    using namespace tr::vrmenu;
    int n=0;auto check=[&](bool yes,const char* why) { ++n;if(!yes) { std::printf("FAIL: %s\n",why);std::exit(1); } };
    wchar_t cwd[MAX_PATH]{};GetCurrentDirectoryW(MAX_PATH,cwd);
    const std::wstring ini=std::wstring(cwd)+L"\\vr-menu-test.ini";
    { std::ofstream f("vr-menu-test.ini");f<<"; keep comment\n[VR]\nValveIndexControllers=0\nValveIndexGripPress=0.63\nValveIndexGripRelease=0.31\nDpadShift=0\nFirstPersonTurnDegreesPerSecond=123\nFirstPersonMotionGunPitchDegrees=-17\n[Other]\nCustom=77\n"; }
    tr::LoadConfig(ini.c_str());
    check(ReadSettings()[9]==0 && tr::Cfg().firstPersonSnapTurnDegrees==0,"older INIs keep smooth turning");
    for(float angle:{30.f,45.f,0.f}) {
        std::wstring e;auto v=ReadSettings();v[9]=angle;
        check(SaveSettings(v,ReadSettings(),e) && ReadSettings()[9]==angle && tr::Cfg().firstPersonSnapTurnDegrees==angle,"snap angle saves and applies at once");
        tr::LoadConfig(ini.c_str());check(tr::Cfg().firstPersonSnapTurnDegrees==angle,"snap angle survives a restart");
    }
    check(SettingCount==10 && std::wstring(Settings()[0].label)==L"Controller Type" &&
        std::wstring(Settings()[1].label)==L"Color Scheme" &&
        std::wstring(Settings()[2].label)==L"Hybrid Modern/Tank Controls" &&
        std::wstring(Settings()[3].label)==L"Body Position" &&
        std::wstring(Settings()[4].label)==L"Arm Length" &&
        std::wstring(Settings()[5].label)==L"Hand HUD","all six settings are exposed");
    check(SettingCount==10 && std::wstring(Settings()[6].label)==L"Parallax Strength" &&
        ReadSettings()[6]==30 && tr::Cfg().parallaxStrength==30,"Parallax Strength defaults to 30%");
    check(std::wstring(Settings()[7].label)==L"Parallax Outlines" &&
        ReadSettings()[7]==50 && tr::Cfg().parallaxOutline==50,"Parallax Outlines defaults to 50%");
    {
        auto before=ReadSettings(),lower=before;std::wstring err;lower[6]=60;
        check(SaveSettings(lower,before,err) && ReadSettings()[6]==60 && tr::Cfg().parallaxStrength==60,
              "Parallax Strength persists and applies immediately");
        ControllerPage pp;pp.Open(false,false,false,0,100,true,60);pp.selected=6;
        check(std::string(pp.Name(6))=="Parallax Strength" && std::string(pp.Value(6))=="60%" &&
              pp.ChangedValue(0x80000000)==70 && pp.ChangedValue(0x40000000)==50 && pp.ChangedValue(0x100000)==30,
              "Parallax Strength row steps by 10% and Select restores 30%");
        pp.parallaxPercent=0;
        check(std::string(pp.Value(6))=="Off" && pp.ChangedValue(0x40000000)==0,"0% reads Off and does not go below");
        auto back=ReadSettings();back[6]=30;
        check(SaveSettings(back,ReadSettings(),err) && ReadSettings()[6]==30,"Parallax Strength restores");
        auto outline=ReadSettings();outline[7]=150;
        check(SaveSettings(outline,ReadSettings(),err) && ReadSettings()[7]==150 && tr::Cfg().parallaxOutline==150,
              "Parallax Outlines persists and applies immediately");
        ControllerPage op;op.Open(false,false,false,0,100,true,30,150);op.selected=7;
        check(std::string(op.Name(7))=="Parallax Outlines" && std::string(op.Value(7))=="150%" &&
              op.ChangedValue(0x80000000)==160 && op.ChangedValue(0x100000)==50,"Parallax Outlines row steps and resets to 50%");
        auto back2=ReadSettings();back2[7]=50;
        check(SaveSettings(back2,ReadSettings(),err) && ReadSettings()[7]==50,"Parallax Outlines restores");
        check(std::wstring(Settings()[8].label)==L"Parallax Debug" && ReadSettings()[8]==0 && tr::Cfg().parallaxDebug==0,
              "Parallax Debug defaults to off");
        auto dbg=ReadSettings();dbg[8]=1;
        check(SaveSettings(dbg,ReadSettings(),err) && ReadSettings()[8]==1 && tr::Cfg().parallaxDebug==1,
              "Parallax Debug persists and applies immediately");
        ControllerPage dp;dp.Open(false,false,false,0,100,true,30,50,1);dp.selected=8;
        check(std::string(dp.Name(8))=="Parallax Debug" && std::string(dp.Value(8))=="Surface Types" &&
              dp.ChangedValue(0x80000000)==2 && dp.ChangedValue(0x40000000)==0 && dp.ChangedValue(0x100000)==0,
              "Parallax Debug cycles Off/Surface Types/Depth Map and Select turns it off");
        dp.debugMode=2;
        check(std::string(dp.Value(8))=="Depth Map" && dp.ChangedValue(0x80000000)==0,"Depth Map wraps to Off");
        auto dbg0=ReadSettings();dbg0[8]=0;
        check(SaveSettings(dbg0,ReadSettings(),err) && ReadSettings()[8]==0,"Parallax Debug restores");
    }
    check(tr::Cfg().wristHud && ReadSettings()[5]==1,"older INIs show the Hand HUD On by default");
    {
        auto before=ReadSettings(),off=before;std::wstring err;off[5]=0;
        check(SaveSettings(off,before,err) && ReadSettings()[5]==0 && !tr::Cfg().wristHud,
              "turning the Hand HUD off persists and applies immediately");
        auto back=ReadSettings();back[5]=1;
        check(SaveSettings(back,ReadSettings(),err) && ReadSettings()[5]==1 && tr::Cfg().wristHud,
              "turning the Hand HUD back on persists and applies immediately");
        ControllerPage hp;hp.Open(false,false,false,0,100,true);hp.selected=5;
        check(std::string(hp.Name(5))=="Hand HUD" && std::string(hp.Value(5))=="On" &&
              hp.ChangedValue(0x80000000)==0,"Hand HUD row shows On and toggles to Off");
    }
    check(Settings()[3].minimum==-20 && Settings()[3].maximum==20,"Body Position spans 20 cm back to 20 cm forward");
    check(ReadSettings()[3]==0 && tr::Cfg().firstPersonBodyForwardCm==0,"existing INIs retain the exact default body position");
    check(!tr::Cfg().hybridModernTankControls && ReadSettings()[2]==0,"older INIs show hybrid controls Off by default");
    check(!tr::Cfg().vrBrighterColors && ReadSettings()[1]==0,"old INIs without a color key retain the original dark look");
    auto original=ReadSettings(),next=original;std::wstring error;next[0]=1;
    check(SaveSettings(next,original,error),"Index selection saves");
    check(ReadSettings()[0]==1 && tr::Cfg().valveIndexControllers,"Index selection persists and applies without a restart");
    tr::SetIndexControllers(false);check(ReadSettings()[0]==0 && !tr::Cfg().valveIndexControllers,"automatic return to Touch is saved");
    tr::SetIndexControllers(true);check(ReadSettings()[0]==1 && tr::Cfg().valveIndexControllers,"and can be chosen again");
    check(GetFileAttributesW((ini+L".vr-options.bak").c_str())!=INVALID_FILE_ATTRIBUTES,"previous INI backed up");
    std::ifstream f("vr-menu-test.ini");std::string contents((std::istreambuf_iterator<char>(f)),{});f.close();
    for(const auto* value:{"keep comment","ValveIndexGripPress=0.63","ValveIndexGripRelease=0.31","DpadShift=0","FirstPersonTurnDegreesPerSecond=123","FirstPersonMotionGunPitchDegrees=-17","Custom=77"})
        check(contents.find(value)!=std::string::npos,"hidden and unrelated settings remain unchanged");
    original=ReadSettings();next[0]=0;check(SaveSettings(next,original,error) && ReadSettings()[0]==0,"Touch selection saves with an existing backup");
    original=ReadSettings();next[0]=.5f;check(!SaveSettings(next,original,error),"non-boolean controller type rejected");
    next[0]=std::numeric_limits<float>::quiet_NaN();check(!SaveSettings(next,original,error),"nonfinite controller type rejected");
    check(ReadSettings()==original,"rejected writes preserve INI");
    original=ReadSettings();next=original;next[1]=1;
    check(SaveSettings(next,original,error) && tr::Cfg().vrBrighterColors,"brighter colors apply immediately after saving");
    check(ReadSettings()[1]==1 && ReadSettings()[0]==original[0],"color persists without changing controller type");
    tr::LoadConfig(ini.c_str());check(tr::Cfg().vrBrighterColors,"brighter choice survives restart");
    original=ReadSettings();next=original;next[1]=0;
    const auto goodPath=tr::g_iniPath;tr::g_iniPath=goodPath+L".missing";
    check(!SaveSettings(next,original,error) && tr::Cfg().vrBrighterColors,"failed color save leaves live rendering unchanged");
    tr::g_iniPath=goodPath;
    check(SaveSettings(next,original,error) && !tr::Cfg().vrBrighterColors,"switching back restores the original dark presentation immediately");
    original=ReadSettings();next=original;next[1]=.5f;
    check(!SaveSettings(next,original,error) && !tr::Cfg().vrBrighterColors,"invalid color choice cannot change live rendering");
    tr::LoadConfig(ini.c_str());check(!tr::Cfg().vrBrighterColors,"dark choice survives restart");
    original=ReadSettings();next=original;next[2]=1;
    check(SaveSettings(next,original,error) && tr::Cfg().hybridModernTankControls,"hybrid On applies immediately after a successful save");
    check(ReadSettings()[2]==1 && ReadSettings()[0]==original[0] && ReadSettings()[1]==original[1],
        "hybrid choice persists without changing controller type or colors");
    tr::LoadConfig(ini.c_str());check(tr::Cfg().hybridModernTankControls,"hybrid On survives restart");
    original=ReadSettings();next=original;next[2]=0;tr::g_iniPath=goodPath+L".missing";
    check(!SaveSettings(next,original,error) && tr::Cfg().hybridModernTankControls,"failed hybrid save leaves live movement setting unchanged");
    tr::g_iniPath=goodPath;
    check(SaveSettings(next,original,error) && !tr::Cfg().hybridModernTankControls,"hybrid Off applies immediately");
    original=ReadSettings();next=original;next[2]=.5f;
    check(!SaveSettings(next,original,error) && !tr::Cfg().hybridModernTankControls,"invalid hybrid choice is rejected");
    tr::LoadConfig(ini.c_str());check(!tr::Cfg().hybridModernTankControls,"hybrid Off survives restart");
    for(float cm:{1.f,5.f,20.f,10.f,-1.f,-20.f,-7.f,0.f}) {
        original=ReadSettings();next=original;next[3]=cm;
        check(SaveSettings(next,original,error) && tr::Cfg().firstPersonBodyForwardCm==cm,"body adjustment applies immediately after saving");
        check(ReadSettings()[3]==cm && ReadSettings()[0]==original[0] && ReadSettings()[1]==original[1] && ReadSettings()[2]==original[2],
              "body adjustment preserves every other menu choice");
        tr::LoadConfig(ini.c_str());check(tr::Cfg().firstPersonBodyForwardCm==cm,"body position survives restart including restoring zero");
    }
    for(float invalid:{-21.f,21.f,.5f,-.5f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        original=ReadSettings();next=original;next[3]=invalid;
        check(!SaveSettings(next,original,error) && tr::Cfg().firstPersonBodyForwardCm==0,"invalid body positions cannot change the saved or live body");
    }
    original=ReadSettings();next=original;next[3]=5;tr::g_iniPath=goodPath+L".missing";
    check(!SaveSettings(next,original,error) && tr::Cfg().firstPersonBodyForwardCm==0,"failed body save keeps the visible body in place");
    tr::g_iniPath=goodPath;
    ControllerPage page;
    check(page.Input(0x100000)==Action::None,"closed page leaves native Select alone");
    page.Open(false);check(std::string(page.Value())=="Meta Touch","Touch name uses requested text");
    check(page.Input(0x40000000)==Action::Change,"native Left adjusts controller type");
    check(page.Input(0x80000000)==Action::Change,"native Right adjusts controller type");
    check(page.Input(0x100000)==Action::Change,"native Select adjusts controller type");
    check(page.Input(0x30000000)==Action::None && page.selected==0,"opposite navigation cancels");
    check(page.Input(0x20100000)==Action::None && page.selected==1,"navigation plus Select cannot accidentally toggle colors");
    check(std::string(page.Value(1))=="Dark","dark colors are the menu default");
    check(page.Input(0x80000000)==Action::Change && page.selected==1,"Right changes the selected color row");
    check(std::string(page.Message())=="Colors apply immediately","color row explains immediate application");
    check(page.Input(0x10000000)==Action::None && page.selected==0,"Up returns to Controller Type");
    check(page.Input(0x10000000)==Action::None && page.selected==9,"Up from first row wraps to Snap Turn");
    check(std::string(page.Name(9))=="Snap Turn" && std::string(page.Value(9))=="Off","snap turn is off by default");
    check(page.ChangedValue(0x80000000)==30 && page.ChangedValue(0x40000000)==45,"Right from Off is 30, Left wraps to 45");
    page.snapDegrees=30;check(std::string(page.Value(9))=="30 degrees" && page.ChangedValue(0x80000000)==45 && page.ChangedValue(0x40000000)==0,"30 steps to 45 or Off");
    page.snapDegrees=45;check(std::string(page.Value(9))=="45 degrees" && page.ChangedValue(0x80000000)==0 && page.ChangedValue(0x40000000)==30,"45 steps to Off or 30");
    check(page.ChangedValue(0x100000)==0,"Select turns snap turn off");
    page.snapDegrees=15;check(page.ChangedValue(0x80000000)==30 && page.ChangedValue(0x40000000)==0,"an INI angle steps to its neighbours");
    page.snapDegrees=90;check(page.ChangedValue(0x80000000)==0 && page.ChangedValue(0x40000000)==45,"a large INI angle steps back to the list");
    page.snapDegrees=0;
    check(page.Input(0x10000000)==Action::None && page.selected==8,"Up visits Parallax Debug");
    check(page.Input(0x10000000)==Action::None && page.selected==7,"Up from Parallax Debug visits Parallax Outlines");
    check(std::string(page.Message())=="Grid between bricks/planks. Select: 50%","Parallax Outlines row explains itself");
    check(page.Input(0x10000000)==Action::None && page.selected==6,"Up from Parallax Outlines visits Parallax Strength");
    check(std::string(page.Message())=="Inside bricks/planks; 0% = off. Select: 30%","Parallax Strength row explains itself");
    check(page.Input(0x10000000)==Action::None && page.selected==5,"Up from Parallax Strength visits Hand HUD");
    check(std::string(page.Message())=="Health on left wrist, ammo on right hand","Hand HUD row explains itself");
    check(page.Input(0x10000000)==Action::None && page.selected==4,"Up from Hand HUD visits Arm Length");
    check(page.Input(0x10000000)==Action::None && page.selected==3,"Up from Arm Length visits Body Position");
    check(std::string(page.Value(3))=="Default (0 cm)" && page.ChangedValue(0x40000000)==-1,"Left from default moves body back one centimetre");
    check(page.ChangedValue(0x80000000)==1,"Right moves body forward one centimetre");
    page.bodyForwardCm=20;
    check(page.ChangedValue(0x80000000)==20 && page.ChangedValue(0x40000000)==19 && page.ChangedValue(0x100000)==0,
          "body setting clamps maximum, steps backwards, and resets on Select");
    check(std::string(page.Value(3))=="Forward 20 cm","forward positions are labelled Forward");
    page.bodyForwardCm=-20;
    check(page.ChangedValue(0x40000000)==-20 && page.ChangedValue(0x80000000)==-19 && page.ChangedValue(0x100000)==0,
          "body setting clamps minimum, steps forwards, and resets on Select");
    check(std::string(page.Value(3))=="Back 20 cm","backward positions are labelled Back with a positive distance");
    page.bodyForwardCm=-5;check(std::string(page.Value(3))=="Back 5 cm","partial backward position label");
    page.bodyForwardCm=20;
    check(page.Input(0xc0000000)==Action::None,"opposite adjustment directions cancel");
    check(page.Input(0x10000000)==Action::None && page.selected==2,"Up from body row visits hybrid controls");
    check(std::string(page.Name(2))=="Hybrid Modern/Tank Controls" && std::string(page.Value(2))=="Off",
        "hybrid row uses the requested label and readable Off value");
    check(page.Input(0x80000000)==Action::Change && page.selected==2,"Right adjusts hybrid controls");
    check(page.Input(0x30000000)==Action::None && page.selected==2,"opposite directions do not move the third row");
    check(page.Input(0x20100000)==Action::None && page.selected==3,"Down to body cannot reset it when Select arrives with navigation");
    check(page.Input(0x20000000)==Action::None && page.selected==4,"Down from the body setting visits Arm Length");
    check(page.Input(0x20000000)==Action::None && page.selected==5,"Down from Arm Length visits Hand HUD");
    check(page.Input(0x20000000)==Action::None && page.selected==6,"Down from Hand HUD visits Parallax Strength");
    check(page.Input(0x20000000)==Action::None && page.selected==7,"Down from Parallax Strength visits Parallax Outlines");
    check(page.Input(0x20000000)==Action::None && page.selected==8,"Down from Parallax Outlines visits Parallax Debug");
    check(page.Input(0x20000000)==Action::None && page.selected==9,"Down visits Snap Turn");
    check(page.Input(0x20000000)==Action::None && page.selected==0,"Down wraps from the last setting");
    check(page.Input(0x20000000)==Action::None && page.selected==1,"Down visits color row");
    check(page.Input(0x20000000)==Action::None && page.selected==2,"Down visits hybrid row");
    check(std::string(page.Message())=="Third person only; applies immediately","hybrid row explains live application");
    check(std::string(page.Message(true)).find("TR6 uses native controls")!=std::string::npos,"TR6 explains the option's game scope");
    page.hybrid=true;check(std::string(page.Value(2))=="On","enabled hybrid choice has readable On value");
    check(page.Input(0x300000)==Action::Back && !page.open,"Back takes precedence and returns one level");
    page.Open(true);check(std::string(page.Value())=="Valve Index","Index name uses requested text");
    OptionsSelection selection;uint64_t input=0x20000000;
    check(!selection.Input(12,input) && selection.vr && input==0,"Down after native setting 12 selects VR Options");
    input=0x40000000;check(!selection.Input(12,input) && input==0,"VR row cannot toggle underlying native setting");
    input=0x100000;check(selection.Input(12,input) && input==0,"VR Select opens child without native action");
    input=0x10000000;selection.Input(12,input);check(!selection.vr && input==0,"Up returns to native setting 12 without skipping it");
    for(int choice=1;choice<=12;++choice) { input=0x100000;check(!selection.Input(choice,input) && input==0x100000,"all original native actions remain available"); }
    input=0x20100000;selection.Input(12,input);check(selection.vr && input==0,"Down plus Select cannot activate hidden native action");
    input=0x200000;selection.Input(12,input);check(input==0x200000,"parent Back remains native");
    input=0;selection.Input(1,input);check(!selection.vr,"returning to a reset Options list clears virtual selection");
    std::printf("PASS: %d VR settings checks\n",n);
}
