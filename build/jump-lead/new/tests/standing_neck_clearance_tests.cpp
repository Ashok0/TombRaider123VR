#include "TorsoClearance.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* label) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
int main() {
 const Vec points[15]={{0,-500,0},{-100,-500,0},{-100,-260,70},{-100,0,0},
  {100,-500,0},{100,-260,70},{100,0,0},{0,-650,0},
  {180,-700,0},{240,-460,30},{180,-250,70},{-180,-700,0},{-240,-460,30},{-180,-250,70},{0,-850,0}};
 Frame bind[15]{};for(int j=0;j<15;++j) bind[j]={IdentityBasis(),points[j]};
 for(float units:{423.f,1000.f}) for(float yaw:{0.f,.7f,-2.5f}) for(int hz:{60,90,120}) {
  Basis basis=RotationMatrix(AxisRotation({0,1,0},yaw));
  for(auto& row:basis.r) for(auto& v:row) v*=units/1000;
  const Frame world{basis,{100,-200,300}};
  Frame original[15]{},pose[15]{};
  for(int j=0;j<15;++j) original[j]=Multiply(world,bind[j]);
  TorsoSurface surface;surface.Add(&bind,1,{-140,-190,-80},{140,100,40},200);
  TorsoEnvelope shape;shape.measured=true;shape.centre=Scale(Add(surface.low,surface.high),.5f);
  shape.radius=Scale(Sub(surface.high,surface.low),.5f);
  const Vec eye=Transform(world,{0,-900,60});
  TorsoClearance guard;
  for(int j=0;j<15;++j) {pose[j]=original[j];if(j==0 || j>=7) pose[j].origin.y+=units*.2f;}
  guard.Apply(&bind,pose,bind,eye,yaw,units,1,1,true,&surface);
  Check(guard.angle==0,"crouched torso starts clear without a bend");
  std::memcpy(pose,original,sizeof(pose));
  guard.Apply(&bind,pose,bind,eye,yaw,units,2,1+1./hz,true,&surface,true);
  Check(shape.Clearance(pose[7],eye,units*.05f)>=.9999f,
   "stationary hands cannot freeze unsafe neck clearance as the body finishes standing");
  // Repeated stand-ups can inherit a bend from the opposite side. The old
  // release smoothing passed through an even worse overlap on these frames.
  for(int step=0;step<120;++step) {
   const Vec target=Transform(world,{0,-850.f-(step%6)*20.f,step%2 ? -80.f : 80.f});
   std::memcpy(pose,original,sizeof(pose));
   const float before=shape.Clearance(pose[7],target,units*.05f);
   const Vec right{std::cos(yaw),0,-std::sin(yaw)};
   const float required=TorsoClearance::Required(shape,pose[7],pose[0].origin,right,target,units);
   const float possible=shape.Clearance(Multiply(TorsoClearance::Bend(pose[0].origin,right,required),pose[7]),target,units*.05f);
   const uint64_t serial=3+step;const double now=1+(2.+step)/hz;
   guard.Apply(&bind,pose,bind,target,yaw,units,serial,now,true,&surface,step%3==0);
   const float after=shape.Clearance(pose[7],target,units*.05f);
   Check(after+.0001f>=std::min(1.f,before),"a retained or smoothed bend cannot worsen neck penetration");
   if(possible>=1) Check(after>=.9999f,"reachable neck clearance takes effect on the current frame");
   Check(std::fabs(guard.angle)<=TorsoClearance::MaxAngle+.00001f,"correction stays inside the existing posture bound");
   for(int j:{0,1,2,3,4,5,6,14}) Check(!std::memcmp(&pose[j],&original[j],sizeof(Frame)),"neck correction preserves hips, legs and tracked head");
   Frame repeat[15]{};std::memcpy(repeat,original,sizeof(repeat));const float angle=guard.angle;
   guard.Apply(&bind,repeat,bind,target,yaw,units,serial,now+.001,true,&surface,true);
   Check(guard.angle==angle && !std::memcmp(pose,repeat,sizeof(pose)),"stereo passes use one identical correction");
  }
 }
 std::printf("PASS: %d standing neck clearance checks\n",checks);
}
