#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
int main(int argc,char** argv) {
    Check(argc==2,"recording supplied");
    for(bool mirror:{false,true}) for(bool feedback:{false,true}) {
        FILE* file=nullptr;fopen_s(&file,argv[1],"r");Check(file!=nullptr,"capture opens");
        ControllerBodyAnchor anchor;BodyFollower follower;BodyFollowSettings settings;
        char line[4096]{};int turns=0,accepted=0,glances=0;uint64_t first=0;
        while(std::fgets(line,sizeof(line),file)) {
            unsigned long long frame=0;double time=0;float base=0,body=0,yaw=0,neck=0;
            int tracked=0,walking=0;Vec eye{},left{},right{},forward{};
            Check(std::sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",
                &frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,
                &left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z)==20,"complete sample");
            const char* drop=std::strstr(line," drop=");
            if(mirror) {eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;
                std::swap(left,right);base=-base;body=-body;yaw=-yaw;}
            // Feed the rendered yaw back during the failing turn, so its
            // recovery is not dependent on the old, frozen body in the log.
            if(feedback && frame>=13410) {
                if(!follower.valid) {follower.valid=true;follower.yaw=body;follower.base=0;follower.time=time;}
                body=follower.yaw;
            }
            anchor.Update(frame,time,eye,left,right,base,body,tracked!=0,walking!=0,yaw,neck,forward,
                drop?float(std::atof(drop+6)):0.f);
            if(feedback && frame>=13410) follower.Update(frame,time,0,yaw,0,{}, {},false,settings,
                anchor.head,false,true,0,true,true,anchor.heading.active?anchor.heading.target:NAN,anchor.rotating);
            if(frame>=13070 && frame<=13250) {++glances;Check(!anchor.rotating,"preceding head glances remain planted");}
            if(frame>=13410 && frame<=13440) Check(!anchor.rotating,"looking down before the turn stays planted");
            if(frame>=13440 && anchor.rotating && !first) first=frame;
            if(frame>=13480 && frame<=13550) {++turns;accepted+=anchor.rotating && anchor.heading.active;}
            if(frame>=13490 && frame<=13550)
                // The controller-derived torso may differ from gaze by the
                // ordinary 30-degree neck range; do not force HMD-facing IK.
                Check(std::fabs(BodyAngle(anchor.heading.target-yaw))<(feedback?.523599f:.25f),"recovery retains accumulated controller facing");
            if(feedback && frame>=13510 && frame<=13550)
                Check(std::fabs(BodyAngle(follower.yaw-yaw))<.523599f,"rendered body catches up to the recorded physical turn");
        }
        std::fclose(file);
        std::printf("%s %s: first turn %llu, active %d/%d; %d planted glance samples\n",
            mirror?"mirrored":"recorded",feedback?"feedback":"replay",(unsigned long long)first,accepted,turns,glances);
        Check(glances>150 && turns>60 && accepted==turns && first>=13440 && first<=13480,"turn recovers before standing discards its origin");
    }
    std::printf("PASS: %d rising roomscale turn checks\n",checks);
}
