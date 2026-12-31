#pragma once
struct OpenVrMock {
    int index=1,asleep=0,dashboard=0,noBindings=0,failInits=0,frame=0; // index: Index controllers in hand
    float stickX[2]{},grip[2]{};bool lower[2]{};
    unsigned eyeW=64;
    int sessions=0,lateManifests=0,errors=0;
};
