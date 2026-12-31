// cl /nologo /std:c++17 /EHsc /I..\src bullet_decal_tests.cpp && bullet_decal_tests
#include "BulletDecalMath.h"
#include <cstdio>
#include <cstdlib>

using namespace tr::bulletdecals;
static int failures=0,checks=0;
static void Check(bool ok,const char* label) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",label); } }
static bool Near(float a,float b,float e) { return std::fabs(a-b)<=e; }

// A 4x4-sector room: walls at x=0/4096 and z=0/4096, floor y=0, ceiling
// y=-2048 (Y down). Optional slope: floor rises toward +x.
struct Room {
    float slope=0;      // floor y change per unit x
    bool door=true;     // a closed door sector at x in [4096,5120), z in [1024,2048)
    bool Solid(Vec3 p) const {
        const bool inDoorway=p.x>=4096 && p.x<5120 && p.z>=1024 && p.z<2048;
        if((p.x<0 || p.x>=4096 || p.z<0 || p.z>=4096) && !(inDoorway && !door)) return true;
        const float floor=-slope*p.x;
        return p.y>=floor || p.y<=-2048;
    }
};

// The game's ricochet point: 1/32 of the shot back from the wall point.
static Vec3 Pulled(Vec3 source,Vec3 wall) { return wall-(wall-source)*(1.f/32); }

int main() {
    Room room;
    auto solid=[&](Vec3 p){ return room.Solid(p); };
    Surface s;

    {   // Wall straight ahead (+x wall).
        const Vec3 src{1000,-800,2000},wall{4096,-700,2100};
        Check(LocateSurface(Pulled(src,wall),src,solid,s),"wall hit located");
        Check(Near(s.point.x,4096,2),"wall point on the wall plane");
        Check(Near(s.normal.x,-1,.01f) && Near(s.normal.y,0,.01f),"wall normal faces the shooter's side");
        Check(StillAttached(s,solid),"wall hole attached");
    }
    {   // Long shot: pull-back is ~250 units.
        const Vec3 src{100,-900,100},wall{4096,-600,3900};
        Check(LocateSurface(Pulled(src,wall),src,solid,s),"long shot located");
        Check(Near(s.point.x,4096,2) && Near(s.point.z,3900,40),"long shot lands at the wall point");
    }
    {   // Estimated source (chest instead of muzzle) still finds the wall.
        const Vec3 muzzle{2000,-900,2000},wall{2500,-900,0};
        const Vec3 estimate{2050,-1000,2100};
        Check(LocateSurface(Pulled(muzzle,wall),estimate,solid,s),"estimated source located");
        Check(Near(s.point.z,0,2) && Near(s.normal.z,1,.05f),"estimated source keeps the -z wall");
    }
    {   // Floor and ceiling.
        const Vec3 src{2000,-1000,2000},floorHit{2600,0,2300},ceilingHit{1500,-2048,1800};
        Check(LocateSurface(Pulled(src,floorHit),src,solid,s),"floor hit located");
        Check(Near(s.point.y,0,2) && Near(s.normal.y,-1,.01f),"floor normal points up (-y)");
        Check(LocateSurface(Pulled(src,ceilingHit),src,solid,s),"ceiling hit located");
        Check(Near(s.point.y,-2048,2) && Near(s.normal.y,1,.01f),"ceiling normal points down (+y)");
    }
    {   // Sloped floor: normal tilts with the slope.
        room.slope=.25f;
        const Vec3 src{1000,-1200,2000},hit{2000,-500,2000};
        Check(LocateSurface(Pulled(src,hit),src,solid,s),"slope hit located");
        Check(s.normal.x<-.15f && s.normal.x>-.35f && s.normal.y<-.9f,"slope normal tilts downhill with the floor gradient");
        room.slope=0;
    }
    {   // Doors: a hole on a closed door goes away when it opens.
        const Vec3 src{2000,-800,1500},wall{4096,-800,1500};
        Check(LocateSurface(Pulled(src,wall),src,solid,s),"door hit located");
        Check(StillAttached(s,solid),"door hole attached while closed");
        room.door=false;
        Check(!StillAttached(s,solid),"door hole dropped when the door opens");
        room.door=true;
    }
    {   // Corner: still a single wall normal or a valid diagonal, never zero.
        const Vec3 src{2000,-800,2000},corner{4095,-800,4095};
        if(LocateSurface(Pulled(src,corner),src,solid,s))
            Check(Near(Length(s.normal),1,.01f) && Dot(s.normal,corner-src)<0,"corner normal is unit and faces the shooter");
        else Check(true,"corner may be rejected");
    }
    {   // Rejections.
        Check(!LocateSurface(Vec3{2000,-800,2000},Vec3{2000,-800,2000},solid,s),"zero-length shot rejected");
        Check(!LocateSurface(Vec3{NAN,0,0},Vec3{0,0,0},solid,s),"non-finite rejected");
        // Open space with no wall within range of the reported point.
        Check(!LocateSurface(Vec3{2000,-800,2000},Vec3{1990,-800,2000},solid,s),"no surface nearby rejected");
    }
    {   // Decal axes lie in the surface plane and have the requested size.
        Surface w{{4096,-700,2000},{-1,0,0}};
        for(uint32_t seed:{1u,777u,5000u}) {
            const Decal d=MakeDecal(w,18,3,seed);
            Check(Near(Dot(d.u,w.normal),0,1e-3f) && Near(Dot(d.v,w.normal),0,1e-3f),"decal axes in plane");
            Check(Near(Length(d.u),18,.01f) && Near(Length(d.v),18,.01f) && Near(Dot(d.u,d.v),0,1e-3f),"decal axes square");
        }
        Surface f{{0,0,0},{0,-1,0}};
        const Decal d=MakeDecal(f,10,0,42);
        Check(Near(Dot(d.u,f.normal),0,1e-3f) && Near(Length(d.v),10,.01f),"floor decal axes in plane");
    }
    {   // Ring: capacity, oldest replaced first, limit changes, removal.
        DecalRing<8> ring;Decal d;
        for(int i=0;i<5;++i) { d.seed=i;ring.Add(d,4); }
        Check(ring.count==4,"ring holds limit");
        bool hasOldest=false,hasNewest=false;
        for(int i=0;i<ring.count;++i) { hasOldest|=ring.items[i].seed==0;hasNewest|=ring.items[i].seed==4; }
        Check(!hasOldest && hasNewest,"oldest hole replaced first");
        d.seed=9;ring.Add(d,2);
        Check(ring.count==2,"lower limit trims");
        ring.RemoveAt(0);Check(ring.count==1,"remove shrinks");
        d.seed=10;ring.Add(d,2);Check(ring.count==2,"add after remove fills");
        ring.Clear();Check(ring.count==0,"clear empties");
    }
    std::printf("%s: %d/%d bullet decal checks\n",failures ? "FAIL" : "PASS",checks-failures,checks);
    return failures ? 1 : 0;
}
