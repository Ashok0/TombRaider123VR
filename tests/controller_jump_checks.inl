// Shared by both mods' controller_jump_test.cpp.
namespace {
struct JumpTerrain { int nearEdge=1<<20,farEdge=1<<20,drop=0,rise=0;bool wall=false; } jumpTerrain;
void* __cdecl JumpFloor(int32_t,int32_t,int32_t,int16_t*) { return &jumpTerrain; }
// Flat ground to nearEdge, a pit to farEdge, then a floor `rise` units up.
int32_t __cdecl JumpHeight(void*,int32_t,int32_t,int32_t z) {
    const auto& t=jumpTerrain;
    return z>=t.farEdge ? t.wall ? -32512 : -t.rise : z>=t.nearEdge ? t.drop : 0;
}
// Runs at the terrain with Jump pressed at z=0; returns where it was accepted, -1 if never.
template<class Setup,class Pose,class Input>
int AcceptedAt(Setup&& setup,uint8_t* lara,Pose& pose,Input&& input,bool controller,int limit,int release=1<<20) {
    setup();
    pose.x_pos=pose.y_pos=pose.z_pos=0;pose.y_rot=0;
    for(int tick=0;pose.z_pos<limit;++tick) {
        float x=0,z=1,turn=0;const bool down=tick<release;
        FirstPersonInput(x,z,turn,false,controller && down);
        *input()=locomotion::Forward|(down ? 0x10u : 0u);
        bool jump;
        {   GroundJumpInputScope scope(lara,TurnTime());scope.Prepare();jump=(*input()&0x10u)!=0; }
        Check(((*input()&0x10u)!=0)==down,"the physical Jump bit is restored");
        if(jump) return pose.z_pos;
        if(tick==12) g_groundJump.until=TurnTime()-1; // a hold outlives the tap window
        pose.z_pos+=47;
    }
    return -1;
}
template<class Setup,class Pose,class Input>
void ControllerJumpChecks(Setup&& setup,uint8_t* lara,Pose& pose,Input&& input,Config& settings) {
    bool ledgeJump=false;
    const auto rig=[&] { setup();settings.runningLedgeJump=ledgeJump; };
    const auto at=[&](bool controller,int limit,int release=1<<20) { return AcceptedAt(rig,lara,pose,input,controller,limit,release); };
    // By default a tap or a hold acts on the same stride as Space, whatever is ahead.
    for(int edge:{300,1000,2048,1<<19}) for(int gap:{0,512,2048}) for(int rise:{-512,0,512,1024}) for(bool wall:{false,true}) {
        jumpTerrain={};jumpTerrain.nearEdge=edge;jumpTerrain.farEdge=edge+gap;jumpTerrain.drop=1024;jumpTerrain.rise=rise;jumpTerrain.wall=wall;
        Check(at(false,1000)==0,"Space jumps at once");
        Check(at(true,1000)==0 && at(true,1000,1)==0,"the controller's Jump does too, held or tapped");
    }
    // With the setting on, a hold waits for the ledge and letting go jumps.
    ledgeJump=true;
    for(int edge:{1024,2048,4096}) {
        jumpTerrain={};jumpTerrain.nearEdge=edge;jumpTerrain.drop=1024;
        const int pad=at(true,edge+200);
        Check(pad>0 && edge-pad>0 && edge-pad<=49,"a held jump waits for the ledge");
    }
    for(int held:{1,3,8,12,20,40}) Check(at(true,4200,held)==held*47,"letting go before the ledge jumps at once");
}
}
