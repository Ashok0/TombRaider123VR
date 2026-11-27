#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main
int main() {
    using namespace tr;using namespace tr::motiongun;using namespace tr::firstperson;
    for(int game:{1,2,3}) for(int count:{15,32}) for(bool armed:{false,true}) {
        BodyRig(game,armed);testConfig.firstPersonFullBodyIK=true;testConfig.firstPersonBodyScale=1;
        testConfig.firstPersonBodyForwardCm=0;testConfig.firstPersonMovementStabilization=true;
        g_bodySkinScope=true;g_pistolBodyScope=armed;Field<uint32_t>(off::item_mesh_bits)=0x3fff;
        ResetBodyFollower();
        auto* obj=Ptr<uint8_t>(dll.objects);auto* geom=obj+off::object_geom;
        Frame native[15]{},bind[32]{},inverse[32]{};
        int mapping[32]{};float poses[32*12]{};
        for(int j=0;j<15;++j) Check(ReadIKJoint(obj,ikNative,15,0,nullptr,nullptr,j,native[j]),"reach fixture reads native skeleton");
        for(int i=0;i<count;++i) {
            const int j=mapping[i]=count==15?i:(i*7)%15;
            Check(ReadIKBind(obj,15,0,nullptr,nullptr,j,bind[i]) && Inverse(bind[i],inverse[i]),"reach fixture recovers model bind");
            auto raw=inverse[i];for(int r=0;r<3;++r) {raw.basis.r[r][1]=inverse[i].basis.r[r][2];raw.basis.r[r][2]=-inverse[i].basis.r[r][1];}
            WriteRows(raw,poses+i*12);WriteRows(Multiply(native[j],inverse[i]),ikNative+i*12);
        }
        if(count>15) {
            *reinterpret_cast<int*>(geom+28)=count;*reinterpret_cast<int**>(geom+48)=mapping;
            *reinterpret_cast<float**>(geom+72)=poses;
        }
        trackingtest::Clock clock;Frame start[15]{},last[15]{};
        const auto scene=g_scenePose;uint8_t savedItem[sizeof(item)]{};std::memcpy(savedItem,item,sizeof(item));
        for(int step=0;step<=180;++step) {
            clock.Advance(1./90);++testVR.m_poseSerial;
            for(int hand=0;hand<2;++hand) testControllerOffset[hand]={hand?.18f:-.18f,.25f,.35f+step*.002f};
            Check(FullBodyIKReady(),"reach fixture enters full-body IK");
            Detour_GetJoints(item);uint32_t mask=0;const float* palette=FirstPersonBodySkin(mask);
            Check(palette!=nullptr,"production draw publishes reach palette");
            Frame posed[15]{};
            for(int j=0;j<15;++j) Check(ReadIKJoint(obj,palette,count,count>15?count:0,
                count>15?mapping:nullptr,count>15?poses:nullptr,j,posed[j]),"reach palette joint remains valid");
            if(step==0) std::memcpy(start,posed,sizeof(start));
            for(int hand=0;hand<2;++hand) {
                Frame target{};Basis controller{};Check(BuildControllerWrist(hand,target,controller),"tracked wrist available");
                const int first=hand?8:11;
                Check(Length(Sub(posed[first+2].origin,target.origin))<.03f,"hands reach controllers throughout extended reach");
                Frame inverseChest{};Inverse(start[7],inverseChest);
                Check(Length(Sub(posed[first].origin,Transform(Multiply(posed[7],inverseChest),start[first].origin)))<.05f,
                    "shoulders follow chest sockets during assistance");
            }
            for(int j=0;j<7;++j) Check(Length(Sub(posed[j].origin,start[j].origin))<.05f,"reaching does not move hips or feet");
            if(step>0) Check(Length(Sub(posed[7].origin,last[7].origin))<2,"torso assistance moves continuously");
            if(step==180) Check(Length(Sub(posed[7].origin,start[7].origin))>2,"overreach activates torso assistance");
            std::memcpy(last,posed,sizeof(last));
        }
        Check(!std::memcmp(&scene,&g_scenePose,sizeof(scene)) && !std::memcmp(savedItem,item,sizeof(item)),"reach leaves camera and gameplay state unchanged");
        g_active=false;Detour_GetJoints(item);
        Check(!std::memcmp(Ptr<float>(dll.joints),ikNative,count*12*sizeof(float)),"third person restores native skeleton");
    }
    std::printf("PASS: %d production torso reach checks (TR1/2/3, unarmed/pistols)\n",checks);
}
