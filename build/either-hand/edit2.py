exec(open('build/either-hand/edit.py').read().split("S='src/'")[0])
sub('src/FirstPerson.cpp',[("    return s.presses.consumed;\n}\nbool FirstPersonCrouched()","    // The holding hand's other button must not draw, fire or walk either.\n    return s.presses.consumed | (s.owner>=0 ? 5u<<(s.owner&1) : 0u);\n}\nbool FirstPersonCrouched()")])
T='tests/'
sub(T+'physical_switch_selftest.h',[
("        auto* palmBind=reinterpret_cast<float*>(leverObjects+192)+10*16;\n        for(int i=0;i<16;++i) palmBind[i]=i%5==0 ? 1.f : 0.f;\n        palmBind[12]=-69;palmBind[13]=-5;palmBind[14]=4;\n",
"""        for(int joint:{10,13}) {
            auto* palmBind=reinterpret_cast<float*>(leverObjects+192)+joint*16;
            for(int i=0;i<16;++i) palmBind[i]=i%5==0 ? 1.f : 0.f;
            palmBind[12]=joint==10 ? -69.f : 69.f;palmBind[13]=-5;palmBind[14]=4;
        }
        *reinterpret_cast<int16_t*>(leverObjects)=15;
        testHands[0]={};testHands[1]={};testHands[0].valid=testHands[1].valid=true;
        g_handInteraction={};g_interactHand=1;g_nativeIcons={};g_duckGrip=false;g_heightCrouch={};
"""),
("""        Check(!SwitchReach(leverItem,item,hand,distance,false),"non-idle clips cannot grab even with stale standing state");
        Field<int16_t>(24)=int16_t(idleAnimation);
""","""        Check(SwitchReach(leverItem,item,hand,distance,false),"any standing clip can grab");
        Field<int16_t>(24)=int16_t(idleAnimation);Field<int16_t>(18)=1;
        Check(!SwitchReach(leverItem,item,hand,distance,false),"walking cannot grab");
        Field<int16_t>(18)=2;
"""),
("!reach(-1100,0,-150) && !reach(1100,0,-150) && !reach(0,0,-1100)","!reach(-2000,0,-150) && !reach(2000,0,-150) && !reach(0,0,-2100)"),
("                Check(reach(0,0,-500),","                Check(reach(0,0,-1400) && reach(0,228,-150),\"larger reach: 1.4 m back, or half a step of floor height\");\n                Check(reach(0,0,-500),"),
("!reach(0,101,-150)","!reach(0,229,-150)"),
("            if(cancel==8) { testHands[0].trigger=.2f;grip(1);testHands[0].trigger=0; }\n","            if(cancel==8) { testHands[0].btnLower=testHands[0].btnUpper=true;grip(1);testHands[0].btnLower=testHands[0].btnUpper=false; }\n"),
("        testHands[1].trigger=0;\n        ResetPhysicalSwitch();g_switchDll=nullptr;","""        testHands[1].trigger=0;testHands[1].grip=0;testControllerOffset[1]={};grip(0);
        // Either hand, grip or trigger: grab, own only that hand's buttons, pull, commit.
        const auto both=[&](int side,int button,float value) {
            (button ? testHands[side].trigger : testHands[side].grip)=value;BuildState(pad,shifted,true,chord);
        };
        const auto silent=[&]() { return !pad.Gamepad.wButtons && !pad.Gamepad.bLeftTrigger && !pad.Gamepad.bRightTrigger; };
        for(int side:{0,1}) for(int button:{0,1}) for(float away:{0.f,.25f}) {
            std::memcpy(leverItem,idleLever,sizeof(leverItem));ResetPhysicalSwitch();g_handInteraction={};
            testMissingHand=1-side;testControllerOffset[side]={};
            Field<int16_t>(24)=77; // turning on the spot
            Field<PHD_3DPOS>(88)={0,0,-1300,0,0,0,0};
            motiongun::Vec at{};Check(SwitchHandAt(side,at),"either hand has a tracked palm");
            const auto place=[&](motiongun::Vec want) { const auto d=Sub(want,at);testControllerOffset[side]={d.x/1000,d.y/1000,d.z/1000}; };
            const auto start=Add(hand,{0,0,-1000*away});
            place(start);both(side,button,0);both(side,button,1);
            Check(g_switchGripClaimed && g_interactHand==side,"LG, RG, LT and RT each grab a lever");
            Check(silent(),"grabbing button never reaches the game");
            both(side,1-button,1);Check(g_switchGripClaimed && silent(),"the holding hand's other button is blocked too");both(side,1-button,0);
            Check(PhysicalInteractionHolds(side) && !PhysicalInteractionHolds(1-side),"only the grabbing hand is busy");
            motiongun::Frame held{firstperson::IdentityBasis(),{1,2,3}},other=held;const auto shown=Add(g_switchPreview.grip,{5,6,7});
            AttachPhysicalSwitchHand(side,held,shown);AttachPhysicalSwitchHand(1-side,other,shown);
            Check(SwitchLength(Sub(held.origin,other.origin))>1 && other.origin.x==1,"the grabbing hand alone is drawn on the lever");
            const int activationsNow=leverActivations;const auto offset=g_switchPreview.handOffset;
            for(int i=0;i<g_switchPreview.path.count && !g_switchCompleted;++i) {
                place(Sub(g_switchPreview.points[i],offset));AdvancePhysicalSwitch(item,nullptr,GetTickCount64());
                Check(g_switchGripClaimed,"a loose grab survives the whole pull");
            }
            Check(leverActivations==activationsNow+1 && g_switchCompleted && Field<int16_t>(24)==77,"either hand completes the native pull once");
            both(side,button,1);Check(silent(),"held button stays owned after completion");
            both(side,button,0);Check(!g_switchGripClaimed && !g_handInteraction.presses.consumed,"release returns the button");
            place(Add(hand,{2000,0,0}));both(side,button,1);
            Check(!g_switchGripClaimed && (button ? (side ? pad.Gamepad.bRightTrigger : pad.Gamepad.bLeftTrigger)==255 :
                (pad.Gamepad.wButtons&(side ? XB_X : XB_LEFT_SHOULDER))!=0),"away from objects every button keeps its normal binding");
            place(start);both(side,button,1);Check(!g_switchGripClaimed,"a button already held does not grab in passing");both(side,button,0);
        }
        // Beside a native Action icon with no physical handle, a squeeze is Action.
        *reinterpret_cast<Fn_SwitchCollision*>(object+64)=nullptr;
        for(int side:{0,1}) for(int button:{0,1}) {
            ResetPhysicalSwitch();g_handInteraction={};testMissingHand=1-side;testControllerOffset[side]={};
            motiongun::Vec palm{};Check(ButtonHandPoint(side,palm),"palm beside icon");
            const auto icon=[&](float sideways,float up) {
                g_nativeIcons.points[0]={int32_t(palm.x+sideways*1000),int32_t(palm.y-up*1000),int32_t(palm.z)};
                g_nativeIcons.count=1;g_nativeIcons.level=AppFlag(drva::app_off::level);g_nativeIcons.time=GetTickCount64(); };
            both(side,button,0);icon(.3f,0);both(side,button,1);
            Check(FirstPersonInteractAction() && silent(),"any squeeze beside an Action icon becomes Action alone");
            both(side,button,0);Check(!FirstPersonInteractAction(),"releasing ends Action");
            icon(.8f,0);both(side,button,1);Check(!FirstPersonInteractAction(),"distant icon leaves controls alone");both(side,button,0);
            icon(.3f,1.5f);both(side,button,1);Check(!FirstPersonInteractAction(),"standing still needs a hand at the icon");both(side,button,0);
            icon(.3f,0);g_nativeIcons.time-=1000;both(side,button,1);Check(!FirstPersonInteractAction(),"stale icon ignored");both(side,button,0);
            *Ptr<int16_t>(dll.lara+2)=1;icon(.3f,0);both(side,button,1);Check(!FirstPersonInteractAction(),"busy standing hands stay native");both(side,button,0);
            *Ptr<int16_t>(dll.lara+2)=0;
            if(game==3) for(int crouch:{71,80}) for(int busy:{0,1}) {
                *Ptr<int16_t>(dll.lara+40)=-1;
                Field<int16_t>(18)=Field<int16_t>(20)=int16_t(crouch);*Ptr<int16_t>(dll.lara+2)=int16_t(busy);
                icon(.5f,1.5f);both(side,button,1);
                Check(FirstPersonInteractAction() && silent(),"crouched hand below a pickup icon picks up with any button");both(side,button,0);
                icon(.8f,1.5f);both(side,button,1);Check(!FirstPersonInteractAction(),"crouched hand off to one side is not at the item");both(side,button,0);
                *Ptr<int16_t>(dll.lara+2)=0;Field<int16_t>(18)=Field<int16_t>(20)=2;
            } else if(game!=3) {
                g_heightCrouch.active=true;icon(.5f,1.f);both(side,button,1);
                Check(FirstPersonInteractAction(),"a real squat reaches down to TR1/2 pickups");both(side,button,0);g_heightCrouch={};
            }
            *reinterpret_cast<Fn_SwitchCollision*>(object+64)=FakeLeverCollision;leverSightBlocked=true;
            icon(.1f,0);both(side,button,1);Check(!FirstPersonInteractAction(),"missing a physical lever does not start its canned animation");
            both(side,button,0);leverSightBlocked=false;*reinterpret_cast<Fn_SwitchCollision*>(object+64)=nullptr;g_nativeIcons={};
        }
        testMissingHand=-1;
        // LG held to duck, then RG: Action without standing up (TR3).
        const auto dual=[&](int state) {
            testHands[0].grip=testHands[1].grip=0;BuildState(pad,shifted,true,chord);
            testHands[0].grip=1;BuildState(pad,shifted,true,chord);*Ptr<int16_t>(dll.lara+40)=-1;Field<int16_t>(18)=Field<int16_t>(20)=int16_t(state);
            testHands[1].grip=1;BuildState(pad,shifted,true,chord);BuildState(pad,shifted,true,chord);
            const auto buttons=pad.Gamepad.wButtons;Check(chord,"both grips are Action");
            testHands[0].grip=testHands[1].grip=0;BuildState(pad,shifted,true,chord);Field<int16_t>(18)=Field<int16_t>(20)=2;return int(buttons);
        };
        Check(dual(2)==0,"standing dual-grip Action still releases Duck");
        Check(dual(71)==(game==3 ? XB_LEFT_SHOULDER : 0) && dual(80)==(game==3 ? XB_LEFT_SHOULDER : 0),"crouched dual-grip Action keeps Duck held in TR3 only");
        *reinterpret_cast<Fn_SwitchCollision*>(object+64)=FakeLeverCollision;testControllerOffset[0]={};g_handInteraction={};g_interactHand=1;
        ResetPhysicalSwitch();g_switchDll=nullptr;"""),
])
sub(T+'button_touch_selftest.cpp',[
("        testControllerOffset[0]=testControllerOffset[1]={};testMissingHand=1-hand;","        testHands[0]={};testHands[1]={};testHands[0].valid=testHands[1].valid=true;g_handInteraction={};g_buttonSqueeze={};g_nativeIcons={};g_interactHand=1;\n        testControllerOffset[0]=testControllerOffset[1]={};testMissingHand=1-hand;"),
("const int before=leverActivations,left=testHapticShots[0],right=testHapticShots[1];","const int before=leverActivations,own=testHapticShots[hand],other=testHapticShots[1-hand];"),
("            Check(testHapticShots[0]==left && testHapticShots[1]-right==leverActivations-before,\n                \"each successful button press acknowledges exactly once on the right, regardless of touching hand\");",
 "            Check(testHapticShots[1-hand]==other && testHapticShots[hand]-own==leverActivations-before,\n                \"each successful button press buzzes exactly once, in the hand that pressed\");"),
("""        if(hand==1) {
            testHands[1].grip=testHands[1].trigger=1;
            BuildState(pad,shifted,true,chord);
            Check(!pad.Gamepad.bRightTrigger && !(pad.Gamepad.wButtons&(XB_X|XB_RIGHT_SHOULDER)) && !g_switchGripClaimed,
                "RG near button consumes RT and Walk without blocking touch");
            leverSightBlocked=true;BuildState(pad,shifted,true,chord);leverSightBlocked=false;
            Check(pad.Gamepad.bRightTrigger==255,"occluded button does not consume RT");
            *Ptr<int16_t>(dll.lara+2)=1;BuildState(pad,shifted,true,chord);*Ptr<int16_t>(dll.lara+2)=0;
            Check(pad.Gamepad.bRightTrigger==255,"armed shooting stays available near buttons");
            tick(outside);BuildState(pad,shifted,true,chord);
            Check(pad.Gamepad.bRightTrigger==255,"RT remains available away from the button face");
            testHands[1].grip=testHands[1].trigger=0;BuildState(pad,shifted,true,chord);
            ResetPhysicalButtons();tick(face.z);
        }
""","""        for(int button:{0,1}) {
            uint8_t oldLever[sizeof(leverItem)];std::memcpy(oldLever,leverItem,sizeof(oldLever));
            const auto squeeze=[&](float value) { (button ? testHands[hand].trigger : testHands[hand].grip)=value;BuildState(pad,shifted,true,chord); };
            const auto normal=[&]() { return button ? (hand ? pad.Gamepad.bRightTrigger : pad.Gamepad.bLeftTrigger)==255 :
                (pad.Gamepad.wButtons&(hand ? XB_X : XB_LEFT_SHOULDER))!=0; };
            ResetPhysicalButtons();tick(face.z-200);const int before=leverActivations;
            leverSightBlocked=true;squeeze(1);leverSightBlocked=false;Check(normal(),"occluded button does not consume a squeeze");squeeze(0);
            *Ptr<int16_t>(dll.lara+2)=4;squeeze(1);*Ptr<int16_t>(dll.lara+2)=0;Check(normal(),"armed shooting stays available near buttons");squeeze(0);
            tick(face.z-600);squeeze(1);Check(normal(),"buttons keep their binding away from the button face");squeeze(0);
            tick(face.z-200);squeeze(1);
            Check(!pad.Gamepad.wButtons && !pad.Gamepad.bLeftTrigger && !pad.Gamepad.bRightTrigger,"squeeze beside a button is consumed");
            now=GetTickCount64();tick(face.z-200);Check(leverActivations==before+1,"grip or trigger of either hand presses the button");
            tick(face.z-200);Check(leverActivations==before+1,"held squeeze presses once");squeeze(0);
            std::memcpy(leverItem,oldLever,sizeof(oldLever));leverActivations=0;
        }
        ResetPhysicalButtons();tick(face.z);
"""),
("""        if(hand==1) testHands[1].grip=testHands[1].trigger=1;
        tick(face.z);
        if(hand==1) {
            BuildState(pad,shifted,true,chord);
            Check(!pad.Gamepad.bRightTrigger,"RG+RT remains consumed at an activated button");
            testHands[1].grip=testHands[1].trigger=0;BuildState(pad,shifted,true,chord);
        }
""","        tick(face.z);\n"),
])
# vent regression, from TombRaider456VR tools/crouch_transition_test.cpp, for TR3
sub(T+'crouch_transition_test.cpp',[
("}\nint main() {\n","""uint32_t ventAction=0x40;
Vec ventBack{};float ventEdge=0;
void __cdecl VentAnimate(uint8_t*) {
    Field<int16_t>(18)=Field<int16_t>(20);
    auto& p=Field<PHD_3DPOS>(88);const int state=Field<int16_t>(18);
    const float speed=state==81 ? 12.f : state==86 ? -12.f : 0.f,yaw=Radians(*Ptr<int16_t>(dll.lara+254));
    p.x_pos+=int32_t(std::lround(std::sin(yaw)*speed));p.z_pos+=int32_t(std::lround(std::cos(yaw)*speed));
}
// Reproduces lara_col_all4s: state 80 needs Back, a drop BEHIND the body and
// the scheme's fire bit to hang, or it only crawls.
void __cdecl VentAboveWater(uint8_t* lara,void*) {
    const auto state=Field<int16_t>(18);auto& goal=Field<int16_t>(20);auto& p=Field<PHD_3DPOS>(88);
    const uint32_t input=*Ptr<uint32_t>(dll.input);
    const auto drop=[&](float ahead) {
        const float yaw=Radians(p.y_rot);
        return (p.x_pos+std::sin(yaw)*ahead)*ventBack.x+(p.z_pos+std::cos(yaw)*ahead)*ventBack.z>ventEdge;
    };
    if(state==88) { Detour_AnimateLara(lara);return; }
    if(state==81 && !(input&1)) goal=80;
    if(state==86 && !(input&2)) goal=80;
    *Ptr<int16_t>(dll.lara+254)=p.y_rot;
    Detour_AnimateLara(lara);
    const auto now=Field<int16_t>(18);
    if((now==86 && drop(-250)) || (now==81 && drop(250))) { goal=80;return; }
    if(now!=80) return;
    if(input&1) { if(!drop(256)) goal=81; }
    else if(input&2) {
        if(!drop(-300)) goal=86;
        else if(input&ventAction) goal=Field<int16_t>(18)=88;
    }
}
}
int main() {
"""),
("    std::printf(\"PASS: %d focused crouch-transition","""    // Vent ledge: LS back, then RT, must reach crawl-to-hang.
    const auto oldAnimate=g_hAnimateLara.m_trampoline,oldAbove=g_hLaraAboveWater.m_trampoline;
    for(bool modern:{false,true}) for(float side:{-.5f,0.f,.5f}) for(int hold:{0,1,2}) {
        const auto setup=[&](int state,int status) {
            TransitionSetup(state,0,status,modern);
            g_hAnimateLara.m_trampoline=reinterpret_cast<void*>(&VentAnimate);
            g_hLaraAboveWater.m_trampoline=reinterpret_cast<void*>(&VentAboveWater);
            Field<PHD_3DPOS>(88)=PHD_3DPOS{};
        };
        setup(80,1);ventAction=modern ? 0x2000000u : 0x40u;
        const float view=Wrap(g_heading.base+testHeadYaw);auto& pos=Field<PHD_3DPOS>(88);auto& state=Field<int16_t>(18);
        pos.y_rot=Angle(view);ventBack={-std::sin(view),-std::cos(view)};ventEdge=600;
        const auto stick=[&](float sx,float sz) { float x=sx,z=sz,turn=0;FirstPersonInput(x,z,turn,false,false); };
        float furthest=0;
        for(int tick=0;tick<120 && state!=88;++tick) {
            stick(side,-.8f);const bool rt=hold==1 || (hold==2 && tick>80);
            *Ptr<uint32_t>(dll.input)=0x20000000u|(rt ? ventAction : 0);
            Detour_LaraAboveWater(item,nullptr);
            furthest=std::max(furthest,pos.x_pos*ventBack.x+pos.z_pos*ventBack.z);
            Check(state==88 || std::fabs(Wrap(Radians(pos.y_rot)-view))<3.1415927f/4,"backing up keeps Lara facing the view");
        }
        Check(furthest>250,"LS back crawls feet first to the ledge");
        Check((state==88)==(hold!=0),"RT at the ledge starts crawl-to-hang, and only RT does");
        setup(86,1);ventEdge=1e9f;
        for(int tick=0;tick<10;++tick) { stick(0,.8f);*Ptr<uint32_t>(dll.input)=0x20000000u;Detour_LaraAboveWater(item,nullptr); }
        Check(state==81 && pos.x_pos*ventBack.x+pos.z_pos*ventBack.z<-20,"LS forward after backing up crawls forward");
        // Armed: the trigger belongs to the tracked gun, never to the ledge.
        setup(80,4);*Ptr<int16_t>(dll.lara+4)=*Ptr<int16_t>(dll.lara+6)=1;g_hLaraGun.m_installed=true;ventEdge=0;
        stick(0,-.8f);*Ptr<uint32_t>(dll.input)=0x20000000u|ventAction;
        Check(CrouchWeaponsEligible(item),"armed crawl fixture owns its tracked gun");
        Detour_LaraAboveWater(item,nullptr);
        Check(state!=88 && (*Ptr<uint32_t>(dll.input)&ventAction) && *Ptr<int16_t>(dll.lara+2)==4,"drawn guns keep the trigger while crawling");
        g_hLaraGun.m_installed=false;
    }
    g_hAnimateLara.m_trampoline=oldAnimate;g_hLaraAboveWater.m_trampoline=oldAbove;
    std::printf("PASS: %d focused crouch-transition"""),
])
