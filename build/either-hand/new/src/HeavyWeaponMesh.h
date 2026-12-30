#pragma once
#include "MotionGunMath.h"

// Bore lines of the two-handed weapons, the TR3 Desert Eagle and the TR2
// automatic pistols (one row per hand), measured from the shipped HD hand
// meshes (1/ITEM/HAND_*.TRM, shared by TR2 and TR3, identical in the BARE
// variants; tools/verify_heavy_weapon_mesh.py re-measures them). Coordinates
// are mesh space, before the wrist's inverse bind.
//
// Unlike the pistols, magnums, Uzis and shotgun, these barrels are NOT parallel to the
// wrist's +Y: they are modelled in Lara's native two-hand hold, tilted up
// 4-15 degrees and to the side 0-5 degrees (the Desert Eagle 3 degrees
// LEFT, so wrist-forward shots left it to the right). Firing along wrist +Y therefore
// sent every shot and projectile away from where the visible barrel pointed.
// "front" is the centre of the muzzle ring; "axis" is the direction along
// which the barrel's turned rings are perpendicular (the bore).
namespace tr::heavyweapon {
struct Model {
    int game,weapon,hand;       // game 1=TR2, 2=TR3 (module digit - 1); hand 0=left, 1=right
    const char* name;
    motiongun::Vec front,axis;
};
inline constexpr Model models[]={
    {1,2,0,"autos", {-57.0787f,145.6852f,45.0922f},{0.00293f,0.98812f,0.15368f}},
    {1,2,1,"autos", {56.7971f,145.3988f,45.0862f},{0.00138f,0.98823f,0.15299f}},
    {1,5,1,"M16",     {76.9000f,323.9563f,86.7491f},{0.06249f,0.98496f,0.16112f}},
    {1,6,1,"grenade", {72.2811f,170.8585f,68.2489f},{0.08888f,0.96357f,0.25225f}},
    {1,7,1,"harpoon", {59.7428f,273.7202f,72.6174f},{0.00120f,0.98095f,0.19423f}},
    {2,2,1,"deagle",  {48.2201f,147.8423f,48.5240f},{-0.05388f,0.99490f,0.08529f}},
    {2,5,1,"MP5",     {68.1434f,240.4451f,69.5337f},{0.05848f,0.98732f,0.14756f}},
    {2,6,1,"rocket",  {69.4793f,132.3373f,37.8082f},{0.06297f,0.99537f,0.07257f}},
    {2,7,1,"grenade", {72.2811f,170.8585f,68.2489f},{0.08888f,0.96357f,0.25225f}},
    {2,8,1,"harpoon", {59.7428f,273.7202f,72.6174f},{0.00120f,0.98095f,0.19423f}},
};
// The TR3 MP5's telescopic sight: centre of the rear rim (the eye end) and of
// the objective ring, and the eyepiece glass radius, all in the same mesh
// space. Its tube is turned parallel to the bore, sitting above it.
struct Scope { motiongun::Vec eyepiece,objective; float radius; };
inline constexpr Scope mp5Scope{{58.913f,38.622f,80.253f},{63.539f,115.658f,92.104f},4.65f};

inline const Model* Find(int game,int weapon,int hand) {
    for(const auto& m:models) if(m.game==game && m.weapon==weapon && m.hand==hand) return &m;
    return nullptr;
}
} // namespace tr::heavyweapon
