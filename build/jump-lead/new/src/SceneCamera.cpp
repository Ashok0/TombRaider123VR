#include "SceneCamera.h"
#include <windows.h>
#include <cstring>

namespace tr {
namespace {
int32_t g_w2v[12]{};
uint64_t g_tick=0;
constexpr float kW2VScale=1.f/16384.f;
}

void SceneCameraCapture(const int32_t* w2v) {
    if(!w2v) return;
    std::memcpy(g_w2v,w2v,sizeof(g_w2v));
    g_tick=GetTickCount64();
}

bool SceneViewFromW2V(const int32_t* w,Affine& out) {
    if(!w || (!w[0] && !w[5] && !w[10])) return false;
    const float sign[3]={1.f,1.f,-1.f};
    const float c[3]={float(w[3]),float(w[7]),float(w[11])};
    for(int i=0;i<3;++i) {
        float t=0;
        for(int j=0;j<3;++j) { out.r[i][j]=sign[i]*float(w[4*i+j])*kW2VScale;t-=out.r[i][j]*c[j]; }
        out.r[i][3]=t;
    }
    return true;
}

bool SceneCameraView(Affine& out,uint64_t maxAgeMs) {
    if(!g_tick || GetTickCount64()-g_tick>maxAgeMs) return false;
    return SceneViewFromW2V(g_w2v,out);
}

} // namespace tr
