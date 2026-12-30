#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
float TestStartupCalibration() {
    constexpr float standingHeight=2.15868568f;
    for(int hz:{60,90,120}) {
        AutoBodyCalibration calibration;calibration.Observe(1,0);
        // The actual failing calibration took this lowered, downward-facing
        // pose as neutral, adding 29.6 cm when the player looked up again.
        for(int i=0;i<hz*3;++i) {
            const Vec head{-.26257f,1.86296284f,.09493f};
#ifdef TRANSITION_BASELINE
            const bool ready=calibration.Ready(true,head,1.+i/double(hz));
#else
            const bool ready=calibration.Ready(true,head,1.+i/double(hz),{.1238488f,-.9583405f,.2573808f});
#endif
            Check(!ready,"automatic calibration must not capture a stable downward inspection as standing");
        }
        bool captured=false;float neutral=0;
        for(int i=0;i<hz;++i) {
            const Vec head{-.283416f,standingHeight,.166894f};
            if(calibration.Ready(true,head,4.+i/double(hz)
#ifndef TRANSITION_BASELINE
                ,{-.0958513f,.0543712f,.99391f}
#endif
                )) {
                Check(i/double(hz)>=.25,"upright calibration still waits for a stable pose");
                captured=true;neutral=head.y;
            }
        }
        Check(captured && std::fabs(neutral-standingHeight)<.00001f,"returning upright captures the correct camera height");
    }
    return standingHeight;
}
void TestImmediateGlance() {
    for(int hz:{60,90,120}) for(float sign:{-1.f,1.f}) for(float pitch:{0.f,-.75f}) {
        ControllerBodyAnchor anchor;float body=0;Vec left{},right{},forward{},eye{};
        for(int i=0;i<=hz*2;++i) {
            const float yaw=sign*i/float(hz)*.7f;
            forward=YawVector({0,pitch,std::sqrt(1-pitch*pitch)},yaw);
            eye=Add({0,1.7f,0},Scale(Flat(forward),.15f));
            left=YawVector({-.2f,1.3f,.35f},yaw);right=YawVector({.2f,1.3f,.35f},yaw);
            anchor.Update(i+1,1.+i/double(hz),eye,left,right,0,body,true,false,yaw,.15f,forward);
            if(anchor.heading.active) body=anchor.heading.target;
        }
        Check(anchor.rotating,"immediate glance begins during active turn continuation, without settling");
        const Vec held=anchor.head,rendered=anchor.renderHead;
        const auto parkedLeft=left,parkedRight=right;
        for(int i=1;i<=hz;++i) {
            const float yaw=sign*(1.4f+.4f*std::sin(i/float(hz)*3.f));
            forward=YawVector({0,pitch,std::sqrt(1-pitch*pitch)},yaw);
            eye=Add({0,1.7f,0},Scale(Flat(forward),.15f));
            // Nonzero sensor noise must not renew the preceding physical turn.
            const Vec noise{.0002f*std::sin(i*.3f),0,.0002f*std::cos(i*.2f)};
            anchor.Update(hz*2+i+1,3.+i/double(hz),eye,Add(parkedLeft,noise),Add(parkedRight,noise),
                0,body,true,false,yaw,.15f,forward);
            if(anchor.heading.active) body=anchor.heading.target;
            Check(Length(Flat(Sub(anchor.head,held)))<.00001f,"first head-only glance pose cannot consume turn placement grace");
            Check(Length(Flat(Sub(anchor.renderHead,rendered)))<.00001f,"immediate glance cannot move the final render anchor");
        }
    }
}
int main(int argc,char** argv) {
    Check(argc>=2,"recorded turn/glance sequence supplied");
    const float neutral=argc>2 ? 2.15868568f : TestStartupCalibration();
    TestImmediateGlance();
    for(bool mirror:{false,true}) for(bool feedback:{false,true}) {
        FILE* file=nullptr;fopen_s(&file,argv[1],"r");Check(file!=nullptr,"recording opens");
        ControllerBodyAnchor anchor;BodyFollower follower;BodyFollowSettings settings;
        char line[4096]{};Vec planted{},rendered{};int turns=0,glances=0;
        while(std::fgets(line,sizeof(line),file)) {
            unsigned long long frame=0;double time=0;float base=0,body=0,yaw=0,neck=0;
            int tracked=0,walking=0;Vec eye{},left{},right{},forward{};
            Check(std::sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",
                &frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,
                &left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z)==20,"complete tracking pose");
            const char* raw=std::strstr(line," orientation-yaw=");Check(raw!=nullptr,"observed headset orientation is present");
            float orientation=float(std::atof(raw+17));
            if(mirror) {eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;std::swap(left,right);
                base=-base;body=-body;yaw=-yaw;orientation=-orientation;}
            if(feedback && follower.valid) body=follower.yaw;
            anchor.Update(frame,time,eye,left,right,base,body,tracked!=0,walking!=0,yaw,neck,forward,
                neutral-eye.y,true,orientation);
            if(feedback) follower.Update(frame,time,0,yaw,0,{},{},false,settings,anchor.head,false,true,0,true,true,
                anchor.heading.active?anchor.heading.target:NAN,anchor.rotating);
            if(frame>=12660 && frame<=12820 && anchor.rotating) ++turns;
            if(frame==12860) {planted=anchor.head;rendered=anchor.renderHead;}
            if(frame>=12860) {
                ++glances;
                Check(!anchor.rotating && !anchor.translating,"post-turn glances cannot renew the old turn or start walking");
                Check(Length(Flat(Sub(anchor.head,planted)))<.00001f,"post-turn glances keep the physical anchor fixed");
                Check(Length(Flat(Sub(anchor.renderHead,rendered)))<.00001f,"post-turn glances keep final mesh placement fixed");
            }
        }
        std::fclose(file);Check(turns>=150 && glances>400,"real rotation and the full following glance sequence are covered");
        std::printf("%s %s: %d active turn poses, %d immediately planted glance poses\n",mirror?"mirrored":"recorded",feedback?"feedback":"replay",turns,glances);
    }
    std::printf("PASS: %d startup calibration and turn/glance transition checks\n",checks);
}
