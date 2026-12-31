#pragma once
// Scope lens maths, ported from the TR4/5 HK scope (HKScopeMath.h there).
#include "MotionGunMath.h"
#include "StereoMath.h"

namespace tr::riflescope {
// Native gun axes: +X right, +Y barrel-forward, +Z up. Same view convention
// as SceneCameraView: x right, y down, z toward the viewer.
inline Affine View(const motiongun::Frame& f) {
    Affine v{};
    for (int i=0;i<3;++i) {
        v.r[0][i]=f.basis.r[i][0];
        v.r[1][i]=-f.basis.r[i][2];
        v.r[2][i]=-f.basis.r[i][1];
    }
    const float p[]={f.origin.x,f.origin.y,f.origin.z};
    for (int row=0;row<3;++row) for (int i=0;i<3;++i) v.r[row][3]-=v.r[row][i]*p[i];
    return v;
}
// The eye must sit behind the eyepiece (up to 35 cm) and within 2.5 cm of
// its axis for the lens to show the scope image.
inline bool EyeBox(const motiongun::Frame& lens, motiongun::Vec eye,float scale) {
    if (!std::isfinite(scale) || scale<=0) return false;
    const auto d=motiongun::Sub(lens.origin,eye);
    const auto axis=[&](int col) { return motiongun::Vec{lens.basis.r[0][col],lens.basis.r[1][col],lens.basis.r[2][col]}; };
    const float relief=motiongun::Dot(d,axis(1))/scale;
    const float x=motiongun::Dot(d,axis(0))/scale,z=motiongun::Dot(d,axis(2))/scale;
    return std::isfinite(relief) && relief>=0.001f && relief<=0.35f && x*x+z*z<=0.025f*0.025f;
}
inline mat4 LensModel(const motiongun::Frame& lens,float scale,float radiusMetres) {
    mat4 m{};
    for (int i=0;i<3;++i) {
        m.m[i]=lens.basis.r[i][0]*radiusMetres*scale;
        m.m[4+i]=lens.basis.r[i][2]*radiusMetres*scale;
        m.m[8+i]=-lens.basis.r[i][1];
    }
    m.m[12]=lens.origin.x;m.m[13]=lens.origin.y;m.m[14]=lens.origin.z;m.m[15]=1;
    return m;
}
// Keep the physical eyepiece's exact screen position, size and perspective.
// Only clip depth can change; translating the display away from the eye
// causes off-axis drift relative to the scope aperture.
inline bool LensProjection(const mat4& projection,const Affine& view,const mat4& model,
                           float scale,float nearPlane,mat4& result) {
    const mat4 mv=Mul4(AffineToMat4(view),model);
    const float closestZ=mv.m[14]+std::fabs(mv.m[2])+std::fabs(mv.m[6]);
    // No projection is meaningful once the eye crosses the lens plane.
    if (closestZ>-.0005f*scale) return false;
    const bool comfort=closestZ>-nearPlane;
    if (comfort && mv.m[10]<.25f) return false;
    result=Mul4(projection,mv);
    // Bypass near clipping only for this lens, preserving X/Y/W exactly.
    if (comfort) for (int col=0;col<4;++col) result.m[col*4+2]=-result.m[col*4+3];
    return true;
}
// 3x at a reference 12 cm eye relief, independent of the eyepiece's size.
// flipY must match the eyes' projection (Cfg().flipProjectionY).
inline mat4 Projection(float nearPlane,float farPlane,float radiusMetres,bool flipY) {
    mat4 p{};
    const float tangent=radiusMetres/(0.12f*3.0f);
    BuildEyeProjection(p,-tangent,tangent,-tangent,tangent,nearPlane,farPlane,flipY);
    return p;
}
} // namespace tr::riflescope
