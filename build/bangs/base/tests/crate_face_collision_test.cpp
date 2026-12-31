#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main

namespace {
float faceX=0,faceZ=1,faceDistance=200;
int faceKind=0;
void __cdecl CrateFace(tr::RoomCollision* c,int32_t x,int32_t y,int32_t z,int16_t,int32_t height) {
    for(int i=0;i<18;i+=3) {
        c->floorSamples[i]=-y;c->floorSamples[i+1]=-4096-y+height;
    }
    if(x*faceX+z*faceZ+c->radius>=faceDistance) {
        if(faceKind==0) c->floorSamples[3]=-768-y;
        else if(faceKind==1) c->hitStatic=1;
        else {c->type=8;c->shift[0]=c->old[0]-x;c->shift[2]=c->old[2]-z;}
    }
}
}
int main() {
    using namespace tr;
    for(int which:{1,2,3}) for(float heading:{0.f,.8f,-1.9f,3.14159265f})
    for(int face=0;face<8;++face) for(int kind:{0,1,2}) for(float carry:{.14805f,.35f})
    for(int nativeState:{0,1,2,3,9,12,15,25,26,27,28,29,71,80}) {
        if(nativeState>=71 && which!=3) continue;
        BodyRig(which,false);
        testConfig.firstPersonFullBodyIK=true;testConfig.firstPersonWallCollision=false;
        testConfig.firstPersonMovementStabilization=true;
        testConfig.positionalTracking=testConfig.firstPersonHeadTranslation=true;
        testConfig.firstPersonBodyForwardCm=0;
        const auto oldBase=g_boundBase;g_boundBase=reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
        for(auto* offset:{&dll.laraItem,&dll.camera,&dll.analogInput,&dll.input,&dll.lara,&dll.frameFrac,&dll.objects,&dll.w2vMatrix,&dll.joints,&dll.renderPass})
            if(*offset) *offset=uint32_t(oldBase+*offset-g_boundBase);
        dll.getCollisionInfo=uint32_t(reinterpret_cast<uint64_t>(&CrateFace)-g_boundBase);
        Field<int16_t>(off::item_anim_state)=int16_t(nativeState);
        g_active=g_haveHeading=g_scenePoseValid=true;g_headingItem=item;g_heading.base=heading;
        g_haveManualInput=false;g_shifted=false;ResetBodyFollower();
        testViewRise=0;testPostureNeckDrop=0;
        const float angle=face*3.14159265359f/4;
        faceX=std::sin(angle);faceZ=std::cos(angle);faceKind=kind;
        const auto local=locomotion::Rotate({faceX,faceZ},-heading);
        testViewRight=local.x*carry;testViewForward=local.z*carry;
        VR().m_rawHeadPose.m[0][3]+=local.x*carry;VR().m_rawHeadPose.m[2][3]-=local.z*carry;
        for(int hand=0;hand<2;++hand) {
            testControllerPose[hand]=VR().m_rawHeadPose;
            testControllerPose[hand].m[0][3]+=hand?.2f:-.2f;
            testControllerPose[hand].m[1][3]-=.6f;
        }
        trackingtest::Clock clock;++VR().m_poseSerial;UpdateControllerBodyAnchor();
        const auto rawHead=VR().m_rawHeadPose;
        const float neutralHeight=VR().m_rawHeadPose.m[1][3];
        const auto itemBefore=std::string(reinterpret_cast<char*>(item),sizeof(item));
        for(int frame=0;frame<75;++frame) {
            clock.Advance(1./90);++VR().m_poseSerial;
            // First reproduce carried tracking under stick travel, then lean
            // with planted hands after stopping. Only the second stays free.
            g_haveManualInput=frame<20;g_manualLocal={0,1};
            const float lean=std::max(0,frame-30)*.004f;
            testViewRight=local.x*(carry+lean);testViewForward=local.z*(carry+lean);
            VR().m_rawHeadPose=rawHead;
            VR().m_rawHeadPose.m[0][3]+=local.x*lean;
            VR().m_rawHeadPose.m[2][3]-=local.z*lean;
            PHD_3DPOS eye{int32_t(std::lround(faceX*140)),-700,int32_t(std::lround(faceZ*140))};
            ClampRenderedHeadToCollision(item,eye);
            locomotion::Vec view{};VR().FirstPersonViewOffset(view.x,view.z);
            const auto world=locomotion::Rotate(view,heading)*LiveWorldUnitsPerMetre();
            const float depth=(eye.x_pos+world.x)*faceX+(eye.z_pos+world.z)*faceZ;
            Check(depth-lean*LiveWorldUnitsPerMetre()<faceDistance-firstperson::EyeWallRadius+2,
                "retained body displacement cannot bypass any crate face during stick movement or after stopping");
            if(frame>30) Check(depth>faceDistance-firstperson::EyeWallRadius-3+lean*LiveWorldUnitsPerMetre(),
                "deliberate head-only leaning remains free after body clearance");
            const auto first=eye;
            PHD_3DPOS repeat{int32_t(std::lround(faceX*140)),-700,int32_t(std::lround(faceZ*140))};
            ClampRenderedHeadToCollision(item,repeat);
            Check(!std::memcmp(&first,&repeat,sizeof(first)),"stereo repeats give identical collision correction");
            Check(eye.y_pos==-700 && VR().m_rawHeadPose.m[1][3]==neutralHeight,
                "horizontal protection preserves camera height and tracking calibration");
            Check(itemBefore==std::string(reinterpret_cast<char*>(item),sizeof(item)),
                "camera protection never changes Lara's native collision root or animation");
        }
    }
    VR().m_system=nullptr;
    std::printf("PASS: %d retained-tracking crate-face checks (TR1/2/3, four faces and diagonals)\n",checks);
}
