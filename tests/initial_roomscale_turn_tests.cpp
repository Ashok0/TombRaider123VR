#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
struct Sample {uint64_t frame;double time;float base,body,yaw,neck;Vec eye,left,right,forward;float drop;};
#include "initial_roomscale_turn_capture.inl"
#include "extended_arm_glance_regression.inl"
#include "pitched_glance_regression.inl"
int main() {
    for(bool mirror:{false,true}) {
        ControllerBodyAnchor anchor;BodyFollower body;BodyFollowSettings settings;
        double first=-1;const float sign=mirror?-1.f:1.f;
        for(auto s:captured) {
            s.eye.x*=sign;s.left.x*=sign;s.right.x*=sign;s.forward.x*=sign;
            if(mirror) std::swap(s.left,s.right);
            s.yaw*=sign;s.body*=sign;
            const float previous=body.valid?body.yaw:s.body;
            anchor.Update(s.frame,s.time,s.eye,s.left,s.right,0,previous,true,false,s.yaw,s.neck,s.forward,s.drop);
            body.Update(s.frame,s.time,0,s.yaw,0,{}, {},false,settings,anchor.head,false,true,0,true,true,
                anchor.heading.active?anchor.heading.target:NAN,anchor.rotating);
            const double elapsed=s.time-captured[0].time;
            if(elapsed<1.5) Check(!anchor.rotating,"lowering the head before the turn leaves Lara planted");
            if(anchor.rotating && first<0) first=elapsed;
            if(elapsed>2.5 && elapsed<2.8)
                Check(std::fabs(BodyAngle(body.yaw-s.yaw))<.18f,"first physical turn follows before the old large-angle unlock");
            if(body.valid && s.frame!=captured[0].frame)
                Check(std::isfinite(body.yaw),"recorded turn keeps finite body facing");
        }
        std::printf("Recorded %s turn acquired at %.3f seconds after load\n",mirror?"left":"right",first);
        Check(first>=1.5 && first<2.15,"fresh coordinated turning releases the initial inspection hold promptly");
    }
    for(int hz:{60,90,120}) for(float direction:{-1.f,1.f}) for(float speed:{.35f,.7f}) {
        ControllerBodyAnchor anchor;float body=0;bool accepted=false;
        const Vec eye{0,1.5f,.10f},left{-.18f,1.25f,.3f},right{.18f,1.25f,.3f};
        for(int i=0;i<hz*2;++i) {
            const float angle=i<hz?0:direction*speed*(i-hz)/hz;
            const auto forward=YawVector({0,-.86f,.510294f},angle);
            anchor.Update(i+1,1+i/double(hz),YawVector(eye,angle),YawVector(left,angle),YawVector(right,angle),
                0,body,true,false,angle,.15f,forward,.20f);
            if(anchor.heading.active) body=anchor.heading.target;
            if(i==hz-1) Check(anchor.loweredInspectionHold,"fixture starts in the inspection hold");
            if(i>hz*1.5) Check(anchor.rotating,"small coordinated turns acquire without a large-angle dead zone");
            accepted|=anchor.rotating;
        }
        Check(accepted,"physical turns work at each refresh rate and direction");
    }
    TestExtendedArmGlances();TestPitchedGlanceTracking();
    std::printf("PASS: %d initial roomscale turn and glance checks\n",checks);
}
