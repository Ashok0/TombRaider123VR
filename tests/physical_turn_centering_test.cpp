#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
#include "recorded_hands_out_regression.inl"
#include "recorded_planted_glance_regression.inl"
#include "close_hands_motion_regression.inl"
int main() {
 TestRecordedHandsOutSwivels();TestRecordedPlantedGlances();TestCloseHandsRecordedMotion();
 for(int hz:{60,90,120}) for(float sign:{-1.f,1.f}) for(float speed:{.35f,1.2f})
 for(float pitch:{0.f,.8f}) {
  ControllerBodyAnchor anchor;BodyFollower body;BodyFollowSettings settings;
  const Vec eye{0,1.65f,.15f*std::cos(pitch)},left{-.2f,1.1f,.35f},right{.2f,1.1f,.35f};
  const Vec gaze{0,-std::sin(pitch),std::cos(pitch)};
  uint64_t frame=0;double now=1;
  auto tick=[&](float angle,float glance=0.f) {
   const Vec h=YawVector(eye,angle),l=YawVector(left,angle),r=YawVector(right,angle);
   anchor.Update(++frame,now,h,l,r,0,body.yaw,true,false,angle+glance,.15f,YawVector(gaze,angle+glance));
   const Vec model{0,0,.34f};const Vec target=Sub(eye,model);
   body.Update(frame,now,0,angle,0,{}, {},false,settings,{},false,false,0,true,true,
    anchor.heading.active ? anchor.heading.target : NAN,anchor.rotating);
   const Vec root=Sub(Sub(h,anchor.MeshOffset(model,body.yaw)),YawVector(model,body.yaw));
   now+=1./hz;return Length(Flat(Sub(root,target)));
  };
  for(int n=0;n<hz;++n) tick(0);
  // A previous physical step may leave a visual-only correction. Actual
  // captures contain 5-17 cm corrections; neither physical anchor nor camera
  // should be changed merely to retire that residual during the next turn.
  anchor.visualCorrection={.08f,0,-.06f};anchor.visualHead=Add(anchor.head,anchor.visualCorrection);
  anchor.visualOffset=Flat(Sub(eye,anchor.visualHead));
  anchor.renderHead=anchor.visualHead;anchor.renderOffset=anchor.visualOffset;
  float angle=0,worst=0;
  for(int n=0;n<hz*10;++n) {
   angle=sign*speed*(n+1)/hz;const float error=tick(angle);
   if(n>hz*2) {worst=std::max(worst,error);Check(error<.015f,"confirmed physical turns retain the pelvis position without spending stale visual corrections");}
  }
  for(int n=0;n<hz;++n) tick(angle);
  const auto stopped=anchor.renderHead;
  for(int n=0;n<hz;++n) {
   tick(angle,.3f*std::sin(n*3.f/hz));
   Check(Length(Flat(Sub(anchor.renderHead,stopped)))<.001f,"head-only glances after the turn cannot continue centering the body");
  }
  std::printf("%d Hz turn=%+.2f pitch=%.1f worst=%.2f mm\n",hz,sign*speed,pitch,worst*1000);
 }
 std::printf("PASS: %d physical-turn centering checks\n",checks);
}
