#include "ControllerBodyAnchor.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tr::firstperson;
using namespace tr::motiongun;
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    for(bool mirror:{false,true}) {
        FILE* file=nullptr;if(fopen_s(&file,argv[1],"r") || !file) return 2;
        ControllerBodyAnchor anchor;char line[4096]{};
        int glances=0,falseTurns=0,turns=0,accepted=0;uint64_t first=0;
        while(std::fgets(line,sizeof(line),file)) {
            unsigned long long frame=0;double time=0;float base=0,body=0,yaw=0,neck=0;
            int tracked=0,walking=0;Vec eye{},left{},right{},forward{};
            if(std::sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",
                &frame,&time,&base,&body,&tracked,&walking,&yaw,&neck,&eye.x,&eye.y,&eye.z,
                &left.x,&left.y,&left.z,&right.x,&right.y,&right.z,&forward.x,&forward.y,&forward.z)!=20) return 2;
            const char* drop=std::strstr(line," drop=");
            if(mirror) {eye.x=-eye.x;left.x=-left.x;right.x=-right.x;forward.x=-forward.x;
                std::swap(left,right);base=-base;body=-body;yaw=-yaw;}
            anchor.Update(frame,time,eye,left,right,base,body,tracked!=0,walking!=0,yaw,neck,forward,
                drop?float(std::atof(drop+6)):0.f);
            if(frame>=44020 && frame<=44200) {++glances;falseTurns+=anchor.rotating || anchor.heading.active;}
            if(frame>=44320 && frame<44465 && anchor.rotating && !first) first=frame;
            if(frame>=44400 && frame<=44440) {++turns;accepted+=anchor.rotating && anchor.heading.active;}
        }
        std::fclose(file);
        std::printf("%s: stationary glances %d/%d; missed-turn recovery %d/%d, first pose %llu\n",
            mirror?"mirrored":"recorded",falseTurns,glances,accepted,turns,(unsigned long long)first);
        if(glances<150 || falseTurns || turns<35 || accepted<turns*.9 || first==0 || first>44395) return 1;
    }
    std::puts("PASS: new controller-position turn releases inspection without admitting the preceding head glances.");
}
