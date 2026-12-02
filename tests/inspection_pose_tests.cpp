#include "ControllerBodyAnchor.h"
#include <array>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int checks=0;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
using Orientations=std::array<Basis,3>;
void Update(ControllerBodyAnchor& a,uint64_t frame,double time,Vec eye,Vec left,Vec right,float base,float body,float yaw,float neck,Vec forward,float drop,float orientation,const Orientations& bases) {
    a.Update(frame,time,eye,left,right,base,body,true,false,yaw,neck,forward,drop,true,orientation
#ifndef INSPECTION_POSE_BASELINE
        ,bases.data()
#endif
        );
}
void StepAfterInspection(ControllerBodyAnchor anchor,uint64_t frame,double time,Vec eye,Vec left,Vec right,float base,float body,float yaw,float neck,Vec forward,float drop,float orientation,const Orientations& bases) {
    for(int hz:{60,90,120}) for(float speed:{.15f,.4f}) for(int direction=0;direction<4;++direction) {
        auto a=anchor;Vec start=a.head,travel{};double first=-1;
        for(int i=1;i<=hz*2;++i) {
            travel=YawVector({0,0,speed*i/hz},direction*1.57079632679f);
            Update(a,frame+i,time+i/double(hz),Add(eye,travel),Add(left,travel),Add(right,travel),base,body,yaw,neck,forward,drop,orientation,bases);
            if(first<0 && Length(Flat(Sub(a.head,start)))>.002f) first=i/double(hz);
        }
        if(first<0 || first>.45 || Length(Flat(Sub(Sub(a.head,start),travel)))>.025f)
            std::printf("step hz=%d speed=%.2f direction=%d first=%.3f error=%.4f\n",hz,speed,direction,first,Length(Flat(Sub(Sub(a.head,start),travel))));
        Check(first>=0 && first<=.45,"a fresh step releases the captured inspection without a long cooldown");
        Check(Length(Flat(Sub(Sub(a.head,start),travel)))<.025f,"fresh four-direction travel is consumed without retaining an inspection offset");
    }
}
void Replay(const char* path,int scenario) {
    const bool tail=scenario==1;
    for(bool mirror:{false,true}) for(bool feedback:{false,true}) {
        FILE* f=nullptr;fopen_s(&f,path,"r");Check(f!=nullptr,"capture opens");
        std::map<uint64_t,Orientations> poses;char line[4096];
        while(fgets(line,sizeof(line),f)) {
            if(strncmp(line,"body-basis: ",12))continue;
            unsigned long long frame;char device[32];Basis b{};
            Check(sscanf(line+12,"%llu %31s %f %f %f %f %f %f %f %f %f",&frame,device,&b.r[0][0],&b.r[0][1],&b.r[0][2],&b.r[1][0],&b.r[1][1],&b.r[1][2],&b.r[2][0],&b.r[2][1],&b.r[2][2])==11,"complete tracked orientation");
            poses[frame][!strcmp(device,"head")?0:!strcmp(device,"left")?1:2]=b;
        }
        rewind(f);ControllerBodyAnchor anchor;BodyFollower follower;BodyFollowSettings settings;
        Vec planted{},stepStart{},stepEnd{},eyeStart{},eyeEnd{},previous{},recordedStart{};double firstTime=-1;float rotationTravel=0;int stepChecks=0;int checked=0;bool appended=false,haveStart=false,haveEnd=false;
        while(fgets(line,sizeof(line),f)) {
            if(!strncmp(line,"body-input-reset",16)){anchor.Reset();follower.Reset();continue;}
            if(strncmp(line,"body-input: ",12))continue;
            unsigned long long frame;double time;float base,body,yaw,neck;int tracked,walking;Vec eye,left,right,forward;
            Check(sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",&frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,&left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z)==20,"complete tracked positions");
            const char* dropText=strstr(line," drop="),*orientationText=strstr(line," orientation-yaw=");
            float drop=dropText?float(atof(dropText+6)):0,orientation=orientationText?float(atof(orientationText+17)):yaw;
            Check(poses.count(frame)!=0,"positions paired with actual orientation matrices");
            auto bases=poses[frame];
            float recordedX=0,recordedZ=0;
            if(scenario==4) Check(sscanf(strstr(line," -> ")+4,"%f %f",&recordedX,&recordedZ)==2,"recorded anchor is available for preservation comparison");
            if(mirror) {
                eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;
                std::swap(left,right);std::swap(bases[1],bases[2]);
                for(auto& b:bases) for(int r=0;r<3;++r) for(int c=0;c<3;++c) if((r==0)!=(c==0))b.r[r][c]=-b.r[r][c];
                base=-base;body=-body;yaw=-yaw;orientation=-orientation;recordedX=-recordedX;
            }
            if(feedback && follower.valid) body=BodyAngle(follower.yaw-follower.base);
            // Preserve explicit analog movement in the earlier part of each run.
            anchor.Update(frame,time,eye,left,right,base,body,tracked,walking,yaw,neck,forward,drop,true,orientation
#ifndef INSPECTION_POSE_BASELINE
                ,bases.data()
#endif
                );
            if(feedback) follower.Update(frame,time,base,base+body,base+yaw,{},{},walking,settings,anchor.head,false,true,0,anchor.held,true,
                anchor.heading.active?BodyAngle(base+anchor.heading.target):NAN,anchor.rotating);
            if(firstTime<0) firstTime=time;
            const double elapsed=time-firstTime;
            if(scenario==4 && elapsed>20 && elapsed<55) {
                Check(!walking,"labelled turn window contains no analog walking");
                rotationTravel+=Length(Flat(Sub(anchor.head,previous)));++checked;
            }
            if(scenario==4 && elapsed>130 && elapsed<162) {
                if(!haveStart){stepStart=anchor.head;recordedStart={recordedX,0,recordedZ};haveStart=true;}
                const Vec recorded=Sub({recordedX,0,recordedZ},recordedStart);
                if(Length(Sub(Flat(Sub(anchor.head,stepStart)),recorded))>=.01f) std::printf("sidestep mismatch frame=%llu delta=(%.6f %.6f) recorded=(%.6f %.6f)\n",frame,anchor.head.x-stepStart.x,anchor.head.z-stepStart.z,recorded.x,recorded.z);
                Check(Length(Sub(Flat(Sub(anchor.head,stepStart)),recorded))<.01f,"turn correction preserves every later sidestep pose within 1 cm");
                ++stepChecks;
            }
            previous=anchor.head;
            if(scenario==3) {
                ++checked;
                Check(!walking && !anchor.translating && anchor.held,"complete earlier planted recording rejects physical translation with actual orientations");
            }
            if(scenario==2 && frame==6330){stepStart=anchor.head;eyeStart=eye;haveStart=true;}
            if(scenario==2 && frame==6420){stepEnd=anchor.head;eyeEnd=eye;haveEnd=true;}
            if(tail && frame==4900) planted=anchor.head;
            if(tail && frame>=4900 && frame<=5400) {
                ++checked;
                if(anchor.translating || Length(Flat(Sub(anchor.head,planted)))>.00001f)std::printf("unexpected travel at pose %llu\n",frame);
                Check(!walking && !anchor.translating,"user-labelled final planted glances cannot become physical steps");
                Check(Length(Flat(Sub(anchor.head,planted)))<.00001f,"entire final glance sequence retains its body position");
            }
            if(tail && frame==5360){StepAfterInspection(anchor,frame,time,eye,left,right,base,body,yaw,neck,forward,drop,orientation,bases);appended=true;}
            if(scenario==0 && frame==5750){stepStart=anchor.head;haveStart=true;}
            if(scenario==0 && frame==5850){stepEnd=anchor.head;haveEnd=true;}
        }
        fclose(f);
        if(tail) Check(checked==501 && appended,"full final glance segment and immediate walking tested");
        else if(scenario==4) {
            Check(checked>1600 && stepChecks>1600,"both labelled windows fully exercised");
            std::printf("rotation translation path %.4f m; %d preserved sidestep poses\n",rotationTravel,stepChecks);
            Check(rotationTravel<.20f,"labelled in-place rotation no longer produces the old 1.54 m translation path");
        }
        else if(scenario==3) Check(checked==1711,"entire earlier planted session exercises actual device orientations");
        else if(scenario==2) {
            Check(haveStart && haveEnd,"newly reported missed left sidestep is present");
            const Vec actual=Flat(Sub(stepEnd,stepStart)),tracked=Flat(Sub(eyeEnd,eyeStart));
            std::printf("reported sidestep: body=(%.3f %.3f), HMD=(%.3f %.3f)\n",actual.x,actual.z,tracked.x,tracked.z);
            Check(actual.x*(mirror?-1:1)<-.25f,"reported left sidestep moves the body, including mirrored right sidestep");
            Check(Length(Sub(actual,tracked))<.05f,"reported step is consumed without excessive extra movement or retained offset");
        }
        else {
            Check(haveStart && haveEnd,"prior recovered lateral interval tested with orientations");
            Check((stepEnd.x-stepStart.x)*(mirror?-1:1)>.15f,"previously recovered sideways movement remains available");
        }
        std::printf("%s %s %s: passed\n",tail?"final glances":scenario==4?"labelled rotation and sidesteps":scenario==2?"reported sidestep":scenario==3?"full planted session":"prior lateral travel",mirror?"mirrored":"recorded",feedback?"feedback":"replay");
    }
}
int main(int argc,char** argv){Check(argc==6,"all positive and negative captures supplied");Replay(argv[1],1);Replay(argv[2],0);Replay(argv[3],2);Replay(argv[4],3);Replay(argv[5],4);std::printf("PASS: %d tracked inspection pose checks\n",checks);}
