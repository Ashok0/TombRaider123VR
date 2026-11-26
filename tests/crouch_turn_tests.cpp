#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
using namespace tr::firstperson;
using namespace tr::motiongun;
int main() {
 int failures=0,checks=0;
 for(int hz:{60,90,120}) for(float direction:{-1.f,1.f})
 for(float pitch:{0.f,-.6f,-.88f,-.96f}) for(int hidden:{0,1,2}) {
  ControllerBodyAnchor a;BodyFollower b;BodyFollowSettings settings;
  uint64_t serial=0;double now=1;float angle=0;
  auto sample=[&](float turn,float drop,float down,float glance,bool render) {
   angle=turn;const float gaze=turn+glance;
   const Vec eye=Add(YawVector({0,1.7f,.15f},turn),{0,-drop,0});
   const Vec left=Add(YawVector({-.2f,1.25f,.35f},turn),{0,-drop,0});
   const Vec right=Add(YawVector({.2f,1.25f,.35f},turn),{0,-drop,0});
   if(!render && hidden==2) b.Reset(); // IK unavailable during a native transition.
   const float body=a.TrackingYaw(b,now+1./hz,gaze);
   a.Update(++serial,now+=1./hz,eye,left,right,0,body,true,false,gaze,.15f,
            YawVector({0,down,std::sqrt(1-down*down)},gaze),drop);
   if(render) b.Update(serial,now,0,a.yaw,gaze,{}, {},false,settings,a.head,false,true,0,a.held,true,
                       a.heading.active ? a.heading.target : NAN,a.rotating);
  };
  auto phase=[&](float seconds,float start,float end,float drop,float down,bool render) {
   for(int i=1;i<=int(seconds*hz);++i) sample(start+(end-start)*i/(seconds*hz),drop,down,0,render);
  };
  phase(1,0,0,0,0,true);
  for(int i=1;i<=hz;++i) sample(0,.65f*i/hz,pitch*i/hz,0,!hidden);
  phase(4,0,direction*3.14159265f,.65f,pitch,!hidden);
  phase(1,angle,angle,.65f,pitch,!hidden);
  for(int i=1;i<=hz;++i) sample(angle,.65f*(1-float(i)/hz),pitch*(1-float(i)/hz),0,true);
  phase(1,angle,angle,0,0,true);
  const float stood=b.yaw;
  for(int i=1;i<=hz*2;++i) sample(angle,0,0,.8f*std::sin(3.14159265f*i/(hz*2)),true);
  const float glanceError=std::fabs(BodyAngle(b.yaw-stood));
  phase(4,angle,angle+direction*3.14159265f,0,0,true);
  phase(1,angle,angle,0,0,true);
  const float error=std::fabs(BodyAngle(b.yaw-angle));
  ++checks;
  if(glanceError>.01f || error>.35f || std::fabs(BodyAngle(stood-direction*3.14159265f))>.35f) {
   ++failures;std::printf("FAIL hz=%d dir=%.0f pitch=%.2f hidden=%d stand=%.1f glance=%.1f final-error=%.1f\n",
     hz,direction,pitch,hidden,stood*57.3f,glanceError*57.3f,error*57.3f);
  }
 }
 std::printf("Crouch/turn/stand: %d scenarios, %d failures\n",checks,failures);return failures?1:0;
}

