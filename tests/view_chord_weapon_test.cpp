// Y+LT and Y+RT through the production gamepad hook must not touch the weapons.
#include "classic_skeleton_fixture.h"
using namespace tr;
// The game's weapon state machine for hold and toggle styles.
int nativeShots=0,nativeWait=0;bool nativeHeld=false;
void NativeGun(bool lt,bool hold,int16_t& status) {
    const bool press=lt && !nativeHeld;nativeHeld=lt;
    if(status==0 && (hold ? lt : press)) { status=2;nativeWait=3; }
    else if(status==4 && (hold ? !lt : press)) { status=3;nativeWait=3; }
    else if((status==2 || status==3) && --nativeWait<=0) status=status==2 ? 4 : 0;
}
int16_t& Status() { return *Ptr<int16_t>(dll.lara+2); }
void __cdecl FakeLaraGun() { NativeGun((*Ptr<uint32_t>(dll.input)&0x20u)!=0,(testConfigFlags&2)!=0,Status()); }

// Every finger order: which goes down first, which comes up first, and both at once.
struct Pad { bool y,l,r; };
uint16_t Game(Pad p,bool) {
    testHands[0]=testHands[1]={};testHands[0].btnUpper=p.y;testHands[0].trigger=p.l ? 1.f : 0.f;testHands[1].trigger=p.r ? 1.f : 0.f;
    XState s{};Detour_XInputGetState(0,&s);
    if(WeaponControlMode() && Status()==4 && g_gunTriggers.WantsShot()) ++nativeShots;
    *Ptr<uint32_t>(dll.input)=s.Gamepad.bLeftTrigger>30 ? 0x20u : 0;
    Detour_LaraGun();
    return s.Gamepad.wButtons;
}
int main() {
    const auto reset=[&](int game,bool hold,int status) {
        BodyRig(game,status!=0);SetMotionHooks(true);
        g_hLaraGun.m_trampoline=reinterpret_cast<void*>(&FakeLaraGun);
        testConfigFlags=1|(hold ? 2 : 0);testConfig.gamepadEnabled=testAllowRecenter=true;testConfig.hybridModernTankControls=false;
        *Ptr<int16_t>(dll.lara+4)=*Ptr<int16_t>(dll.lara+8)=1;Status()=int16_t(status);
        g_gunTriggers.Reset();g_gunEquip.Reset();g_triggerWeapon=0;g_chordRelease={};g_viewToggleHeld=false;
        g_runtimeInitialized=g_runtimeEnabled=g_active=g_haveHeading=true;g_headingItem=item;
        nativeHeld=false;nativeWait=0;nativeShots=0;
        Check(WeaponControlMode(),"fixture has first-person weapon control");
    };
    for(int game:{1,2,3}) for(bool hold:{true,false}) for(bool view:{true,false}) for(int down=0;down<3;++down) for(int up=0;up<3;++up) for(int start:{4,0}) {
        reset(game,hold,start);
        int toggles=0,starts=0,actions=0;
        const auto poll=[&](Pad p,int n=3) { for(int i=0;i<n;++i) {
            const bool before=g_runtimeEnabled;const auto out=Game(p,hold);
            toggles+=before!=g_runtimeEnabled;starts+=(out&XB_START)!=0;actions+=(out&XB_Y)!=0; } };
        poll({});Check(Status()==start,"nothing pressed changes nothing");
        const Pad both{true,view,!view},y{true,false,false},t{false,view,!view};
        // A trigger that lands before Y is an ordinary trigger pull, so only Y first or together with guns away.
        if(down==0) poll(y); else if(down==1 && start==4) poll(t,1);
        actions=0;
        poll(both);
        Check(view ? toggles==1 : starts>0,"the chord still switches");
        Check(Status()==start,"the chord leaves the guns as they were");
        // First person resumes on the next camera update.
        if(view) g_runtimeEnabled=true;
        g_active=g_haveHeading=true;g_headingItem=item;
        nativeShots=0;
        if(up==0) poll(y); else if(up==1) poll(t);
        poll({},8);
        Check(Status()==start,"no release order holsters or draws the guns");
        Check(!g_gunTriggers.WantsShot() && nativeShots==0,"the leftover trigger does not fire");
        Check(actions==0,"the spent Y does not reach the game");
        // And the plain controls still work straight afterwards.
        if(start==4) {
            poll(y);Check(Status()==4,"Y alone waits for its release");
            poll({},12);Check(Status()==0,"a Y tap holsters");
        } else {
            actions=0;poll(y);Check(actions>0,"Y is still Action while unarmed");poll({});
            poll({false,true,false});poll({},12);Check(Status()==4,"LT still draws");
        }
    }
    // Switching out to third person: hold-style weapons stay out while LT is down.
    for(int game:{1,2,3}) for(bool hold:{true,false}) {
        reset(game,hold,4);
        for(int i=0;i<3;++i) Game({true,false,false},hold);
        for(int i=0;i<10;++i) Game({true,true,false},hold);
        Check(!g_runtimeEnabled && Status()==4,"guns stay out through the switch to third person");
        for(int i=0;i<4;++i) Game({false,true,false},hold);
        Check(Status()==4,"and while LT is still held");
        // Back in: third-person guns are out because LT is held (or toggled on).
        for(int i=0;i<4;++i) Game({true,true,false},hold);
        Check(g_runtimeEnabled && Status()==4,"guns stay out through the switch to first person");
        g_active=g_haveHeading=true;g_headingItem=item;
        for(int i=0;i<12;++i) Game({},hold);
        Check(Status()==4,"and first person keeps them after everything is released");
    }
    std::printf("PASS: %d view/graphics chord weapon checks (TR1/2/3)\n",checks);
}
