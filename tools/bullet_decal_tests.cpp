// cl /nologo /std:c++17 /EHsc /I..\src bullet_decal_tests.cpp && bullet_decal_tests
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include "BulletDecalMath.h"
#include "BloodStore.h"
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
    {   // Blood: one ray carries on along the shot, the others fall.
        const Vec3 forward{1,0,0};
        for(int k=0;k<50;++k) {
            auto rnd=[&](int i){ return float((k*37+i*53)%101)/100.f; };
            const BloodRay on=BloodSpray(0,forward,rnd);
            Check(Near(Length(on.dir),1,.001f) && on.dir.x>.75f,"blood carries on along the shot");
            for(int r=1;r<kBloodRays;++r) { const BloodRay drop=BloodSpray(r,forward,rnd);Check(Near(Length(drop.dir),1,.001f) && drop.dir.y>.7f && drop.dir.x>-.3f,"drops fall"); }
        }
        // From a hit 600 above the floor and 700 short of the wall.
        const Vec3 at{3396,-600,2000};auto half=[](int){ return .5f; };
        BloodRay ray=BloodSpray(0,forward,half);
        Check(LocateAlong(at,ray.dir,ray.range,solid,s) && Near(s.point.x,4096,2) && s.normal.x<-.9f,"stain on the wall behind");
        ray=BloodSpray(1,forward,half);
        Check(LocateAlong(at,ray.dir,ray.range,solid,s) && Near(s.point.y,0,2) && s.normal.y<-.9f,"stain on the floor below");
        Check(!LocateAlong(Vec3{500,-600,2000},forward,1100,solid,s),"a wall out of reach stays clean");
    }
    {   // Blood on blood enlarges the stain instead of adding one.
        DecalRing<8> ring;Surface f{{0,0,0},{0,-1,0}};Decal d=MakeDecal(f,40,0,7);d.stain=kFloorStain;ring.Add(d,8);
        Check(JoinStain(ring,Surface{{10,2,5},{0,-1,0}},30) && ring.count==1 && ring.items[0].size>1,"close drop joins");
        Check(!JoinStain(ring,Surface{{90,0,0},{0,-1,0}},30),"far drop does not");
        Check(!JoinStain(ring,Surface{{5,0,0},{1,0,0}},30),"another surface does not");
        Check(!JoinStain(ring,Surface{{5,-200,0},{0,-1,0}},30),"another storey does not");
        for(int i=0;i<200;++i) JoinStain(ring,f,30);
        Check(ring.items[0].size<=1.8f,"growth is limited");
        Check(PoolSpread(0)>.2f && PoolSpread(0)<.3f && PoolSpread(4000)>PoolSpread(1000) && Near(PoolSpread(12000),1,.001f) && Near(PoolSpread(1u<<30),1,.001f),"a pool spreads to full size and stops");
    }
    // Blood that outlives a save and load.
    {
        wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
        const std::wstring file=std::wstring(temp)+L"blood_store_test_"+std::to_wstring(GetCurrentProcessId());
        DeleteFileW(file.c_str());
        auto size=[&] { FILE* f=_wfopen(file.c_str(),L"rb");if(!f) return -1L;std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fclose(f);return n; };
        DecalRing<8> ring;const uint64_t now=1000000;
        for(int i=0;i<6;++i) {       // limit 4: the first two are gone
            Decal d=MakeDecal({{float(i*100),0,50},{0,-1,0}},30,int16_t(i),uint32_t(i+1));
            d.stain=uint8_t(1+i%3);d.size=1.25f;d.born=now-i*1000;ring.Add(d,4);
        }
        auto packed=PackStains(ring,4,now);
        Check(packed.size()==4 && packed[0].room==2 && packed[3].room==5 && packed[3].age==5000,"stains: packed oldest first");
        std::vector<uint8_t> save(0x6800);for(size_t i=0;i<save.size();++i) save[i]=uint8_t(i*7+i/251);
        {
            BloodStore a;a.Open(file);
            Check(a.Find(save.data(),0x6800)==nullptr,"store: nothing on record at first");
            Check(a.Put(save.data(),5000,{}) && a.size()==0 && size()==-1,"store: a save without stains writes nothing");
            Check(a.Put(save.data(),5000,packed) && a.Find(save.data(),0x6800),"store: found in the same session");
        }
        BloodStore b;b.Open(file);
        for(size_t i=5000;i<save.size();++i) save[i]=0xEE;      // what follows the level state does not matter
        const auto* e=b.Find(save.data(),0x6800);
        Check(e && e->stains.size()==4 && !std::memcmp(e->stains.data(),packed.data(),4*sizeof(StainRecord)),"store: found after a restart");
        Check(!b.Find(save.data(),4999),"store: not past the end of the buffer");
        DecalRing<8> back;UnpackStains(e->stains,64,4,now+500,back);
        bool same=back.count==4;
        for(int i=0;i<4 && same;++i) {
            const auto r=packed[i];const auto& d=back.items[i];
            same=d.room==r.room && d.stain==r.stain && d.seed==r.seed && d.size==1.25f && d.born==now+500-r.age && Length(d.u-r.u)==0 && Length(d.v-r.v)==0 && Length(d.surface.point-r.point)==0;
        }
        Check(same,"stains: back exactly as they were");
        UnpackStains(e->stains,4,4,now,back);Check(back.count==2,"stains: a room that does not exist is skipped");
        auto bad=packed;bad[0].point.x=NAN;bad[1].stain=9;bad[2].u={};UnpackStains(bad,64,4,now,back);Check(back.count==1,"stains: nonsense is skipped");
        {   // Bullet holes share the list, and each kind goes back to its own.
            DecalRing<256> holes,stains;
            for(int i=0;i<256;++i) {
                holes.Add(MakeDecal({{float(i),-50,0},{0,0,1}},18,int16_t(i%64),uint32_t(i)),256);
                Decal d=MakeDecal({{float(i),0,0},{0,-1,0}},40,int16_t(i%64),uint32_t(i));d.stain=kFloorStain;d.born=now;stains.Add(d,256);
            }
            auto all=PackStains(holes,256,now);const auto blood=PackStains(stains,256,now);all.insert(all.end(),blood.begin(),blood.end());
            std::vector<uint8_t> other(4000,3);BloodStore c;c.Open(file+L"h");
            Check(all.size()==512 && c.Put(other.data(),4000,all),"holes: stored with the blood");
            BloodStore d;d.Open(file+L"h");const auto* both=d.Find(other.data(),4000);
            Check(both && both->stains.size()==512,"holes: the most of both fit");
            DecalRing<256> h,s2;
            if(both) { UnpackStains(both->stains,64,256,now,h,true);UnpackStains(both->stains,64,256,now,s2); }
            bool right=h.count==256 && s2.count==256;
            for(int i=0;right && i<256;++i) right=h.items[i].stain==kHole && s2.items[i].stain==kFloorStain && h.items[i].size==1 && h.items[i].seed==uint32_t(i) &&
                Length(h.items[i].u-holes.items[i].u)==0 && Length(h.items[i].surface.point-holes.items[i].surface.point)==0 && h.items[i].room==i%64;
            Check(right,"holes: back exactly, apart from the blood");
            DeleteFileW((file+L"h").c_str());
        }
        save[100]^=1;Check(!b.Find(save.data(),0x6800),"store: another save has none");
        Check(b.Put(save.data(),6000,{packed[0]}) && b.Find(save.data(),0x6800)->stains.size()==1,"store: a second save");save[100]^=1;
        Check(b.Find(save.data(),0x6800)->stains.size()==4,"store: the first save keeps its own");
        Check(b.Put(save.data(),5000,{packed[1]}) && b.size()==2,"store: saving the same state again replaces");
        {   BloodStore c;c.Open(file);Check(c.size()==2 && c.Find(save.data(),0x6800)->stains.size()==1,"store: the replacement is what a restart finds"); }
        // Cut short, as by a crash while writing.
        {   FILE* f=_wfopen(file.c_str(),L"ab");std::fwrite("TBS1abc",1,7,f);std::fclose(f);const long cut=size();
            BloodStore c;c.Open(file);Check(c.size()==2 && size()<cut,"store: a damaged end is dropped, the rest kept");
            save[7]=1;Check(c.Put(save.data(),5000,packed),"store: and it can be added to");BloodStore d;d.Open(file);Check(d.size()==3,"store: and read again"); }
        {   BloodStore c;c.Open(file);
            for(int i=0;i<1100;++i) { save[9]=uint8_t(i);save[10]=uint8_t(i>>8);save[11]=1;c.Put(save.data(),5000,{packed[0]}); }
            Check(c.size()<=1024 && c.size()>=768 && c.Find(save.data(),0x6800),"store: the oldest saves make room for new ones");
            BloodStore d;d.Open(file);Check(d.size()==c.size(),"store: and the file follows"); }
        {   BloodStore c;c.Open(L"Z:\\no such folder\\x");Check(!c.Put(save.data(),5000,packed),"store: a file that cannot be written is reported"); }
        DeleteFileW(file.c_str());
    }
    std::printf("%s: %d/%d bullet decal checks\n",failures ? "FAIL" : "PASS",checks-failures,checks);
    return failures ? 1 : 0;
}
