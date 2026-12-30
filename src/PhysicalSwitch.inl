// Included inside FirstPerson.cpp's anonymous namespace. Wall/small levers
// and airlock wheels use this path; activation, commands and level-specific
// callbacks remain in the verified native SwitchCollision handler.
struct SwitchDll {
    uint32_t timestamp,collision,testPosition,movePosition,bounds,getBounds,items,count;
    uint32_t animate,calcMatrices,changes,ranges,commands,control;
};
#include "SwitchAddresses.inl"
const SwitchDll* g_switchDll=nullptr;
float SwitchLength(motiongun::Vec v) { return std::sqrt(motiongun::Dot(v,v)); }
bool SwitchFinite(const motiongun::Frame& frame) {
    float rows[12];motiongun::WriteRows(frame,rows);
    for(float value:rows) if(!std::isfinite(value)) return false;
    return true;
}
hook::InlineHook g_hSwitchCollision,g_hSwitchTestPosition,g_hSwitchMovePosition;
using Fn_SwitchCollision=void (__cdecl*)(int16_t,uint8_t*,void*);
using Fn_SwitchPosition=int32_t (__cdecl*)(const void*,uint8_t*,uint8_t*);
using Fn_SwitchBounds=int16_t* (__cdecl*)(uint8_t*);
struct SwitchCandidate {
    int16_t index=-1,state=-1;
    int level=-1;
    uint8_t* items=nullptr;
    uint64_t seen=0;
    float distance=0;
};
SwitchCandidate g_switchCandidate{},g_switchGrab{};
bool g_switchCompleted=false;
bool g_switchGripDown=false,g_switchGripClaimed=false;
uint8_t* g_switchCommit=nullptr;
void RestoreSwitchPreview();
void RestoreParkedSwitches();

void ResetPhysicalButtons();
void ResetPhysicalSwitch() {
    ResetPhysicalButtons();
    RestoreSwitchPreview();
    RestoreParkedSwitches();
    g_switchCandidate={};g_switchGrab={};g_switchCompleted=false;
    g_switchGripDown=g_switchGripClaimed=false;
}

bool PhysicalHandsReady(int busyStatus) {
    return g_switchDll && g_active && g_scenePoseValid && Gate() &&
        GameDllBound()==g_boundDll && GameDllBase()==g_boundBase &&
        Cfg().positionalTracking && Cfg().firstPersonHeadTranslation &&
        LaraWaterStatus()==0 && *Ptr<int16_t>(g_boundDll->lara+2)>=0 &&
        *Ptr<int16_t>(g_boundDll->lara+2)<=busyStatus &&
        !InteractionAligning() && VR().poseValid();
}
bool PhysicalSwitchReady() { return PhysicalHandsReady(0); }

constexpr motiongun::Vec SwitchPalmMesh{62,40,0}; // right hand; the left mesh mirrors x
bool SwitchPalmLocal(int side,motiongun::Vec& palm) {
    auto* lara=*Ptr<uint8_t*>(g_boundDll->laraItem);
    if (!lara || !g_boundDll->objects) return false;
    const int object=*reinterpret_cast<const int16_t*>(lara+off::item_object_number);
    if (object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    motiongun::Frame bind{},inverse{};
    if (!ReadIKBind(obj,15,0,nullptr,nullptr,side ? 10 : 13,bind) || !motiongun::Inverse(bind,inverse)) return false;
    palm=motiongun::Transform(inverse,{side ? SwitchPalmMesh.x : -SwitchPalmMesh.x,SwitchPalmMesh.y,SwitchPalmMesh.z});
    return true;
}

bool SwitchHandAt(int side,motiongun::Vec& world) {
    motiongun::Frame wrist{};motiongun::Basis controller{};motiongun::Vec palm{};
    if (!VR().poseValid() || !TrackedControllerWrist(side,wrist,controller,&palm)) return false;
    // Unattached calibrated palm: never feed the attached lever pose back into tracking.
    SwitchPalmLocal(side,palm);
    world=motiongun::Transform(wrist,palm);
    return true;
}
// The hand that owns (or is attempting) the current grab.
bool SwitchHand(motiongun::Vec& world) { return SwitchHandAt(g_interactHand,world); }

uint8_t* SwitchItem(const SwitchCandidate& candidate) {
    if (!g_switchDll || !g_boundDll || !g_boundBase || candidate.index<0 ||
        GameDllBound()!=g_boundDll || GameDllBase()!=g_boundBase ||
        candidate.level!=AppFlag(drva::app_off::level) ||
        candidate.items!=*Ptr<uint8_t*>(g_switchDll->items) ||
        candidate.index>=*Ptr<int32_t>(g_switchDll->count)) return nullptr;
    return candidate.items ? candidate.items+candidate.index*off::item_stride : nullptr;
}

struct SwitchPreview {
    bool active=false,attached=false;
    firstperson::SwitchPosePath path{};
    motiongun::Vec points[256]{},grip{},lastHand{},handOffset{};
    int selected=0,joint=0;
    uint64_t lastTime=0;
    int16_t animation=0,frame=0;
    int32_t onScreen=0;
    int32_t savedMatrices[792]{};
    bool valve=false;
    firstperson::ValveTurn valveTurn{};
    motiongun::Frame valveFrame{};
    motiongun::Vec valveLocal{};
} g_switchPreview;
struct ParkedSwitch {
    SwitchCandidate candidate; SwitchPreview preview;
    PHD_3DPOS position{};
    int16_t object=-1;
};
std::vector<ParkedSwitch> g_parkedSwitches;
using Fn_SwitchItem=void (__cdecl*)(uint8_t*);
using Fn_SwitchControl=void (__cdecl*)(int16_t);

void RestoreSwitchPreview() {
    if(g_switchPreview.active) if(auto* item=SwitchItem(g_switchGrab)) {
        *reinterpret_cast<int16_t*>(item+24)=g_switchPreview.animation;
        *reinterpret_cast<int16_t*>(item+26)=g_switchPreview.frame;
        *reinterpret_cast<int32_t*>(item+488)=g_switchPreview.onScreen;
        std::memcpy(item+off::item_joints_prev,g_switchPreview.savedMatrices,sizeof(g_switchPreview.savedMatrices));
    }
    g_switchPreview.active=g_switchPreview.attached=false;
}

bool ParkedSwitchUnchanged(const ParkedSwitch& parked,uint8_t*& item) {
    item=SwitchItem(parked.candidate);
    if (!item) return false;
    if (*reinterpret_cast<int16_t*>(item+16)!=parked.object ||
        std::memcmp(item+off::item_pos,&parked.position,sizeof(parked.position))) return false;
    const auto& pose=parked.preview.path.poses[parked.preview.selected];
    return *reinterpret_cast<int16_t*>(item+18)==parked.candidate.state &&
        *reinterpret_cast<int16_t*>(item+24)==pose.animation &&
        *reinterpret_cast<int16_t*>(item+26)==pose.frame &&
        !(*reinterpret_cast<uint16_t*>(item+off::item_flags)&6);
}

void RestoreParkedSwitches() {
    for (const auto& parked:g_parkedSwitches) {
        uint8_t* item=nullptr;if (!ParkedSwitchUnchanged(parked,item)) continue;
        *reinterpret_cast<int16_t*>(item+24)=parked.preview.animation;
        *reinterpret_cast<int16_t*>(item+26)=parked.preview.frame;
        *reinterpret_cast<int32_t*>(item+488)=parked.preview.onScreen;
        std::memcpy(item+off::item_joints_prev,parked.preview.savedMatrices,sizeof(parked.preview.savedMatrices));
    }
    g_parkedSwitches.clear();
}

void ParkSwitchPreview() {
    if (g_switchPreview.active) {
        auto* item=SwitchItem(g_switchGrab);
        const auto& pose=g_switchPreview.path.poses[g_switchPreview.selected];
        if (!item || *reinterpret_cast<int16_t*>(item+18)!=g_switchGrab.state ||
            *reinterpret_cast<int16_t*>(item+24)!=pose.animation ||
            *reinterpret_cast<int16_t*>(item+26)!=pose.frame ||
            (*reinterpret_cast<uint16_t*>(item+off::item_flags)&6)) {
            // Native/script ownership changed. Discard our preview without
            // restoring a stale pose over the new game state.
            g_switchPreview.active=g_switchPreview.attached=false;
            return;
        }
    }
    if (g_switchPreview.active && g_switchPreview.selected>0 && SwitchItem(g_switchGrab)) {
        // Native state, flags, timers and triggers remain untouched. Only the
        // displayed pose is retained until this same lever is grabbed again.
        g_switchPreview.attached=false;
        auto* item=SwitchItem(g_switchGrab);
        g_parkedSwitches.push_back({g_switchGrab,g_switchPreview,
            *reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos),*reinterpret_cast<const int16_t*>(item+16)});
        g_switchPreview.active=false;
    } else RestoreSwitchPreview();
}

bool RegripSpecialPreview(uint8_t* item,motiongun::Vec hand);
bool ResumeSwitchPreview(uint8_t* target,motiongun::Vec hand,uint64_t now) {
    for (auto it=g_parkedSwitches.begin();it!=g_parkedSwitches.end();) {
        uint8_t* item=nullptr;
        if (!ParkedSwitchUnchanged(*it,item)) { it=g_parkedSwitches.erase(it);continue; }
        if (item!=target) { ++it;continue; }
        g_switchPreview=it->preview;
        if(g_switchPreview.valve && !RegripSpecialPreview(item,hand)) {
            g_switchPreview.active=g_switchPreview.attached=false;return false;
        }
        g_switchPreview.active=g_switchPreview.attached=true;
        g_switchPreview.lastTime=now;g_switchPreview.lastHand=hand;
        g_switchPreview.handOffset=Sub(g_switchPreview.grip,hand);
        g_parkedSwitches.erase(it);
        return true;
    }
    return false;
}

// Return only this lever to its native pose before a conventional Action use.
// A level/script change owns the item and must never be overwritten by a cache.
void PrepareParkedSwitchForNative(int16_t index) {
    for (auto it=g_parkedSwitches.begin();it!=g_parkedSwitches.end();) {
        uint8_t* item=nullptr;
        if (!ParkedSwitchUnchanged(*it,item)) { it=g_parkedSwitches.erase(it);continue; }
        if (it->candidate.index!=index) { ++it;continue; }
        const auto& p=it->preview;
        *reinterpret_cast<int16_t*>(item+24)=p.animation;*reinterpret_cast<int16_t*>(item+26)=p.frame;
        *reinterpret_cast<int32_t*>(item+488)=p.onScreen;
        std::memcpy(item+off::item_joints_prev,p.savedMatrices,sizeof(p.savedMatrices));
        g_parkedSwitches.erase(it);return;
    }
}

// Build matrices on a private item: no AnimateItem, sounds, commands, or triggers.
bool SwitchPoseMatrices(uint8_t* probe,firstperson::SwitchPose pose) {
    *reinterpret_cast<int16_t*>(probe+24)=pose.animation;
    *reinterpret_cast<int16_t*>(probe+26)=pose.frame;
    // CalcItemMatrices pushes the native matrix stack; preserve its caller.
    auto& matrixPointer=*Ptr<int32_t*>(g_boundDll->phdMxptr);
    auto* savedPointer=matrixPointer;
    reinterpret_cast<Fn_SwitchItem>(g_boundBase+g_switchDll->calcMatrices)(probe);
    matrixPointer=savedPointer;
    return true;
}

motiongun::Frame SwitchJoint(const uint8_t* item,int joint) {
    const auto* fixed=reinterpret_cast<const int32_t*>(item+off::item_joints_cur)+joint*12;
    float rows[12];
    for(int i=0;i<12;++i) rows[i]=fixed[i]/16384.f;
    return motiongun::ReadRows(rows);
}

#include "SpecialSwitch.inl"

int WallSwitchObject() {
    return g_boundDll->module[4]==L'1' ? 55 : g_boundDll->module[4]==L'2' ? 104 : 129;
}

// A hand close to a wall lever holds the point it is at. From further away,
// take hold of the nearest part of the lever instead: a point floating well off
// the handle would sweep a much larger arc than the lever itself.
motiongun::Vec LeverContact(uint8_t* item,motiongun::Vec hand) {
    if(!g_switchDll->getBounds) return hand;
    const auto* bounds=reinterpret_cast<Fn_SwitchBounds>(g_boundBase+g_switchDll->getBounds)(item);
    if(!bounds) return hand;
    for(int i=0;i<3;++i) if(bounds[i*2]>bounds[i*2+1]) return hand;
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    const auto flat=locomotion::Rotate({hand.x-pos.x_pos,hand.z-pos.z_pos},-locomotion::Radians(pos.y_rot));
    const motiongun::Vec local{flat.x,hand.y-pos.y_pos,flat.z};
    const auto closest=firstperson::ClampToBox(local,{float(bounds[0]),float(bounds[2]),float(bounds[4])},
        {float(bounds[1]),float(bounds[3]),float(bounds[5])});
    if(SwitchLength(Sub(closest,local))<=LiveWorldUnitsPerMetre()*.18f) return hand;
    const auto world=locomotion::Rotate({closest.x,closest.z},locomotion::Radians(pos.y_rot));
    return {pos.x_pos+world.x,pos.y_pos+closest.y,pos.z_pos+world.z};
}

bool BeginSwitchPreview(uint8_t* item,motiongun::Vec hand,uint64_t now) {
    using namespace motiongun;
    if(!g_boundDll->anims || !g_switchDll->calcMatrices || !g_switchDll->animate ||
       !g_switchDll->changes || !g_switchDll->ranges || !g_switchDll->commands) return false;
    if (ResumeSwitchPreview(item,hand,now)) return true;
    auto& p=g_switchPreview;
    const auto* special=SpecialSwitch(item);p.valve=special && special->wheel;
    const int object=*reinterpret_cast<int16_t*>(item+16);
    if(object<0) return false;
    const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
    if(*reinterpret_cast<Fn_SwitchControl const*>(obj+24)!=
        reinterpret_cast<Fn_SwitchControl>(g_boundBase+g_switchDll->control)) return false;
    // Independent HD animation skeletons need their own grip-path sampling.
    if(*reinterpret_cast<const int32_t*>(obj+off::object_geom+28)>0) return false;
    const int joints=*reinterpret_cast<const int16_t*>(obj);
    if(joints<1 || joints>33) return false;
    const int state=*reinterpret_cast<int16_t*>(item+18);
    p.animation=*reinterpret_cast<int16_t*>(item+24);p.frame=*reinterpret_cast<int16_t*>(item+26);
    if(p.valve && special->game==2) {
        if(!BuildAirlockPath(p.path,*Ptr<firstperson::SwitchAnim*>(g_boundDll->anims),
            *reinterpret_cast<const int16_t*>(obj+72),{p.animation,p.frame,int16_t(state)})) return false;
    } else if(!p.path.Build(*Ptr<firstperson::SwitchAnim*>(g_boundDll->anims),
        *Ptr<firstperson::SwitchChange*>(g_switchDll->changes),*Ptr<firstperson::SwitchRange*>(g_switchDll->ranges),
        *Ptr<int16_t*>(g_switchDll->commands),{p.animation,p.frame,int16_t(state)},1-state)) return false;
    alignas(16) uint8_t probe[off::item_stride];std::memcpy(probe,item,sizeof(probe));
    const auto& pos=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos);
    const Vec origin{float(pos.x_pos),float(pos.y_pos),float(pos.z_pos)};
    SwitchPoseMatrices(probe,p.path.poses[0]);
    Frame start[33]{};
    for(int j=0;j<joints;++j) start[j]=SwitchJoint(probe,j);
    SwitchPoseMatrices(probe,p.path.poses[p.path.count-1]);
    float best=0;Vec local{};p.joint=-1;
    const Vec reached=special ? hand : LeverContact(item,hand);
    const float scale=LiveWorldUnitsPerMetre();
    if(special) {
        Vec grip{};if(!SpecialGripPoint(item,hand,local,grip)) return false;
        p.joint=special->joint;
        if(p.valve) {
            if(!BuildAirlockTrajectory(item,local)) return false;
            p.valveTurn.Grab(std::atan2(local.y,local.x));
        }
    }
    for(int j=0;!special && j<joints;++j) {
        Frame inverse{};if(!Inverse(start[j],inverse)) continue;
        const auto end=SwitchJoint(probe,j);
        const Vec at=Add(inverse.origin,Transform(inverse.basis,Sub(reached,origin)));
        const Vec delta=Sub(Add(end.origin,Transform(end.basis,at)),Sub(reached,origin));
        const float travel=SwitchLength(delta);
        if(!SwitchFinite(end) || travel<scale*.04f || travel>scale*.8f ||
           delta.y*(state==1 ? 1.f : -1.f)<scale*.03f) continue;
        const float score=travel/(1+SwitchLength(Sub(Sub(reached,origin),start[j].origin))/scale);
        if(score>best) { best=score;p.joint=j;local=at; }
    }
    if(p.joint<0) return false;
    for(int i=0;!p.valve && i<p.path.count;++i) {
        SwitchPoseMatrices(probe,p.path.poses[i]);
        const auto frame=SwitchJoint(probe,p.joint);
        p.points[i]=Add(origin,Add(frame.origin,Transform(frame.basis,local)));
        if(!SwitchFinite(frame) || SwitchLength(Sub(p.points[i],hand))>scale) return false;
    }
    p.onScreen=*reinterpret_cast<int32_t*>(item+488);
    std::memcpy(p.savedMatrices,item+off::item_joints_prev,sizeof(p.savedMatrices));
    p.active=p.attached=true;p.selected=0;p.grip=p.points[0];p.lastHand=hand;p.lastTime=now;
    p.handOffset=Sub(p.grip,hand);
    return true;
}

void AttachPhysicalSwitchHand(int hand,motiongun::Frame& wrist,motiongun::Vec trackedGrip) {
    if(hand!=g_interactHand || !g_switchGripClaimed || !g_switchPreview.attached || !SwitchItem(g_switchGrab) || !PhysicalSwitchReady()) return;
    // Anchor the visible REST hand's palm, not the independently calibrated gun
    // grip. Convert the canonical TRM palm through Lara's actual wrist bind.
    motiongun::Vec palm{};
    if (SwitchPalmLocal(hand,palm)) {
        wrist.origin=Sub(g_switchPreview.grip,Transform(wrist.basis,palm));
        return;
    }
    wrist.origin=Add(wrist.origin,Sub(g_switchPreview.grip,trackedGrip));
}

bool UpdateSwitchPreview(uint8_t* item,motiongun::Vec hand,uint64_t now) {
    auto& p=g_switchPreview;
    if(!p.active) return false;
    const float scale=LiveWorldUnitsPerMetre();
    // A stalled simulation or a tracking discontinuity is not a grip release.
    // Ignore that sample, then resume from valid tracked motion on the next tick.
    const bool discontinuity=now<p.lastTime || now-p.lastTime>250 ||
        SwitchLength(Sub(hand,p.lastHand))>scale*.4f;
    p.lastTime=now;p.lastHand=hand;
    if(discontinuity) return false;
    const auto contact=Add(hand,p.handOffset);
    if(p.valve) {
        motiongun::Frame inverse{};
        if(!motiongun::Inverse(p.valveFrame,inverse)) { ParkSwitchPreview();g_switchGripClaimed=false;return false; }
        const auto v=motiongun::Transform(inverse,contact);
        const float r=std::hypot(v.x,v.y),radius=std::hypot(p.valveLocal.x,p.valveLocal.y);
        const int previousSelected=p.selected;const float previousProgress=p.valveTurn.progress;
        if(r<radius*.5f || std::fabs(r-radius)>scale*.16f || std::fabs(v.z-p.valveLocal.z)>scale*.16f ||
           !p.valveTurn.Track(std::atan2(v.y,v.x))) {
            ParkSwitchPreview();g_switchGripClaimed=false;return false;
        }
        p.selected=p.valveTurn.Pose();p.grip=p.points[p.selected];
        if(SwitchLength(Sub(contact,p.grip))>scale*.16f) {
            // Retain the last displayed pose if the hand pulls off the rim.
            // Do not park a newly selected frame that was never displayed.
            p.selected=previousSelected;p.grip=p.points[p.selected];p.valveTurn.progress=previousProgress;
            ParkSwitchPreview();g_switchGripClaimed=false;return false;
        }
        SwitchPoseMatrices(item,p.path.poses[p.selected]);
        std::memcpy(item+off::item_joints_prev,item+off::item_joints_cur,1584);
        return p.valveTurn.Complete();
    }
    float nearest=1.e30f;int selected=p.selected;
    for(int i=0;i<p.path.count;++i) {
        const auto delta=Sub(contact,p.points[i]);const float distance=motiongun::Dot(delta,delta);
        // Prefer the earlier pose where the authored clip has stationary frames.
        if(distance<nearest-.01f) { nearest=distance;selected=i; }
    }
    // Keep the hand attached during an imprecise pull. Progress resumes when
    // it returns to the arc; SwitchReach still rejects a distant hand/body.
    if(nearest>scale*scale*.25f*.25f) return false;
    p.selected=selected;p.grip=p.points[selected];
    SwitchPoseMatrices(item,p.path.poses[selected]);
    std::memcpy(item+off::item_joints_prev,item+off::item_joints_cur,1584); // no automatic interpolation away from the grabbed pose
    // Completion is geometric, not elapsed playback time. Stationary tail poses
    // must not prevent reaching the endpoint or cause a second activation.
    const auto end=p.points[p.path.count-1];
    return selected>0 && SwitchLength(Sub(p.grip,end))<=scale*.008f &&
        SwitchLength(Sub(contact,p.points[0]))>=scale*.03f;
}

// The tracked hand owns reach, independently of the native Action-icon zone.
// Keep Lara on the usable side and floor, within a physical arm's reach.
bool SwitchReach(uint8_t* target,uint8_t* lara,motiongun::Vec hand,float& distance,bool grabbed) {
    const int object=*reinterpret_cast<const int16_t*>(target+16);
    const int state=*reinterpret_cast<const int16_t*>(target+off::item_anim_state);
    // Any standing clip: turning or settling after a step must not disable the
    // hand. The commit supplies native code's idle animation for its one call.
    const auto* special=SpecialSwitch(target);
    if ((object!=WallSwitchObject() && !special) || (special && special->wheel && special->game==2 && state!=0) || (state!=0 && state!=1) ||
        (*reinterpret_cast<const uint16_t*>(target+off::item_flags)&6) ||
        (*reinterpret_cast<const uint16_t*>(target+44)&0x100) ||
        *reinterpret_cast<const int16_t*>(lara+off::item_anim_state)!=2 ||
        (*reinterpret_cast<const uint16_t*>(lara+off::item_flags)&8)) return false;
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(target+off::item_pos);
    if (pos.x_rot || pos.z_rot) return false;
    const int16_t savedAnimation=*reinterpret_cast<int16_t*>(target+24),savedFrame=*reinterpret_cast<int16_t*>(target+26);
    if(grabbed && g_switchPreview.active) {
        *reinterpret_cast<int16_t*>(target+24)=g_switchPreview.animation;
        *reinterpret_cast<int16_t*>(target+26)=g_switchPreview.frame;
    }
    const auto* nativePointer=reinterpret_cast<Fn_SwitchBounds>(g_boundBase+g_switchDll->getBounds)(target);
    int16_t nativeBounds[6]{};
    if(nativePointer) std::memcpy(nativeBounds,nativePointer,sizeof(nativeBounds));
    *reinterpret_cast<int16_t*>(target+24)=savedAnimation;*reinterpret_cast<int16_t*>(target+26)=savedFrame;
    if (!nativePointer) return false;
    const auto* bounds=Ptr<int16_t>(g_switchDll->bounds);
    for (int i=0;i<3;++i) if (nativeBounds[i*2]>nativeBounds[i*2+1] ||
        nativeBounds[i*2]<-4096 || nativeBounds[i*2+1]>4096) return false;
    const auto& body=*reinterpret_cast<const PHD_3DPOS*>(lara+off::item_pos);
    const float height=float(body.y_pos)-float(pos.y_pos);
    if (height<bounds[2]-128 || height>bounds[3]+128) return false; // a step or slope, not another floor
    const auto local=locomotion::Rotate({hand.x-pos.x_pos,hand.z-pos.z_pos},-locomotion::Radians(pos.y_rot));
    const auto bodyLocal=locomotion::Rotate({float(body.x_pos)-float(pos.x_pos),float(body.z_pos)-float(pos.z_pos)},-locomotion::Radians(pos.y_rot));
    const float scale=LiveWorldUnitsPerMetre();
    // A real hand can pass a little way into the wall behind the lever.
    if (bodyLocal.z>nativeBounds[4] || (!grabbed && local.z>nativeBounds[5]+std::max(16.f,scale*.12f))) return false;
    const float dx=bodyLocal.x-std::clamp(bodyLocal.x,float(nativeBounds[0]),float(nativeBounds[1]));
    const float dz=bodyLocal.z-std::clamp(bodyLocal.z,float(nativeBounds[4]),float(nativeBounds[5]));
    if (!std::isfinite(scale) || scale<=1 || dx*dx+dz*dz>scale*scale*firstperson::reach::Body*firstperson::reach::Body) return false;
    if(grabbed && g_switchPreview.active && !g_switchPreview.valve) {
        // The moving handle can leave its original idle bounds, especially
        // when lifting it. Check the authored arc, including the grab offset.
        const auto contact=Add(hand,g_switchPreview.handOffset);distance=1.e30f;
        for(int i=0;i<g_switchPreview.path.count;++i) {
            const auto delta=Sub(contact,g_switchPreview.points[i]);
            distance=std::min(distance,motiongun::Dot(delta,delta));
        }
        return std::isfinite(contact.x) && std::isfinite(contact.y) &&
            std::isfinite(contact.z) && distance<=scale*scale*.6f*.6f;
    }
    if(special) {
        motiongun::Vec jointLocal{},grip{};
        if(!SpecialGripPoint(target,hand,jointLocal,grip)) return false;
        const auto delta=Sub(grip,hand);distance=motiongun::Dot(delta,delta);
        const float radius=scale*(grabbed ? firstperson::reach::LeverHeld : firstperson::reach::Handle);
        return std::isfinite(distance) && distance<=radius*radius;
    }
    const float p[3]={local.x,hand.y-pos.y_pos,local.z};distance=0;
    for(int i=0;i<3;++i) {
        const float d=p[i]-std::clamp(p[i],float(nativeBounds[2*i]),float(nativeBounds[2*i+1]));
        distance+=d*d;
    }
    const float radius=scale*(grabbed ? firstperson::reach::LeverHeld : firstperson::reach::Handle);
    return std::isfinite(distance) && distance<=radius*radius;
}

// Query live level items at grip time. Neither prompt rendering nor a previous
// object-collision callback is required to discover an ordinary wall lever.
SwitchCandidate FindPhysicalSwitch(uint8_t* lara,motiongun::Vec hand,uint64_t now) {
    SwitchCandidate nearest{};
    auto* items=*Ptr<uint8_t*>(g_switchDll->items);
    const int count=*Ptr<int32_t>(g_switchDll->count);
    if (!items || count<1 || count>32768 || !g_boundDll->objects) return nearest;
    const uint32_t los=g_boundDll->los;
    if (!los || !g_boundDll->getFloor) return nearest;
    const auto collision=reinterpret_cast<Fn_SwitchCollision>(g_boundBase+g_switchDll->collision);
    for (int i=0;i<count;++i) {
        auto* target=items+i*off::item_stride;
        const int object=*reinterpret_cast<const int16_t*>(target+16);
        if (object<0 || (object!=WallSwitchObject() && !SpecialSwitch(target))) continue;
        const auto* definition=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
        if (*reinterpret_cast<Fn_SwitchCollision const*>(definition+64)!=collision) continue;
        float distance=0;
        if (!SwitchReach(target,lara,hand,distance,false) ||
            (nearest.index>=0 && distance>=nearest.distance)) continue;
        // A hand inside a wall must not select a lever in the room beyond it.
        using Floor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
        using Sight=int32_t (__cdecl*)(ShotVector*,ShotVector*);
        ShotVector eye{g_scenePose.x_pos,g_scenePose.y_pos,g_scenePose.z_pos,
            *reinterpret_cast<const int16_t*>(lara+off::item_room_number),0};
        reinterpret_cast<Floor>(g_boundBase+g_boundDll->getFloor)(eye.x,eye.y,eye.z,&eye.room);
        ShotVector grip{int32_t(std::lround(hand.x)),int32_t(std::lround(hand.y)),
            int32_t(std::lround(hand.z)),eye.room,0};
        if (!reinterpret_cast<Sight>(g_boundBase+los)(&eye,&grip)) {
            // The hand itself may be inside the wall while the lever is in view.
            const auto point=LeverContact(target,hand);
            if(point.x==hand.x && point.y==hand.y && point.z==hand.z) continue;
            grip={int32_t(std::lround(point.x)),int32_t(std::lround(point.y)),int32_t(std::lround(point.z)),eye.room,0};
            if (!reinterpret_cast<Sight>(g_boundBase+los)(&eye,&grip)) continue;
        }
        nearest={int16_t(i),*reinterpret_cast<const int16_t*>(target+18),
            AppFlag(drva::app_off::level),items,now,distance};
    }
    return nearest;
}

int32_t __cdecl Detour_SwitchTestPosition(const void* bounds,uint8_t* target,uint8_t* lara) {
    if (g_switchCommit && target==g_switchCommit && lara==*Ptr<uint8_t*>(g_boundDll->laraItem)) return 1;
    return g_hSwitchTestPosition.Original<Fn_SwitchPosition>()(bounds,target,lara);
}
int32_t __cdecl Detour_SwitchMovePosition(const void* offset,uint8_t* target,uint8_t* lara) {
    if (g_switchCommit && target==g_switchCommit && lara==*Ptr<uint8_t*>(g_boundDll->laraItem)) return 1;
    return g_hSwitchMovePosition.Original<Fn_SwitchPosition>()(offset,target,lara);
}

void CommitPhysicalSwitch(int16_t index,uint8_t* target,uint8_t* lara,void* collision) {
    // Native SwitchCollision owns the lever, active-item list, sounds and
    // special level callbacks. Only its temporary Lara animation/auto-align
    // changes are suppressed; do not emulate door flags or trigger timing.
    const int steps=g_switchPreview.path.count-1;
    const auto grip=g_switchPreview.grip;
    RestoreSwitchPreview();
    uint8_t animation[10],angles[12],position[40];
    std::memcpy(position,lara+off::item_pos,sizeof(position));
    const auto general=*Ptr<int16_t>(g_boundDll->lara+58);
    std::memcpy(animation,lara+18,sizeof(animation));
    std::memcpy(angles,Ptr<uint8_t>(g_boundDll->lara+256),sizeof(angles));
    const auto status=*Ptr<int16_t>(g_boundDll->lara+2);
    const auto flags=*Ptr<uint16_t>(g_boundDll->lara+60);
    auto& input=*Ptr<uint32_t>(g_boundDll->input);
    const auto savedInput=input;
    // Satisfy only the native activation precondition; the actual clip is
    // restored below without playing Lara's canned animation.
    *reinterpret_cast<int16_t*>(lara+18)=2;
    *reinterpret_cast<int16_t*>(lara+24)=g_boundDll->module[4]==L'3' ? 103 : 11;
    g_switchCommit=target;input|=0x40;
    g_hSwitchCollision.Original<Fn_SwitchCollision>()(index,lara,collision);
    g_switchCommit=nullptr;input=savedInput;
    std::memcpy(lara+18,animation,sizeof(animation));
    std::memcpy(lara+off::item_pos,position,sizeof(position));
    *Ptr<int16_t>(g_boundDll->lara+58)=general;
    std::memcpy(Ptr<uint8_t>(g_boundDll->lara+256),angles,sizeof(angles));
    *Ptr<int16_t>(g_boundDll->lara+2)=status;
    *Ptr<uint16_t>(g_boundDll->lara+60)=flags;
    // The hand has already traversed every visible pose. Execute the native
    // completion commands once in this tick, without timed visual playback.
    for(int i=1;i<steps && (*reinterpret_cast<uint16_t*>(target+off::item_flags)&6)==2;++i) {
        if(i==1) {
            // Initialize native switch code bits/timer handling once. Repeating
            // control would incorrectly consume the timer for every pose.
            const int object=*reinterpret_cast<int16_t*>(target+16);
            const auto* obj=Ptr<uint8_t>(g_boundDll->objects)+object*off::object_stride;
            (*reinterpret_cast<Fn_SwitchControl const*>(obj+24))(index);
        } else reinterpret_cast<Fn_SwitchItem>(g_boundBase+g_switchDll->animate)(target);
    }
    SwitchPoseMatrices(target,{*reinterpret_cast<int16_t*>(target+24),*reinterpret_cast<int16_t*>(target+26),
        *reinterpret_cast<int16_t*>(target+18)});
    std::memcpy(target+off::item_joints_prev,target+off::item_joints_cur,1584);
    g_switchPreview.grip=grip;g_switchPreview.attached=!g_switchPreview.valve;
    LogF("vr-switch: pull committed item=%d state=%d goal=%d status=%u; native activation, FP retained",
        index,*reinterpret_cast<int16_t*>(target+18),*reinterpret_cast<int16_t*>(target+20),
        (*reinterpret_cast<uint16_t*>(target+off::item_flags)>>1)&3);
}

// Run on Lara's simulation tick as well as ordinary collision visits. A held
// lever continues following the hand even when native proximity skips it.
bool AdvancePhysicalSwitch(uint8_t* lara,void* collision,uint64_t now) {
    if (!g_switchGripClaimed || g_switchCompleted) return false;
    auto* target=SwitchItem(g_switchGrab);
    motiongun::Vec hand{};float distance=0;
    if (!PhysicalSwitchReady() || !g_switchGripDown || !target ||
        lara!=*Ptr<uint8_t*>(g_boundDll->laraItem) ||
        *reinterpret_cast<int16_t*>(target+18)!=g_switchGrab.state) {
        ParkSwitchPreview();g_switchGripClaimed=false;return false;
    }
    if(!SwitchHand(hand)) {
        // Brief controller occlusion freezes the handle without demanding a
        // release/regrab. Prolonged tracking loss relinquishes it as before.
        if(now>=g_switchPreview.lastTime && now-g_switchPreview.lastTime<=750) return false;
        ParkSwitchPreview();g_switchGripClaimed=false;return false;
    }
    if(!SwitchReach(target,lara,hand,distance,true)) {
        ParkSwitchPreview();g_switchGripClaimed=false;return false;
    }
    if (!UpdateSwitchPreview(target,hand,now)) return false;
    g_switchCompleted=true;
    CommitPhysicalSwitch(g_switchGrab.index,target,lara,collision);
    return true;
}

void __cdecl Detour_PhysicalSwitchCollision(int16_t index,uint8_t* lara,void* collision) {
    auto original=g_hSwitchCollision.Original<Fn_SwitchCollision>();
    if (g_switchDll && g_boundDll && GameDllBound()==g_boundDll && GameDllBase()==g_boundBase &&
        (*Ptr<uint32_t>(g_boundDll->input)&0x40)) PrepareParkedSwitchForNative(index);
    if (!PhysicalSwitchReady() || lara!=*Ptr<uint8_t*>(g_boundDll->laraItem)) {
        RestoreSwitchPreview();
        g_switchCandidate={};g_switchCompleted=false;g_switchGripClaimed=false;
        original(index,lara,collision);return;
    }
    const uint64_t now=GetTickCount64();
    SwitchCandidate candidate{index,-1,AppFlag(drva::app_off::level),*Ptr<uint8_t*>(g_switchDll->items),now,0};
    auto* target=SwitchItem(candidate);
    motiongun::Vec hand{};float distance=0;
    const bool selected=g_switchGripClaimed && index==g_switchGrab.index && SwitchItem(g_switchGrab)==target;
    const bool inReach=target && SwitchHand(hand) && SwitchReach(target,lara,hand,distance,selected);
    if (inReach && !g_switchGripDown &&
        (g_switchCandidate.seen!=now || distance<g_switchCandidate.distance)) {
        candidate.state=*reinterpret_cast<int16_t*>(target+18);candidate.distance=distance;
        g_switchCandidate=candidate;
    }
    if (selected) {
        // Bounds and eligibility use the original idle animation, not the
        // arbitrary pose currently displayed by the tracked grab.
        if (AdvancePhysicalSwitch(lara,collision,now)) return;
        // Continue native solid collision/indicator drawing without allowing
        // another Action binding to start a canned animation during this grab.
        auto& input=*Ptr<uint32_t>(g_boundDll->input);const auto saved=input;
        input&=~uint32_t(0x40);original(index,lara,collision);input=saved;return;
    }
    original(index,lara,collision);
}

bool UpdatePhysicalSwitchGrip(bool down,bool allowed,uint64_t now) {
    const bool pressed=down && !g_switchGripDown;g_switchGripDown=down;
    if (!down || !allowed || !PhysicalSwitchReady()) {
        if (PhysicalSwitchReady()) ParkSwitchPreview();
        else RestoreSwitchPreview();
        g_switchGrab={};g_switchCompleted=false;g_switchGripClaimed=false;
        if (!allowed || !PhysicalSwitchReady()) g_switchCandidate={};
        return false;
    }
    if (g_switchGripClaimed && !SwitchItem(g_switchGrab)) {
        ParkSwitchPreview();
        g_switchCompleted=false;g_switchGripClaimed=false;
    }
    if (pressed) {
        auto* lara=*Ptr<uint8_t*>(g_boundDll->laraItem);
        motiongun::Vec hand{};
        g_switchCandidate=lara && SwitchHand(hand)
            ? FindPhysicalSwitch(lara,hand,now) : SwitchCandidate{};
    }
    if (pressed && g_switchCandidate.index>=0) {
        auto* target=SwitchItem(g_switchCandidate);
        auto* lara=*Ptr<uint8_t*>(g_boundDll->laraItem);
        motiongun::Vec hand{};float distance=0;
        if (target && SwitchHand(hand) && SwitchReach(target,lara,hand,distance,false) &&
            BeginSwitchPreview(target,hand,now)) {
            g_switchGrab=g_switchCandidate;g_switchGrab.state=*reinterpret_cast<int16_t*>(target+18);
            g_switchGripClaimed=true;
            LogF("vr-switch: attached item=%d joint=%d poses=%d; hand drives lever until end stop",
                g_switchGrab.index,g_switchPreview.joint,g_switchPreview.path.count);
        }
    }
    return g_switchGripClaimed;
}

void RemovePhysicalSwitches() {
    ResetPhysicalSwitch();g_switchCommit=nullptr;
    g_hSwitchCollision.Remove();g_hSwitchMovePosition.Remove();g_hSwitchTestPosition.Remove();g_switchDll=nullptr;
}
void InstallPhysicalSwitches(const GameDllLayout& d,uint64_t base) {
    for (const auto& row:kSwitchDlls) if (row.timestamp==d.timestamp) g_switchDll=&row;
    if (!g_switchDll) return;
    const int game=d.module[4]-L'1';
    const uint8_t animate[3][8]={{0x40,0x53,0x41,0x54,0x48,0x83,0xEC,0x38},
        {0x40,0x53,0x48,0x83,0xEC,0x40,0x48,0x89},
        {0x40,0x53,0x41,uint8_t(d.timestamp==0x6A4B490D ? 0x54 : 0x55),0x48,0x83,0xEC,0x48}};
    const uint8_t calc[3][8]={{0x48,0x89,0x4C,0x24,0x08,0x55,0x41,0x55},
        {0x48,0x89,0x6C,0x24,0x20,0x56,0x41,0x54},
        {0x48,0x89,0x4C,0x24,0x08,0x53,0x55,0x56}};
    if(std::memcmp(reinterpret_cast<void*>(base+g_switchDll->animate),animate[game],8) ||
       std::memcmp(reinterpret_cast<void*>(base+g_switchDll->calcMatrices),calc[game],8)) {
        g_switchDll=nullptr;Log("vr-switch: pose/completion byte checks failed; native interaction retained");return;
    }
    const uint8_t test[]={0x48,0x89,0x6C,0x24,uint8_t(game==2 ? 0x10 : 0x20)};
    const uint8_t move[]={0x48,0x89,0x5C,0x24,uint8_t(game==0 ? 0x08 : 0x10)};
    const uint8_t collide[]={0x48,0x89,0x5C,0x24,0x10};
    if (!g_hSwitchTestPosition.Install(reinterpret_cast<void*>(base+g_switchDll->testPosition),
            reinterpret_cast<void*>(&Detour_SwitchTestPosition),sizeof(test),test,sizeof(test),"VRSwitchTestPosition") ||
        !g_hSwitchMovePosition.Install(reinterpret_cast<void*>(base+g_switchDll->movePosition),
            reinterpret_cast<void*>(&Detour_SwitchMovePosition),sizeof(move),move,sizeof(move),"VRSwitchMovePosition") ||
        !g_hSwitchCollision.Install(reinterpret_cast<void*>(base+g_switchDll->collision),
            reinterpret_cast<void*>(&Detour_PhysicalSwitchCollision),sizeof(collide),collide,sizeof(collide),"VRWallSwitch")) {
        RemovePhysicalSwitches();Log("vr-switch: hook byte checks failed; native interaction retained");return;
    }
    Log("vr-switch: hand-attached wall/small levers and TR2/3 airlock wheels enabled; native completion at end stop");
}
