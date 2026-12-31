// Authored shotgun hold: 77 degrees of left wrist roll must be shared along
// the arm without moving the hand.
#include "FirstPersonIK.h"
#include <cstdio>
using namespace tr::firstperson;
using namespace tr::motiongun;
static int checks=0,fails=0;
static void Check(bool ok,const char* what) { ++checks;if(!ok) { ++fails;std::printf("FAIL: %s\n",what); } }
static constexpr float Deg=.01745329252f;
// Roll (degrees) a joint adds over rest, about the child bone's axis.
static float Roll(const Basis& parent,const Basis& child,Vec axis) {
    const auto d=RotationProduct(RotationOf(child),RotationInverse(RotationOf(parent)));
    return std::fabs(std::remainder(2*std::atan2(Dot(d.v,axis),d.w),6.28318530718f))/Deg;
}
int main() {
    const Frame rest[3]={{IdentityBasis(),{0,0,0}},{IdentityBasis(),{0,110,0}},{IdentityBasis(),{0,210,0}}};
    for(float twist:{-120.f,-77.f,0.f,40.f,77.f}) for(float bend:{20.f,45.f,100.f}) {
        Frame arm[3]{};
        arm[0]={RotationMatrix(AxisRotation({1,0,0},.5f)),{0,0,0}};
        arm[1]={Multiply(arm[0].basis,RotationMatrix(AxisRotation({1,0,0},bend*Deg))),Transform(arm[0].basis,Vec{0,110,0})};
        arm[2]={Multiply(Multiply(arm[1].basis,RotationMatrix(AxisRotation({0,1,0},twist*Deg))),
                         RotationMatrix(AxisRotation({1,0,0},17*Deg))),
                Add(arm[1].origin,Transform(arm[1].basis,Vec{0,100,0}))};
        Vec lower{},pole=Sub(arm[1].origin,Scale(arm[2].origin,.5f));
        Unit(Sub(arm[2].origin,arm[1].origin),lower);
        Frame hold[3]={arm[0],arm[1],arm[2]};
        Check(ShareWristTwist(hold,rest),"authored hold accepted");
        for(int pass=0;pass<2;++pass) {
            const Frame (&reference)[3]=pass ? hold : arm;
            Frame fix[3]{},out[3]{};
            Check(SolveConnectedTrackedArm(arm,arm[2],pole,reference,fix),"arm solves");
            for(int i=0;i<3;++i) out[i]=Multiply(fix[i],arm[i]);
            const float wrist=Roll(out[1].basis,out[2].basis,lower);
            if(twist==-77.f && bend==45.f) std::printf("%s: wrist roll %.1f degrees\n",pass ? "after" : "before",wrist);
            Check(std::fabs(wrist-std::fabs(twist)/(pass ? 3 : 1))<2,pass ? "wrist keeps a third of the roll" : "authored reference keeps all of it");
            const Vec moved=Sub(out[2].origin,arm[2].origin);
            Check(Dot(moved,moved)<.01f,"hand stays in place");
            float turn=0;for(int r=0;r<3;++r) for(int c=0;c<3;++c) turn+=std::fabs(out[2].basis.r[r][c]-arm[2].basis.r[r][c]);
            Check(turn<.01f,"hand keeps its rotation");
            if(pass) {
                Vec up{};Unit(arm[1].origin,up);
                Check(std::fabs(Roll(arm[0].basis,out[0].basis,up)-std::fabs(twist)/3)<2,"shoulder takes a third");
            }
        }
    }
    std::printf("%s: %d wrist twist checks\n",fails ? "FAILED" : "PASS",checks);
    return fails!=0;
}
