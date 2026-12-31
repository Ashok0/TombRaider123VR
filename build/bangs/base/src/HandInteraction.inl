// Either hand, any squeeze: LG, RG, LT or RT. A fresh press is offered, in
// order, to levers/wheels, to push buttons, and finally to native Action beside
// one of the game's own Action icons. Whichever takes it owns that one button
// until it is released, so the game never also sees Duck/Walk/Equip/Shoot.
// Ported from TombRaider456VR (2026-12-30).
struct HandInteraction {
    firstperson::InteractPresses presses{};
    int owner=-1,action=-1; // press bit index driving a grab / holding Action
} g_handInteraction;

bool PhysicalInteractionHolds(int hand) { return hand==g_interactHand && g_switchGripClaimed; }

// TR3 ducking/crawling, or a real squat in TR1/2, whose Lara has no crouch.
bool HandsLowered(const uint8_t* lara) { return IsCrouchState(lara) || g_heightCrouch.active; }

// Squeezing beside a push button presses it, without pushing through its face.
bool SqueezeButton(int hand,uint8_t* lara,uint64_t now) {
    auto* items=*Ptr<uint8_t*>(g_switchDll->items);const int count=*Ptr<int32_t>(g_switchDll->count);
    const int state=*reinterpret_cast<int16_t*>(lara+18);
    if(BoundGame()==1 || !items || count<1 || count>32768 ||
       (state!=2 && !(BoundGame()==3 && (state==71 || state==80)))) return false;
    motiongun::Vec palm{};if(!ButtonHandPoint(hand,palm)) return false;
    const auto& body=*reinterpret_cast<const PHD_3DPOS*>(lara+off::item_pos);
    const float scale=LiveWorldUnitsPerMetre();int best=-1;float nearest=1.e30f;
    for(int i=0;i<count;++i) {
        auto* target=items+i*off::item_stride;const uint8_t* object=nullptr;
        const auto* profile=ButtonObject(target,object);
        if(!profile || !ButtonReady(target)) continue;
        const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(target+off::item_pos);
        if(std::abs(float(body.y_pos)-pos.y_pos)>768 ||
           std::hypot(float(body.x_pos)-pos.x_pos,float(body.z_pos)-pos.z_pos)>1800) continue;
        motiongun::Frame inverse{},world{};firstperson::ButtonSurface face{};float distance=0;
        if(!ButtonFrame(target,object,*profile,inverse,face)) continue;
        const auto local=motiongun::Transform(inverse,palm);
        if(!firstperson::ButtonNear(face,local,scale,distance) || distance>=nearest ||
           !motiongun::Inverse(inverse,world)) continue;
        // Test sight to the button's front: the hand itself may be in the wall.
        if(!ButtonSight(lara,motiongun::Transform(world,{std::clamp(local.x,face.left,face.right),
            std::clamp(local.y,face.top,face.bottom),face.z-scale*.05f}))) continue;
        nearest=distance;best=i;
    }
    if(best<0) return false;
    g_buttonSqueeze={hand,best,now};return true;
}

// Objects the hands can already work directly. Missing one must not start the
// canned native animation instead; Y and Action still can.
bool HasPhysicalHandle(uint8_t* target) {
    const uint8_t* object=nullptr;
    if(ButtonObject(target,object) || SpecialSwitch(target)) return true;
    const int slot=*reinterpret_cast<const int16_t*>(target+16);
    if(slot!=WallSwitchObject()) return false;
    object=Ptr<uint8_t>(g_boundDll->objects)+slot*off::object_stride;
    return *reinterpret_cast<const uint64_t*>(object+64)==g_boundBase+g_switchDll->collision &&
        !*reinterpret_cast<const int32_t*>(object+off::object_geom+28);
}

// Pickups, keyholes, sockets and other native interactions. The icon list is
// the game's own judgement that Action works from where Lara stands. Icons float
// above their item, so lowered hands only need to be somewhere beneath one.
bool HandAtActionIcon(int hand,uint8_t* lara,uint64_t now) {
    const bool lowered=HandsLowered(lara);
    const int state=*reinterpret_cast<int16_t*>(lara+18);
    if(!g_nativeIcons.count || now-g_nativeIcons.time>150 || g_nativeIcons.level!=AppFlag(drva::app_off::level) ||
       (state!=2 && !IsCrouchState(lara)) || !g_boundDll->objects) return false;
    motiongun::Vec palm{};if(!ButtonHandPoint(hand,palm)) return false;
    const float scale=LiveWorldUnitsPerMetre();
    auto* items=*Ptr<uint8_t*>(g_switchDll->items);const int count=*Ptr<int32_t>(g_switchDll->count);
    if(!items || count<1 || count>32768 || !std::isfinite(scale) || scale<=1) return false;
    float nearest=1.e30f;
    for(int i=0;i<g_nativeIcons.count;++i) {
        const auto& p=g_nativeIcons.points[i];
        const motiongun::Vec icon{float(p.x),float(p.y),float(p.z)};
        auto gap=Sub(palm,icon);
        if(lowered) gap.y=std::min(gap.y,0.f); // y points down
        const float distance=SwitchLength(gap);nearest=std::min(nearest,distance);
        if(distance>scale*(lowered ? firstperson::reach::CrouchedIcon : firstperson::reach::Icon)) continue;
        bool physical=false;
        for(int k=0;k<count && !physical;++k) {
            auto* target=items+k*off::item_stride;
            const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(target+off::item_pos);
            physical=std::hypot(icon.x-pos.x_pos,icon.z-pos.z_pos)<=scale*.6f &&
                std::fabs(icon.y-pos.y_pos)<=scale*2.f && *reinterpret_cast<int16_t*>(target+16)>=0 && HasPhysicalHandle(target);
        }
        if(!physical) return true;
    }
    LogF("vr-interact: %s hand squeezed %.2f m from the nearest Action icon, not used (state=%d)",
        hand ? "right" : "left",nearest/scale,state);
    return false;
}
