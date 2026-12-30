#pragma once
#include "StereoMath.h"
#include <algorithm>

namespace tr {
// The orthographic source occupies [-1,1]^3. After placing this box in the
// eye's frame, its depth range includes panel width/height as well as thickness.
// A fixed depth +/- thickness interval cuts through it when the player turns
// or leans. Expand the nominal interval only as far as the transformed box.
inline bool FitOrthoPanelClip(const mat4& eyePanel,float minimumNear,float& nearPlane,float& farPlane) {
    const float centre=-eyePanel.m[14];
    const float radius=std::fabs(eyePanel.m[2])+std::fabs(eyePanel.m[6])+std::fabs(eyePanel.m[10]);
    if(!std::isfinite(centre) || !std::isfinite(radius) || !std::isfinite(minimumNear) ||
       minimumNear<=0 || !std::isfinite(nearPlane) || !std::isfinite(farPlane) ||
       nearPlane<=0 || farPlane<=nearPlane) return false;
    const float closest=centre-radius-minimumNear,farthest=centre+radius+minimumNear;
    if(!std::isfinite(closest) || !std::isfinite(farthest)) return false;
    nearPlane=std::max(minimumNear,std::min(nearPlane,closest));
    farPlane=std::max(farPlane,std::max(farthest,nearPlane+minimumNear));
    return true;
}
}
