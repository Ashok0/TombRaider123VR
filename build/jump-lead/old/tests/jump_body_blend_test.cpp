#include "JumpBodyBlend.h"
#include <cstdio>
#include <cstdlib>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* text) {++checks;if(!ok){std::printf("FAIL: %s\n",text);std::exit(1);}}
constexpr int parent[15]={-1,0,1,2,0,4,5,0,7,8,9,7,11,12,7};
void Pose(const Frame& reference,Frame (&pose)[15],bool airborne,float angle) {
    const Vec p[15]={{0,-.5f,0},{-.1f,0,0},{0,.25f,0},{0,.25f,0},{.1f,0,0},{0,.25f,0},{0,.25f,0},
        {0,-.15f,0},{.18f,-.05f,0},{0,.24f,0},{0,.21f,0},{-.18f,-.05f,0},{0,.24f,0},{0,.21f,0},{0,-.2f,0}};
    for(int j=0;j<15;++j) {
        Frame local{IdentityBasis(),p[j]};
        if(airborne && (j==1 || j==4 || j==7)) local.basis=RotationMatrix(AxisRotation({1,0,0},angle));
        pose[j]=Multiply(parent[j]<0 ? reference : pose[parent[j]],local);
    }
}
int main() {
    for(int hz:{60,90,120}) for(float yaw:{0.f,1.3f,-2.8f}) {
        JumpBodyBlend blend;Frame pose[15]{},start[15]{};
        Frame reference{RotationMatrix(AxisRotation({0,1,0},yaw)),{10,0,20}};
        Pose(reference,pose,false,0);
        Check(blend.Apply(&blend,1,1,0,true,reference,pose),"grounded live pose seeds jump blend");
        Frame inverse{};Inverse(reference,inverse);
        for(int j=0;j<15;++j) start[j]=Multiply(inverse,pose[j]);
        for(int n=0;n<hz;++n) {
            const double now=1.02+double(n)/hz;
            reference.origin={10+n*.02f,-1-n*.03f,20}; // Travel must never be filtered.
            Pose(reference,pose,true,.7f+n*.002f);Frame desired[15]{};
            for(int j=0;j<15;++j) desired[j]=pose[j];
            Check(blend.Apply(&blend,n+2,now,1,true,reference,pose),"authored jump accepts live transition");
            Inverse(reference,inverse);
            if(n==0) for(int j=0;j<15;++j) Check(Length(Sub(Multiply(inverse,pose[j]).origin,start[j].origin))<.00001f,
                "takeoff starts at the previous pose while carrying native jump travel immediately");
            for(int j=1;j<15;++j) Check(std::fabs(Length(Sub(pose[j].origin,pose[parent[j]].origin))-
                Length(Sub(desired[j].origin,desired[parent[j]].origin)))<.00002f,"jump blend preserves connected bone lengths");
            if(n>hz/4) for(int j=0;j<15;++j) Check(Length(Sub(pose[j].origin,desired[j].origin))<.00002f,
                "short transition expires into the live authored jump instead of freezing an animation");
            Frame repeat[15]{};for(int j=0;j<15;++j) repeat[j]=desired[j];
            blend.Apply(&blend,n+2,now,1,true,reference,repeat);
            for(int j=0;j<15;++j) Check(Length(Sub(pose[j].origin,repeat[j].origin))<.00002f,"stereo repeat cannot advance jump animation blend");
        }
        for(int n=0;n<hz/2;++n) {
            Pose(reference,pose,false,0);const Frame left=pose[3],right=pose[6];
            Check(blend.Apply(&blend,hz+n+2,2.02+double(n)/hz,0,true,reference,pose),"ordinary landing blends back to live IK");
            Check(Length(Sub(pose[3].origin,left.origin))<.0001f && Length(Sub(pose[6].origin,right.origin))<.0001f,
                "grounded return preserves the solved floor contacts");
        }
        Pose(reference,pose,true,.8f);Frame native[15]{};for(int j=0;j<15;++j) native[j]=pose[j];
        blend.Apply(&blend,hz*2,3,2,true,reference,pose);
        for(int j=0;j<15;++j) Check(Length(Sub(pose[j].origin,native[j].origin))<.00002f,"hard landing retains its authored impact pose");
    }
    std::printf("PASS: %d jump body blend checks\n",checks);
}
