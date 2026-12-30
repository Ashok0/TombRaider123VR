// Production lever hooks against independent native callbacks and fixed-point matrices.
alignas(16) uint8_t leverItem[3664]{},leverObjects[130*2304]{};
uint8_t* leverItems=leverItem;
int leverCount=1,leverActivations=0,leverTicks=0,leverControls=0,leverPositionCalls=0;
bool leverSightBlocked=false;
void* __cdecl FakeLeverFloor(int32_t,int32_t,int32_t,int16_t*) { return nullptr; }
int32_t __cdecl FakeLeverSight(ShotVector*,ShotVector*) { return !leverSightBlocked; }
int16_t leverBounds[6]={-64,64,-900,0,-32,32};
int16_t leverReach[12]={-220,220,-100,100,-512,0,-1820,1820,-5460,5460,-1820,1820};
firstperson::SwitchAnim leverAnimations[4]{},*leverAnims=leverAnimations;
firstperson::SwitchChange leverChanges[2]={{0,1,0},{1,1,1}},*leverChangePtr=leverChanges;
firstperson::SwitchRange leverRanges[2]={{0,1,2,2},{1,2,3,13}},*leverRangePtr=leverRanges;
int16_t leverCommands[]={4},*leverCommandPtr=leverCommands,dummyLeverFrames[16]{};
int32_t leverStack[48]{},*leverMatrixPtr=leverStack;
template<class T> T& LeverField(size_t offset) { return *reinterpret_cast<T*>(leverItem+offset); }
void __cdecl FakeLeverMatrices(uint8_t* target) {
    const int a=*reinterpret_cast<int16_t*>(target+24),f=*reinterpret_cast<int16_t*>(target+26);
    float progress=a==0 ? 0.f : a==1 ? 1.f : a==2 ? (f-2)/10.f : 1-(f-13)/10.f;
    float rows[24]{};
    motiongun::WriteRows({firstperson::IdentityBasis(),{}},rows);
    motiongun::WriteRows({firstperson::IdentityBasis(),{0,progress*200,std::sin(progress*3.14159265f)*50}},rows+12);
    auto* fixed=reinterpret_cast<int32_t*>(target+off::item_joints_cur);
    for(int i=0;i<24;++i) fixed[i]=int32_t(std::round(rows[i]*16384));
    *reinterpret_cast<int32_t*>(target+488)=123;
    leverMatrixPtr+=12; // The native function leaves a matrix stack push to its caller.
}
void __cdecl FakeLeverAnimate(uint8_t* target) {
    ++leverTicks;
    auto& a=*reinterpret_cast<int16_t*>(target+24);auto& f=*reinterpret_cast<int16_t*>(target+26);
    auto& state=*reinterpret_cast<int16_t*>(target+18);
    if(a==0) { a=2;f=2;state=0; }
    else if(a==1) { a=3;f=13;state=1; }
    else if(++f>leverAnimations[a].last) {
        f=leverAnimations[a].jumpFrame;a=leverAnimations[a].jump;
        *reinterpret_cast<uint16_t*>(target+484)=5;
    }
}
void __cdecl FakeLeverControl(int16_t index) {
    Check(index==0,"native lever control receives grabbed index");
    ++leverControls;LeverField<int16_t>(44)|=0x3e00;FakeLeverAnimate(leverItem);
}
int16_t* __cdecl FakeLeverBounds(uint8_t*) { return leverBounds; }
int32_t __cdecl FakeLeverPosition(const void* bounds,uint8_t* target,uint8_t* lara) {
    ++leverPositionCalls;
    if(!bounds) return 1;
    const auto& a=*reinterpret_cast<PHD_3DPOS*>(target+88);
    const auto& b=*reinterpret_cast<PHD_3DPOS*>(lara+88);
    const auto local=locomotion::Rotate({float(b.x_pos-a.x_pos),float(b.z_pos-a.z_pos)},-Radians(a.y_rot));
    const float p[3]={local.x,float(b.y_pos-a.y_pos),local.z};
    const auto* box=static_cast<const int16_t*>(bounds);
    for(int i=0;i<3;++i) if(p[i]<box[2*i] || p[i]>box[2*i+1]) return 0;
    return b.y_rot==a.y_rot;
}
void __cdecl FakeLeverCollision(int16_t index,uint8_t* lara,void*) {
    if(!(*Ptr<uint32_t>(dll.input)&0x40)) return;
    Check(*reinterpret_cast<int16_t*>(lara+24)==11 || *reinterpret_cast<int16_t*>(lara+24)==103,"commit accepts standing entry or idle loop");
    Check(index==0,"native switch receives selected index");
    const auto before=leverPositionCalls;
    Check(Detour_SwitchTestPosition(leverReach,leverItem,lara)==1 &&
          Detour_SwitchMovePosition(nullptr,leverItem,lara)==1,"commit satisfies native alignment");
    Check(before==leverPositionCalls,"commit bypasses native pose movement");
    ++leverActivations;LeverField<int16_t>(20)=1-LeverField<int16_t>(18);
    LeverField<uint16_t>(484)=3;FakeLeverAnimate(leverItem);
    std::memset(lara+18,41,10);std::memset(lara+88,42,40);
    std::memset(Ptr<uint8_t>(dll.lara+256),0,12);
    *Ptr<int16_t>(dll.lara+2)=1;*Ptr<int16_t>(dll.lara+58)=23;
    *Ptr<uint16_t>(dll.lara+60)&=~0x2000;
}
void TestPhysicalSwitch() {
    for(int i=0;i<4;++i) { leverAnimations[i]={};leverAnimations[i].frames=dummyLeverFrames;leverAnimations[i].interpolation=1; }
    leverAnimations[0].state=1;leverAnimations[0].changeCount=1;
    leverAnimations[1].first=leverAnimations[1].last=leverAnimations[1].jumpFrame=1;
    leverAnimations[1].jump=1;leverAnimations[1].changeCount=1;leverAnimations[1].changeIndex=1;
    leverAnimations[2].first=2;leverAnimations[2].last=12;leverAnimations[2].jump=1;
    leverAnimations[2].jumpFrame=1;leverAnimations[2].commandCount=1;
    leverAnimations[3].state=1;leverAnimations[3].first=13;leverAnimations[3].last=23;leverAnimations[3].commandCount=1;
    for(int game:{1,2,3}) for(int idleAnimation:{11,103}) for(int initial:{0,1}) {
        Reset(2,{},true);dll.module=game==1 ? L"tomb1.dll" : game==2 ? L"tomb2.dll" : L"tomb3.dll";
        // Resolve executable callbacks and globals through one synthetic image base.
        const auto base=reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
        const auto delta=uint32_t(reinterpret_cast<uint64_t>(module)-base);g_boundBase=base;
        for(auto* field:{&dll.laraItem,&dll.camera,&dll.analogInput,&dll.input,&dll.lara}) *field+=delta;
        const auto rva=[&](const void* p) { const auto n=reinterpret_cast<uint64_t>(p)-base;Check(n<0x100000000ull,"synthetic RVA fits");return uint32_t(n); };
        SwitchDll table{};table.items=rva(&leverItems);table.count=rva(&leverCount);
        table.collision=rva(reinterpret_cast<void*>(&FakeLeverCollision));
        dll.getFloor=rva(reinterpret_cast<void*>(&FakeLeverFloor));
        dll.los=rva(reinterpret_cast<void*>(&FakeLeverSight));
        table.bounds=rva(leverReach);table.getBounds=rva(reinterpret_cast<void*>(&FakeLeverBounds));
        table.animate=rva(reinterpret_cast<void*>(&FakeLeverAnimate));table.calcMatrices=rva(reinterpret_cast<void*>(&FakeLeverMatrices));
        table.control=rva(reinterpret_cast<void*>(&FakeLeverControl));
        table.changes=rva(&leverChangePtr);table.ranges=rva(&leverRangePtr);table.commands=rva(&leverCommandPtr);
        dll.anims=rva(&leverAnims);dll.objects=rva(leverObjects);dll.phdMxptr=rva(&leverMatrixPtr);
        for(int joint:{10,13}) {
            auto* palmBind=reinterpret_cast<float*>(leverObjects+192)+joint*16;
            for(int i=0;i<16;++i) palmBind[i]=i%5==0 ? 1.f : 0.f;
            palmBind[12]=joint==10 ? -69.f : 69.f;palmBind[13]=-5;palmBind[14]=4;
        }
        *reinterpret_cast<int16_t*>(leverObjects)=15;
        testHands[0]={};testHands[1]={};testHands[0].valid=testHands[1].valid=true;
        g_handInteraction={};g_interactHand=1;g_nativeIcons={};g_duckGrip=false;g_heightCrouch={};
        auto* object=leverObjects+WallSwitchObject()*off::object_stride;
        *reinterpret_cast<int16_t*>(object)=2;
        *reinterpret_cast<Fn_SwitchControl*>(object+24)=FakeLeverControl;
        *reinterpret_cast<Fn_SwitchCollision*>(object+64)=FakeLeverCollision;
        g_switchDll=&table;g_switchGrab={};g_switchCandidate={};g_switchPreview={};
        g_switchGripDown=g_switchGripClaimed=g_switchCompleted=false;
        g_hSwitchCollision.m_trampoline=reinterpret_cast<void*>(&FakeLeverCollision);
        g_hSwitchTestPosition.m_trampoline=g_hSwitchMovePosition.m_trampoline=reinterpret_cast<void*>(&FakeLeverPosition);
        Field<int16_t>(24)=int16_t(idleAnimation);Field<PHD_3DPOS>(88)={0,0,-150,0,0,0,0};
        g_scenePose={0,-700,-32,0,0,0,0};g_scenePoseValid=true;
        testControllerOffset[1]={};testConfigFlags=1;
        std::memset(leverItem,0,sizeof(leverItem));
        LeverField<int16_t>(16)=int16_t(WallSwitchObject());LeverField<int16_t>(18)=int16_t(initial);
        LeverField<int16_t>(24)=LeverField<int16_t>(26)=int16_t(1-initial);
        uint8_t idleLever[sizeof(leverItem)];std::memcpy(idleLever,leverItem,sizeof(leverItem));
        motiongun::Vec hand{};float distance=0;
        Check(PhysicalSwitchReady() && SwitchHand(hand),"lever has usable first-person tracking");
        motiongun::Frame tracked{};motiongun::Basis controller{};motiongun::Vec rawGrip{};
        Check(TrackedControllerWrist(1,tracked,controller,&rawGrip) &&
            SwitchLength(Sub(hand,motiongun::Transform(tracked,{-7,35,4})))<.001f,
            "grab detection uses the rendered palm with canonical inverse bind and calibration");
        Check(SwitchLength(Sub(hand,motiongun::Transform(tracked,rawGrip)))>100,
            "regression distinguishes visible palm from displaced controller origin");
        Check(SwitchReach(leverItem,item,hand,distance,false),"nearby hand reaches native wall lever");
        Field<int16_t>(24)=12;
        Check(SwitchReach(leverItem,item,hand,distance,false),"any standing clip can grab");
        Field<int16_t>(24)=int16_t(idleAnimation);Field<int16_t>(18)=1;
        Check(!SwitchReach(leverItem,item,hand,distance,false),"walking cannot grab");
        Field<int16_t>(18)=2;
        Check(!SwitchReach(leverItem,item,Add(hand,{1000,0,0}),distance,false),"distant hand cannot grab");
        // Hand reach must work outside the native Action-icon zone in either
        // control scheme, without permitting remote or backside grabs.
        const auto savedBody=Field<PHD_3DPOS>(88);
        const auto savedTarget=LeverField<PHD_3DPOS>(88);
        int16_t savedReach[12];std::memcpy(savedReach,leverReach,sizeof(savedReach));
        for(int yaw:{0,0x4000,0x8000,0xc000}) {
            LeverField<PHD_3DPOS>(88)={100,0,200,0,int16_t(yaw),0,0};
            const auto world=[&](float x,float y,float z) {
                const auto rotated=locomotion::Rotate({x,z},Radians(int16_t(yaw)));
                return motiongun::Vec{100+rotated.x,y,200+rotated.z};
            };
            const auto nearHand=world(0,-700,-32);
            for(int width:{20,440}) {
                leverReach[0]=int16_t(-width);leverReach[1]=int16_t(width);
                const auto reach=[&](float x,float y,float z) {
                    const auto p=world(x,y,z);
                    auto& body=Field<PHD_3DPOS>(88);
                    body.x_pos=int32_t(std::round(p.x));body.y_pos=int32_t(std::round(p.y));body.z_pos=int32_t(std::round(p.z));
                    return SwitchReach(leverItem,item,nearHand,distance,false);
                };
                Check(reach(-450,0,-500) && reach(450,0,-500),"hand reaches lever outside native lateral and depth prompt zone");
                Check(!FakeLeverPosition(leverReach,leverItem,item),"native Action reach rejects the same off-centre body pose");
                Check(!reach(-2000,0,-150) && !reach(2000,0,-150) && !reach(0,0,-2100),"remote body cannot grab a lever");
                Check(reach(0,0,-1400) && reach(0,228,-150),"larger reach: 1.4 m back, or half a step of floor height");
                Check(reach(0,0,-500),"standing back from prompt zone still permits hand contact");
                Check(!reach(0,229,-150) && !reach(0,0,100),"native vertical reach and backside rejection remain enforced");
                Check(leverReach[0]==-width && leverReach[1]==width && leverReach[4]==savedReach[4],"physical reach never rewrites native Action bounds");
            }
        }
        std::memcpy(leverReach,savedReach,sizeof(savedReach));
        Field<PHD_3DPOS>(88)=savedBody;LeverField<PHD_3DPOS>(88)=savedTarget;
        Field<PHD_3DPOS>(88).z_pos=100;
        Check(!SwitchReach(leverItem,item,hand,distance,false),"cannot grab through backside");
        Field<PHD_3DPOS>(88).x_pos=450;Field<PHD_3DPOS>(88).z_pos=-500;Field<PHD_3DPOS>(88).y_rot=Angle(1.2f);
        Check(SwitchReach(leverItem,item,hand,distance,false),"hand replaces Lara facing without moving body");
        --LeverField<int16_t>(16);
        Check(!SwitchReach(leverItem,item,hand,distance,false),"special switches remain native");
        ++LeverField<int16_t>(16);
        XState pad{};bool shifted=false,chord=false;
        leverSightBlocked=true;
        Check(FindPhysicalSwitch(item,hand,GetTickCount64()).index<0,"direct grab rejects blocked line of sight");
        leverSightBlocked=false;
        *reinterpret_cast<Fn_SwitchCollision*>(object+64)=nullptr;
        Check(FindPhysicalSwitch(item,hand,GetTickCount64()).index<0,"direct grab requires ordinary wall-switch handler");
        *reinterpret_cast<Fn_SwitchCollision*>(object+64)=FakeLeverCollision;
        auto grip=[&](float amount,bool gameplay=true) { testHands[1].grip=amount;BuildState(pad,shifted,gameplay,chord); };
        auto grab=[&]() { testControllerOffset[1]={};grip(0);g_switchCandidate={};grip(1);Check(g_switchPreview.active,"fresh grip finds lever without collision candidate or Action icon"); };
        auto move=[&](int pose) { auto d=Sub(Sub(g_switchPreview.points[pose],g_switchPreview.handOffset),hand);testControllerOffset[1]={d.x/1000,d.y/1000,d.z/1000};AdvancePhysicalSwitch(item,nullptr,GetTickCount64()); };
        testHands[1].trigger=1;
        grab();Check(!(pad.Gamepad.wButtons&(XB_X|XB_RIGHT_SHOULDER)),"grab consumes Walk and pitch modifier");
        Check(g_switchGripClaimed && !pad.Gamepad.bRightTrigger,"RG acquires lever with RT already held and consumes shooting");
        testHands[1].trigger=0;grip(1);testHands[1].trigger=1;grip(1);
        Check(g_switchPreview.active && !pad.Gamepad.bRightTrigger,"pressing RT during an RG grab retains it");
        testHands[1].trigger=0;
        Check(g_switchPreview.path.count==13 && leverMatrixPtr==leverStack,"pose sampling preserves native matrix stack");
        const int ticksBefore=leverTicks,controlsBefore=leverControls;
        move(6);Check(g_switchPreview.selected==6 && !g_switchCompleted && leverTicks==ticksBefore,"half pull has no native commands");
        const auto frame=LeverField<int16_t>(26);
        for(int i=0;i<6;++i) Detour_PhysicalSwitchCollision(0,item,nullptr);
        Check(LeverField<int16_t>(26)==frame,"stationary hand holds lever stationary");
        const auto onArc=testControllerOffset[1];
        testControllerOffset[1].x+=.3f;AdvancePhysicalSwitch(item,nullptr,GetTickCount64());
        Check(g_switchPreview.active && g_switchPreview.attached && LeverField<int16_t>(26)==frame,
            "off-arc wobble pauses travel without dropping a held lever");
        testControllerOffset[1]=onArc;move(5);
        Check(g_switchPreview.active && g_switchPreview.selected==5,"returning to arc resumes without a grip edge");
        testMissingHand=1;AdvancePhysicalSwitch(item,nullptr,g_switchPreview.lastTime+100);testMissingHand=-1;
        Check(g_switchPreview.active && g_switchGripClaimed,"brief hand occlusion keeps the grab");
        const auto beforeStall=LeverField<int16_t>(26);
        const uint64_t afterStall=g_switchPreview.lastTime+500;
        Check(UpdatePhysicalSwitchGrip(true,true,afterStall),"input poll after simulation stall retains grip");
        AdvancePhysicalSwitch(item,nullptr,afterStall);
        Check(g_switchPreview.active && LeverField<int16_t>(26)==beforeStall,"stall recovery does not jump or detach");
        g_switchPreview.lastTime=GetTickCount64();move(6);
        // A narrow resting bound must not reject the middle of an authored
        // lift whose handle swings forward beyond that bound.
        const int16_t oldBack=leverBounds[4],oldFront=leverBounds[5];
        leverBounds[4]=int16_t(std::floor(hand.z)-10);leverBounds[5]=int16_t(std::floor(hand.z));
        motiongun::Vec movingHand{};SwitchHand(movingHand);
        Check(movingHand.z>leverBounds[5]+16 && SwitchReach(leverItem,item,movingHand,distance,true),
            "held arc stays reachable beyond the resting hand plane in both pull directions");
        move(7);Check(g_switchPreview.active && g_switchPreview.selected==7,"authored motion outside resting bounds continues");
        leverBounds[4]=oldBack;leverBounds[5]=oldFront;
        motiongun::Frame wrist{firstperson::IdentityBasis(),{20,30,40}};
        AttachPhysicalSwitchHand(1,wrist,Add(g_switchPreview.grip,{5,6,7}));
        Check(SwitchLength(Sub(motiongun::Transform(wrist,{-7,35,4}),g_switchPreview.grip))<.001f,"visible palm attaches to displayed lever");
        move(3);Check(g_switchPreview.selected==3,"reversing hand reverses lever");
        const auto partial=LeverField<int16_t>(26);
        grip(0);Check(!g_switchPreview.active && LeverField<int16_t>(26)==partial && leverTicks==ticksBefore && g_parkedSwitches.size()==1,"early release retains pose without activation");
        Field<int16_t>(18)=1;grip(0);Detour_PhysicalSwitchCollision(0,item,nullptr);
        Check(LeverField<int16_t>(26)==partial,"walking after release retains wall-switch progress");
        Field<int16_t>(18)=2;
        testControllerOffset[1].x+=.075f;grip(1);AdvancePhysicalSwitch(item,nullptr,GetTickCount64());
        Check(g_switchPreview.selected==3 && g_parkedSwitches.empty(),"off-centre regrab resumes without moving or rewinding");
        grip(0);PrepareParkedSwitchForNative(0);
        Check(!std::memcmp(idleLever,leverItem,sizeof(leverItem)) && g_parkedSwitches.empty(),"native Action takeover restores both original palettes and animation");
        grab();move(3);grip(0);
        const auto parked=g_parkedSwitches.front();
        ++LeverField<int16_t>(26);RestoreParkedSwitches();
        Check(LeverField<int16_t>(26)==partial+1,"cache cleanup never overwrites a script-modified pose");
        LeverField<int16_t>(26)=partial;g_parkedSwitches.push_back(parked);
        ResetPhysicalSwitch();Check(!std::memcmp(idleLever,leverItem,sizeof(leverItem)),"explicit reset restores retained switches");
        for(int cancel:{0,2,3,4,5,6,7,8,10,11,13}) {
            grab();move(4);
            const auto held=LeverField<int16_t>(26);
            if(cancel==0) { testMissingHand=1;AdvancePhysicalSwitch(item,nullptr,g_switchPreview.lastTime+751);testMissingHand=-1; }
            if(cancel==2) grip(1,false);
            if(cancel==3) { testHands[0].grip=1;grip(1);Check(chord,"both grips retain Action");testHands[0].grip=0; }
            if(cancel==4) { testHands[0].btnUpper=true;grip(1);testHands[0].btnUpper=false; }
            if(cancel==5) { testControllerOffset[1].x+=.8f;Detour_PhysicalSwitchCollision(0,item,nullptr); }
            if(cancel==6) ResetPhysicalSwitch();
            if(cancel==7) { g_active=false;grip(1);g_active=true; }
            if(cancel==8) { testHands[0].btnLower=testHands[0].btnUpper=true;grip(1);testHands[0].btnLower=testHands[0].btnUpper=false; }
            if(cancel==10) { testHands[0].btnLower=true;grip(1);testHands[0].btnLower=false; }
            if(cancel==11) { testHands[0].stickClick=testHands[1].stickClick=true;grip(1);testHands[0].stickClick=testHands[1].stickClick=false; }
            if(cancel==13) { Field<int16_t>(18)=1;AdvancePhysicalSwitch(item,nullptr,GetTickCount64());Field<int16_t>(18)=2; }
            Check(!g_switchPreview.active && !g_switchPreview.attached && leverTicks==ticksBefore,"tracking, timeout, menus and chords cancel safely");
            if(cancel!=6 && cancel!=7) Check(LeverField<int16_t>(26)==held && g_parkedSwitches.size()==1,"off-arc pull, motion or input loss retains partial pose until regrab");
        }
        grab();uint8_t savedItem[sizeof(item)],savedLara[432];
        std::memset(Ptr<uint8_t>(dll.lara+256),0x17,12);
        *Ptr<uint16_t>(dll.lara+60)=0x1040;
        std::memcpy(savedItem,item,sizeof(item));std::memcpy(savedLara,Ptr<uint8_t>(dll.lara),432);
        *Ptr<uint32_t>(dll.input)=0x800;*Ptr<uint32_t>(dll.input+4)=0xdeadbeef;
        const int activations=leverActivations;move(g_switchPreview.path.count-1);
        Check(g_switchCompleted && leverActivations==activations+1 && LeverField<int16_t>(20)==1-initial,"end stop activates opposite state once");
        Check((LeverField<uint16_t>(484)&6)==4 && leverTicks==ticksBefore+12 && leverControls==controlsBefore+1,"native completion and timer initialization run once");
        Check(!std::memcmp(savedItem,item,sizeof(item)) && !std::memcmp(savedLara,Ptr<uint8_t>(dll.lara),432),"commit preserves Lara position, animation, flags and head angles");
        Check(*Ptr<uint32_t>(dll.input)==0x800 && *Ptr<uint32_t>(dll.input+4)==0xdeadbeef && Gate(),"32-bit input and first-person view preserved");
        *Ptr<uint32_t>(dll.input)=0;Detour_PhysicalSwitchCollision(0,item,nullptr);
        Check(leverActivations==activations+1 && UpdatePhysicalSwitchGrip(true,true,GetTickCount64()+1000),"completed grip cannot repeat or turn into Walk");
        grip(0);g_switchCandidate={};testHands[1].trigger=1;grip(1);
        Check((pad.Gamepad.wButtons&XB_X)!=0 && pad.Gamepad.bRightTrigger==255,"away from usable levers RG Walk and RT remain available");
        testHands[1].trigger=0;testHands[1].grip=0;testControllerOffset[1]={};grip(0);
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
            { float q=0;motiongun::Vec h{};SwitchHand(h);if(!g_switchGripClaimed) std::printf("DBG g%d side%d b%d away%.2f reach%d ready%d cand%d idx=%d hand %.0f %.0f %.0f want %.0f %.0f %.0f state %d box %d %d\n",game,side,button,away,(int)SwitchReach(leverItem,item,h,q,false),(int)PhysicalSwitchReady(),g_switchCandidate.index,g_interactHand,h.x,h.y,h.z,start.x,start.y,start.z,(int)LeverField<int16_t>(18),leverBounds[4],leverBounds[5]); }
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
        ResetPhysicalSwitch();g_switchDll=nullptr;testHands[1].grip=0;testControllerOffset[1]={};
        g_hSwitchCollision.m_trampoline=g_hSwitchTestPosition.m_trampoline=g_hSwitchMovePosition.m_trampoline=nullptr;
    }
}
