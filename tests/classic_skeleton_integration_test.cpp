// Classic Lara must end up in exactly the pose, with exactly the parts, that
// the HD model gets. Every case is played twice from the same start through
// the shipped draw hooks: once as Remastered DrawLara, once as Classic.
#include "classic_skeleton_fixture.h"
#include <map>
#include <vector>
namespace {
using tr::motiongun::Frame;
// Game memory beside the fixture's module, so 32-bit offsets reach all of it.
struct Arena {
    uint8_t objects[16*2304];int32_t stack[24];int32_t* top;int32_t view[3];
    uint8_t appBytes[0x900];uint8_t* app;int32_t ids[400];void* meshTable[300];void** meshes;
    uint8_t torso[256];uint8_t stubs[8][16];
};
Arena* arena=nullptr;
uint32_t Rva(const void* p) { return uint32_t(reinterpret_cast<uint64_t>(p)-reinterpret_cast<uint64_t>(module)); }
uint32_t Stub(int slot,void* fn) {
    uint8_t* s=arena->stubs[slot];s[0]=0xff;s[1]=0x25;std::memset(s+2,0,4);std::memcpy(s+6,&fn,8);return Rva(s);
}
void MakeArena() {
    auto at=(reinterpret_cast<uint64_t>(module)+0x1000000)&~0xffffull;
    for(int i=0;i<4096 && !arena;++i,at+=0x10000) arena=static_cast<Arena*>(VirtualAlloc(
        reinterpret_cast<void*>(at),sizeof(Arena),MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
    Check(arena!=nullptr,"test memory");
}
struct Piece { int id;Frame frame; };
std::vector<Piece> classic;std::multimap<int,Frame> hd;
int normalised=0,backDraws=0;bool remastered=false;
void __cdecl FakeInterpolate(const int32_t* before,const int32_t* now,int32_t frac) {
    Check(now==before+0x630/4,"both tick matrices of one joint");
    for(int i=0;i<12;++i) arena->top[i]=before[i]+int32_t(int64_t(now[i]-before[i])*frac/256);
}
void __cdecl FakeNormalise() { ++normalised; }
void __cdecl FakeMesh(void* mesh,int32_t clip) {
    Check(clip==1,"clip argument forwarded");
    classic.push_back({*static_cast<int32_t*>(mesh),tr::ReadClassicMatrix(arena->top)});
}
void __cdecl FakeItemMatrix(const tr::PHD_3DPOS*,const tr::PHD_3DPOS*) {}
void LoadJoint(int j) {
    FakeInterpolate(reinterpret_cast<int32_t*>(item+0x1f0+j*48),reinterpret_cast<int32_t*>(item+0x820+j*48),*tr::Ptr<int32_t>(dll.frameFrac));
    for(int a=0;a<3;++a) arena->top[a*4+3]+=arena->view[a];
}
int boneCount=15,boneMap[32]{};float bonePoses[32*12]{};Frame boneBind[32]{};
void __cdecl FakeCreature(void* target,int32_t masked) {
    using namespace tr;using namespace tr::motiongun;
    Detour_GetJoints(static_cast<uint8_t*>(target));
    const uint32_t bits=masked ? Field<uint32_t>(off::item_mesh_bits) : UINT32_MAX;
    const float* palette=g_transitionHand>=0 || g_renderArm>=0 ? g_renderWrist>=0 ? g_handSkinPalette : Ptr<float>(dll.joints) :
        g_bodySkinReady ? g_bodyRenderPalette : Ptr<float>(dll.joints);
    bool seen[15]{};
    for(int i=0;i<boneCount;++i) if(const int j=boneMap[i];(bits>>j&1) && !seen[j]) {
        seen[j]=true;hd.insert({j,Multiply(ReadRows(palette+i*12),boneBind[i])}); }
}
int __fastcall FakeLaraHD(void* target) {
    using namespace tr;
    if(!remastered) return 0;
    auto& bits=Field<uint32_t>(off::item_mesh_bits);const uint32_t saved=bits;
    Detour_DrawCreatureHD(target,0);
    for(uint32_t hand:{0x3000u,0x600u}) { bits=hand;Detour_DrawCreatureHD(target,1); } // separate hand or gun models
    bits=saved;return 1;
}
constexpr uint32_t kReturn=0x777;
void __cdecl FakeDrawLara(uint8_t* target) {
    using namespace tr;
    Detour_ClassicItemMatrix(reinterpret_cast<PHD_3DPOS*>(target+off::item_pos_prev),reinterpret_cast<PHD_3DPOS*>(target+off::item_pos),
        uintptr_t(g_boundBase+kReturn));
    if(FirstPersonDrawLara(target,arena->app,&FakeLaraHD)) return;
    for(int j=0;j<15;++j) if(Field<uint32_t>(off::item_mesh_bits)>>j&1) {
        LoadJoint(j);int32_t before[12];std::memcpy(before,arena->top,48);
        Detour_ClassicBodyMesh(Ptr<void*>(dll.lara+0x68)[j],1);
        Check(!std::memcmp(before,arena->top,48),"matrix stack restored after a part");
    }
    const int gun=*Ptr<int16_t>(dll.lara+0x2c);
    if(BoundGame()>1 && gun && (Field<uint32_t>(off::item_mesh_bits)&0x80)) {
        ++backDraws;LoadJoint(7);arena->top[3]+=20*16384;Detour_ClassicBackMesh(arena->meshTable[gun*15+14],1); }
}
struct Case { const char* name;int games;int state,status,weapon;float scale;bool full,unarmed; }; // games: bit per game
float Distance(const Frame& a,const Frame& b) {
    using namespace tr::motiongun;float e=tr::firstperson::Length(Sub(a.origin,b.origin));
    for(int r=0;r<3;++r) for(int c=0;c<3;++c) e=std::max(e,100*std::fabs(a.basis.r[r][c]-b.basis.r[r][c]));return e;
}
Frame native[15]{};
void Animate(int step,bool still) {
    using namespace tr;using namespace tr::motiongun;
    static const motiongun::Vec points[15]={{0,-500,0},{-100,-500,0},{-100,-260,70},{-100,0,0},{100,-500,0},{100,-260,70},{100,0,0},{0,-650,0},
        {180,-700,0},{240,-460,30},{180,-250,70},{-180,-700,0},{-240,-460,30},{-180,-250,70},{0,-850,0}};
    const int camera[3]={37,-815,-22};
    for(int a=0;a<3;++a) { arena->view[a]=-camera[a]*16384;Ptr<int32_t>(dll.w2vMatrix)[a*4+3]=camera[a]; }
    for(int j=0;j<15;++j) {
        for(int tick=0;tick<2;++tick) {
            const float t=float(step)+tick,angle=still ? 0 : .05f*std::sin(t*.05f+j);
            Frame f{firstperson::RotationMatrix(firstperson::AxisRotation({j%3==0 ? 1.f : 0.f,j%3==1 ? 1.f : 0.f,j%3==2 ? 1.f : 0.f},angle)),points[j]};
            if(!still) f.origin=Add(f.origin,{6*std::sin(t*.03f),4*std::cos(t*.04f),5*std::sin(t*.02f)});
            WriteClassicMatrix(f,reinterpret_cast<int32_t*>(item+(tick ? off::item_joints_cur : off::item_joints_prev)+j*48));
        }
        LoadJoint(j);native[j]=ReadClassicMatrix(arena->top);
    }
    for(int i=0;i<boneCount;++i) { Frame inverse{};Inverse(boneBind[i],inverse);WriteRows(Multiply(native[boneMap[i]],inverse),ikNative+i*12); }
}
tr::ClassicMeshDll meshRow{};tr::ClassicBodyDll bodyRow{};
void Setup(const Case& c,int game,int bones,bool hdGraphics) {
    using namespace tr;using namespace tr::motiongun;
    BodyRig(game,c.status!=0);
    testConfig.firstPersonFullBodyIK=c.full;testConfig.firstPersonUnarmedIK=c.unarmed;testConfig.firstPersonBodyScale=c.scale;
    testConfig.firstPersonHideHead=true;testConfig.firstPersonMovementStabilization=true;testConfig.firstPersonShotgunPump=true;
    std::memset(arena,0,offsetof(Arena,stubs));
    for(int o=0;o<16;++o) { std::memcpy(arena->objects+o*2304,module+2048,2304);
        *reinterpret_cast<int16_t*>(arena->objects+o*2304)=15;*reinterpret_cast<int16_t*>(arena->objects+o*2304+2)=int16_t(o*15); }
    dll.objects=Rva(arena->objects);dll.phdMxptr=Rva(&arena->top);arena->top=arena->stack;arena->stack[0]=arena->stack[5]=arena->stack[10]=16384;
    for(int i=0;i<300;++i) { arena->ids[i]=i;arena->meshTable[i]=&arena->ids[i]; }
    arena->meshes=arena->meshTable;arena->app=arena->appBytes;
    *Ptr<int32_t>(dll.frameFrac)=96;
    for(int j=0;j<15;++j) Ptr<void*>(dll.lara+0x68)[j]=arena->meshTable[j];
    { auto* t=arena->torso;*reinterpret_cast<int32_t*>(t)=7;*reinterpret_cast<int16_t*>(t+10)=10; // joint 7 has a measurable shape
      auto* v=reinterpret_cast<int16_t*>(t+12);for(int i=0;i<10;++i) { v[i*3]=int16_t(i*10-40);v[i*3+1]=int16_t(-i*20);v[i*3+2]=int16_t(i%2 ? 60 : -70); }
      Ptr<void*>(dll.lara+0x68)[7]=t; }
    *Ptr<int16_t>(dll.lara+2)=int16_t(c.status);*Ptr<int16_t>(dll.lara+4)=int16_t(c.weapon);
    Field<int16_t>(off::item_anim_state)=Field<int16_t>(off::item_goal_state)=int16_t(c.state);
    if(c.state==3 || c.state==15 || c.state==28 || c.state==26) Field<uint16_t>(off::item_flags)|=8;
    Field<uint32_t>(off::item_mesh_bits)=UINT32_MAX;
    testFlareReady=c.weapon==(game==2 ? 8 : 9) && game>1;
    remastered=hdGraphics;testConfigFlags=hdGraphics ? 1 : 0;
    boneCount=hdGraphics ? bones : 15;
    auto* obj=arena->objects;auto* geom=obj+off::object_geom;
    for(int i=0;i<boneCount;++i) {
        const int j=boneMap[i]=boneCount==15 ? i : (i*7)%15;Frame inverse{};
        Check(ReadIKBind(obj,15,0,nullptr,nullptr,j,boneBind[i]) && Inverse(boneBind[i],inverse),"fixture bind");
        auto raw=inverse;for(int r=0;r<3;++r) { raw.basis.r[r][1]=inverse.basis.r[r][2];raw.basis.r[r][2]=-inverse.basis.r[r][1]; }
        WriteRows(raw,bonePoses+i*12);
    }
    // Classic runs with the last HD model's skin mapping still loaded, and must ignore it.
    static int junkMap[32];static float junkPoses[32*12];
    if(!hdGraphics || boneCount>15) { *reinterpret_cast<int*>(geom+28)=bones;
        *reinterpret_cast<int**>(geom+48)=hdGraphics ? boneMap : junkMap;*reinterpret_cast<float**>(geom+72)=hdGraphics ? bonePoses : junkPoses;
        if(!hdGraphics && bones==15) *reinterpret_cast<int*>(geom+28)=0; }
    for(auto* hook:{&g_hAnimateShotgun,&g_hFireRocket,&g_hFireGrenade,&g_hFireHarpoon}) hook->m_installed=true;
    meshRow={1,Stub(0,reinterpret_cast<void*>(&FakeInterpolate)),Stub(1,reinterpret_cast<void*>(&FakeNormalise)),Rva(arena->view),Rva(&arena->app),
        Rva(&arena->meshes),Stub(2,reinterpret_cast<void*>(&FakeMesh)),0,0};
    bodyRow={1,0,{kReturn}};g_classicMeshDll=&meshRow;g_classicBodyDll=&bodyRow;
    g_hClassicItemMatrix.m_trampoline=reinterpret_cast<void*>(&FakeItemMatrix);
    g_hCrouchDraw.m_trampoline=reinterpret_cast<void*>(&FakeDrawLara);
    g_hDrawCreatureHD.m_trampoline=reinterpret_cast<void*>(&FakeCreature);
    g_classicLara={};g_classicSolve=false;g_solvedClassic=!hdGraphics;
    g_bodySkinScope=g_bodySkinReady=g_pistolBodyScope=g_pistolForearmScope=false;g_renderArm=g_renderWrist=g_transitionHand=-1;
    g_meshOverride=false;g_meshItem=nullptr;g_headHidden=g_rollHidden=g_crouchHidden=g_ledgeArmsOnly=g_unarmedArmsHidden=false;
    g_shotgunBinding={};g_shotgunPump={};g_shotgunLastShot=0;g_pistolArmPose={};g_bodyVisibility={};
    for(auto& aim:g_heavyAim) aim={};
    g_bodySizePrevious.Reset();g_bodySizePreviousObject=-1;
    ResetBodyFollower();g_groundEye.Reset();g_bodyVisualOffset={30,-12};
    // HD measures its own torso buffers while drawing; give both the same chest.
    if(hdGraphics) g_torsoSurface.Add(obj,1,{-40,-180,-70},{50,0,60},10);
}
void Track(int step) {
    for(int hand=0;hand<2;++hand) {
        const float side=hand ? 1.f : -1.f;
        testControllerOffset[hand]={side*(.22f+.08f*std::sin(step*.09f)),.33f+.1f*std::sin(step*.06f+hand),.2f+.15f*std::sin(step*.04f)};
        const auto turn=tr::firstperson::RotationMatrix(tr::firstperson::AxisRotation({0,1,0},.3f*std::sin(step*.07f+hand)));
        for(int r=0;r<3;++r) for(int k=0;k<3;++k) testControllerPose[hand].m[r][k]=turn.r[r][k];
    }
}
void Draw() {
    using namespace tr;
    const int state=Field<int16_t>(off::item_anim_state);
    SetMeshVisibility(true,IsRollState(item),false,locomotion::IsLedgeArmsOnlyState(state,BoundGame()));
    classic.clear();hd.clear();
    Detour_CrouchDraw(item);
}
const Frame* Drawn(int id) { for(auto& p:classic) if(p.id==id) return &p.frame;return nullptr; }
}
int main() {
    using namespace tr;using namespace tr::motiongun;
    MakeArena();
    const Case cases[]={
        {"standing, empty hands",7,2,0,0,1,true,true},{"standing, automatic size",7,2,0,0,0,true,true},{"running",7,1,0,0,0,true,true},
        {"walking back",7,16,0,0,1,true,true},{"pistols",7,2,4,1,1,true,true},{"second sidearm",7,2,4,2,1,true,true},{"uzis running",7,1,4,3,0,true,true},
        {"shotgun",7,2,4,4,1,true,true},{"weapon 5",6,2,4,5,1,true,true},{"weapon 6",6,2,4,6,1,true,true},{"weapon 7",6,2,4,7,1,true,true},
        {"weapon 8",4,2,4,8,1,true,true},{"drawing pistols",7,2,2,1,1,true,true},{"holstering pistols",7,2,3,1,1,true,true},
        {"TR2 held flare",2,2,0,8,1,true,true},{"TR3 held flare",4,2,0,9,1,true,true},{"crouching",4,71,0,0,1,true,true},{"crouched pistols",4,71,4,1,1,true,true},
        {"forward jump",7,3,0,0,1,true,true},{"up jump",7,28,0,0,1,true,true},{"side jump",7,26,0,0,1,true,true},{"side jump, pistols",7,26,4,1,1,true,true},
        {"jump with pistols",7,3,4,1,1,true,true},{"hanging",7,10,1,0,1,true,true},{"pull-up",7,19,1,0,1,true,true},{"ladder",6,56,1,0,1,true,true},
        {"rolling",7,45,0,0,1,true,true},{"arms only",7,2,0,0,1,false,true},{"arms only, pistols",7,2,4,1,1,false,true},{"native arms",7,2,0,0,1,false,false}};
    for(const auto& c:cases) for(int game=1;game<=3;++game) if(c.games>>(game-1)&1) for(int bones:{15,32}) for(bool still:{true,false}) {
        std::vector<std::multimap<int,Frame>> expected;float worst=0,moved=0;int parts=0;
        for(bool hdRun:{true,false}) {
            trackingtest::Clock clock;Setup(c,game,bones,hdRun);
            for(int step=0;step<100;++step) {
                clock.Advance(1./90);++testVR.m_poseSerial;Track(step);Animate(step,still);
                if(!step && c.status==4 && c.weapon) Check(MotionReady(),"armed case is tracked");
                uint8_t before[sizeof(item)];
                Draw();std::memcpy(before,item,sizeof(item));
                if(hdRun) { Check(classic.empty(),"HD draws no Classic parts");expected.push_back(hd);
                    for(const auto& [j,f]:hd) moved=std::max(moved,Distance(f,native[j]));continue; }
                Check(hd.empty(),"Classic draws no HD parts");
                for(int j=0;j<15;++j) {
                    const auto* f=Drawn(j);const auto range=expected[step].equal_range(j);
                    if((f!=nullptr)!=(range.first!=range.second)) { std::fprintf(stderr,"TR%d %s step %d joint %d: Classic %s, HD %s\n",game,c.name,step,j,
                        f ? "drawn" : "hidden",range.first!=range.second ? "drawn" : "hidden");Check(false,"Classic shows the parts HD shows"); }
                    for(auto it=range.first;f && it!=range.second;++it) { ++parts;const float d=Distance(*f,it->second);
                        if(d>.12f && d>worst) std::fprintf(stderr,"TR%d %s step %d joint %d off by %.3f\n",game,c.name,step,j,d);worst=std::max(worst,d); }
                }
                Check(!g_classicSolve && !g_bodySkinScope && !g_bodySkinReady && g_renderArm<0 && !g_classicLara.active && !g_classicDrawScope,"HD scopes restored");
                const auto keep=Field<uint32_t>(off::item_mesh_bits);Draw();
                Check(Field<uint32_t>(off::item_mesh_bits)==keep && !std::memcmp(before,item,sizeof(item)),"drawing the other eye changes no gameplay state");
            }
        }
        std::printf("TR%d %-24s bones=%d %s difference %.4f, parts %d, solver moved %.0f\n",game,c.name,bones,still ? "still " : "moving",worst,parts,moved);
        Check(worst<.12f,"Classic pose equals the HD pose");
    }
    // Weapons, holsters and native restores.
    const Case idle{"",7,2,0,0,1,true,true},guns{"",7,2,4,1,1,true,true};
    for(int game=1;game<=3;++game) {
        const auto ready=[&](const Case& c) { Setup(c,game,15,false);++testVR.m_poseSerial;Track(0);Animate(0,true); };
        ready(idle);*Ptr<int16_t>(dll.lara+0x2c)=3;backDraws=0;Draw();
        Check(Drawn(7) && !Drawn(14) && backDraws==(game>1) && (game==1 || Drawn(3*15+14)),"back gun drawn on the solved chest");
        if(game>1) { Frame inverse{};Inverse(native[7],inverse);Frame at=native[7];at.origin.x+=20;
            Check(Distance(*Drawn(3*15+14),Multiply(*Drawn(7),Multiply(inverse,at)))<.1f,"back gun keeps its place on the chest"); }
        Check(g_torsoSurface.valid && g_torsoSurface.low.y==-180 && g_torsoSurface.high.z==60,"torso measured from the Classic mesh");
        ready(guns);Draw();
        for(int hand:{0,1}) { GunPose gun{};const int joint=hand ? 10 : 13;
            Check(BuildGunPose(hand,gun) && Drawn(joint) && firstperson::Length(Sub(gun.hand,Add(Drawn(joint)->origin,{37,-815,-22})))<.05f,"gun is drawn where it shoots from"); }
        // The guns HD fires along their drawn barrel do so here, from the Classic muzzle.
        for(int weapon=2;weapon<=8;++weapon) { Case heavy=guns;heavy.weapon=weapon;ready(heavy);Draw();++testVR.m_poseSerial;Draw();
            for(int hand:{0,1}) { const auto* hdModel=heavyweapon::Find(game-1,weapon,hand);const auto* model=heavyweapon::Find(game-1,weapon,hand,true);
                Check(!hdModel==!model,"Classic aligns the same weapons as HD");GunPose gun{};const auto* wrist=Drawn(hand ? 10 : 13);
                if(!model || !wrist || !BuildGunPose(hand,gun)) { Check(!model,"heavy weapon pose available");continue; }
                const auto muzzle=Add(Transform(*wrist,model->front),{37,-815,-22});auto axis=Transform(wrist->basis,model->axis);
                axis=Scale(axis,1/firstperson::Length(axis));
                Check(gun.meshAligned && firstperson::Length(Sub(gun.muzzle,muzzle))<.1f && firstperson::Length(Sub(gun.direction,axis))<.002f,"heavy weapon fires from and along its Classic barrel");
                Check(g_heavyAim[hand].scope==(game==3 && weapon==5),"MP5 scope follows the Classic sight"); } }
        // Only the right pistol has been taken out of its holster by hand.
        ready(guns);g_holsterItem=item;g_holsterLevel=0;g_holsters.active=true;g_holsters.weapon=1;g_holsters.mask=2;g_holsters.game=game;
        auto* weapons=arena->app+0x34c;weapons[0]=weapons[1]=11;weapons[2]=weapons[3]=0;Draw();
        Check(Drawn(13) && Drawn(10) && Drawn(1*15+1) && !Drawn(1) && Drawn(4),"left hand empty with its pistol holstered; right holster empty");
        Check(weapons[0]==11 && weapons[1]==11 && !weapons[2] && !weapons[3],"native weapon bytes restored");
        for(int slot:{0,1,2}) Check(g_holsterAnchor[slot].valid && g_holsterVisible[slot],"holster grab points follow the drawn body");
        // Shotgun put on her back by hand: TR1 swaps the torso, TR2/3 the back gun.
        Case shotgun=guns;shotgun.weapon=4;ready(shotgun);g_holsterItem=item;g_holsterLevel=0;g_holsters.active=true;g_holsters.weapon=4;g_holsters.mask=0;g_holsters.game=game;
        weapons[0]=weapons[1]=12;weapons[4]=0;*Ptr<int16_t>(dll.lara+0x2c)=0;Draw();
        Check(game==1 ? Drawn(2*15+7) && !Drawn(7) : Drawn(7) && Drawn(3*15+14),"shotgun appears on her back at once");
        Check(*Ptr<int16_t>(dll.lara+0x2c)==0 && weapons[4]==0,"native back weapon restored");
        ResetPhysicalHolsters();
        // Parts hidden by the game stay hidden; the part count is not disturbed.
        ready(idle);Field<uint32_t>(off::item_mesh_bits)=UINT32_MAX&~0x200u;Draw();
        Check(!Drawn(9) && Drawn(8) && Drawn(10) && Drawn(13),"natively hidden part stays hidden");
        // No usable bind: native pose, centred.
        ready(idle);{ auto* bind=reinterpret_cast<float*>(arena->objects+192);bind[0]=bind[1]=bind[2]=0; }Draw();
        Check(Drawn(7) && std::fabs(Drawn(7)->basis.r[0][0]-1)<.01f,"missing bind keeps the native pose");
        // Outside first person, in shadows, and without the calls: untouched.
        ready(idle);g_active=false;Field<uint32_t>(off::item_mesh_bits)=0x7ffe;classic.clear();Detour_CrouchDraw(item);
        Check(!Drawn(0) && Drawn(14) && Distance(*Drawn(9),native[9])<.01f,"third person is native");
        g_active=true;*Ptr<int32_t>(dll.renderPass)=4;classic.clear();Detour_CrouchDraw(item);
        Check(!Drawn(0) && Drawn(14) && Distance(*Drawn(9),native[9])<.01f,"shadow pass is native");*Ptr<int32_t>(dll.renderPass)=0;
        ready(idle);Check(!ControllerTrackingBlockedReason() && SolvedBodyRendering(),"Classic tracks like HD");
        g_classicMeshDll=nullptr;Check(ControllerTrackingBlockedReason() && !FullBodyIKReady() && !SolvedBodyRendering(),"without the Classic calls head aim is kept");
        g_classicMeshDll=&meshRow;
    }
    { // The call patch redirects one call, refuses a different one and restores it.
        auto* code=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
        const uint8_t caller[]={0x48,0x83,0xec,0x28,0xe8,0,0,0,0,0x48,0x83,0xc4,0x28,0xc3};std::memcpy(code,caller,sizeof(caller));
        const int32_t rel=64-9;std::memcpy(code+5,&rel,4);const uint8_t one[]={0xb8,1,0,0,0,0xc3};std::memcpy(code+64,one,sizeof(one));
        using Fn=int (__cdecl*)();const auto run=reinterpret_cast<Fn>(code);hook::CallPatch patch;
        Check(run()==1 && !patch.Install(code+4,code+80,reinterpret_cast<void*>(+[]{return 2;}),"wrong") && run()==1,"unexpected call refused");
        Check(patch.Install(code+4,code+64,reinterpret_cast<void*>(+[]{return 2;}),"test") && run()==2,"call redirected");
        patch.Remove();Check(run()==1 && !std::memcmp(code+5,&rel,4),"call restored");VirtualFree(code,0,MEM_RELEASE);
    }
    std::printf("PASS: %d Classic skeleton integration checks (TR1/2/3)\n",checks);
    std::fflush(stdout);std::_Exit(0);
}
