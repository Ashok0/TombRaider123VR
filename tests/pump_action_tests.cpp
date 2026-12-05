// cl /std:c++17 /EHsc /I src tests/pump_action_tests.cpp
#include "PumpAction.h"
#include "ShotgunSlide.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
using tr::motiongun::PumpAction;
using tr::motiongun::ShotgunSlide;
static int checks=0;
static void Check(bool ok,const char* label){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
static bool Stroke(PumpAction& p,float from,float to,int steps=10){bool done=false;
    for(int i=0;i<=steps;++i) done=p.Sample(true,from+(to-from)*i/steps)||done; return done;}
int main(){
    PumpAction p;
    Check(p.chambered,"a drawn shotgun starts loaded, like third person");
    Check(!p.Sample(true,.4f) && p.chambered,"pumping a loaded gun does nothing");
    p.Fired();
    Check(!p.chambered,"each fired shot requires a pump");
    Check(!Stroke(p,.40f,.37f),"a small wobble is not a pump");
    Check(!Stroke(p,.37f,.40f) && !p.chambered,"wobble back is still not a pump");
    Check(!Stroke(p,.40f,.32f) && p.pulled,"pull back toward the trigger hand");
    Check(!p.chambered,"pull alone does not chamber");
    Check(Stroke(p,.32f,.40f) && p.chambered,"push forward chambers the next shell");
    p.Fired();
    Check(!Stroke(p,.40f,.32f) && p.pulled,"second pull");
    p.Sample(false,NAN);
    Check(!p.pulled,"losing tracking mid-pump restarts the stroke");
    Check(!Stroke(p,.32f,.40f) && !p.chambered,"push after lost tracking alone does not chamber");
    Check(!Stroke(p,.40f,.32f) && Stroke(p,.32f,.40f) && p.chambered,"full stroke after reacquire chambers");
    p.Fired();
    Check(!Stroke(p,1.2f,1.0f) && !Stroke(p,1.0f,1.2f) && !p.chambered,"hands far apart are not holding the gun");
    p.Reset();Check(p.chambered,"holster/weapon change reloads");
    // Deliberate pump: a brief forward push of the left hand along the barrel.
    using tr::motiongun::PumpGesture;
    PumpGesture g;
    const float fwd[3]={0,0,1};
    double t=10;
    // Move the left hand (relative to the right hand) over `seconds` at 90 Hz;
    // returns how many pumps were detected.
    auto move=[&](float x0,float y0,float z0,float x1,float y1,float z1,float seconds) {
        int pumps=0;const int n=std::max(1,int(seconds*90));
        for(int i=1;i<=n;++i) {
            const float a=float(i)/n,rel[3]={x0+(x1-x0)*a,y0+(y1-y0)*a,z0+(z1-z0)*a};
            t+=1.0/90;pumps+=g.Update(true,rel,fwd,t);
        }
        return pumps;
    };
    Check(move(0,0,.5f,0,0,.5f,2.f)==0,"a still hand never pumps, even with hands far apart");
    {   // Tracking noise of +-3 mm at 90 Hz for 5 s.
        int pumps=0;for(int i=0;i<450;++i){const float j=(i%7-3)*.001f,rel[3]={j,-j,.5f+j};t+=1.0/90;pumps+=g.Update(true,rel,fwd,t);}
        Check(pumps==0,"tracking jitter never pumps");
    }
    Check(move(0,0,.5f,0,0,.55f,.12f)==1,"a brief 5 cm forward push pumps once");
    Check(move(0,0,.55f,0,0,.5f,.15f)==0,"pulling back does not pump");
    t+=1;Check(move(0,0,.5f,0,.04f,.55f,.12f)==1,"an angled (40 degree) forward push pumps");
    t+=1;Check(move(0,.04f,.55f,0,.04f,.40f,.15f)==0,"a backward push does not pump");
    t+=1;Check(move(0,.04f,.40f,.06f,.04f,.40f,.10f)==0,"a sideways push does not pump");
    t+=1;Check(move(.06f,.04f,.40f,.06f,.04f,.55f,1.5f)==0,"a slow forward reposition does not pump");
    t+=1;Check(move(.06f,.04f,.55f,.06f,.04f,.75f,.25f)==1,"one long fast push is one pump (cooldown)");
    // Rack animation: back to the receiver then forward; chambers at the end.
    ShotgunSlide s;
    s.Update(1);Check(s.gripped && s.travel==0,"the forend is held at the front stop");
    s.Rack(2);
    Check(!s.Update(2+ShotgunSlide::Back*.5) && std::fabs(s.travel-.5f)<1e-3f,"the slide runs back");
    Check(!s.Update(2+ShotgunSlide::Back+.001) && s.travel>.99f,"the slide reaches the receiver");
    Check(s.Update(2+ShotgunSlide::Back+ShotgunSlide::Forward+.01) && s.travel==0,"the slide returns forward and chambers");
    Check(!s.Update(3) && s.travel==0,"chambering happens once");
    PumpAction r;r.Fired();r.Rack();
    Check(r.chambered,"a completed rack loads the next shell");
    std::printf("PASS: %d pump checks\n",checks);
}
