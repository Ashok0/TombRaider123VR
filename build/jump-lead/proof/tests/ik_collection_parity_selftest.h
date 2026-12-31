// October 11 TR4/5 fixes exercised through TR1-3's production palette hooks.
namespace {
void ReadyArmedIK(int game) {
    IKSetup(game);SetMotionHooks(true);
    dll.nextItemActive=210;dll.getSpheres=dll.findTargetPoint=dll.los=1;
    *tr::Ptr<int16_t>(dll.lara+2)=4;
    tr::testConfig.firstPersonUnarmedIK=false;
    Check(tr::MotionReady(),"armed IK is available independently of the unarmed option");
}
int parityBodyDraws=0,parityForearmDraws=0,parityHandDraws=0;
bool parityNativeModern=false;
void __cdecl ObserveProximityDraw(uint8_t*) {
    Check(bool(tr::testConfigFlags&2)==parityNativeModern,"proximity gate follows eye versus native shadow scope");
    tr::testConfigFlags|=0x80;
}
void __cdecl ObserveParityDraw(void* target,int32_t masked) {
    using namespace tr;
    Check(masked==1,"first-person draws honor scoped visibility");
    Detour_GetJoints(static_cast<uint8_t*>(target));
    uint32_t skin=0;
    const auto bits=Field<uint32_t>(off::item_mesh_bits);
    if(g_renderArm<0) {
        Check(FirstPersonBodySkin(skin)!=nullptr,"body and forearms use articulated palette");
        Check(FirstPersonNativeBodySkin()!=nullptr,"body and forearms retain jiggle source");
        if(bits==0x1200) ++parityForearmDraws;
        else { ++parityBodyDraws;Check((bits&0x6480u)==0x80u,"body retains torso but excludes head and separate hands"); }
    } else {
        ++parityHandDraws;
        Check(!FirstPersonBodySkin(skin) && g_renderWrist>=0,"gun pass retains rigid calibrated wrist palette");
    }
}
void TestCollectionIKParity() {
    using namespace tr;
    using namespace tr::motiongun;
    using namespace tr::firstperson;
    constexpr float rad=3.14159265358979323846f/180;
    // An analytic chain with a known rest relationship tests forearm roll,
    // including rotations beyond the previous clamp and native recoil roll.
    for(int side:{-1,1}) for(float nativeRoll:{-130.f,0.f,95.f}) {
        Frame bind[3]={{IdentityBasis(),{0,0,0}},{IdentityBasis(),{0,0,100}},
                       {RotationMatrix(AxisRotation({0,0,1},.4f)),{0,0,200}}};
        Frame arm[3]={bind[0],bind[1],bind[2]};
        arm[1].basis=RotationMatrix(AxisRotation({0,0,1},nativeRoll*rad));
        Frame previous{}; motiongun::Vec firstElbow{};
        for(int angle=-540;angle<=540;++angle) {
            Frame target{Multiply(RotationMatrix(AxisRotation({0,0,1},side*angle*rad)),bind[2].basis),bind[2].origin};
            Frame correction[3]{};
            Check(SolveTrackedArm(arm,target,{float(side),0,0},bind,correction),"tracked solver accepts unrestricted wrist roll");
            const auto lower=Multiply(correction[1],arm[1]);
            const auto expected=RotationMatrix(AxisRotation({0,0,1},side*angle*rad));
            // Rigid reach keeps a small elbow bend at full extension (about 1.8 degrees).
            Check(WristBasisError(lower.basis,expected)<.04f,"forearm roll retains rest relationship with rigid elbow bend");
            Check(WristBasisError(Multiply(correction[2],arm[2]).basis,target.basis)<.001f,"wrist remains exact");
            if(angle==-540) firstElbow=lower.origin;
            Check(Dot(Sub(lower.origin,firstElbow),Sub(lower.origin,firstElbow))<.001f,"wrist twist cannot move solved elbow");
            if(angle>-540) Check(WristBasisError(lower.basis,previous.basis)<.02f,"forearm has no discontinuity at roll seam");
            previous=lower;
        }
    }
    for(int game:{1,2,3}) {
        IKSetup(game);g_heading.base=.3f;testHeadYaw=.6f;
        g_groundEye.Reset();g_groundEye.Apply({0,0,0},.3f,{25,-700,90},.9f);
        const auto local=g_groundEye.local;
        const auto worldAnchor=locomotion::Rotate({local.x,local.z},g_heading.base);
        testHeadYaw=-.4f;testAllowRecenter=true;
        const int oldRecenter=testRecenterCalls;
        FirstPersonTrackingOriginChanged(1.f);
        testAllowRecenter=false;
        const auto afterAnchor=locomotion::Rotate({g_groundEye.local.x,g_groundEye.local.z},g_heading.base);
        Check(std::fabs(g_heading.World(testHeadYaw)-.9f)<.001f &&
              locomotion::Length(afterAnchor-worldAnchor)<.001f && g_groundEye.local.y==local.y,
              "System recenter preserves world heading and standing body anchor");
        Check(testRecenterCalls==oldRecenter+1,"origin callback captures shared neutral exactly once");
        testHeadYaw=0;
        for(int state:{2,12,56,80}) {
            IKSetup(game);Field<int16_t>(off::item_anim_state)=int16_t(state);
            testConfigFlags=3;testPoseAvailable=false;
            g_hCrouchDraw.m_trampoline=reinterpret_cast<void*>(&ObserveProximityDraw);
            parityNativeModern=false;Detour_CrouchDraw(item);
            Check(testConfigFlags==0x83,"proximity bypass retains modern controls after render even without tracking");
            *Ptr<int32_t>(dll.renderPass)=4;parityNativeModern=true;Detour_CrouchDraw(item);
        }
        IKSetup(game);Field<int16_t>(off::item_anim_state)=12;
        g_groundEye.Reset();g_groundEye.Apply({0,0,0},0,{0,-700,140},0);
        g_previousBody={};g_dragPrevious=g_dragCurrent=g_dragShown={};g_mountRootHeight.Reset();
        PHD_3DPOS impact{25,-540,80};UpdateLocomotion(impact);
        Check(impact.x_pos==0 && impact.z_pos==140 && impact.y_pos==-540 && g_groundEye.local.y==-700,
              "wall impact retains horizontal anchor and follows native neck height without recalibration");
        for(int armed:{0,1}) for(int angle:{-179,-120,-60,0,60,120,179}) {
            if(armed) ReadyArmedIK(game);else IKSetup(game);
            g_bodyVisualOffset={35,-20};g_bodyWallOffset={-70,-80};
            for(auto& pose:testControllerPose) {
                const auto basis=RotationMatrix(AxisRotation({0,0,1},angle*rad));
                for(int r=0;r<3;++r) for(int c=0;c<3;++c) pose.m[r][c]=basis.r[r][c];
            }
            g_bodySkinScope=true;Detour_GetJoints(item);
            uint32_t mask=0;const auto* render=FirstPersonBodySkin(mask);
            const auto* physics=FirstPersonNativeBodySkin();
            Check(render && physics,"armed and holstered palettes available during wall retraction");
            Check(std::fabs(physics[7*12+3]-(ikNative[7*12+3]-35))<.001f &&
                  std::fabs(physics[7*12+11]-(ikNative[7*12+11]-100))<.001f,
                  "jiggle torso follows rendered body wall retreat");
            for(int hand=0;hand<2;++hand) {
                Frame target{};Basis controller{};
                Check(BuildControllerWrist(hand,target,controller),"calibrated target available");
                const auto wrist=ReadRows(render+(hand ? 10 : 13)*12);
                target=ExpectedPublishedWrist(hand,target);
                const auto error=Sub(wrist.origin,target.origin);
                Check(Dot(error,error)<.01f && WristBasisError(wrist.basis,target.basis)<.001f,
                      "body wall retreat never shifts tracked wrist or clamps orientation");
                if(armed) {
                    const auto saved=wrist;
                    g_renderArm=hand;Detour_GetJoints(item);g_renderArm=-1;
                    const auto rigid=ReadRows(g_handSkinPalette+(hand ? 10 : 13)*12);
                    Check(Dot(Sub(saved.origin,rigid.origin),Sub(saved.origin,rigid.origin))<.01f &&
                          WristBasisError(saved.basis,rigid.basis)<.001f,"IK and rigid gun pass share exact wrist and pivot");
                }
            }
        }
        ReadyArmedIK(game);*Ptr<int16_t>(dll.lara+4)=game==3 ? 2 : 4;
        testMissingHand=0;
        Check(MotionReady(),"single gun requires only right controller");
        Detour_GetJoints(item);uint32_t singleMask=0;
        const auto* single=FirstPersonBodySkin(singleMask);
        Frame singleTarget{};Basis singleController{};
        Check(BuildControllerWrist(1,singleTarget,singleController),"right wrist target remains tracked");
        singleTarget=ExpectedPublishedWrist(1,singleTarget);
        const auto singleError=Sub(ReadRows(single+10*12).origin,singleTarget.origin);
        Check(Dot(singleError,singleError)<.01f && !std::memcmp(single+11*12,ikNative+11*12,3*12*sizeof(float)),
              "missing left tracking preserves authored left arm and connected right arm");
        ReadyArmedIK(game);
        g_hDrawCreatureHD.m_trampoline=reinterpret_cast<void*>(&ObserveParityDraw);
        parityBodyDraws=parityForearmDraws=parityHandDraws=0;
        Detour_DrawCreatureHD(item,0);
        Field<uint32_t>(off::item_mesh_bits)=0x3600;
        Detour_DrawCreatureHD(item,1);
        Check(parityBodyDraws==1 && parityForearmDraws==1 && parityHandDraws==2,
              "all collections draw body, weapon-mesh forearms and both tracked hands");
        Check(Field<uint32_t>(off::item_mesh_bits)==0x3600 && !g_bodySkinScope && g_renderArm==-1,
              "split render scopes restore mask and arm ownership");

        // Sparse HD attachment, nonidentity rest binds and duplicate helper.
        ReadyArmedIK(game);
        int mapping[16];float poses[16*12]{};
        for(int i=0;i<16;++i) {
            mapping[i]=i==15 ? 9 : (i==8 || i==11 || i==13 ? 0 : i);
            const Frame inverseBind{RotationMatrix(AxisRotation({0,1,0},.3f)),{8,-12,17}};
            WriteRows(inverseBind,poses+i*12);
            const auto native=ReadRows(ikNative+mapping[i]*12);
            WriteRows(Multiply(native,HdInverseBind(inverseBind)),Ptr<float>(dll.joints)+i*12);
        }
        std::memcpy(ikNative,Ptr<float>(dll.joints),sizeof(poses));
        auto* geom=Ptr<uint8_t>(dll.objects+off::object_geom);
        *reinterpret_cast<int*>(geom+28)=16;
        *reinterpret_cast<int**>(geom+48)=mapping;
        *reinterpret_cast<float**>(geom+72)=poses;
        g_bodySkinScope=true;Detour_GetJoints(item);
        uint32_t mask=0;const auto* sparse=FirstPersonBodySkin(mask);
        Frame wrist{},target{};Basis controller{};
        Check(ReadIKJoint(Ptr<uint8_t>(dll.objects),sparse,16,16,mapping,poses,10,wrist) &&
              BuildControllerWrist(1,target,controller),"sparse arm recovers missing shoulder and hand joints");
        target=ExpectedPublishedWrist(1,target);
        Check(Dot(Sub(wrist.origin,target.origin),Sub(wrist.origin,target.origin))<.01f &&
              WristBasisError(wrist.basis,target.basis)<.001f,"nonidentity HD bind preserves exact wrist target");
        Check(!std::memcmp(sparse+9*12,sparse+15*12,12*sizeof(float)),"duplicate forearm helpers share correction");

        for(int state=56;state<=61;++state) {
            IKSetup(game);Field<int16_t>(off::item_anim_state)=int16_t(state);
            testConfig.firstPersonJoint=14;testConfig.firstPersonAnchorX=0;
            testConfig.firstPersonAnchorY=0;testConfig.firstPersonAnchorZ=140;
            testConfig.firstPersonInteractionAnchorZ=0;
            PHD_3DPOS eye{};Check(Anchor(eye),"ladder anchor valid");
            Check(g_ladderTorsoOffset.z==(game==1 ? 0.f : -80.f),"80-unit ladder clearance excludes TR1 reused states");
            if(game!=1) ApplyBodyWallClearance(item,{0,-48});
            Check(g_bodyWallOffset.x==0 && g_bodyWallOffset.z==0,"ladder wall correction keeps native feet and grip frame");
            const auto before=ReadRows(ikNative+7*12);
            Detour_GetJoints(item);const auto* palette=FirstPersonBodySkin(mask);
            Check(palette && !std::memcmp(palette,ikNative,7*12*sizeof(float)),"ladder pelvis and leg animation remain authored");
            const auto chestShift=Sub(ReadRows(palette+7*12).origin,before.origin);
            Check(std::fabs(chestShift.x)<.001f && std::fabs(chestShift.y)<.001f &&
                  chestShift.z<=.001f && chestShift.z>=-128.001f && (game!=1 || Length(chestShift)<.001f),
                  "ladder torso uses reachable setback and excludes TR1 reused states");
            for(int first:{8,11}) {
                const auto shoulder=ReadRows(palette+first*12),elbow=ReadRows(palette+(first+1)*12),hand=ReadRows(palette+(first+2)*12);
                const auto a=ReadRows(ikNative+first*12),b=ReadRows(ikNative+(first+1)*12),c=ReadRows(ikNative+(first+2)*12);
                Check(Dot(Sub(hand.origin,c.origin),Sub(hand.origin,c.origin))<.01f && WristBasisError(hand.basis,c.basis)<.001f,
                      "ladder hand preserves native rung grip and rotation");
                const auto shift=chestShift;
                Check(Length(Sub(shoulder.origin,Add(a.origin,shift)))<.01f,
                      "ladder shoulders share the torso clearance and remain attached");
                const Frame native[3]={a,b,c},solved[3]={shoulder,elbow,hand};
                for(int segment=0;segment<2;++segment) {
                    Frame inverse{};Check(Inverse(native[segment],inverse),"native ladder arm is invertible");
                    Check(Length(Sub(Transform(solved[segment],Transform(inverse,native[segment+1].origin)),solved[segment+1].origin))<.01f,
                          "ladder elbow and wrist seams remain connected");
                    motiongun::Vec axis{},across{};
                    Unit(Sub(native[segment+1].origin,native[segment].origin),axis);
                    Unit(Cross(axis,std::fabs(axis.x)<.8f ? motiongun::Vec{1,0,0} : motiongun::Vec{0,1,0}),across);
                    const auto change=Multiply(solved[segment],inverse);
                    Check(std::fabs(Length(Transform(change.basis,across))-1.f)<.001f &&
                          std::fabs(Length(Transform(change.basis,Cross(axis,across)))-1.f)<.001f,
                          "ladder clearance preserves mesh thickness");
                    Check(std::fabs(Length(Sub(solved[segment+1].origin,solved[segment].origin))-
                                    Length(Sub(native[segment+1].origin,native[segment].origin)))<.02f,
                          "ladder clearance preserves each native arm segment length");
                }
            }
            *Ptr<int32_t>(dll.renderPass)=4;Detour_GetJoints(item);
            Check(!std::memcmp(Ptr<float>(dll.joints),ikNative,sizeof(ikNative)),"ladder shadow preserves entire native skeleton");
            Field<int16_t>(off::item_anim_state)=2;Anchor(eye);
            Check(g_ladderTorsoOffset.x==0 && g_ladderTorsoOffset.z==0,"leaving ladder clears clearance");
        }
    }
}
void TestFirstPersonControlMode() {
    using namespace tr;
    for(int game:{1,2,3}) for(int original:{0,2}) for(int graphics:{0,1}) {
        IKSetup(game);g_active=false;
        testConfigFlags=0x80|original|graphics;
        FirstPersonControlModeUpdate();
        Check(testConfigFlags==(0x80|original|graphics),"third-person control preference remains untouched");
        g_active=true;FirstPersonControlModeUpdate();
        Check(testConfigFlags==(0x82|graphics),"first person forces Modern Controls without changing graphics");
        // A settings write while active must not replace the saved third-person mode.
        testConfigFlags=0x40|graphics;FirstPersonControlModeUpdate();
        Check(testConfigFlags==(0x42|graphics),"Tank selection cannot remain active in first person");
        g_active=false;FirstPersonControlModeUpdate();
        Check(testConfigFlags==(0x40|original|graphics),"third person restores saved mode and preserves unrelated settings changes");
        testConfigFlags^=2;const int changed=testConfigFlags;
        FirstPersonControlModeUpdate();
        Check(testConfigFlags==changed,"later third-person preference changes are not overwritten");
        g_active=true;FirstPersonControlModeUpdate();
        testConfig.enabled=false;FirstPersonControlModeUpdate();
        Check(testConfigFlags==changed && !g_controlModeOwned,"disabling the mod releases the control-mode override");
    }
    IKSetup();testConfigFlags=1;g_runtimeInitialized=g_runtimeEnabled=true;
    FirstPersonControlModeUpdate();testAllowRecenter=true;
    FirstPersonToggle();testAllowRecenter=false;
    Check(testConfigFlags==1 && !g_controlModeOwned,"view chord restores Tank Controls immediately");
}
}
