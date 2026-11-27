// Production body-placement adapter with simulated pending HMD translation.
#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main
int main() {
    using namespace tr;using namespace tr::motiongun;using namespace tr::firstperson;
    for(int game:{1,2,3}) for(int hz:{60,90,120}) for(float direction:{-1.f,1.f}) {
        BodyRig(game,false);testConfig.firstPersonFullBodyIK=true;
        testConfig.firstPersonMovementStabilization=true;testConfig.firstPersonBodyForwardCm=10;
        g_haveManualInput=false;g_heading.base=0;ResetBodyFollower();
        g_groundEye.valid=true;g_groundEye.local={30,-850,110};g_groundEye.bodyLocal={0,110};
        testVR.m_poseValid=true;testHeadYaw=0;
        testVR.m_rawHeadPose={{{1,0,0,0},{0,1,0,1.7f},{0,0,1,0}}};
        for(int hand=0;hand<2;++hand) {
            testControllerPose[hand]=testVR.m_rawHeadPose;
            testControllerPose[hand].m[0][3]=hand?.2f:-.2f;
            testControllerPose[hand].m[1][3]-=.6f;testControllerPose[hand].m[2][3]=-.35f;
        }
        trackingtest::Clock clock;
        for(int i=0;i<=hz;++i) {
            clock.Advance(1./hz);++testVR.m_poseSerial;
            testViewRight=.12f*i/hz;testViewForward=.07f*i/hz;
            testVR.m_rawHeadPose.m[0][3]=testViewRight;testVR.m_rawHeadPose.m[2][3]=-testViewForward;
            UpdateControllerBodyAnchor();
        }
        Check(firstperson::Length(g_controllerBodyAnchor.visualOffset)>.1f,"fixture retains head-only lean before stick turning");
        uint8_t savedItem[sizeof(item)]{};std::memcpy(savedItem,item,sizeof(item));
        const float units=LiveWorldUnitsPerMetre();
        const motiongun::Vec camera{17,25,31},pelvis{40,-400,60};
        motiongun::Vec initialRelative{},lastWorld{},lastEye{};
        for(int i=0;i<=hz*19;++i) {
            const float delta=i>0 && i<=hz*18+hz/2 ? direction*3.14159265358979323846f/(3*hz) : 0;
            g_heading.Turn(delta);VR().PivotHeadFloorOffset(delta);
            // The shared test VR stub only records pivots; reproduce its
            // production neutral adjustment without moving the physical HMD.
            const auto pending=locomotion::Rotate({testViewRight,testViewForward},-delta);
            testViewRight=pending.x;testViewForward=pending.z;
            clock.Advance(1./hz);++testVR.m_poseSerial;
            const auto scene=locomotion::Rotate({g_groundEye.local.x,g_groundEye.local.z},g_heading.base);
            g_scenePose={int32_t(std::lround(scene.x)),-850,int32_t(std::lround(scene.z))};
            g_bodyFollower.valid=true;g_bodyFollower.yaw=g_bodyFollower.base=g_heading.base;g_bodyFollower.time=TurnTime();
            const auto place=[&]() {
                const auto mesh=BodyMeshOffset(item);
                return Add(Add(pelvis,camera),Add(FixedBodyPlacement(item,pelvis,camera),{mesh.x,0,mesh.z}));
            };
            const auto world=place();
            const auto view=locomotion::Rotate({testViewRight,testViewForward},g_heading.base)*units;
            const motiongun::Vec eye{g_scenePose.x_pos+view.x,0,g_scenePose.z_pos+view.z};
            const auto relative=YawVector(Flat(Sub(world,eye)),-g_heading.base);
            if(i==0) initialRelative=relative;
            Check(firstperson::Length(Sub(relative,initialRelative))<.05f,"body stays aligned with eye through partial and full stick turns");
            Check(firstperson::Length(Sub(world,place()))<.001f,"stereo repeat cannot advance body placement");
            if(i>hz*18+hz/2+1) {
                Check(firstperson::Length(Sub(world,lastWorld))<.05f,"releasing partial turn leaves body placement settled");
                Check(firstperson::Length(Sub(eye,lastEye))<.05f,"releasing partial turn leaves the eye settled");
            }
            lastWorld=world;lastEye=eye;
        }
        Check(!std::memcmp(savedItem,item,sizeof(item)),"render placement cannot move native Lara");
    }
    std::printf("PASS: %d production stick-turn centering checks (TR1/2/3)\n",checks);
}
