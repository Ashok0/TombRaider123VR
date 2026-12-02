#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
void FixedPivot() {
    for(int hz:{60,90,120}) for(float sign:{-1.f,1.f}) for(Vec model:{Vec{0,0,.15f},Vec{.04f,0,.34f}}) {
        ControllerBodyAnchor anchor;BodyFollower body;BodyFollowSettings settings;
        Vec firstRoot{},firstHead{};
        for(int i=0;i<hz*15;++i) {
            const float t=i/float(hz),turn=sign*std::min(t,10.f)*.9f;
            const float glance=t>10 ? .6f*std::sin((t-10)*3) : 0;
            const Vec forward=YawVector({0,0,1},turn+glance);
            const Vec eye=Add({0,1.7f,0},Scale(forward,.15f));
            const Vec left=YawVector({-.2f,1.3f,.35f},turn),right=YawVector({.2f,1.3f,.35f},turn);
            anchor.Update(i+1,1.+t,eye,left,right,0,body.yaw,true,false,turn+glance,.15f,forward);
            // Production computes the posture goal before the angular update,
            // then resolves final render placement using the updated yaw.
            const Vec meshEye=Sub(eye,anchor.MeshOffset(model,body.yaw));
            body.Update(i+1,1.+t,0,turn+glance,0,Sub(meshEye,YawVector(model,body.yaw)),{},false,settings,
                meshEye,false,true,0,anchor.held,true,anchor.heading.active?anchor.heading.target:NAN,anchor.rotating,true);
            const Vec rendered=Sub(Sub(eye,anchor.MeshOffset(model,body.yaw)),YawVector(model,body.yaw));
            if(i==0){firstRoot=rendered;firstHead=anchor.head;}
            Check(Length(Flat(Sub(anchor.head,firstHead)))<.00001f,"turns and immediate glances cannot move the collision anchor");
            Check(Length(Flat(Sub(rendered,firstRoot)))<.00001f,"final rendered pelvis stays fixed through repeated physical revolutions");
            Check(Length(Flat(Sub(body.root,firstRoot)))<.00001f,"IK footprint does not orbit a rotating eye offset");
        }
        Check(std::fabs(BodyAngle(body.yaw-sign*9.f))<.03f,"fixed pelvis retains physical turn tracking");
        const float trackingYaw=body.yaw;
        const Vec eye=anchor.sampleEye,left=anchor.sampleHands[0],right=anchor.sampleHands[1];
        for(int i=1;i<=hz*4;++i) {
            const float base=sign*6.28318530718f*i/(hz*4);
            const double now=16.+i/double(hz);
            anchor.Update(hz*15+i,now,eye,left,right,base,trackingYaw,true,false,trackingYaw,.15f,YawVector({0,0,1},trackingYaw));
            const Vec meshEye=YawVector(Sub(eye,anchor.MeshOffset(model,trackingYaw)),base);
            const Vec goal=Sub(meshEye,YawVector(model,base+trackingYaw));
            body.Update(hz*15+i,now,base,base+trackingYaw,base+trackingYaw,goal,{},false,settings,meshEye,false,true,0,true,true,NAN,false,true);
            Check(Length(Flat(Sub(body.root,YawVector(firstRoot,base))))<.00002f,"stick turns after physical turning preserve the shared pelvis and foot pivot");
        }
    }
}
void GlanceAfterStep() {
    for(int hz:{60,90,120}) for(int direction=0;direction<4;++direction) {
        ControllerBodyAnchor anchor;Vec eye{},left{},right{};
        for(int i=0;i<hz*3;++i) {
            const Vec travel=YawVector({0,0,std::max(0.f,i/float(hz)-1)*.4f},direction*1.5707963f);
            eye=Add({0,1.7f,.15f},travel);left=Add({-.2f,1.3f,.3f},travel);right=Add({.2f,1.3f,.3f},travel);
            anchor.Update(i+1,1.+i/double(hz),eye,left,right,0,0,true,false,0,.15f,{0,0,1});
        }
        Check(anchor.translating,"glance starts immediately after a physical step");
        const Vec planted=anchor.head,model{0,0,.34f};
        for(int i=1;i<hz*2;++i) {
            const float yaw=.6f*std::sin(i*3.f/hz);const Vec forward=YawVector({0,0,1},yaw);
            const Vec h=Add(eye,Add(Sub(Scale(forward,.15f),{0,0,.15f}),{.10f*std::sin(i*3.f/hz),0,0}));
            anchor.Update(hz*3+i+1,4.+i/double(hz),h,left,right,0,0,true,false,yaw,.15f,forward);
            Check(Length(Flat(Sub(anchor.head,planted)))<.00001f,"a glance cannot spend the preceding step's controller history");
            const Vec root=Sub(Sub(h,anchor.MeshOffset(model,0)),model);
            Check(Length(Flat(Sub(root,Sub(planted,model))))<.00001f,"post-step glance leaves final pelvis fixed");
        }
    }
}
void CapturedTravel(const char* path) {
    for(bool mirrored:{false,true}) {
        FILE* f=nullptr;fopen_s(&f,path,"r");Check(f!=nullptr,"latest mixed-motion capture opens");
        ControllerBodyAnchor anchor;char line[4096];Vec start{},finish{};bool haveStart=false,haveEnd=false;
        int poses=0;const Vec model{0,0,.34f};
        while(fgets(line,sizeof(line),f)) {
            if(!strncmp(line,"body-input-reset",16)){anchor.Reset();continue;}
            if(strncmp(line,"body-input: ",12))continue;
            unsigned long long frame;double time;float base,body,yaw,neck;int tracked,walking;Vec eye,left,right,forward;
            Check(sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",&frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,&left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z)==20,"complete recorded devices");
            const char* drop=strstr(line," drop="),*orientation=strstr(line," orientation-yaw=");
            float rawYaw=orientation?float(atof(orientation+17)):yaw;
            if(mirrored){eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;std::swap(left,right);base=-base;body=-body;yaw=-yaw;rawYaw=-rawYaw;}
            const Vec before=anchor.head;const bool valid=anchor.valid && time>=anchor.time && time-anchor.time<=.5 && base==anchor.base;
            anchor.Update(frame,time,eye,left,right,base,body,tracked,walking,yaw,neck,forward,drop?float(atof(drop+6)):0,true,rawYaw);
            ++poses;
            if(valid && !walking && !anchor.translating) Check(Length(Flat(Sub(anchor.head,before)))<.00001f,"no position change without accepted travel in the full latest recording");
            // This interval contains common lateral travel of the tracked
            // devices with a stable head orientation. The old body never moved.
            if(frame==5750){start=anchor.head;haveStart=true;}
            if(frame==5850){finish=anchor.head;haveEnd=true;}
            // Rendering uses current yaw, never an independent HMD recenter.
            const Vec rendered=Sub(Sub(eye,anchor.MeshOffset(model,body)),YawVector(model,body));
            const Vec expected=Sub(anchor.head,YawVector(model,anchor.positionYaw));
            Check(Length(Flat(Sub(rendered,expected)))<.00001f,"recorded render placement has exactly one translation owner");
        }
        fclose(f);Check(poses>6500 && haveStart && haveEnd,"entire mixed session exercised");
        Check((finish.x-start.x)*(mirrored?-1:1)>.15f,"previously locked lateral travel now moves the body in either direction");
        std::printf("%s: recovered %.1f cm lateral travel in formerly locked interval\n",mirrored?"mirrored":"recorded",Length(Flat(Sub(finish,start)))*100);
    }
}
int main(int argc,char** argv){Check(argc==2,"recording supplied");FixedPivot();GlanceAfterStep();CapturedTravel(argv[1]);std::printf("PASS: %d body position ownership checks\n",checks);}
