import subprocess
R1='C:/dev/TombRaider123VR/';R4='C:/dev/TombRaider456VR/'
def sub(p,prs):
    b=open(p,'rb').read();crlf=b'\r\n' in b;t=b.decode('utf-8').replace('\r\n','\n')
    for a,c in prs:
        assert t.count(a)==1,(p,a[:90],t.count(a));t=t.replace(a,c)
    open(p,'wb').write((t.replace('\n','\r\n') if crlf else t).encode('utf-8'))
H='''#pragma once
#include <cmath>

namespace tr::firstperson {
// First person leaves the ground on the tick Jump is pressed. The original game
// reads the stick for about ten more ticks before takeoff, so a push that
// arrives in that time turns the rising upright jump into the leap it would have
// become. Speeds are the native takeoff commands, identical in TR1-5: upright
// (-110 up, 2 forward), directional (-100 up, 50 forward), gravity 6 per tick.
struct LateJump {
    static constexpr int Window=10,Up=-110,Leap=-100,Speed=50,Gravity=6;
    static constexpr float Flight=-Leap*2.f/Gravity-1; // ticks back to takeoff height
    const void* owner=nullptr;
    int level=-1,launchY=0,ticks=0; // completed airborne ticks
    int speed=0,drop=0;             // nonzero speed: gliding
    void Reset() { *this={}; }
    void Arm(const void* item,int currentLevel,int y) { *this={};owner=item;level=currentLevel;launchY=y; }
    // Advances one tick; false once this jump is over or no longer ours.
    bool Tick(const void* item,int currentLevel,bool airborne) {
        if(!owner) return false;
        if(owner!=item || level!=currentLevel || !airborne) { Reset();return false; }
        ++ticks;return true;
    }
    bool CanTurn(int fallSpeed) const {
        return owner && !speed && ticks>0 && ticks<=Window && fallSpeed==Up+Gravity*ticks;
    }
    // A late leap has less air left and starts above the native arc. Cover the
    // same ground and lose the extra height by the time she is back level.
    void Turn(int& fallSpeed,int& forward) {
        const float left=Flight-ticks;
        speed=int(std::lround(Speed*Flight/left));
        drop=int(std::lround((Leap-Up)*ticks/left));
        fallSpeed+=Leap-Up+drop;forward=speed;
    }
    // Back at takeoff height: fall on exactly as the native leap would.
    void Settle(int& fallSpeed,int& forward) {
        if(!speed || ticks<int(Flight)) return;
        if(forward==speed) { forward=Speed;fallSpeed-=drop; }
        Reset();
    }
};
}
'''
def code(g):
    lvl='AppFlag(drva::app_off::level)' if g==1 else 'AppState(drva::app_off::level)'
    flag='(*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)' if g==1 else '(*reinterpret_cast<const uint32_t*>(item+0x1820)&8u)'
    room='off::item_room_number' if g==1 else 'off::item_room'
    turn,move=('252','254') if g==1 else ('off::lara_turn_rate','off::lara_move_angle')
    head='g_heading.World(VR().HeadYawRadians())' if g==1 else 'Wrap(g_headingBase+VR().HeadYawRadians())'
    first='off::anim_stride' if g==1 else '48';fo=(20,22) if g==1 else (28,30)
    return f'''// Jump first, LS a moment later: glide out of the upright jump into the native
// forward/back/side leap, which then owns collision, grabs and landing.
void TurnUprightJump(uint8_t* item) {{
    using namespace locomotion;
    const bool airborne=item && item==g_headingItem && {flag}!=0 && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0;
    if(!g_lateJump.Tick(item,{lvl},airborne)) return;
    auto& forward=*reinterpret_cast<int16_t*>(item+34);
    auto& fall=*reinterpret_cast<int16_t*>(item+36);
    int speed=forward,fallSpeed=fall;
    if(g_lateJump.speed) {{
        g_lateJump.Settle(fallSpeed,speed);
        forward=int16_t(speed);fall=int16_t(fallSpeed);return;
    }}
    auto& state=*reinterpret_cast<int16_t*>(item+off::item_anim_state);
    auto& clip=*reinterpret_cast<int16_t*>(item+off::item_anim_number);
    if(!g_active || !g_haveHeading || !Gate() || state!=28 || clip!=28 || !g_lateJump.CanTurn(fallSpeed)) {{
        g_lateJump.Reset();return;
    }}
    if(!g_haveManualInput || g_shifted || Length(g_manualLocal)<=.0001f ||
       !g_boundDll->anims || !g_boundDll->getFloor || !g_boundDll->getHeight) return;
    const auto direction=MovementAction(g_manualLocal,true)&Directions;
    const int leap=direction==Forward ? 3 : direction==Back ? 25 : direction==Left ? 27 : direction==Right ? 26 : 0;
    if(!leap) return;
    const int next=leap==3 ? 77 : leap==25 ? 75 : leap==27 ? 79 : 81;
    const auto* a=*Ptr<const uint8_t*>(g_boundDll->anims)+next*{first};
    const int first=*reinterpret_cast<const int16_t*>(a+{fo[0]}),last=*reinterpret_cast<const int16_t*>(a+{fo[1]});
    if(*reinterpret_cast<const int16_t*>(a+10)!=leap || first<0 || last<first) return;
    // lara_as_compress refuses a leap into anything over 384 units higher just
    // ahead. Ask from takeoff height, so jumping at a ledge stays an up-jump.
    auto& pos=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos);
    const float head={head},travel=MovementYaw(g_manualLocal,head);
    const int x=pos.x_pos+int(std::sin(travel)*256),z=pos.z_pos+int(std::cos(travel)*256);
    using GetFloor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    using GetHeight=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);
    int16_t room=*reinterpret_cast<const int16_t*>(item+{room});
    void* floor=reinterpret_cast<GetFloor>(g_boundBase+g_boundDll->getFloor)(x,g_lateJump.launchY-762,z,&room);
    const int height=floor ? reinterpret_cast<GetHeight>(g_boundBase+g_boundDll->getHeight)(floor,x,g_lateJump.launchY-762,z) : -32512;
    if(height==-32512 || height-g_lateJump.launchY < -384) return;
    g_lateJump.Turn(fallSpeed,speed);
    forward=int16_t(speed);fall=int16_t(fallSpeed);
    state=int16_t(leap);*reinterpret_cast<int16_t*>(item+off::item_goal_state)=int16_t(leap);
    clip=int16_t(next);*reinterpret_cast<int16_t*>(item+off::item_anim_number+2)=int16_t(std::min(first+g_lateJump.ticks,last));
    pos.y_rot=Angle(head);
    *Ptr<int16_t>(g_boundDll->lara+{turn})=0;
    *Ptr<int16_t>(g_boundDll->lara+{move})=Angle(travel);
    if(g_jumpBodyBlend.valid) g_jumpBodyBlend.mode=-1; // ease the pose across
    LogF("firstperson: upright jump turned into leap %d after %d ticks, speed %d",leap,g_lateJump.ticks,speed);
}}

'''
def common(g):
    lvl='AppFlag(drva::app_off::level)' if g==1 else 'AppState(drva::app_off::level)'
    return lvl
import re
for g,r in ((1,R1),(4,R4)):
    open(r+'src/LateJump.h','w',newline='\r\n' if b'\r\n' in open(r+'src/JumpLanding.h','rb').read() else '\n').write(H)
    skip=r+('src/JumpParity.inl' if g==1 else 'src/FirstPerson.cpp');fp=r+'src/FirstPerson.cpp'
    b=open(skip,'rb').read();crlf=b'\r\n' in b;t=b.decode().replace('\r\n','\n')
    i=t.index("    // Native compression keeps reading the stick, so third person can press\n");j=t.index("    // Compression normally rejects low ceilings",i)
    bits='uint32_t' if g==1 else 'uint64_t'
    t=t[:i]+f"""    const bool neutral=!(*Ptr<{bits}>(g_boundDll->input)&locomotion::Directions) &&
        (!g_haveManualInput || locomotion::Length(g_manualLocal)<=.0001f);
"""+t[j:]
    a="    if(takeoff>=0) launch(takeoff);\n}\n";assert t.count(a)==1
    t=t.replace(a,"    if(takeoff>=0) launch(takeoff);\n    if(takeoff==91 && neutral) g_lateJump.Arm(item,"+common(g)+",pos.y_pos);\n}\n\n"+code(g).rstrip('\n')+"\n")
    open(skip,'wb').write((t.replace('\n','\r\n') if crlf else t).encode())
    sub(fp,[("double g_bodyJumpTime = -1e9; // last Jump delivered by physically jumping\n",""),("    if(press) g_bodyJumpTime=TurnTime();\n",""),
     ('#include "JumpBodyBlend.h"\n','#include "JumpBodyBlend.h"\n#include "LateJump.h"\n'),
     ("firstperson::JumpLanding g_jumpLanding;\n","firstperson::JumpLanding g_jumpLanding;\nfirstperson::LateJump g_lateJump;\n"),
     ("    g_jumpLanding.Reset();g_landingDip.Reset();" if g==4 else "g_jumpBodyBlend.Reset();g_jumpLanding.Reset();","    g_lateJump.Reset();g_jumpLanding.Reset();g_landingDip.Reset();" if g==4 else "g_jumpBodyBlend.Reset();g_lateJump.Reset();g_jumpLanding.Reset();"),
     ("    jumpInput.Prepare();\n","    TurnUprightJump(item);\n    jumpInput.Prepare();\n")])
    sub(r+'TombRaiderVR.vcxproj',[('    <ClInclude Include="src\\JumpLanding.h" />\n','    <ClInclude Include="src\\JumpLanding.h" />\n    <ClInclude Include="src\\LateJump.h" />\n')])
    rd=open(r+'README.md','rb').read();c2=b'\r\n' in rd;s=rd.decode().replace('\r\n','\n')
    o="With LS already pushed, A takes off at once. With LS\n  centred, Lara waits the original game's brief preparation so you can still pick a\n  direction, then jumps upright."
    assert s.count(o)==1
    s=s.replace(o,"A takes off at once. Push LS within about a third of a\n  second after a straight-up jump and Lara glides into the forward, back or side\n  leap, landing where the normal leap would.")
    if g==4:
        o="Directional standing jumps still skip the preparatory crouch; an undirected\njump waits it out so a direction can still be chosen."
        assert s.count(o)==1;s=s.replace(o,"Stationary jumps still skip the preparatory crouch.")
    open(r+'README.md','wb').write((s.replace('\n','\r\n') if c2 else s).encode())
# tests: committed versions expect instant takeoff again; add the glide
subprocess.check_call(['git','checkout','--','tests/jump_port_selftest.h'],cwd=R1)
subprocess.check_call(['git','checkout','--','tools/landing_recovery_regression.inl'],cwd=R4)
GL='''int glideStep=0,glideCalls=0;
void* __cdecl GlideFloor(int32_t,int32_t y,int32_t,int16_t*) { ++glideCalls;Check(y==-762,"leap clearance is asked from takeoff height");return &glideStep; }
int32_t __cdecl GlideHeight(void*,int32_t,int32_t,int32_t) { return glideStep; }
'''
def test(g):
    if g==1:
        games,setup='int game:{1,2,3}','PortSetup(game,2,{},heading);'
        cmds,clip,st,fl='portCommands','Field<int16_t>(24)','Field<int16_t>(18)','(Field<uint16_t>(off::item_flags)&8)'
        P,F,run='Field<PHD_3DPOS>(off::item_pos)','Field<int16_t>','Detour_LaraAboveWater(item,nullptr);'
        rv=lambda f:f'uint32_t(reinterpret_cast<uint64_t>(&{f})-g_boundBase)'
        poll='''float x=stick.x,z=stick.z,turn=0;FirstPersonInput(x,z,turn,false,jump);
            axes[0]=int16_t(std::lround(x*32767));axes[1]=int16_t(std::lround(z*32767));axes[2]=axes[3]=0;
            *Ptr<uint32_t>(dll.input)=(jump ? 0x10u : 0u)|MovementAction({x,z},true);'''
        pre='auto* axes=Ptr<int16_t>(dll.analogInput);*Ptr<int16_t>(dll.lara+2)=int16_t(status);*Ptr<int16_t>(dll.lara+4)=1;'
        n='portAnimations'
    else:
        games,setup='int which:{0,1}','setup(which,true,false);Head(heading);pos.y_rot=Angle(heading);'
        cmds,clip,st,fl='instantCommands','clip','state','(flags&8)'
        P,run='pos','Detour_LaraAboveWater(itemMemory,nullptr);'
        rv=lambda f:f'rva(&{f})'
        poll='''float x=stick.x,y=stick.z,r=0;
            analogMemory[0]=int16_t(x*20000);analogMemory[1]=int16_t(y*20000);analogMemory[2]=analogMemory[3]=Angle(heading);
            FirstPersonInput(x,y,r,false,jump);actionInput=(jump?0x10:0)|(MovementAction(stick,true)&Directions);'''
        pre='*reinterpret_cast<int16_t*>(laraMemory+2)=int16_t(status);*reinterpret_cast<int16_t*>(laraMemory+4)=1;'
        n='instantAnimations'
    fld=(lambda o:f'Field<int16_t>({o})') if g==1 else (lambda o:f'*reinterpret_cast<int16_t*>(itemMemory+{o})')
    return f'''    // Jump first, LS afterwards: leave at once, then glide into the leap.
    for({games}) for(int status:{{0,4}}) for(int delay:{{1,2,5,10,11}}) for(bool tap:{{false,true}})
    for(Vec direction:{{Vec{{0,1}},Vec{{0,-1}},Vec{{-1,0}},Vec{{1,0}}}}) for(float heading:{{0.f,-2.9f}}) for(int step:{{0,-384,-385,1024}}) {{
        {setup}{pre}
        dll.getFloor={rv('GlideFloor')};dll.getHeight={rv('GlideHeight')};glideStep=step;glideCalls=0;
        const auto poll=[&](Vec stick,bool jump) {{
            {poll}
            {run}
        }};
        poll({{}},true);
        Check({clip}==28 && {fl} && {cmds}==1,"Jump leaves the ground on its own tick");
        for(int i=1;i<delay;++i) poll({{}},false);
        Check({clip}==28,"centred stick stays an upright jump");
        const int leap=direction.x<0?27:direction.x>0?26:direction.z<0?25:3;
        const int next=direction.x<0?79:direction.x>0?81:direction.z<0?75:77;
        const float yaw=MovementYaw(direction,heading);
        const auto along=[&]() {{ return {P}.x_pos*std::sin(yaw)+{P}.z_pos*std::cos(yaw); }};
        const float start=along();
        poll(direction,false);
        const bool glide=delay<=10 && step>=-384;
        Check(({clip}==next && {st}==leap)==glide && ({clip}==28)==!glide,"LS soon after takeoff leaps that way; too late or facing a wall stays upright");
        if(!glide) continue;
        Check(along()-start>48 && along()-start<75,"glide starts on the same tick, never faster than a running jump");
        // Follow to takeoff height and beyond, against the native -100/50 arc.
        int tick=delay+1,level=0;float at=0;int peak=0;
        while(tick<48) {{
            poll(tap ? Vec{{}} : direction,false);++tick;peak=std::min(peak,int({P}.y_pos));
            if(!level && {P}.y_pos>=0) {{ level=tick;at=along(); }}
            if(tick==47) {{
                const int y=-100*tick+3*tick*(tick+1);
                Check(std::fabs(along()-50.f*tick)<75 && std::abs({P}.y_pos-y)<60,"longer falls land where the native leap lands");
                Check({fld(34)}==50 && {fld(36)}==-100+6*tick,"native leap speeds resume below takeoff height");
            }}
        }}
        Check(level>=32 && level<=34 && std::fabs(at-50.f*level)<75,"level landing matches the native leap, tapped or held");
        Check(peak>=-953,"glide never rises above an upright jump");
        Check({cmds}==1 && {n}==48,"glide adds no takeoff or simulation tick");
    }}
    for({games}) for(int guard=0;guard<4;++guard) {{ // not our clean upright jump any more
        const float heading=0;const int status=0;{setup}{pre}
        dll.getFloor={rv('GlideFloor')};dll.getHeight={rv('GlideHeight')};glideStep=0;
        const auto poll=[&](Vec stick,bool jump) {{
            {poll}
            {run}
        }};
        poll({{}},true);poll({{}},false);
        if(guard==0) {fld(36)}=5;   // bumped the ceiling
        if(guard==1) {st}=10;       // caught a ledge
        if(guard==2) g_active=false; // third person
        if(guard==3) dll.getFloor=0;
        const int before={clip};poll({{0,1}},false);
        Check({clip}==before,"interrupted upright jumps are never redirected");
    }}
'''
sub(R1+'tests/jump_port_selftest.h',[("void TestJumpPort() {\n",GL+"void TestJumpPort() {\n"),
 ("    for(int game:{1,2,3}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {",test(1)+"    for(int game:{1,2,3}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {")])
p=R4+'tools/instant_jump_regression.inl'
subprocess.check_call(['git','checkout','--','tools/instant_jump_regression.inl'],cwd=R4)
sub(p,[("       (analogMemory[0] || analogMemory[1])) {","       true) { // atan2(0,0)+camTurn: a centred stick steers too"),
 ('#include "landing_recovery_regression.inl"\n',GL+'#include "landing_recovery_regression.inl"\n'),
 ("    for(int which:{0,1}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {",
"""    for(int which:{0,1}) for(float slack:{-.6f,.6f}) { // armed, body trailing the head
        setup(which,true,false);*reinterpret_cast<int16_t*>(laraMemory+2)=4;*reinterpret_cast<int16_t*>(laraMemory+4)=1;
        Head(0);pos.y_rot=Angle(slack);float x=0,y=0,r=0;FirstPersonInput(x,y,r,false,true);
        analogMemory[0]=analogMemory[1]=0;actionInput=0x10;Detour_LaraAboveWater(itemMemory,nullptr);
        Check(clip==28 && analogMemory[2]==Angle(0),"armed neutral jump goes straight up, not sideways");
    }
"""+test(4)+"    for(int which:{0,1}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {")])
