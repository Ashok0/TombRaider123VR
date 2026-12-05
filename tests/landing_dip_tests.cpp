// cl /std:c++17 /EHsc /I src tests/landing_dip_tests.cpp
#include "LandingDip.h"
#include <cstdio>
#include <cstdlib>
using tr::firstperson::LandingDip;
static int checks=0;
static void Check(bool ok,const char* label){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
int main(){
    LandingDip d;
    d.Trigger(10,0,1);Check(!d.Active(10),"no impact, no dip");
    d.Trigger(10,80,0);Check(!d.Active(10),"scale 0 disables the dip");
    d.Trigger(10,80,1);
    Check(d.Metres(10)==0,"dip starts at the current eye height");
    Check(d.Metres(10+LandingDip::DownSeconds)>.087f && d.Metres(10+LandingDip::DownSeconds)<.089f,"reaches impact-scaled depth");
    float last=1;bool falling=true;
    for(double t=10+LandingDip::DownSeconds;t<10+LandingDip::DownSeconds+LandingDip::UpSeconds;t+=.01){const float m=d.Metres(t);falling=falling&&m<=last+1e-6f;last=m;}
    Check(falling,"recovery rises monotonically");
    Check(d.Metres(10.5)==0 && !d.Active(10.5),"fully recovered afterwards");
    d.Trigger(20,1000,3);Check(d.depth<=LandingDip::MaxMetres*3+1e-6f,"depth is capped");
    d.Trigger(20.05,30,1);Check(d.depth>.4f,"a smaller landing never shallows an active dip");
    std::printf("PASS: %d landing dip checks\n",checks);
}
