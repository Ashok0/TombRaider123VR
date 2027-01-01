// Shoe prints without the game: real run and walk foot tracks (ankle height and
// forward travel, from TR1's own animation data), stances, slides, the fade and
// the trail limit; and in TR1-3 the snow map.
#include "../src/Footprints.h"
#include <cstdio>
#include <iterator>
#if __has_include("../src/SnowMap.inl")
#include "../src/SnowMap.inl"
#define SNOW_MAP 1
#endif
using namespace tr::bulletdecals;
static int checks=0,failures=0;
static void Check(bool ok,const char* why) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",why); } }
struct Key { float y,z; };
static const Key runL[]={{-175,141},{-158,194},{-108,225},{-85,255},{-67,267},{-64,259},{-68,248},{-65,250},{-68,247},{-96,225},{-139,216},{-167,251},{-192,305},{-259,353},{-312,435},{-315,535},{-311,630},{-314,708},{-303,775},{-257,852},{-212,959},{-181,1079}};
static const Key runR[]={{-178,-256},{-240,-214},{-263,-137},{-276,-59},{-280,21},{-279,105},{-267,188},{-239,279},{-209,379},{-172,492},{-151,602},{-136,663},{-118,706},{-98,749},{-78,776},{-65,790},{-58,791},{-55,774},{-64,751},{-81,736},{-109,732},{-150,743}};
static const Key walkL[]={{-69,102},{-70,159},{-64,173},{-58,168},{-56,170},{-56,176},{-55,186},{-57,186},{-58,183},{-61,184},{-64,191},{-72,197},{-83,205},{-99,233},{-113,282},{-118,351},{-112,433},{-88,528}};
static const Key walkR[]={{-60,-85},{-65,-76},{-73,-63},{-88,-42},{-102,-9},{-105,44},{-96,114},{-95,185},{-78,278},{-67,383},{-64,431},{-61,452},{-56,454},{-53,459},{-53,462},{-55,462},{-58,458},{-59,455}};
constexpr float kUnits=440;
template<int N> int Steps(const Key (&k)[N],float keySeconds,float cycle,double hz,int cycles,float* worst) {
    FootStep foot;int prints=0;float last=-9999;
    const double length=N*keySeconds;
    for(double t=0;t<length*cycles;t+=1/hz) {
        const double f=t/keySeconds;const int i=int(f),a=i%N,b=(i+1)%N;const float w=float(f-i);
        const float za=k[a].z+cycle*float(i/N),zb=k[b].z+cycle*float((i+1)/N);
        const Vec3 at{0,k[a].y+(k[b].y-k[a].y)*w,za+(zb-za)*w};
        if(foot.Update(at,{0,0,1},-at.y,t,kUnits)) { ++prints;if(last>-9999) *worst=std::max(*worst,std::fabs(at.z-last-cycle));last=at.z; }
    }
    return prints;
}
int main() {
    for(double hz:{30.,45.,60.,72.,80.,90.,120.,144.}) {
        float off=0;
        const int rl=Steps(runL,1/30.f,1034,hz,10,&off),rr=Steps(runR,1/30.f,1034,hz,10,&off);
        const int wl=Steps(walkL,2/30.f,540,hz,10,&off),wr=Steps(walkR,2/30.f,540,hz,10,&off);
        std::printf("%3.0f Hz: run %d/%d, walk %d/%d prints in 10 strides, %.0f units uneven\n",hz,rl,rr,wl,wr,off);
        for(int n:{rl,rr,wl,wr}) Check(n>=10 && n<=11,"one print for each step");
        Check(off<40,"prints are a stride apart");
    }
    {   FootStep f;int n=0;double t=0;
        for(;t<3;t+=.011) n+=f.Update({std::sin(float(t)*3)*4,-55,0},{0,0,1},55,t,kUnits);
        Check(n==1,"standing still leaves one print");
        for(;t<6;t+=.011) n+=f.Update({0,-55,float(t-3)*900},{0,0,1},55,t,kUnits);
        Check(n==1,"sliding leaves none");
        const float z=900*3;for(;t<7;t+=.011) n+=f.Update({0,-55,z},{0,0,1},55,t,kUnits);
        Check(n==2,"coming to rest leaves one");
        for(;t<8;t+=.011) n+=f.Update({0,-200,z},{0,0,1},200,t,kUnits);
        Check(n==2,"a jump leaves none in the air");
        f.Interrupt();for(;t<9;t+=.011) n+=f.Update({0,-55,z},{0,0,1},55,t,kUnits);
        Check(n==2,"landing on the same spot, or changing view, adds nothing");
        for(;t<10;t+=.011) n+=f.Update({0,-55,z},{1,0,0},55,t,kUnits);
        Check(n==3,"turning on the spot leaves a turned print"); }
    {   PrintTrail t;Print p;const Surface floor{{0,0,0},{0,-1,0}};
        Check(MakePrint(floor,{0,0,1},false,3,0,p) && p.room==3 && std::fabs(p.surface.point.z-kBootCentre)<.01f,"print sits under the boot");
        Check(Dot(p.v,{0,0,1})>0 && std::fabs(Dot(p.u,p.v))<.01f,"toe forward");
        Print l;MakePrint(floor,{0,0,1},true,3,0,l);Check(Dot(l.u,p.u)<0,"left mirrors right");
        Check(!MakePrint({{0,0,0},{1,0,0}},{0,0,1},true,3,0,l),"no print on a wall");
        t.Add(p);float before=2;bool slow=true;
        for(int s=0;s<90;++s) { const float k=t.Strength(0,s,90);slow=slow && k<=before && (before>1 || before-k<.02f);before=k; }
        Check(slow && t.Strength(0,0,90)==1 && before>0 && before<.05f,"fades slowly and evenly to nothing");
        t.Expire(89.9,90);Check(t.items.size()==1,"still there just before");t.Expire(90,90);Check(t.items.empty(),"gone after");
        for(int i=0;i<400;++i) { p.surface.point={float(i)*200,0,0};p.born=i*.01;t.Add(p); }
        Check(int(t.items.size())==PrintTrail::kMax && t.Strength(0,4,90)<.05f && t.Strength(100,4,90)>.9f,"a full trail fades out its oldest instead of cutting them");
        p.surface.point.x+=10;t.Add(p);Check(int(t.items.size())==PrintTrail::kMax,"stepping in a print replaces it");
        bool packed=true;for(float a=0;a<6.28f;a+=.05f) for(float k:{0.f,.37f,1.f}) { Print q;MakePrint(floor,{std::sin(a),0,std::cos(a)},false,0,0,q);
            const float s=(PrintSeed(q,k)-40)*6.5f,turn=std::floor(s),fade=(s-turn-.01f)/.98f;packed=packed && turn>=0 && turn<64 && std::fabs(fade-k)<.001f; }
        Check(packed,"strength survives packing"); }
#ifdef SNOW_MAP
    for(const auto& l:kSnowLevels) {
        const auto* t=kSnowTiles+l.first;bool sorted=true,found=true;
        for(int i=0;i<l.count;++i) {
            if(i) sorted=sorted && t[i-1].x*256+t[i-1].z<=t[i].x*256+t[i].z;
            const uint64_t m=kSnowMasks[t[i].mask];int c=0;while(!(m>>c&1)) ++c;
            const Vec3 p{t[i].x*1024.f+(c&7)*128+64,t[i].y*256.f,t[i].z*1024.f+(c>>3)*128+64};
            found=found && SnowAt(t,l.count,kSnowMasks,p) && !SnowAt(t,l.count,kSnowMasks,p+Vec3{0,-40000,0});
        }
        Check(sorted && found,"every snow tile is found, at its own height only");
    }
    Check(!SnowAt(kSnowTiles,kSnowLevels[0].count,kSnowMasks,{200.f*1024,0,200.f*1024}),"nothing outside the map");
#endif
    std::printf("%s: %d/%d shoe print checks\n",failures?"FAIL":"PASS",checks-failures,checks);return failures!=0;
}
