#include <intrin.h>
static const void* portSceneCaller=nullptr;
#define _ReturnAddress() portSceneCaller
#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main
#undef _ReturnAddress
void __cdecl PortNativeCamera(tr::PHD_3DPOS*) {}
void __cdecl PortOpenRoom(tr::RoomCollision* c,int32_t,int32_t,int32_t,int16_t,int32_t) {
    for(int i=0;i<6;++i) {c->floorSamples[i*3]=0;c->floorSamples[i*3+1]=-2000;}
}
int main() {
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    setvbuf(stdout,nullptr,_IONBF,0);
    using namespace tr;using namespace tr::motiongun;using namespace tr::firstperson;
    for(int game:{1,2,3}) for(int count:{15,32}) for(bool armed:{false,true}) for(int hz:{60,90,120}) {
        BodyRig(game,armed);testConfig.firstPersonFullBodyIK=true;testConfig.firstPersonBodyScale=1;
        testConfig.firstPersonBodyForwardCm=0;testConfig.firstPersonMovementStabilization=true;
        g_bodySkinScope=true;g_pistolBodyScope=armed;Field<uint32_t>(off::item_mesh_bits)=0x3fff;
        ResetBodyFollower();
        auto* obj=Ptr<uint8_t>(dll.objects);auto* geom=obj+off::object_geom;
        Frame native[15]{},bind[32]{},inverse[32]{};
        int mapping[32]{};float poses[32*12]{};
        for(int j=0;j<15;++j) Check(ReadIKJoint(obj,ikNative,15,0,nullptr,nullptr,j,native[j]),"reach fixture reads native skeleton");
        for(int i=0;i<count;++i) {
            const int j=mapping[i]=count==15?i:(i*7)%15;
            Check(ReadIKBind(obj,15,0,nullptr,nullptr,j,bind[i]) && Inverse(bind[i],inverse[i]),"reach fixture recovers model bind");
            auto raw=inverse[i];for(int r=0;r<3;++r) {raw.basis.r[r][1]=inverse[i].basis.r[r][2];raw.basis.r[r][2]=-inverse[i].basis.r[r][1];}
            WriteRows(raw,poses+i*12);WriteRows(Multiply(native[j],inverse[i]),ikNative+i*12);
        }
        if(count>15) {
            *reinterpret_cast<int*>(geom+28)=count;*reinterpret_cast<int**>(geom+48)=mapping;
            *reinterpret_cast<float**>(geom+72)=poses;
        }
        trackingtest::Clock clock;
        testConfig.firstPersonRoomscaleMove=true;
        testConfig.firstPersonBodyFollowsHead=true;
        g_haveManualInput=false;g_shifted=false;g_heading.base=0;
        g_groundEye.valid=true;g_groundEye.local={0,-850,0};g_groundEye.bodyLocal={};
        testVR.m_poseValid=true;
        Frame settled[15]{};bool steps=false;
        const auto scene=g_scenePose;
        for(int n=0;n<hz*6;++n) {
            clock.Advance(1./hz);++testVR.m_poseSerial;
            const float distance=std::clamp((n-hz)/float(hz),0.f,3.f)*.25f;
            testViewRight=0;testViewForward=distance;
            testVR.m_rawHeadPose={{{1,0,0,0},{0,1,0,1.7f},{0,0,1,-distance}}};
            for(int hand=0;hand<2;++hand) {
                auto& h=testControllerPose[hand];h=testVR.m_rawHeadPose;
                h.m[0][3]=hand?.18f:-.18f;h.m[1][3]-=.45f;h.m[2][3]-=.3f;
                testControllerOffset[hand]={h.m[0][3],.45f,distance+.3f};
            }
            Detour_GetJoints(item);uint32_t mask=0;const float* palette=FirstPersonBodySkin(mask);
            Check(palette!=nullptr,"roomscale draw publishes complete body");
            Frame posed[15]{};
            for(int j=0;j<15;++j) Check(ReadIKJoint(obj,palette,count,count>15?count:0,
                count>15?mapping:nullptr,count>15?poses:nullptr,j,posed[j]),"roomscale palette joint remains valid");
            if(n>hz*2 && n<hz*4 && n%(hz/4)==0) {
                Check(g_bodyFollower.stepWeight>.1f,"accepted physical walking drives leg phase");
                float saved[384]{};std::memcpy(saved,palette,count*12*sizeof(float));
                testConfig.firstPersonRoomscaleMove=false;Detour_GetJoints(item);palette=FirstPersonBodySkin(mask);
                for(int i=0;i<count;++i) for(int k=0;k<12;++k) {
                    const float change=std::fabs(saved[i*12+k]-palette[i*12+k]);
                    if(mapping[i]==0 || mapping[i]>=7) Check(change<.02f,"foot motion cannot tilt or lower pelvis, chest or arms");
                    else steps|=change>.1f;
                }
                testConfig.firstPersonRoomscaleMove=true;
                const auto render=g_controllerBodyAnchor.renderOffset;
                g_controllerBodyAnchor.renderOffset.x+=.25f;g_controllerBodyAnchor.renderOffset.z-=.1f;
                Detour_GetJoints(item);palette=FirstPersonBodySkin(mask);Frame hip{};
                ReadIKJoint(obj,palette,count,count>15?count:0,count>15?mapping:nullptr,count>15?poses:nullptr,0,hip);
                Check(std::fabs(hip.origin.y-posed[0].origin.y)<.01f,"horizontal turn centering preserves body height");
                g_controllerBodyAnchor.renderOffset=render;
            }
            Check(!std::memcmp(&scene,&g_scenePose,sizeof(scene)),"rendered walking cannot move camera");
            if(n==hz*5) std::memcpy(settled,posed,sizeof(settled));
            if(n>hz*5) for(int foot:{3,6}) Check(std::fabs(posed[foot].origin.y-settled[foot].origin.y)<1.f,"physical stop settles both feet");
        }
        Check(steps,"production foot overlay changes the legs");
        Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=3;
        Field<uint16_t>(off::item_flags)=8;clock.Advance(1./hz);++testVR.m_poseSerial;Detour_GetJoints(item);
        Check(g_jumpBodyBlend.valid && g_jumpBodyBlend.mode==1 && g_jumpBodyBlend.blending,"takeoff enters the body animation blend");
        clock.Advance(.20);++testVR.m_poseSerial;Detour_GetJoints(item);
        Check(!g_jumpBodyBlend.blending,"native airborne animation owns body after blend duration");
        Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=2;
        Field<uint16_t>(off::item_flags)=0;clock.Advance(1./hz);++testVR.m_poseSerial;Detour_GetJoints(item);
        Check(g_jumpBodyBlend.mode==0 && g_jumpBodyBlend.blending,"touchdown blends back to live IK");
        clock.Advance(.20);++testVR.m_poseSerial;Detour_GetJoints(item);
        Check(!g_jumpBodyBlend.blending,"standing IK resumes after touchdown blend");
    }
    // Button crouch is native to TR3. Verify the rendered rise and IK share
    // one height, including the stationary-controller case that exposed necks.
    for(bool armed:{false,true}) {
        BodyRig(3,armed);testConfig.firstPersonFullBodyIK=true;testConfig.firstPersonBodyScale=1;
        testConfig.firstPersonMovementStabilization=true;testConfig.firstPersonRoomscaleMove=false;
        testConfig.firstPersonBodyForwardCm=0;g_haveManualInput=false;g_heading.base=0;
        g_bodySkinScope=true;g_pistolBodyScope=armed;Field<uint32_t>(off::item_mesh_bits)=0x3fff;
        ResetBodyFollower();g_groundEye.valid=true;g_groundEye.local={0,-850,0};g_groundEye.bodyLocal={};
        testPostureNeckDrop=0;testViewRise=0;
        auto* obj=Ptr<uint8_t>(dll.objects);
        for(int h=0;h<2;++h) {
            testControllerPose[h]=testVR.m_rawHeadPose;
            testControllerPose[h].m[0][3]=h?.18f:-.18f;testControllerPose[h].m[1][3]-=.45f;
            testControllerPose[h].m[2][3]-=.3f;testControllerOffset[h]={h?.18f:-.18f,.45f,.3f};
        }
        trackingtest::Clock clock;int crouchedY=0;float firstHip=0,settledHip=0;
        for(int n=0;n<180;++n) {
            clock.Advance(1./90);++testVR.m_poseSerial;
            Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=n>=30 && n<90?71:2;
            PHD_3DPOS camera{0,-850,0};UpdateLocomotion(camera);g_scenePose=camera;
            g_torsoSurface.Add(obj,1,{-140,-190,-80},{140,100,40},200);
            Detour_GetJoints(item);uint32_t mask=0;const auto* palette=FirstPersonBodySkin(mask);
            if(n>=90) {
                Check(palette!=nullptr,"stand-up publishes the full body");Frame hip{};
                Check(ReadIKJoint(obj,palette,15,0,nullptr,nullptr,0,hip),"stand-up hip is valid");
                Check(g_torsoClearance.after+.0001f>=std::min(1.f,g_torsoClearance.before),"stand-up never freezes an unsafe neck correction");
                Check(std::fabs(VisualBodyPostureDrop(item)-std::max(0.f,float(camera.y_pos+850))/1000)<.002f,"TR3 body and camera use the same stance height");
                if(n==90) {Check(std::abs(camera.y_pos-crouchedY)<=1,"TR3 stand-up has no initial camera snap");firstHip=hip.origin.y;}
                if(n==104) {
                    Check(camera.y_pos<crouchedY-100 && camera.y_pos>-800,"TR3 camera rises over time");
                    Check(hip.origin.y<firstHip-30,"TR3 body rises with the camera");
                }
                if(n==135) settledHip=hip.origin.y;
                if(n>150) Check(std::fabs(hip.origin.y-settledHip)<1,"TR3 body stops rising when camera settles");
            }
            if(n==89) crouchedY=camera.y_pos;
        }
        const auto fit=g_groundTorso;const auto surface=g_torsoSurface;
        Check(fit.valid && surface.valid,"recenter fixture has a fitted standing body");
        g_bodySize.valid=true;g_bodySize.factor=.83f;g_bodySize.units=1000;g_bodySizeObject=42;
        const auto size=g_bodySize;const float eyeY=g_groundEye.local.y;
        testAllowRecenter=true;
        for(float yaw:{.8f,-1.3f,.5f,0.f}) {
            g_autoBodyCalibration.pending=g_autoBodyCalibration.waiting=true;
            FirstPersonTrackingOriginChanged(yaw);
            Check(!std::memcmp(&fit,&g_groundTorso,sizeof(fit)) && !std::memcmp(&surface,&g_torsoSurface,sizeof(surface)),"system recenter preserves fitted torso and measured outfit");
            Check(!std::memcmp(&size,&g_bodySize,sizeof(size)) && g_bodySizeObject==42,"system recenter preserves standing body scale");
            Check(g_groundEye.local.y==eyeY && !g_autoBodyCalibration.pending && !g_autoBodyCalibration.waiting,"system recenter preserves camera height without scheduling a second calibration");
        }
        testAllowRecenter=false;
    }
    // Drive the actual scene-camera hook for every supported contact family.
    for(int game:{1,2,3}) for(int state:{10,30,31,56,57,58,59,60,61,75,76,77,78,79,82,83}) {
        if(state>=75 && game!=3) continue;
        if(!(locomotion::IsLedgeHangState(state) || locomotion::IsLadderState(game,state) || (game==3 && locomotion::IsMonkeyBarState(state)))) continue;
        BodyRig(game,false);testConfig.firstPersonFullBodyIK=true;testConfig.firstPersonBodyFollowsHead=false;
        testConfig.firstPersonWallCollision=false;testConfig.firstPersonMovementStabilization=true;
        testConfig.firstPersonRoomscaleMove=false;testConfig.firstPersonAnchorZ=testConfig.firstPersonInteractionAnchorZ=16;
        g_haveManualInput=false;g_heading.base=.8f;g_previousBody={};g_neutralTaken=true;testAllowRecenter=true;
        g_autoBodyCalibration.Observe(0,0);g_autoBodyCalibration.pending=g_autoBodyCalibration.waiting=false;
        g_blockCamera.Reset();g_mountCamera.Reset();g_gripEye.Reset();g_mountRootHeight.Reset();
        Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=int16_t(state);
        Field<PHD_3DPOS>(off::item_pos).y_rot=locomotion::Angle(.8f);Field<PHD_3DPOS>(off::item_pos_prev)=Field<PHD_3DPOS>(off::item_pos);
        const auto oldBase=g_boundBase;g_boundBase=reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
        for(auto* offset:{&dll.laraItem,&dll.camera,&dll.analogInput,&dll.input,&dll.lara,&dll.frameFrac,&dll.objects,&dll.w2vMatrix,&dll.joints,&dll.renderPass})
            if(*offset) *offset=uint32_t(oldBase+*offset-g_boundBase);
        dll.getCollisionInfo=uint32_t(reinterpret_cast<uint64_t>(&PortOpenRoom)-g_boundBase);
        dll.w2vSceneReturn=4;portSceneCaller=reinterpret_cast<void*>(g_boundBase+4);
        g_hGenerateW2V.m_trampoline=reinterpret_cast<void*>(&PortNativeCamera);
        testViewRight=.25f;testViewForward=.10f;testViewRise=0;testPostureNeckDrop=0;
        testVR.m_rawHeadPose.m[0][3]=.25f;testVR.m_rawHeadPose.m[2][3]=-.10f;
        for(int h=0;h<2;++h) {testControllerPose[h]=testVR.m_rawHeadPose;testControllerPose[h].m[0][3]+=h?.2f:-.2f;testControllerPose[h].m[1][3]-=.6f;}
        ResetControllerBodyAnchor();testAllowConsume=true;
        trackingtest::Clock clock;
        const auto root=Field<PHD_3DPOS>(off::item_pos);bool leaned=false;
        for(int n=0;n<50;++n) {
            clock.Advance(1./90);++testVR.m_poseSerial;
            if(n==10) {testViewRight+=.04f;testVR.m_rawHeadPose.m[0][3]+=.04f;leaned=true;}
            PHD_3DPOS camera{};Detour_GenerateW2V(&camera);
            Check(g_active && g_gripEye.active,"supported grip enters production camera alignment");
            if(n>25) Check(std::hypot(testViewRight-.04f,testViewForward)<.001f,"hanging view removes inherited body displacement while retaining fresh head lean");
            const float x=testViewRight,z=testViewForward;Detour_GenerateW2V(&camera);
            Check(x==testViewRight && z==testViewForward,"stereo repeat does not consume grip offset twice");
            Check(testViewRise==0 && !std::memcmp(&root,&Field<PHD_3DPOS>(off::item_pos),sizeof(root)),"grip centering preserves height and native contact root");
        }
        Check(leaned,"grip fixture includes live movement after contact");testAllowConsume=false;testAllowRecenter=false;
    }
    for(int game:{1,2,3}) for(int hand:{0,1}) for(int weapon=1;weapon<=(game==1?4:game==2?7:8);++weapon) {
        HolsterInput h;h.game=game;
        if(!h.WeaponEligible(hand,weapon,0,weapon)) continue;
        Check(h.Poll(hand,true,true,hand,weapon,.1f,0,weapon),"grip claims eligible holster");
        Check(!h.CanFire(hand,true),"actual drawing still blocks fire");
        h.Poll(hand,true,true,hand,weapon,.4f,0,weapon);
        Check(h.Has(hand) && h.hand[hand].claimed && !h.Transferring(hand),"withdrawn weapon keeps grip ownership without a transfer");
        Check(!h.CanFire(hand,true),"trigger held through draw must release");
        h.CanFire(hand,false);Check(h.CanFire(hand,true),"fresh trigger fires while drawing grip remains held");
        h.Poll(hand,true,true,hand,weapon,.1f,4,weapon);
        Check(!h.CanFire(hand,true),"returning to holster suppresses firing again");
    }
    std::printf("PASS: %d production port checks (TR1/2/3, 15/32 bones, armed/unarmed, 60/90/120 Hz)\n",checks);
}
