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
// Feet together (one a little ahead) in the air, apart on the ground.
void Landing(int hz,float yaw,bool setOff) {
    JumpBodyBlend blend;
    const Frame reference{RotationMatrix(AxisRotation({0,1,0},yaw)),{3,0,-2}};Frame inverse{};Inverse(reference,inverse);
    auto legs=[&](Frame (&pose)[15],float spread,float stride,float bend) {
        Pose(reference,pose,false,0);
        Frame target[4]={pose[0],pose[7],pose[3],pose[6]};
        for(int leg=0;leg<2;++leg) {
            const float side=leg ? 1.f : -1.f;
            target[2+leg].origin=Multiply(reference,Frame{IdentityBasis(),{side*spread,-bend,side*stride}}).origin;
            target[2+leg].basis=Multiply(reference.basis,RotationMatrix(AxisRotation({0,1,0},side*spread)));
        }
        target[0].origin.y+=.03f;target[1].origin.y+=.03f;
        Check(ReposeTorso(pose,target,Transform(reference.basis,{0,0,1})),"test pose");
    };
    auto local=[&](const Frame& f) { return Multiply(inverse,f).origin; };
    Frame pose[15]{},before[15]{};uint64_t serial=1;double now=1;
    for(int n=0;n<hz/2;++n,now+=1./hz) { legs(pose,.05f,.08f,.06f);blend.Apply(&blend,serial++,now,1,true,reference,pose); }
    for(int j=0;j<15;++j) before[j]=pose[j];
    const float gapAir=Length(Sub(local(pose[3]),local(pose[6])));
    float halfway=0,last=-1,fastest=0,knee=0,lowest=-9;int arrived=-1;
    for(int n=0;n<hz;++n,now+=1./hz) {
        const bool moving=setOff && n>hz/10;
        legs(pose,.17f,0,0);Frame want[15]{};for(int j=0;j<15;++j) want[j]=pose[j];
        Check(blend.Apply(&blend,serial++,now,0,true,reference,pose,!moving),"landing accepted");
        for(int j:{1,2,3,4,5,6}) Check(std::fabs(Length(Sub(pose[j].origin,pose[parent[j]].origin))-Length(Sub(want[j].origin,want[parent[j]].origin)))<.0005f,"landing keeps the legs connected");
        const Vec l=local(pose[3]),r=local(pose[6]);const float gap=r.x-l.x;
        for(int j=1;j<7;++j) fastest=std::max(fastest,Length(Sub(pose[j].origin,before[j].origin))*(j%3==0 ? 1.f : 0.f));
        for(int j:{2,5}) knee=std::max(knee,Length(Sub(pose[j].origin,before[j].origin)));
        lowest=std::max(lowest,std::max(l.y,r.y));
        if(n==0) Check(std::fabs(gap-.1f)<.012f,"feet touch down where they were in the air");
        Check(gap>=last-.0001f,"feet only ever move apart");last=gap;
        if(n==int(hz*.2)) halfway=gap;
        if(n>hz/10) Check(std::max(l.y,r.y)>-.0005f && std::min(l.y,r.y)>-.0005f,"both feet are on the floor after a tenth of a second");
        bool same=true;for(int j=0;j<15;++j) same=same && Length(Sub(pose[j].origin,want[j].origin))<.0005f;
        if(same && arrived<0) arrived=n;
        Frame again[15]{};for(int j=0;j<15;++j) { again[j]=want[j];before[j]=pose[j]; }
        blend.Apply(&blend,serial-1,now,0,true,reference,again,!moving);
        for(int j=0;j<15;++j) Check(Length(Sub(pose[j].origin,again[j].origin))<.00002f,"both eyes see the same feet");
    }
    (void)gapAir;
    Check(lowest<.0005f,"feet never go through the floor");
    if(!setOff) Check(halfway>.16f && halfway<.28f,"halfway through, the feet are halfway apart");
    Check(arrived>0 && arrived<=int(hz*(setOff ? .33f : .46f))+1,"the glide ends in the exact stance");
    // The old behaviour covered this in one frame: 15 cm.
    Check(fastest<1.9f/hz && knee<2.6f/hz,"no joint jumps");
    if(yaw==0) std::printf("  %d Hz%s: fastest foot %.1f mm, knee %.1f mm a frame, done after %.2f s\n",hz,setOff?" setting off":"",fastest*1000,knee*1000,double(arrived)/hz);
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
            Check(blend.Apply(&blend,hz+n+2,2.02+double(n)/hz,0,true,reference,pose,true),"ordinary landing blends back to live IK");
            if(n>hz*.45f) Check(Length(Sub(pose[3].origin,left.origin))<.0001f && Length(Sub(pose[6].origin,right.origin))<.0001f,
                "grounded return ends on the solved floor contacts");
        }
        Landing(hz,yaw,false);Landing(hz,yaw,true);
        Pose(reference,pose,true,.8f);Frame native[15]{};for(int j=0;j<15;++j) native[j]=pose[j];
        blend.Apply(&blend,hz*2,3,2,true,reference,pose);
        for(int j=0;j<15;++j) Check(Length(Sub(pose[j].origin,native[j].origin))<.00002f,"hard landing retains its authored impact pose");
    }
    std::printf("PASS: %d jump body blend checks\n",checks);
}
