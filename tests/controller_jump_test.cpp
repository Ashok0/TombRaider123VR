// Running jumps: the controller's Jump against the keyboard's, production input path.
#include "classic_skeleton_fixture.h"
#include "controller_jump_checks.inl"
namespace {
uint8_t jumpClips[104*off::anim_stride]{};
const uint8_t* jumpClipTable=nullptr;
void JumpRig(int game) {
    Reset(1,{0,1},true);
    dll.module=game==1 ? L"tomb1.dll" : game==2 ? L"tomb2.dll" : L"tomb3.dll";testConfigFlags=2;
    std::memset(jumpClips,0,sizeof(jumpClips));
    for(int n:{16,18}) {
        auto* a=jumpClips+n*off::anim_stride;
        *reinterpret_cast<int16_t*>(a+10)=3;*reinterpret_cast<int32_t*>(a+12)=47<<16;
        *reinterpret_cast<int16_t*>(a+off::anim_frame_base)=360;*reinterpret_cast<int16_t*>(a+off::anim_frame_end)=366;
    }
    jumpClipTable=jumpClips;
    // Callbacks live below the synthetic globals: rebase both to positive RVAs.
    constexpr uint32_t bias=0x10000000;g_boundBase-=bias;
    for(auto* p:{&dll.laraItem,&dll.camera,&dll.analogInput,&dll.input,&dll.lara}) *p+=bias;
    const auto rva=[](const void* p) { return uint32_t(reinterpret_cast<uint64_t>(p)-g_boundBase); };
    dll.anims=rva(&jumpClipTable);
    dll.getFloor=rva(reinterpret_cast<void*>(&JumpFloor));dll.getHeight=rva(reinterpret_cast<void*>(&JumpHeight));
    g_groundJump.Reset();Field<int16_t>(off::item_anim_number)=0;
}
}
int main() {
    for(int game:{1,2,3}) ControllerJumpChecks([&] { JumpRig(game); },item,Field<PHD_3DPOS>(off::item_pos),
        [] { return Ptr<uint32_t>(dll.input); },testConfig);
    std::printf("PASS: %d controller jump checks (TR1/2/3)\n",checks);
}
