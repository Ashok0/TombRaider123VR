// Focused production-hook regression only; no game DLL or full suite executes.
#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main
namespace {
void TransitionSetup(int state,int required,int status,bool modern=true,int game=3) {
    GunSetup(game,modern,true,status,0);
    testConfig.firstPersonFullBodyIK=testConfig.firstPersonUnarmedIK=true;
    testConfig.firstPersonPhysicalCrouch=testConfig.firstPersonMoveWithHead=true;
    Field<int16_t>(18)=Field<int16_t>(20)=int16_t(state);
    Field<int16_t>(22)=int16_t(required);Field<int16_t>(24)=258;
    g_hLaraGun.m_installed=false; // No weapon scope changes the native busy flag.
    g_heading.base=.4f;testHeadYaw=.7f;
    g_groundEye.Reset();g_renderTurn.Reset();g_mountRootHeight.Reset();g_mountBodyTransition.Reset();
    g_previousBody={};g_dragPrevious=g_dragCurrent=g_dragShown={};
    testViewRight=testViewForward=testViewRise=0;
    testControllerOffset[0]=testControllerOffset[1]={};
}
}
int main() {
    TransitionSetup(80,71,1);
    Check(CanSteerCrouch(item),"TR3 queued duck keeps crawl steering");
    Check(FullBodyIKReady() && UnarmedIKReady(),"TR3 native crawl busy flag keeps tracked hands");
    for(bool modern:{false,true}) for(int state:{71,80,81,84,85,86,89,90})
        for(int queued:{0,2,71,80,81,84,85,86,89,90}) for(int status:{0,1}) {
        TransitionSetup(state,queued,status,modern);
        Check(CanSteerCrouch(item) && FullBodyIKReady() && UnarmedIKReady(),"ordinary postures retain steering and IK");
        for(int hand:{0,1}) {
            motiongun::Frame wrist{};motiongun::Basis basis{};
            Check(BuildControllerWrist(hand,wrist,basis),"crawling wrist is available");
            const auto before=wrist.origin;testControllerOffset[hand].x+=.1f;
            Check(BuildControllerWrist(hand,wrist,basis) && std::fabs(firstperson::Length(Sub(wrist.origin,before))-100)<.01f,"both wrists follow controller movement while crawling");
        }
        float x=.6f,y=.8f,turn=.5f;FirstPersonInput(x,y,turn,false,false);
        const auto expected=Rotate(Vec{.6f,.8f},1.1f);
        Check(g_haveManualInput && turn==0 && Length(g_manualWorld-expected)<.001f,"crawl intent follows headset yaw in both control modes");
        nativeSpeed=state==86 ? -10 : 10;Tick();
        Check(std::fabs(beforeCollision.x-expected.x*10)<2 && std::fabs(beforeCollision.z-expected.z*10)<2,"production simulation sends forward and backward crawl toward headset-relative intent");
        Check(ticks==1 && collisions==1 && Field<PHD_3DPOS>(88).y_pos==7 && !g_crouchDrive,"native animation and collision run once and steering scope ends");
        Check(Field<int16_t>(22)==queued && *Ptr<int16_t>(dll.lara+2)==status,"simulation preserves queued posture and native hands-busy status");
        wall=true;const auto before=Field<PHD_3DPOS>(88);Tick();
        Check(Field<PHD_3DPOS>(88).x_pos==before.x_pos && Field<PHD_3DPOS>(88).z_pos==before.z_pos,"native wall collision remains authoritative");
        testViewRise=-.65f;Check(FirstPersonPhysicalDuck(),"low headset requests physical crouch through transition");
        testViewRise=0;Check(!FirstPersonPhysicalDuck(),"standing headset releases physical crouch request");
        Check(Field<int16_t>(22)==queued && *Ptr<int16_t>(dll.lara+2)==status,"physical posture leaves native ceiling and queued states intact");
    }
    for(int queued:{10,19,40,41,72,87,88}) {
        TransitionSetup(80,queued,1);
        Check(!CanSteerCrouch(item) && !UnarmedIKReady() && !FullBodyIKReady(),"required interaction/roll/hang retains native control");
        TransitionSetup(80,0,1);Field<int16_t>(20)=int16_t(queued);
        Check(!CanSteerCrouch(item) && !UnarmedIKReady() && !FullBodyIKReady(),"interaction/roll/hang goal retains native hands");
    }
    for(int guard=0;guard<5;++guard) {
        TransitionSetup(80,71,1);
        if(guard==0) *Ptr<uint16_t>(dll.lara+60)|=0x2000;
        if(guard==1) Field<uint16_t>(off::item_flags)|=8;
        if(guard==2) Field<int16_t>(off::item_hit_points)=0;
        if(guard==3) testWater=1;
        if(guard==4) *Ptr<int16_t>(dll.lara+40)=0;
        Check(!CanSteerCrouch(item) && !UnarmedIKReady() && !FullBodyIKReady(),"alignment, gravity, death, water and vehicles retain guards");
    }
    for(int status:{1,2,3,4}) {
        TransitionSetup(2,0,status);Check(!UnarmedIKReady(),"standing busy/equip states do not gain unarmed hands");
    }
    TransitionSetup(80,71,1);testMissingHand=0;Check(!UnarmedIKReady(),"missing controller retains tracking guard");
    TransitionSetup(80,71,1);testConfig.firstPersonUnarmedIK=false;Check(!UnarmedIKReady(),"unarmed hands respect INI switch");
    TransitionSetup(80,71,1);g_active=false;
    float x=0,y=1,turn=0;FirstPersonInput(x,y,turn,false,false);
    Check(!g_haveManualInput && !UnarmedIKReady() && !FullBodyIKReady() && !FirstPersonPhysicalDuck(),"third person keeps native posture and input");
    for(int game:{1,2}) {
        for(int state:{71,80,81,84,85,86,89,90}) {
            TransitionSetup(state,71,1,true,game);
            Check(!CanUseCrouchCamera(item) && !CanSteerCrouch(item) && !UnarmedIKReady(),"TR3-only posture IDs never enable crawl overrides in TR1/2");
        }
        TransitionSetup(2,0,0,true,game);
        Check(UnarmedIKReady() && FullBodyIKReady(),"TR1/2 standing tracked hands remain available");
        testViewRise=-.65f;
        Check(!FirstPersonPhysicalDuck() && HidePhysicalCrouchBody(item) && !PhysicalCrouchEligible(item),"TR1/2 physical squat still hides body without native crawl");
        testViewRise=0;
        Check(!FirstPersonPhysicalDuck() && !HidePhysicalCrouchBody(item),"TR1/2 standing restores physical body");
    }
    constexpr float kPi=3.14159265358979323846f;
    // Armed crouch draws only hands. Exercise the production tracking adapter
    // while no body palette updates, then resume the standing follower.
    for(int which:{1,2,3}) for(int hz:{60,90,120}) for(float sign:{-1.f,1.f}) {
        TransitionSetup(2,0,0,true,which);g_heading.base=0;
        g_controllerBodyAnchor.Reset();g_bodyFollower.Reset();
        trackingtest::Clock clock;
        const auto sample=[&](float yaw,float drop,bool render,float glance=0.f) {
            clock.Advance(1./hz);++VR().m_poseSerial;testHeadYaw=yaw+glance;testViewRise=-drop;
            VR().m_poseValid=true;
            VR().m_rawHeadPose={};VR().m_rawHeadPose.m[1][1]=1;
            VR().m_rawHeadPose.m[0][0]=VR().m_rawHeadPose.m[2][2]=std::cos(testHeadYaw);
            VR().m_rawHeadPose.m[0][2]=-std::sin(testHeadYaw);VR().m_rawHeadPose.m[2][0]=std::sin(testHeadYaw);
            const auto eye=motiongun::Add(firstperson::YawVector({0,1.7f,.15f},yaw),{0,-drop,0});
            const auto left=motiongun::Add(firstperson::YawVector({-.2f,1.25f,.35f},yaw),{0,-drop,0});
            const auto right=motiongun::Add(firstperson::YawVector({.2f,1.25f,.35f},yaw),{0,-drop,0});
            auto position=[](vr::HmdMatrix34_t& pose,motiongun::Vec p) {
                pose.m[0][3]=p.x;pose.m[1][3]=p.y;pose.m[2][3]=-p.z;
            };
            position(VR().m_rawHeadPose,eye);
            position(testControllerPose[0],left);position(testControllerPose[1],right);
            UpdateControllerBodyAnchor();
            const auto& anchor=g_controllerBodyAnchor;
            if(render) g_bodyFollower.Update(VR().PoseSerial(),TurnTime(),0,anchor.yaw,yaw+glance,
                {},{},false,BodyFollowSettings(),anchor.head,false,true,0,anchor.held,true,
                anchor.heading.active ? anchor.heading.target : NAN,anchor.rotating);
        };
        for(int i=0;i<hz;++i) sample(0,0,true);
        Field<int16_t>(18)=Field<int16_t>(20)=which==3 ? 71 : 2;
        for(int i=0;i<hz;++i) sample(0,.65f,false);
        for(int i=1;i<=hz*4;++i) sample(sign*kPi*i/(hz*4),.65f,false);
        for(int i=0;i<hz;++i) sample(sign*kPi,.65f,false);
        Check(g_bodyFollower.valid && std::fabs(g_bodyFollower.yaw)<.001f,
            "hidden crouch fixture retains a stale but valid body palette");
        Field<int16_t>(18)=Field<int16_t>(20)=2;
        for(int i=0;i<hz;++i) sample(sign*kPi,0,true);
        Check(std::fabs(firstperson::BodyAngle(g_bodyFollower.yaw-sign*kPi))<.2f,
            "standing restores the accepted crouched turn through the production tracking adapter");
        const float held=g_bodyFollower.yaw;
        for(int i=0;i<hz*2;++i) sample(sign*kPi,0,true,.8f*std::sin(kPi*i/(hz*2)));
        Check(std::fabs(firstperson::BodyAngle(g_bodyFollower.yaw-held))<.001f,
            "head-only glances after standing cannot spend the crouched turn again");
        for(int i=1;i<=hz*4;++i) sample(sign*kPi*(1+float(i)/(hz*4)),0,true);
        for(int i=0;i<hz;++i) sample(sign*2*kPi,0,true);
        Check(std::fabs(firstperson::BodyAngle(g_bodyFollower.yaw))<.2f,
            "the next standing physical turnaround retains normal response");
    }
    std::printf("PASS: %d focused crouch-transition checks (TR3 fix, TR1/2 guards)\n",checks);
}
