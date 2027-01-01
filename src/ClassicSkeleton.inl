// Classic Lara posed by the same body solver as the HD model. Included by
// FirstPerson.cpp after the HD palette hook, whose drawing rules it shares.
// Ported from TombRaider456VR (2026-12-31).
//
// Classic DrawLara draws 15 rigid meshes, each with its own joint matrix, and
// in TR2/3 a weapon on the back. It builds those matrices exactly as GetJoints
// does for HD: world axes, relative to the render camera. So the native joints
// become a plain 15-joint palette, the solver poses it, and each mesh is drawn
// with the result.
struct ClassicMeshDll {
    uint32_t timestamp,interpolate,normalise,viewRel,app,meshes;
    uint32_t drawMesh,bodyReturn,backReturn; // ins_mesh and its two calls for Lara
};
constexpr ClassicMeshDll kClassicMeshDlls[]={
    {0x6A4B48FF,0x74EC0,0x73E00,0x2C8C10,0x41E090,0x41DD88,0x69F30,0xFEDC,0x0}, // TR1 pdb
    {0x6A4B7C28,0x75320,0x74290,0x2C9B50,0x41EFD0,0x41ECC8,0x6A300,0xFF0C,0x0}, // TR1 retail
    {0x6AA1567E,0x75D30,0x74CA0,0x2CB8F0,0x420D70,0x420A68,0x6AD10,0x1016C,0x0}, // TR1 egs
    {0x6A4B4915,0xA9860,0xA8710,0x307DB0,0x4331F0,0x42F510,0x9BE00,0x17CD9,0x17E6C}, // TR2 pdb
    {0x6A4B7C3F,0xA9740,0xA8610,0x307CF0,0x433130,0x42F450,0x9BC80,0x17D01,0x17E9C}, // TR2 retail
    {0x6AA15696,0xA95A0,0xA8470,0x309A70,0x434EB0,0x4311D0,0x9BAE0,0x17821,0x179BC}, // TR2 egs
    {0x6A4B490D,0xF5900,0xF47B0,0x35EC40,0x491F78,0x48B700,0xE60F0,0x2AF86,0x2B0FD}, // TR3 pdb
    {0x6A4B7C37,0xF76E0,0xF65B0,0x361B80,0x494EB8,0x48E640,0xE7DC0,0x2B049,0x2B1BD}, // TR3 retail
    {0x6AA1568D,0xF83D0,0xF72A0,0x363920,0x496C58,0x4903E0,0xE8AA0,0x2B159,0x2B2CD}, // TR3 egs
};
namespace classic_off {
constexpr int backGun=0x2C,meshPointers=0x68;          // LARA_INFO
constexpr int vertexCount=0x0A,vertices=0x0C,vertexStride=6; // mesh: int16 x,y,z
constexpr int fullFraction=0x374;                      // app: draw at this tick, not between ticks
constexpr int weaponBytes=0x34C;                       // app: hands 2, thighs 2, back 1
}
// ins_mesh draws every rigid mesh and Sky.cpp already hooks it for the TR2/3
// horizon, so only Lara's own two calls are redirected here.
hook::CallPatch g_hClassicBodyMesh,g_hClassicBackMesh;

struct ClassicView {
    uint32_t mask=UINT32_MAX;
    bool solve=false;        // run the body solver, as the HD body pass would
    bool tracked=false;      // hands come from the weapon or flare pass
    bool bare=false;         // empty hands drawn on their own, without a body
};
struct ClassicLaraDraw {
    bool active=false;
    uint8_t* item=nullptr;uint32_t savedBits=0;
    uint32_t mask=UINT32_MAX;
    int part=0;
    motiongun::Frame posed[15]{},correction[15]{};
    void* mesh[15]{};        // replacement meshes; null keeps the native one
    int16_t* backGun=nullptr;int16_t savedBackGun=0;
};
ClassicLaraDraw g_classicLara;

void EndClassicLara() {
    if(g_classicLara.item) *reinterpret_cast<uint32_t*>(g_classicLara.item+off::item_mesh_bits)=g_classicLara.savedBits;
    if(g_classicLara.backGun) *g_classicLara.backGun=g_classicLara.savedBackGun;
    g_classicLara={};
}

// The parts, and the way of posing them, that Detour_DrawCreatureHD would use
// for the same moment.
ClassicView ClassicVisibleParts(const uint8_t* item) {
    ClassicView view{};
    if(g_rollHidden) { view.mask=0;return view; }
    const uint32_t body=FirstPersonBodyMask(item);
    const bool handsOnly=body==firstperson::HandMeshBits,armsOnly=body==firstperson::ArmMeshBits;
    const auto hands=[](uint32_t mask) {
        for(int hand=0;hand<2;++hand) {
            vr::HmdMatrix34_t pose{};
            if(VR().ControllerPose(hand,pose)) mask|=1u<<(hand ? 10 : 13);
        }
        return mask;
    };
    if(MotionReady() || FlareIKReady()) {
        view.tracked=true;view.solve=!handsOnly;
        view.mask=hands(handsOnly ? 0u : body&~firstperson::HeadMeshBit&~firstperson::HandMeshBits);
        return view;
    }
    if(handsOnly && firstperson::TraversalTransitionHandsOnly(
        *reinterpret_cast<const int16_t*>(item+off::item_anim_state),BoundGame(),g_bodyVisibility.mask)) {
        view.solve=true;view.mask=body;return view;
    }
    if(handsOnly && UnarmedIKReady()) { view.bare=true;view.mask=hands(0u);return view; }
    if(g_crouchHidden) { view.mask=0;return view; }
    view.solve=body!=UINT32_MAX || g_headHidden || g_ledgeArmsOnly || g_unarmedArmsHidden || UnarmedIKReady();
    view.mask=firstperson::HdDrawMeshBits(UINT32_MAX,false,g_ledgeArmsOnly,
        g_unarmedArmsHidden && !handsOnly && !armsOnly,g_headHidden)&body;
    return view;
}

void* ClassicObjectMesh(int object,int joint) {
    if(object<0) return nullptr;
    const auto* entry=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    if(*reinterpret_cast<const int16_t*>(entry)<15) return nullptr; // not loaded in this level
    auto* const* meshes=*Ptr<void**>(g_classicMeshDll->meshes);
    const int first=*reinterpret_cast<const int16_t*>(entry+2);
    return meshes && first>=0 ? meshes[first+joint] : nullptr;
}
// The object holding Lara's meshes for a weapon: her hands with it drawn, and
// her thighs (or TR1 back) with it put away. Object 0 is Lara herself.
int ClassicGunObject(int weapon) {
    static constexpr int table[3][9]={{0,1,3,4,2,-1,-1,-1,-1},{0,1,4,5,3,6,7,8,-1},{0,1,4,5,3,6,7,8,9}};
    const int game=g_boundDll->module[4]-L'1';
    return game>=0 && game<3 && weapon>=0 && weapon<=8 ? table[game][weapon] : -1;
}
// HolsterRenderScope has already chosen the hands and holsters for physical
// transfers in the app's weapon bytes. Follow whatever it changed.
void SelectClassicHolsterMeshes(const uint8_t* app,const uint8_t (&native)[5]) {
    const auto* now=app+classic_off::weaponBytes;
    const int weapon=g_holsters.weapon;
    for(int hand=0;hand<2;++hand) {
        const int joint=hand ? 10 : 13,thigh=hand ? 4 : 1;
        if(now[hand]!=native[hand]) g_classicLara.mesh[joint]=
            ClassicObjectMesh(now[hand]==WeaponHand(weapon) ? ClassicGunObject(weapon) : 0,joint);
        if(now[2+hand]!=native[2+hand]) g_classicLara.mesh[thigh]=
            ClassicObjectMesh(ClassicGunObject(HolsterWeapon(now[2+hand])),thigh);
    }
    if(now[4]==native[4]) return;
    const int object=ClassicGunObject(HolsterWeapon(now[4]));
    if(BoundGame()==1) { g_classicLara.mesh[7]=ClassicObjectMesh(object,7);return; } // part of her torso
    auto* back=Ptr<int16_t>(g_boundDll->lara+classic_off::backGun);
    g_classicLara.backGun=back;g_classicLara.savedBackGun=*back;
    *back=int16_t(std::max(0,object));
}

// The solver keeps the chest clear of the eyes using the drawn mesh's bounds.
void MeasureClassicTorso(const void* model) {
    const auto* mesh=*Ptr<const uint8_t*>(g_boundDll->lara+classic_off::meshPointers+7*8);
    if(!mesh) return;
    if(g_torsoSurface.owner!=model) { g_torsoSurface.Reset();g_torsoSurface.owner=model; }
    const unsigned id=unsigned(reinterpret_cast<uintptr_t>(mesh))|1u;
    if(g_torsoSurface.Known(id)) return;
    const int count=*reinterpret_cast<const int16_t*>(mesh+classic_off::vertexCount);
    if(count<8 || count>1024) return;
    motiongun::Vec low{1e9f,1e9f,1e9f},high{-1e9f,-1e9f,-1e9f};
    for(int i=0;i<count;++i) {
        const auto* v=reinterpret_cast<const int16_t*>(mesh+classic_off::vertices+i*classic_off::vertexStride);
        low={std::min(low.x,float(v[0])),std::min(low.y,float(v[1])),std::min(low.z,float(v[2]))};
        high={std::max(high.x,float(v[0])),std::max(high.y,float(v[1])),std::max(high.z,float(v[2]))};
    }
    g_torsoSurface.Add(model,id,low,high,unsigned(count));
    LogF("classic body: measured torso vertices=%d local bounds=(%.0f,%.0f,%.0f)..(%.0f,%.0f,%.0f)",
        count,low.x,low.y,low.z,high.x,high.y,high.z);
}

// Two-handed shotgun hold: the authored left wrist relative to the right one
// while no recoil clip plays. HD captures the same thing from its palette.
void CaptureClassicShotgun(const uint8_t* item,const motiongun::Frame (&native)[15],const motiongun::Frame& bind) {
    motiongun::Frame inverse{},inverseBind{};
    if(!MotionReady() || CurrentMotionWeapon()!=4 || !g_shotgunPump.chambered ||
       TurnTime()-g_shotgunLastShot<=1.5 || !motiongun::Inverse(native[10],inverse) ||
       !motiongun::Inverse(bind,inverseBind)) return;
    const auto grip=motiongun::Multiply(inverse,native[13]);
    const auto travel=motiongun::Transform(inverseBind.basis,motiongun::Vec{0,-kShotgunSlideTravel,0});
    const float reach=std::sqrt(motiongun::Dot(grip.origin,grip.origin));
    if(!std::isfinite(reach) || reach>=LiveWorldUnitsPerMetre() || !(motiongun::Dot(travel,travel)>1e-4f)) return;
    const int game=int(g_boundDll->module[4]),level=AppFlag(drva::app_off::level);
    const bool same=g_shotgunBinding.item==item && g_shotgunBinding.base==g_boundBase &&
        g_shotgunBinding.game==game && g_shotgunBinding.level==level;
    g_shotgunBinding={item,g_boundBase,game,level,grip,travel,same ? g_shotgunBinding.since : VR().PoseSerial()};
}

motiongun::Frame ReadClassicMatrix(const int32_t* m) {
    float rows[12];for(int i=0;i<12;++i) rows[i]=float(m[i])/16384.f;
    return motiongun::ReadRows(rows);
}
void WriteClassicMatrix(const motiongun::Frame& frame,int32_t* m) {
    float rows[12];motiongun::WriteRows(frame,rows);
    for(int i=0;i<12;++i) m[i]=int32_t(std::lround(rows[i]*16384.f));
}

// Every native joint, computed as DrawLara is about to.
bool ReadClassicSkeleton(uint8_t* item,const uint8_t* app,motiongun::Frame (&native)[15]) {
    int32_t* matrix=*Ptr<int32_t*>(g_boundDll->phdMxptr);
    if(!matrix) return false;
    int32_t saved[12];std::memcpy(saved,matrix,sizeof(saved));
    const auto interpolate=reinterpret_cast<void (__cdecl*)(const void*,const void*,int32_t)>(g_boundBase+g_classicMeshDll->interpolate);
    const auto normalise=reinterpret_cast<void (__cdecl*)()>(g_boundBase+g_classicMeshDll->normalise);
    const int32_t* view=Ptr<int32_t>(g_classicMeshDll->viewRel);
    const int fraction=*reinterpret_cast<const int32_t*>(app+classic_off::fullFraction) ? 0x100 : *Ptr<int32_t>(g_boundDll->frameFrac);
    bool finite=true;
    for(int j=0;j<15;++j) {
        interpolate(item+off::item_joints_prev+j*off::joint_stride,item+off::item_joints_cur+j*off::joint_stride,fraction);
        for(int axis=0;axis<3;++axis) matrix[axis*4+3]+=view[axis];
        normalise();
        native[j]=ReadClassicMatrix(matrix);
        motiongun::Frame inverse{};
        finite=finite && firstperson::Finite(native[j]) && motiongun::Inverse(native[j],inverse);
    }
    std::memcpy(matrix,saved,sizeof(saved));
    return finite;
}

// HD draws tracked hands in passes of their own, at the wrist each shot is
// fired from. Returns false where that pass would keep the native hand.
bool ClassicHandPose(uint8_t* item,int hand,int pass,const ClassicView& view,
                     const motiongun::Frame (&native)[15],motiongun::Frame& posed) {
    motiongun::Frame wrist{};motiongun::Vec nativeHand{};
    if(view.bare) {
        motiongun::Basis controller{};
        if(!BuildControllerWrist(hand,wrist,controller)) return false;
        nativeHand=NativeJointPoint(item,hand ? 10 : 13);
    } else {
        GunPose gun{};
        if(!BuildGunPose(hand,gun)) return false;
        wrist={gun.basis,gun.hand};nativeHand=gun.nativeHand;
    }
    motiongun::Vec camera=motiongun::Sub(nativeHand,native[hand ? 10 : 13].origin);
    if(g_boundDll->w2vMatrix) {
        const auto* w=Ptr<int32_t>(g_boundDll->w2vMatrix);
        if(w[0] || w[5] || w[10]) camera={float(w[3]),float(w[7]),float(w[11])};
    }
    wrist.origin=motiongun::Sub(wrist.origin,camera);
    if(view.tracked && view.solve && PistolBodyPoseMatches(item,pass)) wrist=g_pistolArmPose.joint[hand ? 2 : 5];
    if(view.tracked) g_drawnWristWorld[hand]={true,VR().PoseSerial(),{wrist.basis,motiongun::Add(wrist.origin,camera)}};
    if(!firstperson::Finite(wrist)) return false;
    posed=wrist;return true;
}

bool SolveClassicSkeleton(uint8_t* item,const ClassicView& view,const motiongun::Frame (&native)[15],
                          motiongun::Frame (&posed)[15],bool& solved) {
    using namespace motiongun;
    const int object=*reinterpret_cast<const int16_t*>(item+off::item_object_number);
    if(object<0 || !g_boundDll->objects) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    Frame bind[15]{};float palette[15*12]{};
    for(int j=0;j<15;++j) {
        Frame inverse{};
        if(!ReadIKBind(obj,15,0,nullptr,nullptr,j,bind[j]) || !Inverse(bind[j],inverse)) return false;
        WriteRows(Multiply(native[j],inverse),palette+j*12);
    }
    MeasureClassicTorso(obj);
    if(BodyVisualOffsetApplies(item) && !FitAirborneBodyPalette(item,palette,15))
        stabilization::OffsetBodyPalette(palette,15,BodyRenderOffset());
    const int pass=g_boundDll->renderPass ? *Ptr<int32_t>(g_boundDll->renderPass) : 0;
    if(view.solve) {
        ApplyLadderTorsoClearance(item,palette,15);
        g_pistolArmPose.valid=false;g_pistolArmSolveReady=false;
        solved=SolveBodyPalette(item,palette,15,false);
        if(solved) {
            ++g_armIKSolved;
            if(!NativeLandingAnimation(item) && g_pistolBodyScope) PistolBodyArmPose(item,palette,15,pass,true);
        }
        Vec holsterCamera{};
        if(HolsterCameraOffset(item,palette,15,holsterCamera)) CaptureHolsterAnchors(item,palette,15,holsterCamera);
    }
    CaptureClassicShotgun(item,native,bind[10]); // for the next frame, as the HD gun pass does
    for(int j=0;j<15;++j) {
        posed[j]=Multiply(ReadRows(palette+j*12),bind[j]);
        if(!firstperson::Finite(posed[j])) return false;
    }
    if(view.tracked || view.bare) for(int hand=0;hand<2;++hand) {
        const int joint=hand ? 10 : 13;
        if(!(view.mask>>joint&1u)) continue;
        if(ClassicHandPose(item,hand,pass,view,native,posed[joint]) && view.tracked) {
            ++g_motionCorrections[hand];
            CaptureHeavyWeaponAim(item,{firstperson::IdentityBasis(),{}},hand,true);
        }
        if(view.tracked) ++g_motionHandPasses[hand];
    }
    return true;
}

// Called where DrawLara has set up the item matrix and not yet read mesh_bits.
void BeginClassicLara(uint8_t* item) {
    auto& draw=g_classicLara;
    EndClassicLara();
    auto* app=*Ptr<uint8_t*>(g_classicMeshDll->app);
    if(!app) return;
    const ClassicView view=ClassicVisibleParts(item);
    auto& bits=*reinterpret_cast<uint32_t*>(item+off::item_mesh_bits);
    // Keep parts the game itself hides hidden, but not first person's own
    // edits of the same bits: HD ignores those for the body as well.
    draw.active=true;draw.item=item;draw.savedBits=bits;
    draw.mask=view.mask&(g_meshOverride && item==g_meshItem ? g_meshBaseBits : bits);
    bits=UINT32_MAX; // DrawLara must visit every part so they can be counted
    // Aim and torso shape measured from the HD model do not describe the
    // Classic one. Body size and standing height carry over.
    if(!g_solvedClassic) {
        g_solvedClassic=true;g_torsoSurface.Reset();
        for(auto& aim:g_heavyAim) aim={};
    }

    motiongun::Frame native[15]{};
    bool ready=ReadClassicSkeleton(item,app,native),solved=false;
    if(!ready) { EndClassicLara();return; } // wholly native
    {
        uint8_t nativeWeapons[5];std::memcpy(nativeWeapons,app+classic_off::weaponBytes,sizeof(nativeWeapons));
        const HolsterRenderScope holsters(item,app);
        SelectClassicHolsterMeshes(app,nativeWeapons);
        // One complete body pass, as the HD draw hook scopes it.
        const bool skin=g_bodySkinScope,pistol=g_pistolBodyScope,forearm=g_pistolForearmScope;
        const int arm=g_renderArm;
        g_renderArm=-1;g_classicSolve=g_bodySkinScope=true;g_bodySkinReady=false;g_pistolForearmScope=false;
        g_pistolBodyScope=view.tracked ? MotionReady() : SidearmWeapon() || MotionReady();
        ready=SolveClassicSkeleton(item,view,native,draw.posed,solved);
        g_classicSolve=false;g_bodySkinScope=skin;g_bodySkinReady=false;
        g_pistolBodyScope=pistol;g_pistolForearmScope=forearm;g_renderArm=arm;
    }
    // Keep the native pose, centred on the player, if the model has no usable bind.
    const auto offset=(BodyVisualOffsetApplies(item) ? BodyRenderOffset() : locomotion::Vec{})+BodyMeshOffset(item);
    for(int j=0;j<15;++j) {
        motiongun::Frame inverse{};
        if(!ready) draw.posed[j]=motiongun::Multiply({firstperson::IdentityBasis(),{offset.x,0,offset.z}},native[j]);
        motiongun::Inverse(native[j],inverse); // checked by ReadClassicSkeleton
        draw.correction[j]=motiongun::Multiply(draw.posed[j],inverse);
    }
    static int logged=-1;static uint64_t nextLog=0;
    const int state=!ready ? 0 : view.tracked ? 3 : solved ? 2 : 1;
    if(state!=logged && GetTickCount64()>=nextLog) {
        logged=state;nextLog=GetTickCount64()+2000;
        LogF("classic body: %s visible=0x%x",state==0 ? "native pose (skeleton unavailable)" : state==1 ? "native pose, fitted" :
            state==2 ? "solved with empty hands" : "solved with tracked hands",draw.mask&0x7fff);
    }
}

using Fn_ClassicMesh=void (__cdecl*)(void*,int32_t);
void DrawClassicLaraMesh(int joint,void* mesh,int32_t clip,Fn_ClassicMesh original) {
    auto& draw=g_classicLara;
    int32_t* matrix=draw.active ? *Ptr<int32_t*>(g_boundDll->phdMxptr) : nullptr;
    if(!matrix || joint<0 || joint>=15) { original(mesh,clip);return; }
    if(!(draw.mask>>joint&1u)) return;
    int32_t saved[12];std::memcpy(saved,matrix,sizeof(saved));
    WriteClassicMatrix(motiongun::Multiply(draw.correction[joint],ReadClassicMatrix(matrix)),matrix);
    original(mesh,clip);
    std::memcpy(matrix,saved,sizeof(saved));
}
Fn_ClassicMesh ClassicMeshOriginal() { return reinterpret_cast<Fn_ClassicMesh>(g_boundBase+g_classicMeshDll->drawMesh); }
void __cdecl Detour_ClassicBodyMesh(void* mesh,int32_t clip) {
    const int joint=g_classicLara.active ? g_classicLara.part++ : -1;
    if(joint>=0 && joint<15 && g_classicLara.mesh[joint]) mesh=g_classicLara.mesh[joint];
    DrawClassicLaraMesh(joint,mesh,clip,ClassicMeshOriginal());
}
void __cdecl Detour_ClassicBackMesh(void* mesh,int32_t clip) {
    DrawClassicLaraMesh(7,mesh,clip,ClassicMeshOriginal());
}

void RemoveClassicSkeleton() {
    EndClassicLara();
    g_hClassicBodyMesh.Remove();g_hClassicBackMesh.Remove();g_classicMeshDll=nullptr;
}
void InstallClassicSkeleton(const GameDllLayout& d,uint64_t base) {
    RemoveClassicSkeleton();
    // DrawLara's own hook ends each draw and gives the game its bits back.
    if(!g_classicBodyDll || !g_hCrouchDraw.installed() || !d.phdMxptr || !d.objects || !d.frameFrac) return;
    for(const auto& entry:kClassicMeshDlls) if(entry.timestamp==d.timestamp) {
        const auto call=[&](hook::CallPatch& patch,uint32_t ret,void* detour,const char* name) {
            return patch.Install(reinterpret_cast<void*>(base+ret-5),reinterpret_cast<void*>(base+entry.drawMesh),detour,name);
        };
        // The detours read this, so it is set before the calls are redirected.
        g_classicMeshDll=&entry;
        if(call(g_hClassicBodyMesh,entry.bodyReturn,reinterpret_cast<void*>(&Detour_ClassicBodyMesh),"ClassicLaraBody") &&
           (!entry.backReturn || call(g_hClassicBackMesh,entry.backReturn,reinterpret_cast<void*>(&Detour_ClassicBackMesh),"ClassicLaraBackGun"))) {
            Log("firstperson: Classic Lara uses the full body solver");
        } else {
            RemoveClassicSkeleton();
            Log("firstperson: Classic mesh calls unavailable; Classic graphics keep head aim");
        }
        return;
    }
}
