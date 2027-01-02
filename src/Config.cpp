#include "Config.h"
#include "VRMenuSettings.h"
#include "DefaultIni.h"
#include "Log.h"

#include <windows.h>
#include <string>
#include <cstdlib>
#include <cstdio>
#include <cwchar>
#include <cmath>
#include <algorithm>

namespace tr {
namespace {

Config g_cfg;
float  g_liveScale = 423.0f;
float  g_liveIpd   = 1.0f;
std::wstring g_iniPath;
motiongun::Calibration g_liveGun, g_savedGun;

int GetInt(const wchar_t* key, int def, const wchar_t* ini) {
    return static_cast<int>(GetPrivateProfileIntW(L"VR", key, def, ini));
}

bool GetBool(const wchar_t* key, bool def, const wchar_t* ini) {
    return GetInt(key, def ? 1 : 0, ini) != 0;
}

// GetPrivateProfileIntW parses decimal only and stops at the first non-digit,
// so "0x79" would come back as 0 and silently disable the feature. Read the raw
// string and let wcstol's base-0 handle 0x/decimal alike.
int GetIntAuto(const wchar_t* key, int def, const wchar_t* ini) {
    wchar_t buf[64] = {};
    wchar_t defBuf[64] = {};
    swprintf_s(defBuf, L"%d", def);
    GetPrivateProfileStringW(L"VR", key, defBuf, buf, 64, ini);
    wchar_t* end = nullptr;
    const long v = wcstol(buf, &end, 0);
    if (end == buf) return def;
    return static_cast<int>(v);
}

// Read a comma- or space-separated list of room indices. Returns how many were
// stored. Absent or malformed entries simply yield an empty list -- a bad line
// must not become an exclusion nobody asked for.
// Returns how many parsed, or -1 when the key is ABSENT -- which is not the
// same as present and empty. A caller carrying a built-in list has to tell "the
// ini says nothing" from "the ini says none", and an empty string cannot hold
// that difference on its own, so an out-of-band default carries it instead.
int GetIntList(const wchar_t* key, int* out, int maxOut, const wchar_t* ini) {
    wchar_t buf[512] = {};
    const wchar_t kAbsent[] = L"\x01";
    GetPrivateProfileStringW(L"VR", key, kAbsent, buf, 512, ini);
    if (wcscmp(buf, kAbsent) == 0) return -1;
    int n = 0;
    const wchar_t* p = buf;
    while (*p && n < maxOut) {
        while (*p == L' ' || *p == L',' || *p == L'	') ++p;
        if (!*p) break;
        wchar_t* end = nullptr;
        const long v = wcstol(p, &end, 0);
        if (end == p) break;
        if (v >= 0) out[n++] = static_cast<int>(v);
        p = end;
    }
    return n;
}

float GetFloat(const wchar_t* key, float def, const wchar_t* ini) {
    wchar_t buf[64] = {};
    wchar_t defBuf[64] = {};
    swprintf_s(defBuf, L"%g", def);
    GetPrivateProfileStringW(L"VR", key, defBuf, buf, 64, ini);
    return static_cast<float>(_wtof(buf));
}

} // namespace

const Config& Cfg() { return g_cfg; }
const motiongun::Calibration& LiveMotionGunCalibration() { return g_liveGun; }

void AdjustMotionGunCalibration(int command) {
    motiongun::AdjustCalibration(g_liveGun, command);
    LogF("gun calibration: right=%.5fm up=%.5fm back=%.5fm pitch=%.1f yaw=%.1f roll=%.1f",
         g_liveGun.rightMetres,g_liveGun.raiseMetres,g_liveGun.gripForwardMetres,
         g_liveGun.pitchDegrees,g_liveGun.yawDegrees,g_liveGun.rollDegrees);
}
void RestoreMotionGunCalibration() {
    g_liveGun=g_savedGun;
    Log("gun calibration: restored last loaded/saved fit");
}
bool SaveMotionGunCalibration() {
    if (g_iniPath.empty()) return false;
    const std::wstring backup=g_iniPath+L".motion-gun-calibration.bak";
    if (!CopyFileW(g_iniPath.c_str(),backup.c_str(),FALSE)) {
        LogF("gun calibration: INI backup failed (%lu); not saving",GetLastError());
        return false;
    }
    const wchar_t* keys[]={L"FirstPersonMotionGunRightMetres",
        L"FirstPersonMotionGunRaiseMetres",L"FirstPersonMotionGunGripForwardMetres",
        L"FirstPersonMotionGunPitchDegrees",L"FirstPersonMotionGunYawDegrees",
        L"FirstPersonMotionGunRollDegrees"};
    const float values[]={g_liveGun.rightMetres,g_liveGun.raiseMetres,
        g_liveGun.gripForwardMetres,g_liveGun.pitchDegrees,
        g_liveGun.yawDegrees,g_liveGun.rollDegrees};
    for (int i=0;i<6;++i) {
        wchar_t value[40]{};
        swprintf_s(value,L"%.5f",values[i]);
        if (!WritePrivateProfileStringW(L"VR",keys[i],value,g_iniPath.c_str())) {
            LogF("gun calibration: save failed (%lu); original INI is in the backup",GetLastError());
            return false;
        }
    }
    g_savedGun=g_liveGun;
    Log("gun calibration: saved to INI");
    return true;
}

float LiveWorldUnitsPerMetre() { return g_liveScale; }
float LiveIpdScale()           { return g_liveIpd; }

void AdjustWorldScale(float factor) {
    g_liveScale *= factor;
    if (g_liveScale < 16.0f)   g_liveScale = 16.0f;
    if (g_liveScale > 8192.0f) g_liveScale = 8192.0f;
    LogTuning("world scale");
}

void AdjustIpdScale(float factor) {
    g_liveIpd *= factor;
    if (g_liveIpd < 0.1f)  g_liveIpd = 0.1f;
    if (g_liveIpd > 10.0f) g_liveIpd = 10.0f;
    LogTuning("ipd");
}

void ResetTuning() {
    g_liveScale = g_cfg.worldUnitsPerMetre;
    g_liveIpd   = g_cfg.ipdScale;
    LogTuning("reset to ini");
}

void WarnIgnoredOptions() {
    // Mode 3 never writes the view matrix, so anything that acts on it is inert.
    if (g_cfg.eyeOffsetMode == 3) {
        if (!g_cfg.perEyeView) {
            Log("config: PerEyeView=0 is IGNORED with EyeOffsetMode=3 -- that "
                "mode never writes the view matrix. Set EyeOffsetMode=0 to use it.");
        }
        if (g_cfg.debugEyeYawDegrees != 0.0f) {
            Log("config: DebugEyeYawDegrees is IGNORED with EyeOffsetMode=3 -- "
                "it acts on the view matrix, which that mode leaves untouched.");
        }
    }
}

void LogTuning(const char* why) {
    LogF("tuning [%s]: WorldUnitsPerMetre=%.1f  IpdScale=%.3f "
         "(eye separation ~%.1f world units for a 64 mm IPD)",
         why, g_liveScale, g_liveIpd, 0.064f * g_liveScale * g_liveIpd);
}

bool EnsureConfigFile(const wchar_t* path) {
    // CREATE_NEW rather than "test then write": it fails if the file exists,
    // so there is no window between the check and the write in which an
    // existing ini could be clobbered. Overwriting somebody's tuned settings
    // would be the one truly unrecoverable thing this function could do.
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;   // exists, or unwritable

    // The template carries LF; expand to CRLF so the file opens sanely in
    // Notepad. The ini API is happy with either.
    const char* p = DefaultIniText();
    std::string out;
    out.reserve(40000);
    for (; *p; ++p) {
        if (*p == '\n') out += '\r';
        out += *p;
    }

    DWORD written = 0;
    const BOOL ok = WriteFile(h, out.data(), (DWORD)out.size(), &written, nullptr);
    CloseHandle(h);

    if (!ok || written != out.size()) {
        // A half-written ini is worse than none: the next run would read a
        // truncated file and silently take defaults for everything past the
        // cut. Remove it and let the caller report nothing was created.
        DeleteFileW(path);
        return false;
    }
    return true;
}

void LoadConfig(const wchar_t* ini) {
    g_iniPath=ini ? ini : L"";
    g_liveGun=g_savedGun=g_cfg.firstPersonMotionGunCalibration;
    if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) {
        Log("config: no TombRaiderVR.ini found, using defaults");
        return;
    }

    g_cfg.enabled             = GetBool (L"Enabled",            g_cfg.enabled,            ini);
    g_cfg.enhancedEffects     = GetBool (L"EnhancedEffects",    g_cfg.enhancedEffects,    ini);
    g_cfg.bulletHoles         = GetBool (L"BulletHoles",        g_cfg.bulletHoles,        ini);
    g_cfg.bulletHoleLimit     = std::clamp(GetInt(L"BulletHoleLimit",g_cfg.bulletHoleLimit,ini),1,256);
    g_cfg.bloodStains = GetBool(L"BloodStains",g_cfg.bloodStains,ini);
    g_cfg.bloodStainLimit = std::clamp(GetInt(L"BloodStainLimit",g_cfg.bloodStainLimit,ini),1,256);
    g_cfg.snowFootprintSeconds = std::clamp(GetFloat(L"SnowFootprintSeconds",g_cfg.snowFootprintSeconds,ini),0.f,600.f);
    g_cfg.keepEnemyBodies = GetBool(L"KeepEnemyBodies",g_cfg.keepEnemyBodies,ini);
    g_cfg.enemyBodyLimit = std::clamp(GetInt(L"EnemyBodyLimit",g_cfg.enemyBodyLimit,ini),1,256);
    g_cfg.wetDrips=GetBool(L"WetDrips",g_cfg.wetDrips,ini);
    g_cfg.wetDripSeconds=std::clamp(GetFloat(L"WetDripSeconds",g_cfg.wetDripSeconds,ini),1.f,600.f);
    g_cfg.wetDripAmount=std::clamp(GetFloat(L"WetDripAmount",g_cfg.wetDripAmount,ini),0.f,4.f);
    g_cfg.wetSkin=std::clamp(GetFloat(L"WetSkin",g_cfg.wetSkin,ini),0.f,2.f);
    g_cfg.waterEffects=GetBool(L"WaterEffects",g_cfg.waterEffects,ini);
    g_cfg.waterReflections=GetBool(L"WaterReflections",g_cfg.waterReflections,ini);
    g_cfg.waterReflectionScale=std::clamp(GetFloat(L"WaterReflectionScale",g_cfg.waterReflectionScale,ini),.2f,1.f);
    g_cfg.waterReflectionStrength=std::clamp(GetFloat(L"WaterReflectionStrength",g_cfg.waterReflectionStrength,ini),0.f,3.f);
    g_cfg.waterRefraction=std::clamp(GetFloat(L"WaterRefraction",g_cfg.waterRefraction,ini),0.f,3.f);
    g_cfg.waterWaves=std::clamp(GetFloat(L"WaterWaves",g_cfg.waterWaves,ini),0.f,3.f);
    g_cfg.waterRipples=GetBool(L"WaterRipples",g_cfg.waterRipples,ini);
    g_cfg.bigSplash=std::clamp(GetFloat(L"BigSplash",g_cfg.bigSplash,ini),0.f,3.f);
    g_cfg.waterCaustics=std::clamp(GetFloat(L"WaterCaustics",g_cfg.waterCaustics,ini),0.f,3.f);
    g_cfg.parallax=GetBool(L"Parallax",g_cfg.parallax,ini);
    g_cfg.parallaxDepth=std::clamp(GetFloat(L"ParallaxDepth",g_cfg.parallaxDepth,ini),0.f,64.f);
    g_cfg.parallaxDistance=std::clamp(GetFloat(L"ParallaxDistance",g_cfg.parallaxDistance,ini),512.f,32768.f);
    g_cfg.parallaxShade=std::clamp(GetFloat(L"ParallaxShade",g_cfg.parallaxShade,ini),0.f,1.f);
    g_cfg.parallaxMaps=GetBool(L"ParallaxMaps",g_cfg.parallaxMaps,ini);
    g_cfg.parallaxStrength=std::clamp(GetFloat(L"ParallaxStrength",g_cfg.parallaxStrength,ini),0.f,200.f);
    g_cfg.parallaxOutline=std::clamp(GetFloat(L"ParallaxOutline",g_cfg.parallaxOutline,ini),0.f,200.f);
    g_cfg.parallaxBrickOffset=std::clamp(GetFloat(L"ParallaxBrickOffset",g_cfg.parallaxBrickOffset,ini),-200.f,200.f);
    g_cfg.parallaxRockOffset=std::clamp(GetFloat(L"ParallaxRockOffset",g_cfg.parallaxRockOffset,ini),-200.f,200.f);
    g_cfg.parallaxSmoothOffset=std::clamp(GetFloat(L"ParallaxSmoothOffset",g_cfg.parallaxSmoothOffset,ini),-200.f,200.f);
    g_cfg.parallaxDecals=std::clamp(GetFloat(L"ParallaxDecals",g_cfg.parallaxDecals,ini),0.f,1.f);
    g_cfg.parallaxObjects=GetBool(L"ParallaxObjects",g_cfg.parallaxObjects,ini);
    g_cfg.parallaxDebug=std::clamp(std::round(GetFloat(L"ParallaxDebug",g_cfg.parallaxDebug,ini)),0.f,2.f);
    g_cfg.parallaxDepthWrite=GetBool(L"ParallaxDepthWrite",g_cfg.parallaxDepthWrite,ini);
    g_cfg.headRelativeAudio   = GetBool (L"HeadRelativeAudio",  g_cfg.headRelativeAudio,  ini);

    // Mode=mono | stereo
    {
        wchar_t mode[32] = {};
        GetPrivateProfileStringW(L"VR", L"Mode", L"stereo", mode, 32, ini);
        g_cfg.monoTracking = (_wcsicmp(mode, L"mono") == 0);
    }

    g_cfg.positionalTracking  = GetBool (L"PositionalTracking", g_cfg.positionalTracking, ini);
    g_cfg.seatedOrigin        = GetBool (L"SeatedOrigin",       g_cfg.seatedOrigin,       ini);
    g_cfg.ceilingClearance    = GetBool (L"CeilingClearance",   g_cfg.ceilingClearance,   ini);
    g_cfg.ceilingMarginUnits  = GetFloat(L"CeilingMarginUnits", g_cfg.ceilingMarginUnits, ini);
    g_cfg.portalCulling       = GetBool (L"PortalCulling",      g_cfg.portalCulling,      ini);
    g_cfg.cullFovMarginDegrees = GetFloat(L"CullFovMarginDegrees", g_cfg.cullFovMarginDegrees, ini);
    g_cfg.cullMaxDepth        = GetInt  (L"CullMaxDepth",       g_cfg.cullMaxDepth,       ini);
    g_cfg.cullMaxPortals      = GetInt  (L"CullMaxPortals",     g_cfg.cullMaxPortals,     ini);
    g_cfg.cullFarUnits        = GetFloat(L"CullFarUnits",       g_cfg.cullFarUnits,       ini);
    g_cfg.cullWidenBounds     = GetBool (L"CullWidenBounds",    g_cfg.cullWidenBounds,    ini);
    g_cfg.cullObjects         = GetBool (L"CullObjects",        g_cfg.cullObjects,        ini);
    g_cfg.cullDumpKey         = GetIntAuto(L"CullDumpKey",      g_cfg.cullDumpKey,        ini);
    g_cfg.skyAtInfinity       = GetBool (L"SkyAtInfinity",      g_cfg.skyAtInfinity,      ini);
    g_cfg.firstPerson         = GetBool (L"FirstPerson",        g_cfg.firstPerson,        ini);
    g_cfg.firstPersonJoint    = GetInt  (L"FirstPersonJoint",   g_cfg.firstPersonJoint,   ini);
    g_cfg.firstPersonAnchorX  = GetInt  (L"FirstPersonAnchorX", g_cfg.firstPersonAnchorX, ini);
    g_cfg.firstPersonAnchorY  = GetInt  (L"FirstPersonAnchorY", g_cfg.firstPersonAnchorY, ini);
    g_cfg.firstPersonAnchorZ  = GetInt  (L"FirstPersonAnchorZ", g_cfg.firstPersonAnchorZ, ini);
    g_cfg.firstPersonInteractionAnchorZ = GetInt(L"FirstPersonInteractionAnchorZ",
                                                g_cfg.firstPersonInteractionAnchorZ, ini);
    g_cfg.firstPersonYawFromLara     = GetBool(L"FirstPersonYawFromLara",
                                                g_cfg.firstPersonYawFromLara, ini);
    g_cfg.firstPersonHeadTranslation = GetBool(L"FirstPersonHeadTranslation",
                                                g_cfg.firstPersonHeadTranslation, ini);
    g_cfg.firstPersonFullBodyIK = GetBool(L"FirstPersonFullBodyIK", g_cfg.firstPersonFullBodyIK, ini);
    g_cfg.firstPersonBodyYawSlackDegrees = GetFloat(L"FirstPersonBodyYawSlackDegrees", g_cfg.firstPersonBodyYawSlackDegrees, ini);
    g_cfg.firstPersonBodyLeanRadiusMetres = GetFloat(L"FirstPersonBodyLeanRadiusMetres", g_cfg.firstPersonBodyLeanRadiusMetres, ini);
    g_cfg.firstPersonBodyFollowSpeedMetres = GetFloat(L"FirstPersonBodyFollowSpeedMetres", g_cfg.firstPersonBodyFollowSpeedMetres, ini);
    g_cfg.firstPersonBodyHandYawWeight = GetFloat(L"FirstPersonBodyHandYawWeight", g_cfg.firstPersonBodyHandYawWeight, ini);
    const float armLength=GetFloat(L"FirstPersonArmLengthPercent",80,ini);
    g_cfg.firstPersonArmLengthPercent=std::isfinite(armLength) ? std::round(std::clamp(armLength,80.f,120.f)) : 80;
    g_cfg.firstPersonBodyScale = GetFloat(L"FirstPersonBodyScale", g_cfg.firstPersonBodyScale, ini);
    const float bodyForward=GetFloat(L"FirstPersonBodyForwardCm",0,ini);
    g_cfg.firstPersonBodyForwardCm=std::isfinite(bodyForward) ? std::round(std::clamp(bodyForward,-20.f,20.f)) : 0;
    g_cfg.firstPersonPhysicalCrouch = GetBool(L"FirstPersonPhysicalCrouch", g_cfg.firstPersonPhysicalCrouch, ini);
    g_cfg.firstPersonPhysicalJump = GetBool(L"FirstPersonPhysicalJump", g_cfg.firstPersonPhysicalJump, ini);
    g_cfg.firstPersonWallCollision = GetBool(L"FirstPersonWallCollision", g_cfg.firstPersonWallCollision, ini);
    g_cfg.worldInventory = GetBool(L"WorldInventory", g_cfg.worldInventory, ini);
    g_cfg.firstPersonUnarmedIK = GetBool(L"FirstPersonUnarmedIK", g_cfg.firstPersonUnarmedIK, ini);
    g_cfg.firstPersonHideHead        = GetBool(L"FirstPersonHideHead",
                                                g_cfg.firstPersonHideHead, ini);
    g_cfg.firstPersonHeadAim         = GetBool(L"FirstPersonHeadAim",
                                                g_cfg.firstPersonHeadAim, ini);
    g_cfg.firstPersonMotionGuns      = GetBool(L"FirstPersonMotionGuns",
                                                g_cfg.firstPersonMotionGuns, ini);
    g_cfg.firstPersonShotgunPump     = GetBool(L"FirstPersonShotgunPump",
                                                g_cfg.firstPersonShotgunPump, ini);
    g_cfg.firstPersonRifleScope      = GetBool(L"FirstPersonRifleScope",
                                                g_cfg.firstPersonRifleScope, ini);
    g_cfg.firstPersonAutoAimDegrees = GetFloat(L"FirstPersonAutoAimDegrees",
                                                g_cfg.firstPersonAutoAimDegrees,ini);
    if (!std::isfinite(g_cfg.firstPersonAutoAimDegrees))
        g_cfg.firstPersonAutoAimDegrees=45.0f;
    g_cfg.firstPersonAutoAimDegrees=std::clamp(g_cfg.firstPersonAutoAimDegrees,0.0f,60.0f);
    g_cfg.firstPersonMotionGunHotkeys=GetBool(L"FirstPersonMotionGunHotkeys",
                                                g_cfg.firstPersonMotionGunHotkeys,ini);
    auto& gunCal=g_cfg.firstPersonMotionGunCalibration;
    gunCal.rightMetres=GetFloat(L"FirstPersonMotionGunRightMetres",
                                gunCal.rightMetres,ini);
    gunCal.raiseMetres=GetFloat(L"FirstPersonMotionGunRaiseMetres",
                                gunCal.raiseMetres,ini);
    gunCal.gripForwardMetres=GetFloat(L"FirstPersonMotionGunGripForwardMetres",
                                      gunCal.gripForwardMetres,ini);
    gunCal.pitchDegrees=GetFloat(L"FirstPersonMotionGunPitchDegrees",
                                 gunCal.pitchDegrees,ini);
    gunCal.yawDegrees=GetFloat(L"FirstPersonMotionGunYawDegrees",
                               gunCal.yawDegrees,ini);
    gunCal.rollDegrees=GetFloat(L"FirstPersonMotionGunRollDegrees",
                                gunCal.rollDegrees,ini);
    auto safe=[](float value,float low,float high,float fallback) {
        return std::isfinite(value) ? std::fmax(low,std::fmin(high,value))
                                    : fallback;
    };
    gunCal.rightMetres=safe(gunCal.rightMetres,-.5f,.5f,0);
    gunCal.raiseMetres=safe(gunCal.raiseMetres,-.5f,.5f,motiongun::Calibration{}.raiseMetres);
    gunCal.gripForwardMetres=safe(gunCal.gripForwardMetres,-.5f,.5f,.1778f);
    gunCal.pitchDegrees=safe(gunCal.pitchDegrees,-90,90,-30);
    gunCal.yawDegrees=safe(gunCal.yawDegrees,-90,90,0);
    gunCal.rollDegrees=safe(gunCal.rollDegrees,-180,180,0);
    g_liveGun=g_savedGun=gunCal;
    g_cfg.firstPersonRecenterKey     = GetIntAuto(L"FirstPersonRecenterKey",
                                                g_cfg.firstPersonRecenterKey, ini);
    g_cfg.firstPersonBodyFollowsHead = GetBool (L"FirstPersonBodyFollowsHead",
                                                g_cfg.firstPersonBodyFollowsHead, ini);
    g_cfg.firstPersonBodyDeadzoneDegrees = GetFloat(L"FirstPersonBodyDeadzoneDegrees",
                                                g_cfg.firstPersonBodyDeadzoneDegrees, ini);
    g_cfg.firstPersonBodyTurnDegreesPerFrame = GetFloat(L"FirstPersonBodyTurnDegreesPerFrame",
                                                g_cfg.firstPersonBodyTurnDegreesPerFrame, ini);
    g_cfg.firstPersonTurnDegreesPerSecond = GetFloat(L"FirstPersonTurnDegreesPerSecond",
                                                g_cfg.firstPersonTurnDegreesPerSecond, ini);
    // Whole 15 degree steps, as the VR Options row reads it.
    g_cfg.firstPersonSnapTurnDegrees=std::round(std::clamp(GetFloat(L"FirstPersonSnapTurnDegrees",
        g_cfg.firstPersonSnapTurnDegrees,ini),0.f,90.f)/15)*15;
    g_cfg.firstPersonTurnDeadzone = GetFloat(L"FirstPersonTurnDeadzone",
                                                g_cfg.firstPersonTurnDeadzone, ini);
    g_cfg.firstPersonMovementStabilization =
        GetBool(L"FirstPersonMovementStabilization",
                g_cfg.firstPersonMovementStabilization, ini);
    g_cfg.firstPersonDriftLog = GetBool(L"FirstPersonDriftLog", g_cfg.firstPersonDriftLog, ini);
    g_cfg.firstPersonMountSmoothingSeconds = GetFloat(L"FirstPersonMountSmoothingSeconds",
        g_cfg.firstPersonMountSmoothingSeconds,ini);
    g_cfg.firstPersonLandingDip = std::clamp(GetFloat(L"FirstPersonLandingDip",
        g_cfg.firstPersonLandingDip,ini),0.f,3.f);
    g_cfg.firstPersonRoomscaleMove   = GetBool (L"FirstPersonRoomscaleMove",
                                                g_cfg.firstPersonRoomscaleMove, ini);
    g_cfg.firstPersonRoomscaleDeadzoneMetres = GetFloat(L"FirstPersonRoomscaleDeadzoneMetres",
                                                g_cfg.firstPersonRoomscaleDeadzoneMetres, ini);
    g_cfg.firstPersonRoomscaleFullMetres = GetFloat(L"FirstPersonRoomscaleFullMetres",
                                                g_cfg.firstPersonRoomscaleNeckMetres, ini);
    g_cfg.firstPersonRoomscaleNeckMetres = GetFloat(L"FirstPersonRoomscaleNeckMetres",
                                                g_cfg.firstPersonRoomscaleNeckMetres, ini);
    g_cfg.firstPersonRoomscaleDriftMetres = GetFloat(L"FirstPersonRoomscaleDriftMetres",
                                                g_cfg.firstPersonRoomscaleDriftMetres, ini);
    g_cfg.firstPersonMoveWithHead    = GetBool (L"FirstPersonMoveWithHead",
                                                g_cfg.firstPersonMoveWithHead, ini);
    g_cfg.worldUnitsPerMetre  = GetFloat(L"WorldUnitsPerMetre", g_cfg.worldUnitsPerMetre, ini);
    g_cfg.ipdScale            = GetFloat(L"IpdScale",           g_cfg.ipdScale,           ini);
    g_cfg.scaleUpKey          = GetIntAuto(L"ScaleUpKey",       g_cfg.scaleUpKey,         ini);
    g_cfg.scaleDownKey        = GetIntAuto(L"ScaleDownKey",     g_cfg.scaleDownKey,       ini);
    g_cfg.ipdUpKey            = GetIntAuto(L"IpdUpKey",         g_cfg.ipdUpKey,           ini);
    g_cfg.ipdDownKey          = GetIntAuto(L"IpdDownKey",       g_cfg.ipdDownKey,         ini);
    g_cfg.resetTuningKey      = GetIntAuto(L"ResetTuningKey",   g_cfg.resetTuningKey,     ini);
    g_cfg.scaleStep           = GetFloat(L"ScaleStep",          g_cfg.scaleStep,          ini);
    if (g_cfg.scaleStep < 1.01f) g_cfg.scaleStep = 1.01f;
    if (g_cfg.scaleStep > 4.0f)  g_cfg.scaleStep = 4.0f;
    g_cfg.eyeWidth            = GetInt  (L"EyeWidth",           g_cfg.eyeWidth,           ini);
    g_cfg.eyeHeight           = GetInt  (L"EyeHeight",          g_cfg.eyeHeight,          ini);
    g_cfg.superSample         = GetFloat(L"SuperSample",        g_cfg.superSample,        ini);
    g_cfg.flipProjectionY     = GetBool (L"FlipProjectionY",    g_cfg.flipProjectionY,    ini);
    g_cfg.flipViewY           = GetBool (L"FlipViewY",          g_cfg.flipViewY,          ini);
    g_cfg.swapEyes            = GetBool (L"SwapEyes",           g_cfg.swapEyes,           ini);
    g_cfg.flipSubmitV         = GetBool (L"FlipSubmitV",        g_cfg.flipSubmitV,        ini);
    g_cfg.eyeMarkers          = GetBool (L"EyeMarkers",         g_cfg.eyeMarkers,         ini);
    g_cfg.perEyeView          = GetBool (L"PerEyeView",         g_cfg.perEyeView,         ini);
    g_cfg.debugEyeYawDegrees  = GetFloat(L"DebugEyeYawDegrees", g_cfg.debugEyeYawDegrees, ini);
    g_cfg.eyeOffsetMode       = GetIntAuto(L"EyeOffsetMode",    g_cfg.eyeOffsetMode,      ini);
    g_cfg.hudDepthMetres      = GetFloat(L"HudDepthMetres",     g_cfg.hudDepthMetres,     ini);
    g_cfg.hudSizeDegrees      = GetFloat(L"HudSizeDegrees",     g_cfg.hudSizeDegrees,     ini);
    g_cfg.hudLockToHead       = GetBool (L"HudLockToHead",      g_cfg.hudLockToHead,      ini);
    g_cfg.hudFlipY            = GetBool (L"HudFlipY",           g_cfg.hudFlipY,           ini);
    g_cfg.wristHud            = GetBool (L"WristHud",           g_cfg.wristHud,           ini);
    g_cfg.wristHudOffsetX     = GetFloat(L"WristHudOffsetX",    g_cfg.wristHudOffsetX,    ini);
    g_cfg.wristHudOffsetY     = GetFloat(L"WristHudOffsetY",    g_cfg.wristHudOffsetY,    ini);
    g_cfg.wristHudOffsetZ     = GetFloat(L"WristHudOffsetZ",    g_cfg.wristHudOffsetZ,    ini);
    g_cfg.wristHudPitch       = GetFloat(L"WristHudPitch",      g_cfg.wristHudPitch,      ini);
    g_cfg.wristHudYaw         = GetFloat(L"WristHudYaw",        g_cfg.wristHudYaw,        ini);
    g_cfg.wristHudRoll        = GetFloat(L"WristHudRoll",       g_cfg.wristHudRoll,       ini);
    g_cfg.wristHudWidthMetres = GetFloat(L"WristHudWidthMetres",g_cfg.wristHudWidthMetres,ini);
    g_cfg.wristHudShowDegrees = GetFloat(L"WristHudShowDegrees",g_cfg.wristHudShowDegrees,ini);
    g_cfg.ammoHudOffsetX      = GetFloat(L"AmmoHudOffsetX",     g_cfg.ammoHudOffsetX,     ini);
    g_cfg.ammoHudOffsetY      = GetFloat(L"AmmoHudOffsetY",     g_cfg.ammoHudOffsetY,     ini);
    g_cfg.ammoHudOffsetZ      = GetFloat(L"AmmoHudOffsetZ",     g_cfg.ammoHudOffsetZ,     ini);
    g_cfg.ammoHudWidthMetres  = GetFloat(L"AmmoHudWidthMetres", g_cfg.ammoHudWidthMetres, ini);
    g_cfg.preserveProjOffset  = GetBool (L"PreserveProjOffset", g_cfg.preserveProjOffset, ini);
    g_cfg.projOffsetScale     = GetFloat(L"ProjOffsetScale",    g_cfg.projOffsetScale,    ini);
    g_cfg.ortho3D             = GetBool (L"Ortho3D",            g_cfg.ortho3D,            ini);
    g_cfg.ortho3DDepthMetres  = GetFloat(L"Ortho3DDepthMetres", g_cfg.ortho3DDepthMetres, ini);
    g_cfg.ortho3DLockToHead   = GetBool (L"Ortho3DLockToHead",  g_cfg.ortho3DLockToHead,  ini);
    g_cfg.ortho3DSizeDegrees  = GetFloat(L"Ortho3DSizeDegrees", g_cfg.ortho3DSizeDegrees, ini);
    g_cfg.ortho3DSlabMetres   = GetFloat(L"Ortho3DSlabMetres",  g_cfg.ortho3DSlabMetres,  ini);
    g_cfg.dumpDraws           = GetIntAuto(L"DumpDraws",        g_cfg.dumpDraws,          ini);
    g_cfg.dumpKey             = GetIntAuto(L"DumpKey",          g_cfg.dumpKey,            ini);
    g_cfg.videoDepthMetres    = GetFloat(L"VideoDepthMetres",   g_cfg.videoDepthMetres,   ini);
    g_cfg.videoLockToHead     = GetBool (L"VideoLockToHead",    g_cfg.videoLockToHead,    ini);
    g_cfg.videoSizeDegrees    = GetFloat(L"VideoSizeDegrees",   g_cfg.videoSizeDegrees,   ini);
    g_cfg.videoOffscreen      = GetBool (L"VideoOffscreen",     g_cfg.videoOffscreen,     ini);
    g_cfg.videoFlipV          = GetBool (L"VideoFlipV",         g_cfg.videoFlipV,         ini);
    g_cfg.gamepadEnabled      = GetBool (L"GamepadEnabled",     g_cfg.gamepadEnabled,     ini);
    g_cfg.dpadShift           = GetBool (L"DpadShift",           g_cfg.dpadShift,          ini);
    g_cfg.dpadShiftDeadzone   = GetFloat(L"DpadShiftDeadzone",   g_cfg.dpadShiftDeadzone,  ini);
    g_cfg.gamepadLogButtons   = GetBool (L"GamepadLogButtons",  g_cfg.gamepadLogButtons,  ini);
    g_cfg.vrBrighterColors = GetBool(L"VRBrighterColors",false,ini);
    g_cfg.runningLedgeJump = GetBool(L"RunningLedgeJump",false,ini);
    g_cfg.hybridModernTankControls = GetBool(L"HybridModernTankControls",false,ini);
    LogF("config: Hybrid Modern/Tank Controls=%s (third-person Walk + back hop)",
        g_cfg.hybridModernTankControls ? "ON" : "OFF");
    g_cfg.valveIndexControllers = GetBool(L"ValveIndexControllers",g_cfg.valveIndexControllers,ini);
    g_cfg.valveIndexGripPress = GetFloat(L"ValveIndexGripPress",g_cfg.valveIndexGripPress,ini);
    g_cfg.valveIndexGripRelease = GetFloat(L"ValveIndexGripRelease",g_cfg.valveIndexGripRelease,ini);
    {
        wchar_t runtime[32]={};
        GetPrivateProfileStringW(L"VR",L"VRRuntime",L"OpenVR",runtime,32,ini);
        g_cfg.controllerDiagnostics=GetBool(L"ControllerDiagnostics",g_cfg.controllerDiagnostics,ini);
        g_cfg.openXr=_wcsicmp(runtime,L"OpenXR")==0;
        g_cfg.openXrSuperSample=GetFloat(L"OpenXRSuperSample",g_cfg.openXrSuperSample,ini);
        g_cfg.openXrHandPitchDegrees=GetFloat(L"OpenXRHandPitch",g_cfg.openXrHandPitchDegrees,ini);
        LogF("config: VR runtime=%s",g_cfg.openXr ? "OpenXR" : "OpenVR (SteamVR)");
    }
    g_cfg.decoupledPitch      = GetBool (L"DecoupledPitch",     g_cfg.decoupledPitch,     ini);
    g_cfg.decoupledPitchChord = GetBool (L"DecoupledPitchChord", g_cfg.decoupledPitchChord, ini);
    g_cfg.decoupledPitchWaterOff = GetBool (L"DecoupledPitchWaterOff", g_cfg.decoupledPitchWaterOff, ini);
    g_cfg.gamepadMenuUsesBack = GetBool (L"GamepadMenuUsesBack", g_cfg.gamepadMenuUsesBack, ini);
    g_cfg.logCallsites        = GetBool (L"LogCallsites",       g_cfg.logCallsites,       ini);
    g_cfg.perEyeProjection    = GetIntAuto(L"PerEyeProjection", g_cfg.perEyeProjection,   ini);
    g_cfg.flatHud             = GetBool (L"FlatHud",            g_cfg.flatHud,            ini);
    g_cfg.duplicateDraws      = GetBool (L"DuplicateDraws",     g_cfg.duplicateDraws,     ini);
    g_cfg.mirrorToWindow      = GetBool (L"MirrorToWindow",     g_cfg.mirrorToWindow,     ini);
    g_cfg.desktopVsync        = GetBool (L"DesktopVsync",       g_cfg.desktopVsync,       ini);
    g_cfg.nearClip            = GetFloat(L"NearClip",           g_cfg.nearClip,           ini);
    g_cfg.farClip             = GetFloat(L"FarClip",            g_cfg.farClip,            ini);
    g_cfg.verboseFirstFrame   = GetBool (L"VerboseFirstFrame",  g_cfg.verboseFirstFrame,  ini);
    g_cfg.traceFrames         = GetInt  (L"TraceFrames",        g_cfg.traceFrames,        ini);
    g_cfg.traceStartFrame     = GetInt  (L"TraceStartFrame",    g_cfg.traceStartFrame,    ini);
    g_cfg.traceKey            = GetIntAuto(L"TraceKey",         g_cfg.traceKey,           ini);

    // TR1-3 chest physics: same configuration keys as the TR4/5 implementation.
    g_cfg.dynamicBones           = GetBool (L"DynamicBones",           g_cfg.dynamicBones,           ini);
    g_cfg.dynamicBonesTorsoJoint = GetInt  (L"DynamicBonesTorsoJoint", g_cfg.dynamicBonesTorsoJoint, ini);
    g_cfg.dynamicBonesAnchorX    = GetFloat(L"DynamicBonesAnchorX",    g_cfg.dynamicBonesAnchorX,    ini);
    g_cfg.dynamicBonesAnchorY    = GetFloat(L"DynamicBonesAnchorY",    g_cfg.dynamicBonesAnchorY,    ini);
    g_cfg.dynamicBonesAnchorZ    = GetFloat(L"DynamicBonesAnchorZ",    g_cfg.dynamicBonesAnchorZ,    ini);
    g_cfg.dynamicBonesStiffness  = GetFloat(L"DynamicBonesStiffness",  g_cfg.dynamicBonesStiffness,  ini);
    g_cfg.dynamicBonesDamping    = GetFloat(L"DynamicBonesDamping",    g_cfg.dynamicBonesDamping,    ini);
    g_cfg.dynamicBonesGravity    = GetFloat(L"DynamicBonesGravity",    g_cfg.dynamicBonesGravity,    ini);
    g_cfg.dynamicBonesDriveScale = GetFloat(L"DynamicBonesDriveScale", g_cfg.dynamicBonesDriveScale, ini);
    g_cfg.dynamicBonesSeparation = GetFloat(L"DynamicBonesSeparation", g_cfg.dynamicBonesSeparation, ini);
    g_cfg.dynamicBonesAxis       = GetInt  (L"DynamicBonesAxis",       g_cfg.dynamicBonesAxis,       ini);
    g_cfg.dynamicBonesDriveDeadzone = GetFloat(L"DynamicBonesDriveDeadzone", g_cfg.dynamicBonesDriveDeadzone, ini);
    g_cfg.dynamicBonesDriveMax   = GetFloat(L"DynamicBonesDriveMax",   g_cfg.dynamicBonesDriveMax,   ini);
    g_cfg.dynamicBonesDriveMode  = GetInt  (L"DynamicBonesDriveMode",  g_cfg.dynamicBonesDriveMode,  ini);
    g_cfg.dynamicBonesAirGravity = GetFloat(L"DynamicBonesAirGravity", g_cfg.dynamicBonesAirGravity, ini);
    g_cfg.dynamicBonesLandImpulse = GetFloat(L"DynamicBonesLandImpulse", g_cfg.dynamicBonesLandImpulse, ini);
    g_cfg.dynamicBonesDriveSmoothing = GetFloat(L"DynamicBonesDriveSmoothing", g_cfg.dynamicBonesDriveSmoothing, ini);
    if (g_cfg.dynamicBonesDriveSmoothing <= 0.0f || g_cfg.dynamicBonesDriveSmoothing > 1.0f)
        g_cfg.dynamicBonesDriveSmoothing = 0.25f;
    g_cfg.dynamicBonesApply      = GetBool (L"DynamicBonesApply",      g_cfg.dynamicBonesApply,      ini);
    g_cfg.dynamicBonesShader     = GetInt  (L"DynamicBonesShader",     g_cfg.dynamicBonesShader,     ini);
    g_cfg.dynamicBonesForwardSign = GetInt (L"DynamicBonesForwardSign", g_cfg.dynamicBonesForwardSign, ini);
    g_cfg.dynamicBonesChestStrength = GetFloat(L"DynamicBonesChestStrength", g_cfg.dynamicBonesChestStrength, ini);
    g_cfg.dynamicBonesChestTop    = GetFloat(L"DynamicBonesChestTop",    g_cfg.dynamicBonesChestTop,    ini);
    g_cfg.dynamicBonesChestBottom = GetFloat(L"DynamicBonesChestBottom", g_cfg.dynamicBonesChestBottom, ini);
    g_cfg.dynamicBonesChestDepth  = GetFloat(L"DynamicBonesChestDepth",  g_cfg.dynamicBonesChestDepth,  ini);
    g_cfg.dynamicBonesChestWidth  = GetFloat(L"DynamicBonesChestWidth",  g_cfg.dynamicBonesChestWidth,  ini);
    g_cfg.dynamicBonesChestBand   = GetFloat(L"DynamicBonesChestBand",   g_cfg.dynamicBonesChestBand,   ini);
    g_cfg.dynamicBonesRegionDebug = GetFloat(L"DynamicBonesRegionDebug", g_cfg.dynamicBonesRegionDebug, ini);
    g_cfg.dynamicBonesDebugScale = GetFloat(L"DynamicBonesDebugScale", g_cfg.dynamicBonesDebugScale, ini);
    g_cfg.dynamicBonesMaxDisplace = GetFloat(L"DynamicBonesMaxDisplace", g_cfg.dynamicBonesMaxDisplace, ini);
    g_cfg.bangPhysics            = GetFloat(L"BangPhysics",            g_cfg.bangPhysics,            ini);
    g_cfg.dynamicBonesTeleport   = GetFloat(L"DynamicBonesTeleport",   g_cfg.dynamicBonesTeleport,   ini);
    g_cfg.dynamicBonesReportFrames = GetInt(L"DynamicBonesReportFrames", g_cfg.dynamicBonesReportFrames, ini);
    g_cfg.dynamicBonesLogJoints  = GetBool (L"DynamicBonesLogJoints",  g_cfg.dynamicBonesLogJoints,  ini);

    const Config physicsDefaults;
    if (!std::isfinite(g_cfg.dynamicBonesAnchorX)) g_cfg.dynamicBonesAnchorX = physicsDefaults.dynamicBonesAnchorX;
    if (!std::isfinite(g_cfg.dynamicBonesAnchorY)) g_cfg.dynamicBonesAnchorY = physicsDefaults.dynamicBonesAnchorY;
    if (!std::isfinite(g_cfg.dynamicBonesAnchorZ)) g_cfg.dynamicBonesAnchorZ = physicsDefaults.dynamicBonesAnchorZ;
    if (!std::isfinite(g_cfg.dynamicBonesStiffness)) g_cfg.dynamicBonesStiffness = physicsDefaults.dynamicBonesStiffness;
    if (!std::isfinite(g_cfg.dynamicBonesDamping)) g_cfg.dynamicBonesDamping = physicsDefaults.dynamicBonesDamping;
    if (!std::isfinite(g_cfg.dynamicBonesGravity)) g_cfg.dynamicBonesGravity = physicsDefaults.dynamicBonesGravity;
    if (!std::isfinite(g_cfg.dynamicBonesDriveScale)) g_cfg.dynamicBonesDriveScale = physicsDefaults.dynamicBonesDriveScale;
    if (!std::isfinite(g_cfg.dynamicBonesDriveDeadzone)) g_cfg.dynamicBonesDriveDeadzone = physicsDefaults.dynamicBonesDriveDeadzone;
    if (!std::isfinite(g_cfg.dynamicBonesAirGravity)) g_cfg.dynamicBonesAirGravity = physicsDefaults.dynamicBonesAirGravity;
    if (!std::isfinite(g_cfg.dynamicBonesLandImpulse)) g_cfg.dynamicBonesLandImpulse = physicsDefaults.dynamicBonesLandImpulse;
    if (!std::isfinite(g_cfg.dynamicBonesDriveSmoothing)) g_cfg.dynamicBonesDriveSmoothing = physicsDefaults.dynamicBonesDriveSmoothing;
    if (!std::isfinite(g_cfg.dynamicBonesDriveMax)) g_cfg.dynamicBonesDriveMax = physicsDefaults.dynamicBonesDriveMax;
    if (!std::isfinite(g_cfg.dynamicBonesChestStrength)) g_cfg.dynamicBonesChestStrength = physicsDefaults.dynamicBonesChestStrength;
    if (!std::isfinite(g_cfg.dynamicBonesChestTop)) g_cfg.dynamicBonesChestTop = physicsDefaults.dynamicBonesChestTop;
    if (!std::isfinite(g_cfg.dynamicBonesChestBottom)) g_cfg.dynamicBonesChestBottom = physicsDefaults.dynamicBonesChestBottom;
    if (!std::isfinite(g_cfg.dynamicBonesChestDepth)) g_cfg.dynamicBonesChestDepth = physicsDefaults.dynamicBonesChestDepth;
    if (!std::isfinite(g_cfg.dynamicBonesChestWidth)) g_cfg.dynamicBonesChestWidth = physicsDefaults.dynamicBonesChestWidth;
    if (!std::isfinite(g_cfg.dynamicBonesChestBand)) g_cfg.dynamicBonesChestBand = physicsDefaults.dynamicBonesChestBand;
    if (!std::isfinite(g_cfg.dynamicBonesRegionDebug)) g_cfg.dynamicBonesRegionDebug = physicsDefaults.dynamicBonesRegionDebug;
    if (!std::isfinite(g_cfg.dynamicBonesDebugScale)) g_cfg.dynamicBonesDebugScale = physicsDefaults.dynamicBonesDebugScale;
    if (!std::isfinite(g_cfg.dynamicBonesSeparation)) g_cfg.dynamicBonesSeparation = physicsDefaults.dynamicBonesSeparation;
    if (!std::isfinite(g_cfg.dynamicBonesMaxDisplace)) g_cfg.dynamicBonesMaxDisplace = physicsDefaults.dynamicBonesMaxDisplace;
    if (!std::isfinite(g_cfg.dynamicBonesTeleport)) g_cfg.dynamicBonesTeleport = physicsDefaults.dynamicBonesTeleport;
    if (g_cfg.dynamicBonesStiffness <= 0.0f) g_cfg.dynamicBonesStiffness = physicsDefaults.dynamicBonesStiffness;
    if (!std::isfinite(g_cfg.bangPhysics)) g_cfg.bangPhysics = physicsDefaults.bangPhysics;
    g_cfg.bangPhysics = std::fmin(std::fmax(g_cfg.bangPhysics, 0.0f), 200.0f);
    if (g_cfg.dynamicBonesTeleport <= 0.0f) g_cfg.dynamicBonesTeleport = physicsDefaults.dynamicBonesTeleport;
    if (g_cfg.dynamicBonesSeparation <= 0.0f) g_cfg.dynamicBonesSeparation = physicsDefaults.dynamicBonesSeparation;
    if (g_cfg.dynamicBonesDamping < 0.0f) g_cfg.dynamicBonesDamping = physicsDefaults.dynamicBonesDamping;
    if (g_cfg.dynamicBonesMaxDisplace < 0.0f) g_cfg.dynamicBonesMaxDisplace = physicsDefaults.dynamicBonesMaxDisplace;
    if (g_cfg.dynamicBonesDriveMax < 0.0f) g_cfg.dynamicBonesDriveMax = physicsDefaults.dynamicBonesDriveMax;
    if (g_cfg.dynamicBonesChestStrength < 0.0f) g_cfg.dynamicBonesChestStrength = physicsDefaults.dynamicBonesChestStrength;
    if (g_cfg.dynamicBonesTorsoJoint < 0 || g_cfg.dynamicBonesTorsoJoint >= 15) g_cfg.dynamicBonesTorsoJoint = 7;

    LogF("config: chest physics=%s shader=%d apply=%d drive=%d strength=%.2f",
         g_cfg.dynamicBones ? "on" : "off", g_cfg.dynamicBonesShader,
         g_cfg.dynamicBonesApply, g_cfg.dynamicBonesDriveMode,
         g_cfg.dynamicBonesChestStrength);

    // A zero or negative interval would divide by zero in the report path.
    if (g_cfg.dynamicBonesReportFrames < 1) g_cfg.dynamicBonesReportFrames = 900;

    g_liveScale = g_cfg.worldUnitsPerMetre;
    g_liveIpd   = g_cfg.ipdScale;

    if (g_cfg.superSample < 0.25f) g_cfg.superSample = 0.25f;
    if (g_cfg.superSample > 4.0f)  g_cfg.superSample = 4.0f;
    if (g_cfg.worldUnitsPerMetre < 1.0f) g_cfg.worldUnitsPerMetre = 1.0f;

    // Culling budgets. The lower bounds are not taste: a depth or portal budget
    // of zero would silently turn the feature into a no-op that still logs as
    // active, and the upper bounds keep a typo out of the render thread.
    if (g_cfg.cullMaxDepth   < 1)     g_cfg.cullMaxDepth   = 1;
    if (g_cfg.cullMaxDepth   > 64)    g_cfg.cullMaxDepth   = 64;
    if (g_cfg.cullMaxPortals < 64)    g_cfg.cullMaxPortals = 64;
    if (g_cfg.cullMaxPortals > 65536) g_cfg.cullMaxPortals = 65536;
    if (g_cfg.cullFovMarginDegrees < 0.0f)  g_cfg.cullFovMarginDegrees = 0.0f;
    if (g_cfg.cullFovMarginDegrees > 45.0f) g_cfg.cullFovMarginDegrees = 45.0f;
    if (g_cfg.cullFarUnits < 0.0f)          g_cfg.cullFarUnits = 0.0f;

    LogF("config: mode=%s tracking=%s origin=%s units/m=%.1f ss=%.2f "
         "flipProjY=%d flipViewY=%d dup=%d flatHud=%d",
         g_cfg.monoTracking ? "MONO head-tracking" : "stereo",
         g_cfg.positionalTracking ? "rotation+position" : "rotation only",
         g_cfg.seatedOrigin ? "seated" : "standing",
         g_cfg.worldUnitsPerMetre, g_cfg.superSample,
         g_cfg.flipProjectionY, g_cfg.flipViewY,
         g_cfg.duplicateDraws, g_cfg.flatHud);
    LogF("config: culling=%s margin=%.1fdeg depth<=%d portals<=%d far=%.0f "
         "widen=%d objects=%d  sky=%s",
         g_cfg.portalCulling ? "head frustum" : "ENGINE (rooms will vanish)",
         g_cfg.cullFovMarginDegrees, g_cfg.cullMaxDepth, g_cfg.cullMaxPortals,
         g_cfg.cullFarUnits, g_cfg.cullWidenBounds, g_cfg.cullObjects,
         g_cfg.skyAtInfinity ? "infinity" : "ENGINE (finite dome)");
    Log("config: startup camera=third person (always); Y+LT switches first/third person");
    LogF("config: first person joint %d offset (%d,%d,%d), interaction Z %d, "
         "stable VR heading, head translation %s, head %s",
         g_cfg.firstPersonJoint, g_cfg.firstPersonAnchorX,
         g_cfg.firstPersonAnchorY, g_cfg.firstPersonAnchorZ,
         g_cfg.firstPersonInteractionAnchorZ,
         g_cfg.firstPersonHeadTranslation ? "ON" : "off (rotation only)",
         g_cfg.firstPersonHideHead ? "hidden (mesh_bits bit 14)" : "DRAWN");
    LogF("config: first person armed head aim=%s",
         g_cfg.firstPersonHeadAim ? "on" : "OFF");
    LogF("config: first person body-follows-head=%s (dead zone %.0f deg, "
         "%.1f deg/frame), move-with-head=%s",
         g_cfg.firstPersonBodyFollowsHead ? "on" : "OFF",
         g_cfg.firstPersonBodyDeadzoneDegrees,
         g_cfg.firstPersonBodyTurnDegreesPerFrame,
         g_cfg.firstPersonMoveWithHead ? "on (camera-relative controls only)" : "OFF");
    LogF("config: first person roomscale=%s (dead zone %.2f m, neck pivot %.2f m, "
         "direct collision drag; turn %.0f deg/sec)",
         g_cfg.firstPersonRoomscaleMove ? "on" : "OFF",
         g_cfg.firstPersonRoomscaleDeadzoneMetres,
         g_cfg.firstPersonRoomscaleNeckMetres,
         g_cfg.firstPersonTurnDegreesPerSecond);
    if (g_cfg.traceFrames > 0) {
        LogF("config: frame-graph trace armed -- %d frame(s), hotkey vk=0x%02X",
             g_cfg.traceFrames, g_cfg.traceKey);
    }
}

#include "VRMenuSettings.inl"
void SetIndexControllers(bool index) {
    const auto original=vrmenu::ReadSettings();auto values=original;values[0]=index ? 1.f : 0.f;
    std::wstring error;
    if(!vrmenu::SaveSettings(values,original,error)) Log("config: could not save the controller type");
    g_cfg.valveIndexControllers=index;
}

} // namespace tr
