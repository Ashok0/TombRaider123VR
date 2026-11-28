#include "OrthoPanelClip.h"
#include <cstdio>
#include <cstdlib>
using namespace tr;
int checks=0;
void Check(bool ok,const char* why) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
float TransformRow(const mat4& m,int row,float x,float y,float z) {
    return m.m[row]*x+m.m[4+row]*y+m.m[8+row]*z+m.m[12+row];
}
void Fit(const mat4& m,float minimum,float& n,float& f) {
#ifndef BASELINE
    Check(FitOrthoPanelClip(m,minimum,n,f),"finite panel has valid clipping planes");
#endif
}
int main() {
    // Exact GPU projection and first joint origin from the Venice medipack/
    // flare report. X/Y are on screen, but the old Z/W is -1.4059: clipped.
    const mat4 native={{.00117233291f,0,0,0, 0,-.00208333344f,0,0, 0,0,-.001953125f,0, -.750293076f,1,-1,1}};
    const mat4 captured={{.466789782f,.0154964272f,.0219054054f,.0041072634f,
        .0956513584f,-.241488695f,1.90837121f,.357819587f,
        -.0306186024f,-.14829433f,-.793767154f,-.148831338f,
        -234.475372f,651.93573f,-2657.22339f,318.028412f}};
    const float x=643,y=697,z=-510,w=TransformRow(captured,3,x,y,z);
    Check(TransformRow(captured,2,x,y,z)/w < -1.4f,"capture reproduces an icon inside the old near plane");
    mat4 panel{};panel.m[15]=1;
    // Recover the eye-space depth row from clip W and the native ortho scale.
    for(int c=0;c<3;++c) panel.m[c*4+2]=-captured.m[c*4+3]/native.m[c*5];
    panel.m[14]=-captured.m[15]-panel.m[2]*native.m[12]-panel.m[6]*native.m[13]-panel.m[10]*native.m[14];
    float n=687.375f,f=1004.625f;Fit(panel,4.23f,n,f);
    mat4 projection{};BuildEyeProjection(projection,-1,1,-1,1,n,f,true);
    const float correctedZ=-projection.m[10]*w+projection.m[14];
    std::printf("Captured pickup depth: old %.4f, corrected %.4f; clipping %.2f..%.2f\n",
                TransformRow(captured,2,x,y,z)/w,correctedZ/w,n,f);
    Check(correctedZ>=-w && correctedZ<=w,"captured pickup is visible after fitting the panel's depth range");
    for(float scale:{100.f,423.f,1000.f}) for(float pitch:{-1.4f,-.9f,0.f,.9f,1.4f})
    for(float yaw:{-2.8f,-1.2f,0.f,1.2f,2.8f}) for(float shift:{-.75f,0.f,.75f})
    for(float eye:{-.032f,.032f}) {
        Affine rotation=RotY(yaw*57.29578f),tilt=Affine::Identity();
        tilt.r[1][1]=tilt.r[2][2]=std::cos(pitch);tilt.r[1][2]=-std::sin(pitch);tilt.r[2][1]=std::sin(pitch);
        auto view=Mul(tilt,rotation);view.r[0][3]=eye*scale;view.r[1][3]=shift*scale;view.r[2][3]=shift*scale;
        mat4 lift{};lift.m[0]=1.04f*scale;lift.m[5]=-.585f*scale;lift.m[10]=-.25f*scale;lift.m[14]=-2*scale;lift.m[15]=1;
        const auto eyePanel=Mul4(AffineToMat4(view),lift);
        float nearPlane=1.625f*scale,farPlane=2.375f*scale;
        mat4 oldP{};BuildEyeProjection(oldP,-1.1f,.9f,-1.2f,1.f,nearPlane,farPlane,true);
        Fit(eyePanel,.01f*scale,nearPlane,farPlane);
        Check(nearPlane>=.01f*scale && farPlane>nearPlane,"near plane stays positive, including panels crossing behind the eye");
        mat4 newP{};BuildEyeProjection(newP,-1.1f,.9f,-1.2f,1.f,nearPlane,farPlane,true);
        const auto oldQ=Mul4(oldP,eyePanel),newQ=Mul4(newP,eyePanel);
        for(int c=0;c<4;++c) for(int row:{0,1,3})
            Check(oldQ.m[c*4+row]==newQ.m[c*4+row],"clipping changes preserve screen position, shape and stereo disparity");
        for(float px:{-1.f,0.f,1.f}) for(float py:{-1.f,0.f,1.f}) for(float pz:{-1.f,0.f,1.f}) {
            const float cw=TransformRow(newQ,3,px,py,pz),cz=TransformRow(newQ,2,px,py,pz);
            if(cw>.011f*scale) Check(cz>=-cw-.001f && cz<=cw+.001f,"every forward-facing sampled panel point survives depth clipping");
        }
    }
    mat4 invalid{};invalid.m[14]=NAN;n=1;f=2;
    Check(!FitOrthoPanelClip(invalid,.01f,n,f) && n==1 && f==2,"invalid depth does not damage the existing clipping interval");
    std::printf("PASS: %d orthographic panel clipping checks\n",checks);
}
