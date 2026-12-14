// cl /std:c++17 /EHsc /I src tests/pump_action_tests.cpp
#include "PumpAction.h"
#include "ShotgunSlide.h"
#include "GunHaptics.h"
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
    // "Pump first" slide flash: strong at once, pulses, gone after a second.
    using tr::motiongun::PumpGlow;
    Check(PumpGlow(0)>.8f,"the flash starts bright");
    Check(PumpGlow(250)<PumpGlow(0) && PumpGlow(500)>PumpGlow(250),"the flash pulses");
    Check(PumpGlow(999)>0 && PumpGlow(1000)==0 && PumpGlow(5000)==0,"the flash lasts one second");
    // Reminder: trigger pulled on an unpumped two-handed shotgun.
    using tr::motiongun::PumpReminder;
    PumpReminder pr;
    Check(!pr.Update(true,false,1000),"a press on a loaded gun does not remind");
    Check(!pr.Update(false,true,1010) && pr.Update(true,true,1020),"a fresh press on an unpumped gun reminds");
    Check(!pr.Update(true,true,1030),"holding the trigger does not repeat the reminder");
    pr.Update(false,true,1100);
    Check(!pr.Update(true,true,1200),"a quick re-press shares the reminder");
    pr.Update(false,true,1700);
    Check(pr.Update(true,true,1800),"a later press reminds again");
    // Haptics: the reminder buzzes the left hand softly and survives the
    // holster code clearing hover every idle frame.
    {
        tr::GunHaptics gh;gh.Remind(0,5000);
        int soft=0,strong=0;
        for(uint64_t t=5000;t<5400;t+=10) {
            gh.Hover(0,false,t);
            gh.Update(t,[&](int hand,unsigned short d){ if(hand==0) (d<1000 ? soft : strong)++; });
        }
        Check(soft>=3 && strong==0,"the pump reminder is a few soft taps on the left hand");
    }
    // Support hand: lets go of the forend when far, regrips when near.
    using tr::motiongun::ShotgunSupportHand;
    ShotgunSupportHand h;
    Check(h.Update(.05f,20)==1 && h.OnForend(),"a hand near the forend at draw holds it");
    Check(h.Update(.25f,20.011)==1 && h.held,"moving the hand a little keeps the grip");
    h.Update(.50f,20.022);
    Check(!h.held && h.weight<1 && h.weight>0 && !h.OnForend(),"a hand pulled well away starts letting go");
    h.Update(.50f,20.3);
    Check(h.weight==0,"the let-go hand is fully free after the blend");
    Check(h.Update(.25f,20.4)==0 && !h.held,"hovering between the thresholds stays free (hysteresis)");
    h.Update(.10f,20.411);
    Check(h.held && h.weight>0 && h.weight<1 && !h.OnForend(),"returning near the forend eases back on");
    h.Update(.10f,20.7);
    Check(h.weight==1 && h.OnForend(),"back on the forend: pumping is allowed again");
    h.Reset();
    Check(h.Update(.60f,30)==0 && !h.held,"a hand far away after a reset starts free with no blend");
    {   // Wrist blend: endpoints exact, midpoint halfway in angle and position.
        using namespace tr::motiongun;
        Frame a{{{{1,0,0},{0,1,0},{0,0,1}}},{0,0,0}};
        Frame b{{{{0,-2,0},{2,0,0},{0,0,2}}},{10,20,30}}; // 90 deg about Z, scale 2
        const Frame m=BlendWrist(a,b,.5f),e0=BlendWrist(a,b,0),e1=BlendWrist(a,b,1);
        Check(e0.origin.x==0 && e0.basis.r[0][0]==1 && e1.origin.z==30 && e1.basis.r[0][1]==-2,"blend endpoints are exact");
        const float c=std::cos(.7853982f)*1.5f;
        Check(std::fabs(m.basis.r[0][0]-c)<1e-4f && std::fabs(m.basis.r[1][0]-c)<1e-4f &&
              std::fabs(m.basis.r[2][2]-1.5f)<1e-4f && std::fabs(m.origin.y-10)<1e-4f,"blend midpoint is 45 deg, half scale and halfway");
    }
    std::printf("PASS: %d pump checks\n",checks);
}
