def sub(p,prs):
    b=open(p,'rb').read();crlf=b'\r\n' in b;t=b.decode('utf-8').replace('\r\n','\n')
    for x in prs:
        a,c=x[0],x[1];n=x[2] if len(x)>2 else 1
        assert t.count(a)==n,(p,a,t.count(a));t=t.replace(a,c)
    open(p,'wb').write((t.replace('\n','\r\n') if crlf else t).encode('utf-8'))
S='src/'
sub(S+'PhysicalSwitch.inl',[
("bool PhysicalSwitchReady() {","bool PhysicalHandsReady(int busyStatus) {"),
("LaraWaterStatus()==0 && *Ptr<int16_t>(g_boundDll->lara+2)==0 &&\n        !InteractionAligning() && VR().poseValid();\n}\n",
 "LaraWaterStatus()==0 && *Ptr<int16_t>(g_boundDll->lara+2)>=0 &&\n        *Ptr<int16_t>(g_boundDll->lara+2)<=busyStatus &&\n        !InteractionAligning() && VR().poseValid();\n}\nbool PhysicalSwitchReady() { return PhysicalHandsReady(0); }\n"),
("SwitchPalmMesh{62,40,0};\nbool SwitchPalmLocal(motiongun::Vec& palm) {","SwitchPalmMesh{62,40,0}; // right hand; the left mesh mirrors x\nbool SwitchPalmLocal(int side,motiongun::Vec& palm) {"),
("ReadIKBind(obj,15,0,nullptr,nullptr,10,bind)","ReadIKBind(obj,15,0,nullptr,nullptr,side ? 10 : 13,bind)"),
("    palm=motiongun::Transform(inverse,SwitchPalmMesh);","    palm=motiongun::Transform(inverse,{side ? SwitchPalmMesh.x : -SwitchPalmMesh.x,SwitchPalmMesh.y,SwitchPalmMesh.z});"),
("bool SwitchHand(motiongun::Vec& world) {","bool SwitchHandAt(int side,motiongun::Vec& world) {"),
("!TrackedControllerWrist(1,wrist,controller,&palm)","!TrackedControllerWrist(side,wrist,controller,&palm)"),
("    SwitchPalmLocal(palm);\n    world=motiongun::Transform(wrist,palm);\n    return true;\n}\n",
 "    SwitchPalmLocal(side,palm);\n    world=motiongun::Transform(wrist,palm);\n    return true;\n}\n// The hand that owns (or is attempting) the current grab.\nbool SwitchHand(motiongun::Vec& world) { return SwitchHandAt(g_interactHand,world); }\n"),
("bool BeginSwitchPreview(uint8_t* item,motiongun::Vec hand,uint64_t now) {",
"""// A hand close to a wall lever holds the point it is at. From further away,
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

bool BeginSwitchPreview(uint8_t* item,motiongun::Vec hand,uint64_t now) {"""),
("    float best=0;Vec local{};p.joint=-1;\n","    float best=0;Vec local{};p.joint=-1;\n    const Vec reached=special ? hand : LeverContact(item,hand);\n"),
("Transform(inverse.basis,Sub(hand,origin)));","Transform(inverse.basis,Sub(reached,origin)));"),
("Transform(end.basis,at)),Sub(hand,origin));","Transform(end.basis,at)),Sub(reached,origin));"),
("SwitchLength(Sub(Sub(hand,origin),start[j].origin))","SwitchLength(Sub(Sub(reached,origin),start[j].origin))"),
("    if(hand!=1 || !g_switchGripClaimed","    if(hand!=g_interactHand || !g_switchGripClaimed"),
("    if (SwitchPalmLocal(palm)) {","    if (SwitchPalmLocal(hand,palm)) {"),
("""    // All three games enter STOP through 11, then settle into idle loop 103.
    // Requiring only the entry clip makes a stationary TR1/2 Lara ungrabbable.
    const int animation=*reinterpret_cast<const int16_t*>(lara+off::item_anim_number);
""","""    // Any standing clip: turning or settling after a step must not disable the
    // hand. The commit supplies native code's idle animation for its one call.
"""),
("        (animation!=11 && animation!=103) ||\n",""),
("    if (height<bounds[2] || height>bounds[3]) return false;","    if (height<bounds[2]-128 || height>bounds[3]+128) return false; // a step or slope, not another floor"),
("""    if (bodyLocal.z>nativeBounds[4] || (!grabbed && local.z>nativeBounds[5]+16)) return false;
    const float scale=LiveWorldUnitsPerMetre();
""","""    const float scale=LiveWorldUnitsPerMetre();
    // A real hand can pass a little way into the wall behind the lever.
    if (bodyLocal.z>nativeBounds[4] || (!grabbed && local.z>nativeBounds[5]+std::max(16.f,scale*.12f))) return false;
"""),
("dx*dx+dz*dz>scale*scale*.9f*.9f","dx*dx+dz*dz>scale*scale*firstperson::reach::Body*firstperson::reach::Body"),
("scale*(grabbed ? .25f : .10f)","scale*(grabbed ? firstperson::reach::LeverHeld : firstperson::reach::Handle)"),
("scale*(grabbed ? .40f : .18f)","scale*(grabbed ? firstperson::reach::LeverHeld : firstperson::reach::Handle)"),
("        if (!reinterpret_cast<Sight>(g_boundBase+los)(&eye,&grip)) continue;\n",
"""        if (!reinterpret_cast<Sight>(g_boundBase+los)(&eye,&grip)) {
            // The hand itself may be inside the wall while the lever is in view.
            const auto point=LeverContact(target,hand);
            if(point.x==hand.x && point.y==hand.y && point.z==hand.z) continue;
            grip={int32_t(std::lround(point.x)),int32_t(std::lround(point.y)),int32_t(std::lround(point.z)),eye.room,0};
            if (!reinterpret_cast<Sight>(g_boundBase+los)(&eye,&grip)) continue;
        }
"""),
("    g_switchCommit=target;input|=0x40;\n","""    // Satisfy only the native activation precondition; the actual clip is
    // restored below without playing Lara's canned animation.
    *reinterpret_cast<int16_t*>(lara+18)=2;
    *reinterpret_cast<int16_t*>(lara+24)=g_boundDll->module[4]==L'3' ? 103 : 11;
    g_switchCommit=target;input|=0x40;
"""),
])
b=open(S+'PhysicalButton.inl','rb').read().decode().replace('\r\n','\n')
i=b.index("// Claim RG/RT near a supported push-button face");j=b.index("void AdvancePhysicalButton(")
crlf=b'\r\n' in open(S+'PhysicalButton.inl','rb').read()
b=b[:i]+"""// A squeeze beside a button, found while polling input and carried out by the
// next simulation step a moment later.
struct ButtonSqueeze { int hand=-1,index=-1;uint64_t time=0; } g_buttonSqueeze;
int TakeButtonSqueeze(int hand,uint64_t now) {
    if(g_buttonSqueeze.hand!=hand) return -1;
    const auto request=g_buttonSqueeze;g_buttonSqueeze={};
    return now>=request.time && now-request.time<=250 ? request.index : -1;
}
"""+b[j:]
open(S+'PhysicalButton.inl','wb').write((b.replace('\n','\r\n') if crlf else b).encode())
sub(S+'PhysicalButton.inl',[
("uint8_t* lara,void* collision) {\n    if(!ButtonReady","uint8_t* lara,void* collision,int hand) {\n    if(!ButtonReady"),
("VR().ButtonPressHaptic();","VR().ButtonPressHaptic(hand); // the hand that pressed it"),
("        if(h.latched) {\n","        const int squeezed=TakeButtonSqueeze(hand,now);\n        if(h.latched && squeezed<0) {\n"),
("        if(!previous.valid || now<=previous.time || now-previous.time>250 || SwitchLength(Sub(point,previous.point))>scale*.4f) continue;\n",
 "        if(squeezed<0 && (!previous.valid || now<=previous.time || now-previous.time>250 || SwitchLength(Sub(point,previous.point))>scale*.4f)) continue;\n        // Neighbouring buttons can both lie under one hand: press the closer.\n        int best=-1;float nearest=1.e30f;motiongun::Frame pressedInverse{};firstperson::ButtonSurface pressed{};\n"),
("            if(!profile || !ButtonReady(target)) continue;\n","            if((squeezed>=0 && i!=squeezed) || !profile || !ButtonReady(target)) continue;\n"),
("""            if(!ButtonFrame(target,object,*profile,inverse,face) ||
               !firstperson::ButtonTouch(face,motiongun::Transform(inverse,previous.point),motiongun::Transform(inverse,point),scale) ||
               !ButtonSight(lara,point)) continue;
            h.latched=true;h.inverse=inverse;h.face=face;
            ActivatePhysicalButton(int16_t(i),target,lara,collision);g_buttonHands[1-hand].valid=false;return;
        }
""","""            if(!ButtonFrame(target,object,*profile,inverse,face)) continue;
            const auto local=motiongun::Transform(inverse,point);
            if(squeezed<0 && (!firstperson::ButtonTouch(face,motiongun::Transform(inverse,previous.point),local,scale) ||
               !ButtonSight(lara,point))) continue;
            const float distance=std::hypot(local.x-(face.left+face.right)*.5f,local.y-(face.top+face.bottom)*.5f);
            if(distance<nearest) { nearest=distance;best=i;pressedInverse=inverse;pressed=face; }
        }
        if(best>=0) {
            h.latched=true;h.inverse=pressedInverse;h.face=pressed;
            ActivatePhysicalButton(int16_t(best),items+best*off::item_stride,lara,collision,hand);
            g_buttonHands[1-hand].valid=false;return;
        }
"""),
])
sub(S+'ButtonTouch.h',[
('#include "MotionGunMath.h"\n','#include "HandInteraction.h"\n'),
("current.z>plane+scale*.12f) return false;","current.z>plane+scale*.20f) return false;"),
("    return x>=face.left && x<=face.right && y>=face.top && y<=face.bottom;\n}\n",
"""    // The palm centre may miss a small button that the hand still covers.
    const float margin=scale*.03f;
    return x>=face.left-margin && x<=face.right+margin && y>=face.top-margin && y<=face.bottom+margin;
}
// A squeeze beside the button: in front of it, or slightly pushed through.
inline bool ButtonNear(ButtonSurface face,motiongun::Vec hand,float scale,float& distance) {
    if(!std::isfinite(hand.x+hand.y+hand.z) || !std::isfinite(scale) || scale<=1 || hand.z>face.z+scale*.12f) return false;
    const motiongun::Vec closest{std::clamp(hand.x,face.left,face.right),std::clamp(hand.y,face.top,face.bottom),face.z};
    const auto delta=motiongun::Sub(hand,closest);distance=std::sqrt(motiongun::Dot(delta,delta));
    return distance<=scale*reach::Panel;
}
"""),
])
sub(S+'PhysicalHolster.inl',[
("extern bool g_switchGripClaimed;\n","bool PhysicalInteractionHolds(int hand);\n"),
("!(hand==1 && g_switchGripClaimed)","!PhysicalInteractionHolds(hand)")])
sub(S+'VRSystem.h',[
("    // Physical button acknowledgement: right hand, using the existing\n","    // Physical button acknowledgement in the pressing hand, using the existing\n"),
("void ButtonPressHaptic() { GunShotHaptic(1); }","void ButtonPressHaptic(int hand) { GunShotHaptic(hand); }")])
sub(S+'FirstPerson.h',[("bool FirstPersonSwitchGrip(bool down,bool allowed);\n","""bool FirstPersonSwitchGrip(bool down,bool allowed);
// Either hand's grip or trigger beside something interactive. eligible and the
// result use 1<<hand for grips and 4<<hand for triggers; returned buttons belong
// to the interaction until released and must not reach the game.
unsigned FirstPersonInteract(const float grip[2],const float trigger[2],unsigned eligible);
// True while such a press should act as native Action.
bool FirstPersonInteractAction();
// Lara is ducking or crawling in first person (TR3).
bool FirstPersonCrouched();
""")])
sub(S+'FirstPerson.cpp',[
('#include "PhysicalSwitch.inl"\n','int g_interactHand=1; // Hand owning the current physical grab: 0 left, 1 right.\n#include "PhysicalSwitch.inl"\n'),
('#include "PhysicalHolster.inl"\n','#include "PhysicalHolster.inl"\n#include "HandInteraction.inl"\n'),
("void __cdecl Detour_DrawActionIndicators() {\n","// This frame's native Action icons, before any HUD-only repositioning.\nstruct NativeIcons { actionicon::Point points[20]{};int count=0,level=-1;uint64_t time=0; } g_nativeIcons;\n\nvoid __cdecl Detour_DrawActionIndicators() {\n"),
("    if (!g_active || !g_boundDll || !g_boundBase || !VR().poseValid()) {\n        original();\n","    g_nativeIcons.count=0;\n    if (!g_active || !g_boundDll || !g_boundBase || !VR().poseValid()) {\n        original();\n"),
("    std::memcpy(saved, points, count * sizeof(saved[0]));\n","    std::memcpy(saved, points, count * sizeof(saved[0]));\n    std::memcpy(g_nativeIcons.points,points,count*sizeof(saved[0]));\n    g_nativeIcons.count=count;g_nativeIcons.level=AppFlag(drva::app_off::level);g_nativeIcons.time=GetTickCount64();\n"),
("""    return UpdatePhysicalSwitchGrip(down,allowed,GetTickCount64()) ||
        (down && allowed && PhysicalButtonGrip());
}
""","""    return UpdatePhysicalSwitchGrip(down,allowed,GetTickCount64());
}

unsigned FirstPersonInteract(const float grip[2],const float trigger[2],unsigned eligible) {
    auto& s=g_handInteraction;
    const unsigned pressed=s.presses.Update(grip,trigger)&eligible;
    const auto now=GetTickCount64();
    if(s.owner>=0) {
        const unsigned bit=1u<<s.owner;
        if(!FirstPersonSwitchGrip((s.presses.down&bit)!=0,(eligible&bit)!=0)) s.owner=-1;
    } else {
        const bool ready=PhysicalSwitchReady();
        // The left hand cannot grab while it is carrying a flare.
        const int flare=BoundGame()==2 ? 8 : BoundGame()==3 ? 9 : -1;
        for(int i=0;i<4 && s.owner<0 && ready;++i) if(pressed&(1u<<i)) {
            if(!(i&1) && CurrentMotionWeapon()==flare) continue;
            g_interactHand=i&1;
            FirstPersonSwitchGrip(false,true); // each attempt is a fresh press
            if(FirstPersonSwitchGrip(true,true)) {
                s.owner=i;s.presses.consumed|=1u<<i;
                LogF("vr-interact: grabbed with %s %s",i&1 ? "right" : "left",i<2 ? "grip" : "trigger");
            }
        }
        if(s.owner<0) {
            FirstPersonSwitchGrip(false,eligible!=0);
            // Native crawling marks empty hands busy (1) but still allows pickups.
            auto* lara=ready || PhysicalHandsReady(1) ? *Ptr<uint8_t*>(g_boundDll->laraItem) : nullptr;
            if(!ready && !IsCrouchState(lara)) lara=nullptr;
            for(int i=0;i<4 && lara;++i) if(pressed&(1u<<i)) {
                if(ready && SqueezeButton(i&1,lara,now)) s.presses.consumed|=1u<<i;
                else if(HandAtActionIcon(i&1,lara,now)) {
                    s.presses.consumed|=1u<<i;s.action=i;
                    LogF("vr-interact: native Action from %s %s",i&1 ? "right" : "left",i<2 ? "grip" : "trigger");
                } else continue;
                break;
            }
        }
    }
    if(s.action>=0 && !(s.presses.down&eligible&(1u<<s.action))) s.action=-1;
    return s.presses.consumed;
}
bool FirstPersonCrouched() {
    return g_active && g_boundDll && g_boundBase && Gate() && CanUseCrouchCamera(*Ptr<uint8_t*>(g_boundDll->laraItem));
}
bool FirstPersonInteractAction() { return g_handInteraction.action>=0; }
"""),
# --- vent crawl-back ---
("float g_crouchTravelYaw=0;\n","float g_crouchTravelYaw=0;\nbool g_crouchBack=false;      // LS asks for a real crawl-back: Lara keeps facing the view\nbool g_crouchGaitChange=false; // the outgoing crawl gait is still stopping\n"),
("    const bool backward=*reinterpret_cast<const int16_t*>(item+off::item_anim_state)==86;\n    // Backward clips","    const bool backward=g_crouchBack;\n    // Backward clips"),
("        mask=0x20u | (status>=2 ? 0x40u : 0u);","        // Fire is 0x40 in tank controls, 0x2000000 in modern ones (lara_col_all4s).\n        mask=0x20u | (status>=2 ? 0x2000040u : 0u);"),
("            if (distance>0 && distance<=128) {\n                pos.x_pos=before.x_pos+int32_t(std::lround(std::sin(g_crouchTravelYaw)",
 "            if (distance>0 && distance<=128 && g_crouchGaitChange) {\n                // The stick reversed: don't coast the old way while it stops.\n                pos.x_pos=before.x_pos;pos.z_pos=before.z_pos;\n            } else if (distance>0 && distance<=128) {\n                pos.x_pos=before.x_pos+int32_t(std::lround(std::sin(g_crouchTravelYaw)"),
("    FinishFirstPersonLanding(item);\n    g_crouchDrive=false;\n","    FinishFirstPersonLanding(item);\n    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;\n"),
("    g_groundMoveAction = 0;\n    g_crouchDrive=false;\n","    g_groundMoveAction = 0;\n    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;\n"),
("    g_crouchDrive=false;g_crouchWeaponScope=nullptr;","    g_crouchDrive=g_crouchBack=g_crouchGaitChange=false;g_crouchWeaponScope=nullptr;"),
("            g_crouchDrive=true;g_crouchTravelYaw=std::atan2(world.x,world.z);\n","""            g_crouchDrive=true;g_crouchTravelYaw=std::atan2(world.x,world.z);
            // LS back is a native crawl-back, feet first. Turning Lara round to
            // crawl forward instead left her head at a vent's ledge, where the
            // native crawl-to-hang (Back + Fire, drop BEHIND her) can't start.
            // Once backing up, a wider sector keeps diagonals from flickering.
            g_crouchBack=g_manualLocal.z<0 &&
                -g_manualLocal.z>std::fabs(g_manualLocal.x)*(state==86 ? .5f : .9f);
            g_crouchGaitChange=g_crouchBack ? state==81 : state==86;
"""),
("            input=(input&~Directions)|(state==86 ? Back : Forward);","            input=(input&~Directions)|(g_crouchBack ? Back : Forward);"),
])
sub(S+'Gamepad.cpp',[
("void BuildState(XState& out, bool& shifted, bool gameplay, bool& gripAction) {","// Left grip is holding Duck. Adding the right grip for Action must not make a\n// crouched Lara stand up before she can reach for anything.\nbool g_duckGrip=false;\n\nvoid BuildState(XState& out, bool& shifted, bool gameplay, bool& gripAction) {"),
("""    const bool switchGrip = FirstPersonSwitchGrip(R.grip > 0.5f,
        gameplay && !(holsterGrips&2) && !gripAction && !photoChord && !L.btnUpper && !L.btnLower &&
        L.trigger <= 0.12f);
    FirstPersonFlareMotion(gameplay && L.valid && !holsterGrips && !switchGrip &&""",
"""    const bool crouchedAction=gripAction && g_duckGrip && FirstPersonCrouched();
    unsigned eligible=0;
    for(int hand=0;hand<2;++hand) if(gameplay && h[hand].valid && !photoChord && !L.btnUpper && !L.btnLower) {
        if(!gripAction && !(holsterGrips&(1u<<hand))) eligible|=1u<<hand;
        eligible|=4u<<hand;
    }
    const float grips[]={L.valid ? L.grip : 0.f,R.valid ? R.grip : 0.f};
    const float triggers[]={L.valid ? L.trigger : 0.f,R.valid ? R.trigger : 0.f};
    const unsigned taken=FirstPersonInteract(grips,triggers,eligible);
    FirstPersonFlareMotion(gameplay && L.valid && !holsterGrips && !taken &&"""),
("    if (!gripAction && !(holsterGrips&1) && L.grip > 0.5f) b |= XB_LEFT_SHOULDER;\n",
"""    // A crouched Lara keeps the Duck she was already holding.
    const bool duckGrip=(!gripAction || crouchedAction) && !(taken&1) && !(holsterGrips&1) && L.grip > 0.5f;
    if (duckGrip) b |= XB_LEFT_SHOULDER;
    g_duckGrip=duckGrip && gameplay; // a grip held in a menu is not a crouch
"""),
("!gripAction && !switchGrip && !(holsterGrips&2)","!gripAction && !(taken&2) && !(holsterGrips&2)"),
("    out.Gamepad.bLeftTrigger  = Trig(L.trigger);    // Equip\n    // A nearby physical interaction owns RG+RT; do not draw/fire or enable\n    // the pitch chord while the right hand is operating it.\n    out.Gamepad.bRightTrigger = switchGrip ? 0 : Trig(R.trigger);\n",
 "    // A nearby physical interaction owns the button that started it.\n    out.Gamepad.bLeftTrigger  = (taken&4) ? 0 : Trig(L.trigger);    // Equip\n    out.Gamepad.bRightTrigger = (taken&8) ? 0 : Trig(R.trigger);    // Shoot\n"),
("    if (gripAction && !viewToggle && !graphicsToggle)\n","    if ((gripAction || FirstPersonInteractAction()) && !viewToggle && !graphicsToggle)\n"),
("    FirstPersonPhysicalDuck(gameplay && !gripAction &&","    FirstPersonPhysicalDuck(gameplay && (!gripAction || FirstPersonCrouched()) &&"),
])
sub('TombRaiderVR.vcxproj',[('    <ClInclude Include="src\\PhysicalButton.inl" />\n','    <ClInclude Include="src\\PhysicalButton.inl" />\n    <ClInclude Include="src\\HandInteraction.h" />\n    <ClInclude Include="src\\HandInteraction.inl" />\n')])
