#include "TorsoReach.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* label) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
int main() {
 float smallestReduction=1;
 for(float size:{.85f,1.f,1.15f}) for(float yaw:{-2.5f,0.f,1.5f})
 for(float fit:{80.f,100.f,120.f}) for(int mode=0;mode<4;++mode) {
  const Frame world{RotationMatrix(AxisRotation({0,1,0},yaw)),{150,-200,80}};
  Frame native[15]{};
  const Vec positions[15]={{0,-900,0},{-100,-900,0},{-100,-450,0},{-100,0,0},
   {100,-900,0},{100,-450,0},{100,0,0},{0,-1200,0},
   {180,-1250,0},{180,-970,0},{180,-720,0},{-180,-1250,0},{-180,-970,0},{-180,-720,0},{0,-1500,0}};
  Frame bind[15]{};
  for(int j=0;j<15;++j) {bind[j]={IdentityBasis(),Scale(positions[j],size)};native[j]=Multiply(world,bind[j]);}
  TorsoEnvelope envelope;Check(envelope.Capture(bind),"body envelope available");
  const Vec eye=Transform(world,{0,-1800*size,0});
  Frame last[15]{};
  for(int step=0;step<=200;++step) {
   Frame pose[15]{},repeat[15]{},arms[2][3]{},hands[2]{};
   std::memcpy(pose,native,sizeof(pose));std::memcpy(repeat,native,sizeof(repeat));
   for(int hand=0;hand<2;++hand) {
    const int first=hand ? 8 : 11;
    for(int j=0;j<3;++j) arms[hand][j]=native[first+j];
    Vec reach{0,0,(350.f+step*2)*size*fit/100};
    if(mode==1 && hand==1) reach.z=300*size*fit/100;
    if(mode==2 && hand==1) reach.z=-reach.z;
    if(mode==3) reach={hand ? reach.z : -reach.z,0,0};
    hands[hand]={world.basis,Add(arms[hand][0].origin,Transform(world.basis,reach))};
   }
   Check(AssistTorsoReach(pose,arms,hands,1000,fit,envelope,eye),"reach assistance succeeds");
   Check(AssistTorsoReach(repeat,arms,hands,1000,fit,envelope,eye) && !std::memcmp(pose,repeat,sizeof(pose)),
         "stereo redraw is deterministic and cannot compound the bend");
   Check(!std::memcmp(pose,native,7*sizeof(Frame)) && !std::memcmp(&pose[14],&native[14],sizeof(Frame)),
         "hips, legs, feet and head stay fixed");
   Check(envelope.Clearance(pose[7],eye,50)>=std::min(1.f,envelope.Clearance(native[7],eye,50)),
         "reach assistance preserves headset clearance");
   Frame inverse{};Check(Inverse(native[7],inverse),"chest reference invertible");
   const auto chestChange=Multiply(pose[7],inverse);
   for(int hand=0;hand<2;++hand) {
    const int first=hand ? 8 : 11;
    Check(Length(Sub(pose[first].origin,Transform(chestChange,native[first].origin)))<.001f,
          "shoulder remains rigidly attached to chest");
    Check(Length(Sub(pose[first].origin,native[first].origin))<60.01f,"socket assistance remains modest");
    Frame chain[3]={pose[first],pose[first+1],pose[first+2]},corrections[3]{};
    Check(SolveConnectedTrackedArm(chain,hands[hand],Transform(world.basis,{hand ? .6f : -.6f,1,-.25f}),arms[hand],corrections,true,nullptr,fit),
          "assisted arm solve remains valid");
    Frame solved[3]{};for(int j=0;j<3;++j) solved[j]=Multiply(corrections[j],chain[j]);
    Check(Length(Sub(solved[0].origin,chain[0].origin))<.001f,"arm solve keeps attached socket");
    Check(Length(Sub(solved[2].origin,hands[hand].origin))<.03f,"hands never stop short of controller at long reach");
    for(int j=0;j<2;++j) Check(Length(Sub(Transform(corrections[j],chain[j+1].origin),solved[j+1].origin))<.03f,
          "elbow and wrist mesh seams stay connected");
    const float a=Length(Sub(solved[1].origin,solved[0].origin));
    const float b=Length(Sub(solved[2].origin,solved[1].origin));
    Check(std::fabs(a/b-280.f/250.f)<.001f,"remaining extension preserves upper/forearm proportions");
    if(step<70) Check(std::fabs(a+b-530*size*fit/100)<.02f,"ordinary reach uses fitted lengths without extra stretch");
    for(int r=0;r<3;++r) for(int c=0;c<3;++c)
     Check(std::fabs(solved[2].basis.r[r][c]-hands[hand].basis.r[r][c])<.001f,"hand size and orientation stay exact");
    const float natural=530*size*fit/100;
    if(mode==0 && step==200) {
     const float before=Length(Sub(hands[hand].origin,arms[hand][0].origin))-natural;
     const float after=Length(Sub(hands[hand].origin,chain[0].origin))-natural;
     const float reduction=(before-after)/before;
     smallestReduction=std::min(smallestReduction,reduction);
     Check(reduction>.10f,"forward overreach uses at least ten percent less excess length");
    }
   }
   if(step==0) Check(!std::memcmp(pose,native,sizeof(pose)),"ordinary reachable poses do not move the torso");
   if(step>0) for(int j=7;j<14;++j) Check(Length(Sub(pose[j].origin,last[j].origin))<3,
         "smooth controller reach cannot pop the torso");
   std::memcpy(last,pose,sizeof(last));
  }
 }
 // Near-head reaches must not pull the chest through the headset, including
 // when the starting pose already needs its native clearance correction.
 for(float side:{-1.f,1.f}) for(float eyey:{-1350.f,-1450.f,-1550.f})
 for(float eyez:{-200.f,-100.f,0.f,100.f,200.f}) {
  Frame pose[15]{};
  for(auto& joint:pose) joint.basis=IdentityBasis();
  pose[0].origin={0,-900,0};pose[7].origin={0,-1200,0};pose[14].origin={0,-1500,0};
  Frame arms[2][3]{},hands[2]{};
  for(int hand=0;hand<2;++hand) {
   const int first=hand ? 8 : 11;const float x=hand ? 180.f : -180.f;
   for(int j=0;j<3;++j) arms[hand][j]=pose[first+j]={IdentityBasis(),{x,-1250+j*250.f,0}};
   hands[hand]={IdentityBasis(),{x,-1250,side*700}};
  }
  TorsoEnvelope envelope;Check(envelope.Capture(pose),"clearance fixture valid");
  const Vec eye{0,eyey,eyez};const float before=envelope.Clearance(pose[7],eye,50);
  Check(AssistTorsoReach(pose,arms,hands,1000,100,envelope,eye),"near-head assistance succeeds");
  Check(envelope.Clearance(pose[7],eye,50)+.00001f>=std::min(1.f,before),"near-head reaching never worsens penetration");
 }
 std::printf("PASS: %d torso-assisted reach checks; minimum forward excess-length reduction %.1f%%\n",checks,smallestReduction*100);
}
