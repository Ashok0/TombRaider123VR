#pragma once
#include <cstdint>
struct MockControl {
    int errors;char firstError[128];
    int noOpenGl,headsetMissing,neverReady,stop,resume,announceRecenter,profileChanged,loseSession,hidden,unfocused,headLost,stealContext,noFrameProfile;
    int index; // 0 Touch, 1 Index, 2 Steam Frame, 3 something new
    float head[7],eye[2][7],fov[2][4],grip[2][7],localInStage[7]; // poses: quaternion xyzw, position xyz
    int handTracked[2];
    struct { char path[64];float value[2]; } inputs[8];
    int frames,layers,instances,sessionsDestroyed,haptics[2];float amplitude[2];
    unsigned submitted[2],width,height;
};
