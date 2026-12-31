// Included by locomotion_selftest.cpp. Native callbacks reproduce the actual
// sample writes in GetCollisionInfo: four in TR1/2, six in TR3.
namespace {
int eyeSamples=4, blockedEyeSample=-1, eyeObstacle=0, eyeQueryY=0;
int eyeWallOrigin=0,eyeWallDirection=1,eyeWallDistance=500;
void __cdecl NativeEyeCollision(tr::RoomCollision* coll,int32_t x,int32_t y,
                                int32_t,int16_t,int32_t height) {
    eyeQueryY=y;
    Check(coll->radius==tr::firstperson::EyeWallRadius || coll->radius==64,"horizontal eye radius is 56; vertical probes retain 64");
    Check(height==762,"camera query uses native capsule height");
    for (int i=0;i<eyeSamples;++i) {
        coll->floorSamples[3*i]=0;
        coll->floorSamples[3*i+1]=-2000;
        coll->floorSamples[3*i+2]=0;
    }
    // TR1/2 deliberately leave offsets 48..71 untouched.
    if (blockedEyeSample>=0) {
        if (eyeObstacle==1) coll->floorSamples[3*blockedEyeSample]=-700;
        if (eyeObstacle==2) coll->floorSamples[3*blockedEyeSample+1]=0;
        if (eyeObstacle==3) coll->floorSamples[3*blockedEyeSample]=-32512;
    }
    if (eyeObstacle==4) coll->hitStatic=1;
    if (eyeObstacle==5) coll->type=8;
    if (eyeObstacle==6) coll->shift[0]=1;
    if (eyeObstacle==7 && (x-eyeWallOrigin)*eyeWallDirection>=eyeWallDistance) coll->type=8;
}
void TestCameraClearance() {
    using namespace tr;
    for (int game:{1,2,3}) {
        Reset(2,{},true);
        dll.module=game==1 ? L"tomb1.dll" : game==2 ? L"tomb2.dll" : L"tomb3.dll";
        // Keep every game-data RVA backed by the fixture when resolving the
        // real callback. Pointing Lara's state at callback machine code can
        // incorrectly disable the standing collision path.
        const auto oldBase=g_boundBase;
        g_boundBase=reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
        for(auto* offset:{&dll.laraItem,&dll.camera,&dll.analogInput,&dll.input,&dll.lara})
            *offset=uint32_t(oldBase+*offset-g_boundBase);
        dll.getCollisionInfo=uint32_t(reinterpret_cast<uint64_t>(&NativeEyeCollision)-g_boundBase);
        dll.frameFrac=uint32_t(reinterpret_cast<uint64_t>(module+200)-g_boundBase);
        *Ptr<int32_t>(dll.frameFrac)=128;
        auto& body=Field<PHD_3DPOS>(off::item_pos);
        body={75000,3072,31000,0,0,0,0};
        Field<PHD_3DPOS>(off::item_pos_prev)=body;
        testConfig.positionalTracking=testConfig.firstPersonHeadTranslation=true;
        eyeSamples=game==3 ? 6 : 4;
        blockedEyeSample=-1; eyeObstacle=0;
        // Logged standing eye is 701 units above the root. A few millimetres
        // across the false ceiling at root-762 used to snap X/Z to the root.
        for (float base:{0.f,.7f,2.8f}) for (int degree=0;degree<=720;degree+=5) {
            g_heading.base=base;
            const float a=degree*locomotion::Pi/180;
            testViewRight=.04f*std::sin(a);
            testViewForward=.04f*std::cos(a);
            testViewRise=.02f*std::sin(2*a);
            PHD_3DPOS eye{74901,2371,30921,0,0,0,0};
            ClampRenderedHeadToCollision(item,eye);
            Check(eye.x_pos==74901 && eye.y_pos==2371 && eye.z_pos==30921,
                  "looking around in an open room never retracts the standing eye");
        }
        testViewRight=testViewForward=testViewRise=0;
        testConfig.firstPersonWallCollision=true;g_heading.base=0;
        eyeWallOrigin=body.x_pos;
        for(int state:{2,3,9,12,15,25,26,27,28,29}) for(int sign:{-1,1}) for(bool wall:{false,true}) {
            Field<int16_t>(off::item_anim_state)=int16_t(state);eyeWallDirection=sign;eyeObstacle=wall?7:0;eyeWallDistance=500;
            const auto root=body;
            for(int offset=480;offset<=550;++offset) {
                PHD_3DPOS eye{body.x_pos+sign*offset,body.y_pos-701,body.z_pos,0,0,0,0};
                ClampRenderedHeadToCollision(item,eye);
                Check(eye.x_pos==body.x_pos+sign*std::min(offset,wall?499:512) && eye.z_pos==body.z_pos,
                      "jump wall sweep remains continuous when tracked offset crosses its reach limit");
                Check(eye.y_pos==body.y_pos-701 && !std::memcmp(&root,&body,sizeof(body)),
                      "wall reach limiting preserves jump height and native root");
            }
            if(wall) {
                eyeWallDistance=100;
                for(int offset=130;offset<240;++offset) {
                    PHD_3DPOS eye{body.x_pos+sign*offset,body.y_pos-701,body.z_pos,0,0,0,0};
                    ClampRenderedHeadToCollision(item,eye);
                    Check(eye.x_pos==body.x_pos+sign*99,
                          "jump wall contact cannot retreat in coarse 16-unit increments");
                }
            }
        }
        Field<int16_t>(off::item_anim_state)=2;eyeObstacle=0;

        for (int sample=0;sample<eyeSamples;++sample) for (int obstacle=1;obstacle<=6;++obstacle) {
            blockedEyeSample=sample; eyeObstacle=obstacle;
            PHD_3DPOS eye{74901,2371,30921,0,0,0,0};
            ClampRenderedHeadToCollision(item,eye);
            Check(eye.x_pos==body.x_pos && eye.z_pos==body.z_pos,
                  "real floor, ceiling, missing room, static and collision shifts still block the eye");
        }
        testConfig.firstPersonWallCollision=false;
        PHD_3DPOS freeEye{74901,2371,30921,0,0,0,0};
        ClampRenderedHeadToCollision(item,freeEye);
        Check(freeEye.x_pos==body.x_pos && freeEye.z_pos==body.z_pos,
              "base camera still stops at geometry with free physical leaning enabled");
        for(int state:{0,1,2,12,15,3,9,25,26,27,28,29}) for(float lean:{0.f,.2f,.8f}) {
            Field<int16_t>(off::item_anim_state)=int16_t(state);
            testViewRight=lean;testViewForward=lean;
            PHD_3DPOS anchor{74901,2371,30921,0,0,0,0};
            const auto before=body;
            ClampRenderedHeadToCollision(item,anchor);
            Check(anchor.x_pos==body.x_pos && anchor.z_pos==body.z_pos && anchor.y_pos==2371,
                  "walking jumping and impact retain base clearance independently of HMD lean");
            Check(!std::memcmp(&before,&body,sizeof(body)),"camera clearance never moves Lara through the obstacle");
            ClampRenderedHeadToCollision(item,anchor);
            Check(anchor.x_pos==body.x_pos && anchor.z_pos==body.z_pos,
                  "physical leaning cannot retract an already safe base camera");
        }
        testViewRight=testViewForward=0;
    }
}
}
