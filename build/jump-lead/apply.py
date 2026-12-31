import os
def sub(p,prs):
    b=open(p,'rb').read();crlf=b'\r\n' in b;t=b.decode('utf-8').replace('\r\n','\n')
    for a,c in prs:
        assert t.count(a)==1,(p,a[:80],t.count(a));t=t.replace(a,c)
    open(p,'wb').write((t.replace('\n','\r\n') if crlf else t).encode('utf-8'))
for g,p,last in (('123','src/JumpParity.inl',22),('456','src/FirstPerson.cpp',30)):
    r=f'C:/dev/TombRaider{g}VR/'
    bits='uint32_t' if g=='123' else 'uint64_t'
    a="    // Compression normally rejects low ceilings and unsupported ground before\n"
    sub(r+p,[(a,f"""    // Native compression keeps reading the stick, so third person can press
    // Jump first and choose the direction before takeoff. Launching at once with
    // a centred stick committed to an upright jump. Wait out those frames and
    // leap as soon as a direction arrives; a real-body jump cannot wait.
    const bool neutral=!(*Ptr<{bits}>(g_boundDll->input)&locomotion::Directions) &&
        (!g_haveManualInput || locomotion::Length(g_manualLocal)<=.0001f);
    const double sinceBodyJump=TurnTime()-g_bodyJumpTime;
    if(neutral && goal==15 && !(sinceBodyJump>=0 && sinceBodyJump<.5) &&
       (entering || frame<*reinterpret_cast<const int16_t*>(compression+{last}))) return;
"""+a)])
    sub(r+'src/FirstPerson.cpp',[
     ("bool g_jumpPressed = false;\n","bool g_jumpPressed = false;\ndouble g_bodyJumpTime = -1e9; // last Jump delivered by physically jumping\n"),
     ("TurnTime());\n    const int state=item ? *reinterpret_cast<const int16_t*>(item+off::item_anim_state) : -1;\n    if(j.detected)","TurnTime());\n    if(press) g_bodyJumpTime=TurnTime();\n    const int state=item ? *reinterpret_cast<const int16_t*>(item+off::item_anim_state) : -1;\n    if(j.detected)")])
R4='C:/dev/TombRaider456VR/';R1='C:/dev/TombRaider123VR/'
sub(R4+'src/FirstPerson.cpp',[
("    int16_t* axes=nullptr;\n    int16_t saved[2]{};\n    explicit DirectionalJumpAxesScope","    int16_t* axes=nullptr;\n    int16_t saved[4]{};\n    bool lockHeading=false;\n    explicit DirectionalJumpAxesScope"),
("        if(direction!=locomotion::Left && direction!=locomotion::Right && direction!=locomotion::Back) return;\n        const int status=*Ptr<int16_t>(g_boundDll->lara+2),weapon=CurrentMotionWeapon();\n        const bool armed=weapon!=8",
"""        if(direction==0) {
            // Armed STOP steers toward camTurn even from a centred stick, so
            // body-follow yaw slack would turn a neutral Jump into a side-jump.
            const auto input=*Ptr<uint64_t>(g_boundDll->input);
            const int preparing=*reinterpret_cast<const int16_t*>(item+off::item_anim_state);
            if((preparing!=15 && (preparing!=2 || !(input&0x10u))) || (input&locomotion::Directions)) return;
            lockHeading=true;
            axes=Ptr<int16_t>(g_boundDll->analogInput);
            for(int i=0;i<4;++i) saved[i]=axes[i];
            axes[0]=axes[1]=0;
            axes[2]=axes[3]=reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos)->y_rot;
            return;
        }
        if(direction!=locomotion::Left && direction!=locomotion::Right && direction!=locomotion::Back) return;
        const int status=*Ptr<int16_t>(g_boundDll->lara+2),weapon=CurrentMotionWeapon();
        const bool armed=weapon!=8"""),
("    ~DirectionalJumpAxesScope() { if(axes) { axes[0]=saved[0];axes[1]=saved[1]; } }\n",
"""    ~DirectionalJumpAxesScope() {
        if(!axes) return;
        axes[0]=saved[0];axes[1]=saved[1];
        if(lockHeading) { axes[2]=saved[2];axes[3]=saved[3]; }
    }
"""),
])
LEAD='''
    // Jump first, direction afterwards: any stick push during the native
    // compression picks the leap, as in third person.
'''
sub(R1+'tests/jump_port_selftest.h',[
("        Detour_LaraAboveWater(item,nullptr);\n        const auto& pos=Field<PHD_3DPOS>(off::item_pos);\n        Check(Field<int16_t>(off::item_anim_number)==(forward>0 ? 77 : 28),",
"""        Detour_LaraAboveWater(item,nullptr);
        const auto& pos=Field<PHD_3DPOS>(off::item_pos);
        if(forward==0) {
            Check(Field<int16_t>(24)==73 && portCommands==0,"centred stick waits in compression for a direction");
            for(int i=0;i<10;++i) {axes[2]=axes[3]=0;Detour_LaraAboveWater(item,nullptr);}
            Check(ticks==11 && collisions==11,"upright jump leaves no later than native compression");ticks=collisions=1;
        }
        Check(Field<int16_t>(off::item_anim_number)==(forward>0 ? 77 : 28),"""),
("        if(first) {\n            const int expected=direction.x<0?79",
"""        if(first && Length(direction)==0) {
            Check(Field<int16_t>(24)==73 && portCommands==0,"centred stick waits in compression for a direction");
            for(int i=0;i<10;++i) Detour_LaraAboveWater(item,nullptr);
            Check(Field<int16_t>(24)==28 && portCommands==1,"undirected jump leaves upright at the end of compression");
            ticks=collisions=portAnimations=1;
        } else if(first) {
            const int expected=direction.x<0?79"""),
("    for(int game:{1,2,3}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {",
LEAD+"""    for(int game:{1,2,3}) for(int status:{0,2,4}) for(int delay:{1,4,9}) for(bool held:{false,true})
    for(Vec direction:{Vec{0,1},Vec{0,-1},Vec{-1,0},Vec{1,0}}) for(float heading:{0.f,-2.9f}) {
        PortSetup(game,2,{},heading);*Ptr<int16_t>(dll.lara+2)=int16_t(status);*Ptr<int16_t>(dll.lara+4)=1;
        auto* axes=Ptr<int16_t>(dll.analogInput);
        const auto poll=[&](Vec stick,bool jump) {
            float x=stick.x,z=stick.z,turn=0;FirstPersonInput(x,z,turn,false,jump);
            axes[0]=int16_t(std::lround(x*32767));axes[1]=int16_t(std::lround(z*32767));
            *Ptr<uint32_t>(dll.input)=(jump ? 0x10u : 0u)|MovementAction({x,z},true);
            Detour_LaraAboveWater(item,nullptr);
        };
        poll({},true);for(int i=1;i<delay;++i) poll({},held);
        Check(Field<int16_t>(24)==73 && !portCommands,"Jump alone has not committed to an upright jump yet");
        poll(direction,held);
        const int expected=direction.x<0?79:direction.x>0?81:direction.z<0?75:77;
        Check(Field<int16_t>(24)==expected && portCommands==1,"LS pushed after Jump leaps that way at once, tapped or held, armed or not");
        const float yaw=MovementYaw(direction,heading);const auto& p=Field<PHD_3DPOS>(off::item_pos);
        Check(std::fabs(p.x_pos-std::sin(yaw)*50)<2 && std::fabs(p.z_pos-std::cos(yaw)*50)<2,"late direction launches relative to the headset");
        Check(ticks==delay+1 && portAnimations==delay+1,"late leap adds no simulation ticks");
    }
    for(int game:{1,2,3}) { // jumping for real: Lara leaves with the player
        PortSetup(game,2,{});g_bodyJumpTime=TurnTime();*Ptr<uint32_t>(dll.input)=0x10;
        Detour_LaraAboveWater(item,nullptr);g_bodyJumpTime=-1e9;
        Check(Field<int16_t>(24)==28 && portCommands==1,"physical jump is not delayed");
    }
    for(int game:{1,2,3}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {"""),
])
sub(R4+'tools/instant_jump_regression.inl',[
("       (analogMemory[0] || analogMemory[1])) {","       true) { // atan2(0,0)+camTurn: a centred stick steers too"),
("        if(first) {\n            Check((flags&8) && pos.y_pos<0 && clip==(direction==0?28:",
"""        if(first && direction==0) {
            Check(!(flags&8) && clip==73 && instantCommands==0,"centred stick waits in compression for a direction");
            for(int i=0;i<10;++i) Detour_LaraAboveWater(itemMemory,nullptr);
            Check((flags&8) && clip==28 && instantCommands==1,"undirected jump leaves upright at the end of compression");
            instantAnimations=instantCollisions=jumpTicks=1;
        } else if(first) {
            Check((flags&8) && pos.y_pos<0 && clip==(direction==0?28:"""),
("    for(int which:{0,1}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {",
LEAD+"""    for(int which:{0,1}) for(int status:{0,2,4}) for(int delay:{1,4,9}) for(bool held:{false,true})
    for(int direction:{1,2,4,8}) for(float slack:{0.f,.6f}) for(float heading:{0.f,-2.9f}) {
        setup(which,true,false);
        *reinterpret_cast<int16_t*>(laraMemory+2)=int16_t(status);*reinterpret_cast<int16_t*>(laraMemory+4)=1;
        Head(heading);pos.y_rot=Angle(heading+slack); // the body may trail the head
        const auto poll=[&](int bits,bool jump) {
            float x=bits==4?-1.f:bits==8?1.f:0.f,y=bits==1?1.f:bits==2?-1.f:0.f,r=0;
            analogMemory[0]=int16_t(x*20000);analogMemory[1]=int16_t(y*20000);analogMemory[2]=analogMemory[3]=Angle(heading);
            FirstPersonInput(x,y,r,false,jump);actionInput=uint64_t(bits)|(jump?0x10:0);
            Detour_LaraAboveWater(itemMemory,nullptr);
            Check(analogMemory[2]==Angle(heading),"jump heading scope restores camera input");
        };
        poll(0,true);for(int i=1;i<delay;++i) poll(0,held);
        Check(clip==73 && !instantCommands,"Jump alone has not committed to an upright jump yet");
        poll(direction,held);
        Check((flags&8) && clip==(direction==1?77:direction==2?75:direction==4?79:81) && instantCommands==1,
              "LS pushed after Jump leaps that way at once, tapped or held, armed or not");
        const float expected=heading+(direction==2 ? kPi : direction==4 ? -kPi/2 : direction==8 ? kPi/2 : 0);
        Check(std::fabs(pos.x_pos-std::sin(expected)*50)<2 && std::fabs(pos.z_pos-std::cos(expected)*50)<2,"late direction launches relative to the headset");
        Check(instantAnimations==delay+1,"late leap adds no simulation ticks");
    }
    for(int which:{0,1}) { // jumping for real: Lara leaves with the player
        setup(which,true,false);float x=0,y=0,r=0;FirstPersonInput(x,y,r,false,true);actionInput=0x10;
        analogMemory[0]=analogMemory[1]=0;g_bodyJumpTime=TurnTime();Detour_LaraAboveWater(itemMemory,nullptr);g_bodyJumpTime=-1e9;
        Check(clip==28 && instantCommands==1,"physical jump is not delayed");
    }
    for(int which:{0,1}) for(bool first:{false,true}) for(int stride:{0,10,11,21}) {"""),
])
sub(R1+'README.md',[("- **Responsive jumps.** There is no preparatory knee dip and ordinary landings\n  recover immediately.","- **Responsive jumps.** With LS already pushed, A takes off at once. With LS\n  centred, Lara waits the original game's brief preparation so you can still pick a\n  direction, then jumps upright. There is no knee dip and ordinary landings\n  recover immediately.")])
sub(R4+'README.md',[("- **Responsive jumps.** There is no preparatory crouch and only a short landing\n  recovery.","- **Responsive jumps.** With LS already pushed, A takes off at once. With LS\n  centred, Lara waits the original game's brief preparation so you can still pick a\n  direction, then jumps upright. There is no visible crouch and only a short landing\n  recovery."),
("Stationary jumps still skip the preparatory crouch.","Directional standing jumps still skip the preparatory crouch; an undirected\njump waits it out so a direction can still be chosen.")])
