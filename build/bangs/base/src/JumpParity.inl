// First-person jump/landing port; native animation commands own physics.
bool FinishFirstPersonLanding(uint8_t* item,bool landedThisTick=false) {
    if(!item || !g_active || !g_haveHeading || item!=g_headingItem || !Gate() ||
       !GroundBodyAvailable(item) || !g_boundDll->anims ||
       (BoundGame()<1 || BoundGame()>3) ||
       (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) ||
       *reinterpret_cast<const int16_t*>(item+22)!=0) return false;
    auto& state=*reinterpret_cast<int16_t*>(item+off::item_anim_state);
    auto& goal=*reinterpret_cast<int16_t*>(item+off::item_goal_state);
    auto& clip=*reinterpret_cast<int16_t*>(item+off::item_anim_number);
    // Native collision can clear gravity and request STOP/RUN while the
    // current state still names the jump. Catch that contact before rendering
    // or input polling; otherwise even the first post-landing A tap is lost.
    const bool contact=landedThisTick && (state==3 || (state>=25 && state<=28));
    const bool recovery=locomotion::IsLandingAnimation(state,clip) &&
        !locomotion::IsHardLanding(state,clip);
    if((!contact && !recovery) || (goal!=1 && goal!=2) || clip<0) return false;
    const auto* anims=*Ptr<const uint8_t*>(g_boundDll->anims);
    if(!anims || *reinterpret_cast<const int16_t*>(anims+clip*off::anim_stride+10)!=state) return false;
    // Running landings continue into the normal run. Stationary landings go
    // straight to the stable idle loop, removing the recovery foot shuffle.
    const int target=goal==1 ? 0 : 103;
    const auto* next=anims+target*off::anim_stride;
    const int16_t first=*reinterpret_cast<const int16_t*>(next+20);
    const int16_t last=*reinterpret_cast<const int16_t*>(next+22);
    if(*reinterpret_cast<const int16_t*>(next+10)!=goal || first<0 || last<=first ||
       *reinterpret_cast<const int16_t*>(next+24)!=target ||
       *reinterpret_cast<const int32_t*>(next+16)!=0 ||
       *reinterpret_cast<const int32_t*>(next+12)!=(goal==1 ? 47<<16 : 0) ||
       *reinterpret_cast<const int16_t*>(next+32)!=(goal==1 ? BoundGame()*2 : 0)) return false;
    clip=int16_t(target);state=goal;
    *reinterpret_cast<int16_t*>(item+off::item_anim_number+2)=first;
    // Position, fall speed, damage and collision have already been resolved by
    // the native tick. Do not advance another tick or reset tracked movement.
    g_jumpLanding.Reset();g_rootMotion.Reset();g_groundGait.Reset();
    g_torsoPose.Reset();g_mountBodyTransition.Reset();g_bodyLanding=false;
    return true;
}

void SkipFirstPersonJumpPreparation(uint8_t* item) {
    if(!item || item!=g_headingItem || !g_active || !g_haveHeading || !Gate() ||
       !Cfg().gamepadEnabled || g_shifted || !GroundBodyAvailable(item) || !GroundJumpControlsAvailable() ||
       !g_boundDll->anims || !g_nativeJumpCompression ||
       (BoundGame()<1 || BoundGame()>3) ||
       (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8) ||
       *reinterpret_cast<const int16_t*>(item+22)!=0) return;
    const auto* anims=*Ptr<const uint8_t*>(g_boundDll->anims);
    if(!anims) return;
    auto& state=*reinterpret_cast<int16_t*>(item+off::item_anim_state);
    auto& goal=*reinterpret_cast<int16_t*>(item+off::item_goal_state);
    auto& clip=*reinterpret_cast<int16_t*>(item+off::item_anim_number);
    auto& frame=*reinterpret_cast<int16_t*>(item+off::item_anim_number+2);
    // Only known takeoff clips: the native end command supplies velocity,
    // gravity and the original airborne animation. Never tick physics twice.
    const auto validTakeoff=[&](int animation,int expectedState,int next,int frames) {
        const auto* a=anims+animation*off::anim_stride;
        const auto* b=anims+next*off::anim_stride;
        const int first=*reinterpret_cast<const int16_t*>(a+20);
        return *reinterpret_cast<const int16_t*>(a+10)==expectedState && first>=0 &&
            *reinterpret_cast<const int16_t*>(a+22)==first+frames-1 &&
            *reinterpret_cast<const int16_t*>(a+24)==next &&
            *reinterpret_cast<const int16_t*>(a+26)==*reinterpret_cast<const int16_t*>(b+20) &&
            *reinterpret_cast<const int16_t*>(b+10)==expectedState &&
            *reinterpret_cast<const int16_t*>(a+32)==(frames==7 ? BoundGame()+2 : BoundGame()==1 ? 1 : 2);
    };
    const auto launch=[&](int animation) {
        const auto* a=anims+animation*off::anim_stride;
        clip=int16_t(animation);frame=*reinterpret_cast<const int16_t*>(a+22);
        state=*reinterpret_cast<const int16_t*>(a+10);
        g_groundMoveAction=0;g_stabilizeRoot=g_hardStopRoot=false;g_rootMotion.Reset();
    };
    // Running jumps keep their native seven-frame run-up. lara_col_forwardjump
    // carries Lara over a ledge during those grounded frames; skipping them
    // launched her up to ~376 units early and short of maximum-distance gaps.
    // Only the stationary compression (no horizontal travel) is skipped below.
    const bool entering=state==2 && goal==15 && (clip==11 || clip==103);
    const bool compressing=state==15 && clip==73;
    if(!entering && !compressing) return;
    const auto* compression=anims+73*off::anim_stride;
    const int compressionCommands=*reinterpret_cast<const int16_t*>(compression+32);
    if(*reinterpret_cast<const int16_t*>(compression+10)!=15 ||
       *reinterpret_cast<const int16_t*>(compression+22)-*reinterpret_cast<const int16_t*>(compression+20)!=10 ||
       *reinterpret_cast<const int16_t*>(compression+24)!=91 ||
       compressionCommands!=(BoundGame()==1 ? 2 : 3) ||
       !validTakeoff(74,25,75,3) || !validTakeoff(76,3,77,3) ||
       !validTakeoff(78,27,79,3) || !validTakeoff(80,26,81,3) ||
       !validTakeoff(91,28,28,3)) return;
    const bool neutral=!(*Ptr<uint32_t>(g_boundDll->input)&locomotion::Directions) &&
        (!g_haveManualInput || locomotion::Length(g_manualLocal)<=.0001f);
    // Compression normally rejects low ceilings and unsupported ground before
    // takeoff. Query the same standing hull before skipping those frames;
    // uneven support stays native until its floor adjustment has settled.
    if(!g_boundDll->getCollisionInfo) return;
    const auto& pos=*reinterpret_cast<const PHD_3DPOS*>(item+off::item_pos);
    RoomCollision clearance{};
    clearance.radius=100;clearance.badPos=32512;clearance.badNeg=-32512;clearance.badCeiling=0;
    clearance.facing=*Ptr<int16_t>(g_boundDll->lara+254);
    clearance.old[0]=pos.x_pos;clearance.old[1]=pos.y_pos;clearance.old[2]=pos.z_pos;
    reinterpret_cast<Fn_GetCollisionInfo>(g_boundBase+g_boundDll->getCollisionInfo)(
        &clearance,pos.x_pos,pos.y_pos,pos.z_pos,*reinterpret_cast<const int16_t*>(item+off::item_room_number),762);
    if(clearance.floorSamples[0]!=0 || clearance.floorSamples[1]>-100) return;
    if(entering) {
        // STOP approved Jump this tick. Run the usual compression controller
        // immediately so its native direction/floor checks still select the
        // jump. All three native routines leave the COLL_INFO argument unused.
        state=15;clip=73;frame=*reinterpret_cast<const int16_t*>(compression+20);
        DirectionalJumpAxesScope axes(item);
        g_nativeJumpCompression(item,nullptr);
    }
    // A rejected direction keeps goal 15, whose native default is an up-jump.
    // Death/fall/other requests retain native dispatch instead of forcing a jump.
    const int takeoff=goal==3 ? 76 : goal==25 ? 74 : goal==27 ? 78 : goal==26 ? 80 : goal==15 ? 91 : -1;
    if(takeoff>=0) launch(takeoff);
    if(takeoff==91 && neutral) g_lateJump.Arm(item,AppFlag(drva::app_off::level),pos.y_pos);
}

// Jump first, LS a moment later: glide out of the upright jump into the native
// forward/back/side leap, which then owns collision, grabs and landing.
void TurnUprightJump(uint8_t* item) {
    using namespace locomotion;
    const bool airborne=item && item==g_headingItem && (*reinterpret_cast<const uint16_t*>(item+off::item_flags)&8u)!=0 && LaraWaterStatus()==0 &&
        *reinterpret_cast<const int16_t*>(item+off::item_hit_points)>0;
    if(!g_lateJump.Tick(item,AppFlag(drva::app_off::level),airborne)) return;
    auto& forward=*reinterpret_cast<int16_t*>(item+34);
    auto& fall=*reinterpret_cast<int16_t*>(item+36);
    int speed=forward,fallSpeed=fall;
    if(g_lateJump.speed) {
        g_lateJump.Settle(fallSpeed,speed);
        forward=int16_t(speed);fall=int16_t(fallSpeed);return;
    }
    auto& state=*reinterpret_cast<int16_t*>(item+off::item_anim_state);
    auto& clip=*reinterpret_cast<int16_t*>(item+off::item_anim_number);
    if(!g_active || !g_haveHeading || !Gate() || state!=28 || clip!=28 || !g_lateJump.CanTurn(fallSpeed)) {
        g_lateJump.Reset();return;
    }
    if(Length(g_lateStick)<=.0001f ||
       !g_boundDll->anims || !g_boundDll->getFloor || !g_boundDll->getHeight) return;
    const auto direction=MovementAction(g_lateStick,true)&Directions;
    const int leap=direction==Forward ? 3 : direction==Back ? 25 : direction==Left ? 27 : direction==Right ? 26 : 0;
    if(!leap) return;
    const int next=leap==3 ? 77 : leap==25 ? 75 : leap==27 ? 79 : 81;
    const auto* a=*Ptr<const uint8_t*>(g_boundDll->anims)+next*off::anim_stride;
    const int first=*reinterpret_cast<const int16_t*>(a+20),last=*reinterpret_cast<const int16_t*>(a+22);
    if(*reinterpret_cast<const int16_t*>(a+10)!=leap || first<0 || last<first) return;
    // lara_as_compress refuses a leap into anything over 384 units higher just
    // ahead. Ask from takeoff height, so jumping at a ledge stays an up-jump.
    auto& pos=*reinterpret_cast<PHD_3DPOS*>(item+off::item_pos);
    const float head=g_heading.World(VR().HeadYawRadians()),travel=MovementYaw(g_lateStick,head);
    const int x=pos.x_pos+int(std::sin(travel)*256),z=pos.z_pos+int(std::cos(travel)*256);
    using GetFloor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
    using GetHeight=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);
    int16_t room=*reinterpret_cast<const int16_t*>(item+off::item_room_number);
    void* floor=reinterpret_cast<GetFloor>(g_boundBase+g_boundDll->getFloor)(x,g_lateJump.launchY-762,z,&room);
    const int height=floor ? reinterpret_cast<GetHeight>(g_boundBase+g_boundDll->getHeight)(floor,x,g_lateJump.launchY-762,z) : -32512;
    if(height==-32512 || height-g_lateJump.launchY < -384) return;
    g_lateJump.Turn(fallSpeed,speed);
    forward=int16_t(speed);fall=int16_t(fallSpeed);
    state=int16_t(leap);*reinterpret_cast<int16_t*>(item+off::item_goal_state)=int16_t(leap);
    clip=int16_t(next);*reinterpret_cast<int16_t*>(item+off::item_anim_number+2)=int16_t(std::min(first+g_lateJump.ticks,last));
    pos.y_rot=Angle(head);
    *Ptr<int16_t>(g_boundDll->lara+252)=0;
    *Ptr<int16_t>(g_boundDll->lara+254)=Angle(travel);
    auto* analog=Ptr<int16_t>(g_boundDll->analogInput);
    analog[2]=analog[3]=Angle(head); // steer the leap from this view, as at takeoff
    if(g_jumpBodyBlend.valid) g_jumpBodyBlend.mode=-1; // ease the pose across
    LogF("firstperson: upright jump turned into leap %d after %d ticks, speed %d",leap,g_lateJump.ticks,speed);
}
