// Turn-vs-glance classification against labelled real VR sessions.
// Glance windows: Lara's facing must stay put while only the head turns.
// Turn windows: Lara's facing must follow the player's physical rotation.
#include "ControllerBodyAnchor.h"
#include "BodyTurnDetector.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace tr::firstperson;
using namespace tr::motiongun;
static int checks=0,failures=0;
static void Check(bool ok,const char* what) {++checks;if(!ok){++failures;std::printf("  FAIL: %s\n",what);}}
static float Deg(float r){return r*57.2957795f;}

struct Pose {unsigned long long frame=0;double time=0;float yaw=0,neck=.15f;int walking=0;Vec eye{},left{},right{},forward{};Basis head{};bool hasBasis=false;};
static std::vector<Pose> Load(const std::string& path) {
    std::vector<Pose> poses;std::map<unsigned long long,Basis> bases;
    FILE* file=nullptr;fopen_s(&file,path.c_str(),"r");
    if(!file){std::printf("cannot open %s\n",path.c_str());std::exit(2);}
    char line[4096];
    while(std::fgets(line,sizeof(line),file)) {
        if(!std::strncmp(line,"body-basis: ",12)) {
            unsigned long long frame;char device[32];Basis b{};
            if(std::sscanf(line+12,"%llu %31s %f %f %f %f %f %f %f %f %f",&frame,device,&b.r[0][0],&b.r[0][1],&b.r[0][2],
                &b.r[1][0],&b.r[1][1],&b.r[1][2],&b.r[2][0],&b.r[2][1],&b.r[2][2])==11 && !std::strcmp(device,"head")) bases[frame]=b;
            continue;
        }
        if(std::strncmp(line,"body-input: ",12)) continue;
        Pose p;float base,body;int tracked;
        if(std::sscanf(line+12,"%llu %lf %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f",&p.frame,&p.time,&base,&body,&tracked,&p.walking,
            &p.yaw,&p.neck,&p.eye.x,&p.eye.y,&p.eye.z,&p.left.x,&p.left.y,&p.left.z,&p.right.x,&p.right.y,&p.right.z,
            &p.forward.x,&p.forward.y,&p.forward.z)!=20) continue;
        poses.push_back(p);
    }
    std::fclose(file);
    for(auto& p:poses) {auto it=bases.find(p.frame);if(it!=bases.end()){p.head=it->second;p.hasBasis=true;}}
    return poses;
}
static void Mirror(Pose& p) {
    p.eye.x=-p.eye.x;p.left.x=-p.left.x;p.right.x=-p.right.x;p.forward.x=-p.forward.x;std::swap(p.left,p.right);p.yaw=-p.yaw;
    for(int r=0;r<3;++r) for(int c=0;c<3;++c) if((r==0)!=(c==0)) p.head.r[r][c]=-p.head.r[r][c];
}
// Same tracking-space conventions as ControllerBodyAnchor.
static void Inputs(const Pose& p,float& gaze,Vec& pivot) {
    Vec up{};
    if(p.hasBasis) up={p.head.r[0][1],p.head.r[1][1],-p.head.r[2][1]};
    else {
        const float h=std::hypot(p.forward.x,p.forward.z);
        up=h>.0001f ? Vec{-p.forward.x*p.forward.y/h,h,-p.forward.z*p.forward.y/h} : Vec{0,1,0};
    }
    gaze=BodyTurnDetector::GazeYaw(p.forward,up,p.yaw);
    pivot=Sub(p.eye,ControllerBodyAnchor::NeckLever(p.neck,p.yaw,p.forward,p.hasBasis ? &p.head : nullptr));
}
enum Kind {Glance,Turn,Report};
struct Window {const char* name;unsigned long long first,last;Kind kind;};
struct Result {float maxDrift=0,finalError=0,gazeSpan=0,bodySpan=0,offCentre=0;unsigned long long firstTurn=0;int frames=0;};
// integrated=false: the detector alone. integrated=true: the production path,
// ControllerBodyAnchor feeding BodyFollower with the rendered yaw fed back,
// measuring the facing Lara's mesh is actually drawn with.
static std::map<std::string,Result> Replay(const std::vector<Pose>& source,const std::vector<Window>& windows,bool mirror,bool integrated,bool trace=false) {
    BodyTurnDetector detector;ControllerBodyAnchor anchor;BodyFollower follower;BodyFollowSettings settings;
    std::map<std::string,Result> results;std::map<std::string,float> startBody,startGaze;
    for(Pose p:source) {
        if(mirror) Mirror(p);
        float gaze;Vec pivot;Inputs(p,gaze,pivot);
        float body;
        if(integrated) {
            const float fed=follower.valid ? follower.TrackingYaw() : p.yaw;
            anchor.Update(p.frame,p.time,p.eye,p.left,p.right,0,fed,true,p.walking!=0,p.yaw,p.neck,p.forward,0,true,NAN,p.hasBasis ? &p.head : nullptr);
            follower.Update(p.frame,p.time,0,anchor.yaw,0,{},{},p.walking!=0,settings,anchor.head,false,true,0,anchor.held,true,
                anchor.heading.active ? anchor.heading.target : NAN,anchor.rotating,true);
            body=follower.TrackingYaw();
        } else body=detector.Update(p.time,gaze,pivot,p.left,p.right,true);
        if(trace && p.frame%10==0) std::printf("    %llu gaze=%7.1f torso=%7.1f body=%7.1f coh=%5.2f turning=%d\n",p.frame,Deg(gaze),Deg(detector.torso),Deg(body),detector.coherence,int(detector.turning));
        for(auto& w:windows) {
            if(p.frame<w.first || p.frame>w.last) continue;
            auto& r=results[w.name];
            if(!r.frames){startBody[w.name]=body;startGaze[w.name]=gaze;}
            ++r.frames;
            r.maxDrift=std::max(r.maxDrift,std::fabs(BodyAngle(body-startBody[w.name])));
            r.gazeSpan=std::max(r.gazeSpan,std::fabs(BodyAngle(gaze-startGaze[w.name])));
            r.bodySpan=std::max(r.bodySpan,std::fabs(BodyAngle(body-startBody[w.name])));
            if((integrated ? anchor.rotating : detector.turning) && !r.firstTurn) r.firstTurn=p.frame;
            r.finalError=std::fabs(BodyAngle(body-gaze));
            // Horizontal distance between the camera and Lara's rendered eye.
            if(integrated) r.offCentre=Length(Flat(anchor.MeshOffset(body)));
        }
    }
    return results;
}
static void Session(const char* label,const std::string& path,const std::vector<Window>& windows,bool trace=false) {
    const auto poses=Load(path);
    for(bool integrated:{false,true}) for(bool mirror:{false,true}) {
        const auto results=Replay(poses,windows,mirror,integrated,trace && !mirror && !integrated);
        for(auto& w:windows) {
            const auto it=results.find(w.name);
            if(it==results.end()){std::printf("  %s: window %s missing\n",label,w.name);Check(false,"window present");continue;}
            const auto& r=it->second;
            std::printf("%-10s %-8s %-8s %-26s head swing %6.1f  Lara moved %6.1f  end error %6.1f  off-centre %5.1f cm  first turn %llu\n",
                label,integrated?"rendered":"detector",mirror?"mirror":"recorded",w.name,Deg(r.gazeSpan),Deg(r.bodySpan),Deg(r.finalError),r.offCentre*100,r.firstTurn);
            if(w.kind==Turn) {
                Check(r.bodySpan>r.gazeSpan*.6f,"physical turn rotates Lara");
                Check(r.finalError<.35f,"Lara ends a physical turn facing within 20 degrees of the player");
                if(integrated) Check(r.offCentre<.04f,"after a physical turn the camera is centred on Lara's head (within 4 cm)");
            } else if(w.kind==Glance) Check(r.maxDrift<.0873f,"head-only glance leaves Lara's facing within 5 degrees");
        }
    }
}
// Synthetic, fully controlled motions at several frame rates.
static void Synthetic() {
    for(int hz:{60,90,120}) for(float sign:{-1.f,1.f}) {
        auto run=[&](float headAmp,float handShare,float handsDown,float& maxBody,float& endBody) {
            BodyTurnDetector d;maxBody=0;endBody=0;
            for(int i=0;i<=hz*3;++i) {
                const float t=i/float(hz);
                const float head=sign*headAmp*std::min(1.f,t/.6f);           // head rotates over 0.6 s and holds
                const float torso=head*handShare;                               // how much the hands rotate with it
                const Vec neck{0,1.55f,0};
                const Vec l=Add(neck,YawVector({-.2f,-.35f-handsDown,.30f-handsDown},torso));
                const Vec r=Add(neck,YawVector({ .2f,-.35f-handsDown,.30f-handsDown},torso));
                endBody=d.Update(1+t,head,neck,l,r,true);
                maxBody=std::max(maxBody,std::fabs(endBody));
            }
        };
        float m,e;
        run(1.2f,0.f,0.f,m,e);Check(m<.01f,"synthetic: pure 70-degree glance never rotates Lara");
        run(1.2f,.3f,0.f,m,e);Check(m<.0873f,"synthetic: glance with sympathetic hand sway stays within 5 degrees");
        run(1.6f,1.f,0.f,m,e);Check(std::fabs(std::fabs(e)-1.6f)<.15f,"synthetic: 90-degree body turn with hands forward is followed");
        run(3.1f,1.f,.25f,m,e);Check(std::fabs(BodyAngle(std::fabs(e)-3.1f))<.2f,"synthetic: 180-degree turn with lowered hands is followed");
        run(.25f,1.f,0.f,m,e);Check(m<.01f,"synthetic: tiny torso twist inside the deadband is ignored");
    }
    // Controllers lost: head slack keeps Lara roughly aligned.
    BodyTurnDetector d;float body=0;
    for(int i=0;i<=180;++i) body=d.Update(1+i/90.,std::min(1.f,i/90.f)*2.5f,{0,1.55f,0},{},{},false);
    Check(std::fabs(2.5f-body)<=1.01f,"synthetic: untracked controllers fall back to bounded head slack");
}
int main(int argc,char** argv) {
    const std::string dir=argc>1 ? argv[1] : ".";
    const bool trace=argc>2 && !std::strcmp(argv[2],"trace");
    Synthetic();
    std::printf("synthetic: %d checks, %d failures\n",checks,failures);
    // The recorded turn back to centre is still in progress until ~12910: both
    // hands keep swinging with the head (coherence 0.5-1.1). Glances follow.
    Session("transition",dir+"/turn_glance_transition_capture.log",{{"turn 12660-12820",12660,12820,Turn},{"glances 12920-end",12920,99999,Glance}},trace);
    Session("rising",dir+"/rising_roomscale_turn_capture.log",{{"glances 13070-13250",13070,13250,Glance},{"wide glance 13250-13410",13250,13410,Glance},{"look down 13410-13440",13410,13440,Glance},{"turn 13440-13550",13440,13550,Turn}},trace);
    Session("reacquire",dir+"/roomscale_turn_reacquire_capture.log",{{"glances 44020-44200",44020,44200,Glance},{"turn 44320-44465",44320,44465,Turn}},trace);
    // After 1050 the player sways the whole upper body side to side while
    // looking down: the eye travels ~55 cm laterally, the hands stay beneath
    // it and their connecting line rotates ~50 degrees with the head. That is
    // not a head-only glance and three tracked points cannot call it one.
    Session("planted",dir+"/planted_glance_travel_capture.log",{{"turn 705-1050",705,1050,Turn},{"upper-body sway 1050-end",1050,99999,Report}},trace);
    Session("inspection",dir+"/inspection_pose_capture.log",{{"glances 4900-5400",4900,5400,Glance}},trace);
    std::printf("%s: %d checks, %d failures\n",failures?"FAIL":"PASS",checks,failures);
    return failures?1:0;
}
