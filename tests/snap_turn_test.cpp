// Snap turning through the production input handler and body follower.
#include "classic_skeleton_fixture.h"
int main() {
    using namespace tr;
    for(int game:{1,2,3}) for(float angle:{30.f,45.f}) for(float side:{-1.f,1.f}) for(int hz:{60,90,120}) {
        BodyRig(game,false);g_renderTurn.Reset();testConfig.firstPersonSnapTurnDegrees=angle;g_snapTurn={};
        trackingtest::Clock clock;
        const auto flick=[&](float stick) {
            float x=0,z=0,turn=stick;FirstPersonInput(x,z,turn,false,false,false);
            Check(turn==0,"the game never sees the turning stick");
            turn=stick;FirstPersonInput(x,z,turn,false,false,false); // It may poll twice per view.
            clock.Advance(1./hz);return g_renderTurn.Step(TurnTime())*57.29578f;
        };
        flick(0);
        for(int n=0;n<3;++n) {
            Check(flick(side*.3f)==0,"a small stick movement does not turn");
            Check(std::fabs(flick(side)-side*angle)<.001f,"a flick turns by exactly the chosen angle in one view");
            float rest=0;for(int i=0;i<hz;++i) rest+=std::fabs(flick(side*(i%2 ? 1.f : .5f)));
            Check(rest==0,"a held or wavering stick does not turn again");
            for(int i=0;i<3;++i) Check(flick(0)==0,"releasing the stick does not turn");
        }
        g_active=false;{ float x=0,z=0,turn=side;FirstPersonInput(x,z,turn,false,false,false); }g_active=true;
        Check(flick(side)==0,"a stick already held when first person resumes does not turn");
        flick(0);Check(std::fabs(flick(-side)+side*angle)<.001f,"the next flick works after resuming");
        // The visible body follows the same step rigidly about the eye.
        firstperson::BodyFollower body;firstperson::BodyFollowSettings follow;
        const motiongun::Vec eye{1,0,2},root{1.1f,0,1.8f};
        for(uint64_t f=1;f<4;++f) body.Update(f,f*.01,0,0,0,root,root,false,follow,eye);
        const auto before=motiongun::Sub(body.root,eye);const float yaw=body.yaw,rad=side*angle/57.29578f;
        body.Update(4,.04,rad,rad,rad,motiongun::Add(eye,firstperson::YawVector(before,rad)),root,false,follow,eye);
        Check(std::fabs(firstperson::BodyAngle(body.yaw-yaw-rad))<.001f,"the body faces the new way in the same view");
        Check(firstperson::Length(motiongun::Sub(motiongun::Sub(body.root,eye),firstperson::YawVector(before,rad)))<.01f,"the feet stay under the eye");
        testConfig.firstPersonSnapTurnDegrees=0;g_snapTurn={};g_renderTurn.Reset();
        flick(side);Check(std::fabs(flick(side)-side*testConfig.firstPersonTurnDegreesPerSecond/hz)<.01f,"Off keeps smooth turning");
    }
    std::printf("PASS: %d snap turn checks (TR1/2/3)\n",checks);
}
