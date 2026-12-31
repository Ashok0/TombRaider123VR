#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
int main(int argc,char** argv) {
    Check(argc==2,"planted-foot recording supplied");
    for(bool mirror:{false,true}) for(bool feedback:{false,true}) {
        FILE* file=nullptr;fopen_s(&file,argv[1],"r");Check(file!=nullptr,"capture opens");
        ControllerBodyAnchor anchor;BodyFollower follower;BodyFollowSettings settings;
        char line[4096]{};int samples=0,oldSteps=0,turns=0;Vec planted{},rendered{};
        while(std::fgets(line,sizeof(line),file)) {
            unsigned long long frame=0;double time=0;float base=0,body=0,yaw=0,neck=0,x=0,z=0;
            int tracked=0,walking=0,held=0,turn=0,move=0;Vec eye{},left{},right{},forward{};
            Check(std::sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f -> %f %f %d %d %d",
                &frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,
                &left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z,
                &x,&z,&held,&turn,&move)==25,"complete recorded input");
            const char* drop=std::strstr(line," drop=");
            const char* orientation=std::strstr(line," orientation-yaw=");
            Check(orientation!=nullptr,"full headset orientation included");
            float orientationYaw=float(std::atof(orientation+17));
            if(mirror) {eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;
                std::swap(left,right);base=-base;body=-body;yaw=-yaw;orientationYaw=-orientationYaw;}
            if(feedback && follower.valid) body=follower.yaw;
            anchor.Update(frame,time,eye,left,right,base,body,tracked!=0,walking!=0,yaw,neck,forward,
                drop?float(std::atof(drop+6)):0.f
#ifndef PLANTED_TRAVEL_BASELINE
                ,true,orientationYaw
#endif
                );
            if(feedback) follower.Update(frame,time,0,yaw,0,{}, {},false,settings,
                anchor.head,false,true,0,true,true,anchor.heading.active?anchor.heading.target:NAN,anchor.rotating);
            ++samples;oldSteps+=move!=0;turns+=anchor.rotating;
            if(anchor.translating || !anchor.held) std::printf("Unexpected step at %llu\n",frame);
            Check(!walking && !anchor.translating && anchor.held,"entire planted-foot test never authorizes a physical step");
            // The initial body turn precedes the repeated left/right glances.
            // Check the actual render anchor as well as the movement flag.
            if(frame==1050) {planted=anchor.head;rendered=anchor.renderHead;}
            if(frame>1050) {
                Check(!anchor.rotating,"later glances do not restart body rotation");
                Check(Length(Flat(Sub(anchor.head,planted)))<.00001f,"glances keep the physical anchor planted");
                Check(Length(Flat(Sub(anchor.renderHead,rendered)))<.00001f,"glances keep the rendered body planted");
            }
        }
        std::fclose(file);
        Check(samples==1711 && oldSteps==203,"entire reported session is exercised, including all old false steps");
        Check(turns>150,"initial rotation remains available");
        std::printf("%s %s: %d poses; 203 old false-step poses now planted; initial rotation retained\n",
            mirror?"mirrored":"recorded",feedback?"feedback":"replay",samples);
    }
    // Actual walking while looking down, including a head glance and small
    // opposing hand noise, must still work in every direction and at low speed.
    for(int hz:{60,90,120}) for(float speed:{.1f,.2f,.6f}) for(int direction=0;direction<4;++direction) {
        ControllerBodyAnchor anchor;Vec start{},travel{};int permitted=0;
        for(int i=0;i<hz*5;++i) {
            const float elapsed=std::max(0.f,float(i)/hz-1.f),yaw=.2f*std::sin(elapsed);
            const Vec forward=YawVector({0,-.9f,std::sqrt(.19f)},yaw);
            travel=YawVector({0,0,speed*elapsed},direction*1.5707963f);
            const Vec eye=Add(Add({0,1.7f,0},Scale(Flat(forward),.15f)),travel);
            const float noise=.0005f*std::sin(i*.13f);
            anchor.Update(i+1,1.+i/double(hz),eye,Add(travel,{-.2f+noise,1.4f,.3f}),
                Add(travel,{.2f-noise,1.4f,.3f}),0,0,true,false,yaw,.15f,forward);
            if(!i) start=anchor.head;
            if(anchor.translating) ++permitted;
        }
        if(permitted<=hz*2) std::printf("walking hz=%d speed=%.3f direction=%d accepted=%d error=%.4f\n",hz,speed,direction,permitted,Length(Flat(Sub(Sub(anchor.head,start),travel))));
        Check(permitted>hz*2,"slow and normal walking remain responsive during downward glances");
        Check(Length(Flat(Sub(Sub(anchor.head,start),travel)))<.03f,"walking consumes confirmed travel without a new large deadzone");
    }
    std::printf("PASS: %d planted glance travel checks\n",checks);
}
