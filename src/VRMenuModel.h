#pragma once
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include "VRMenuSettings.h"
namespace tr::vrmenu {
enum class Action { None,Change,Back };
struct ControllerPage {
    bool open=false,index=false,bright=false,hybrid=false,handHud=true,saveFailed=false;
    int selected=0;
    float bodyForwardCm=0,armLengthPercent=100,parallaxPercent=30,outlinePercent=50,debugMode=0,snapDegrees=0;
    mutable char bodyValue[32]{};
    void Open(bool useIndex,bool brighter=false,bool hybridControls=false,float bodyForward=0,float armLength=100,bool hand=true,float parallax=30,float outline=50,float debug=0,float snap=0) {
        open=true;index=useIndex;bright=brighter;hybrid=hybridControls;handHud=hand;selected=0;saveFailed=false;
        bodyForwardCm=bodyForward;armLengthPercent=armLength;parallaxPercent=parallax;outlinePercent=outline;debugMode=debug;snapDegrees=snap;
    }
    Action Input(uint64_t buttons) {
        if(!open) return Action::None;
        if(buttons&0x200000) { open=false;return Action::Back; }
        // Consume navigation before changes, avoiding an accidental toggle when
        // a direction and Select arrive together. Opposite directions cancel.
        const auto vertical=buttons&0x30000000;
        if(vertical) {
            if(vertical!=0x30000000) {
                selected=(selected+(vertical==0x10000000 ? SettingCount-1 : 1))%SettingCount;
                saveFailed=false;
            }
            return Action::None;
        }
        if((buttons&0xc0000000)==0xc0000000) return Action::None;
        if(buttons&0xc0100000) return Action::Change;
        return Action::None;
    }
    bool Enabled(int row) const { return row==0 ? index : row==1 ? bright : row==5 ? handHud : hybrid; }
    float ChangedValue(uint64_t buttons) const {
        if(selected==9) { // Off, 30, 45; another angle from the INI steps to its neighbour.
            if(buttons&0x100000) return 0.f;
            if(buttons&0x40000000) return snapDegrees<=0 ? 45.f : snapDegrees>45 ? 45.f : snapDegrees>30 ? 30.f : 0.f;
            return snapDegrees<30 ? 30.f : snapDegrees<45 ? 45.f : 0.f;
        }
        if(selected==8) return buttons&0x100000 ? 0.f : float((int(debugMode)+(buttons&0x40000000 ? 2 : 1))%3);
        if(selected==7) return buttons&0x100000 ? 50.f : std::clamp(outlinePercent+(buttons&0x40000000 ? -10.f : 10.f),0.f,200.f);
        if(selected==6) return buttons&0x100000 ? 30.f : std::clamp(parallaxPercent+(buttons&0x40000000 ? -10.f : 10.f),0.f,200.f);
        if(selected==4) return buttons&0x100000 ? 100.f : std::clamp(armLengthPercent+(buttons&0x40000000 ? -1.f : 1.f),80.f,120.f);
        if(selected!=3) return Enabled(selected) ? 0.f : 1.f;
        if(buttons&0x100000) return 0; // Select restores the exact default.
        return std::clamp(bodyForwardCm+(buttons&0x40000000 ? -1.f : 1.f),-20.f,20.f);
    }
    const char* Name(int row) const {
        return row==0 ? "Controller Type" : row==1 ? "Color Scheme" : row==2 ? "Hybrid Modern/Tank Controls" : row==3 ? "Body Position" : row==4 ? "Arm Length" : row==5 ? "Hand HUD" : row==6 ? "Parallax Strength" : row==7 ? "Parallax Outlines" : row==8 ? "Parallax Debug" : "Snap Turn";
    }
    const char* Value(int row=0) const {
        if(row==9) {
            if(snapDegrees<=0) return "Off";
            std::snprintf(bodyValue,sizeof(bodyValue),"%.0f degrees",snapDegrees);return bodyValue;
        }
        if(row==8) return debugMode==1 ? "Surface Types" : debugMode==2 ? "Depth Map" : "Off";
        if(row==7) { std::snprintf(bodyValue,sizeof(bodyValue),"%.0f%%",outlinePercent);return bodyValue; }
        if(row==6) {
            if(parallaxPercent==0) return "Off";
            std::snprintf(bodyValue,sizeof(bodyValue),"%.0f%%",parallaxPercent);return bodyValue;
        }
        if(row==4) { std::snprintf(bodyValue,sizeof(bodyValue),"%.0f%%",armLengthPercent);return bodyValue; }
        if(row==3) {
            if(bodyForwardCm==0) return "Default (0 cm)";
            std::snprintf(bodyValue,sizeof(bodyValue),"%s %.0f cm",bodyForwardCm<0 ? "Back" : "Forward",
                          std::fabs(bodyForwardCm));return bodyValue;
        }
        return row==0 ? (index ? "Valve Index" : "Meta Touch") :
            row==1 ? (bright ? "Brighter" : "Dark") : Enabled(row) ? "On" : "Off";
    }
    const char* Message(bool tr6=false) const {
        if(saveFailed) return "Could not save setting";
        if(selected==9) return tr6 ? "TR1-3 first person only" : "First person only. Off = smooth turning";
        if(selected==8) return tr6 ? "TR1-3 only" : debugMode==1 ? "Red brick Green rock Blue smooth Yellow decal Grey other" :
            debugMode==2 ? "Red detail Green outline Blue cavity; magenta = no map" : "Colour-code parallax surfaces";
        if(selected==7) return tr6 ? "TR1-3 only" : "Grid between bricks/planks. Select: 50%";
        if(selected==6) return tr6 ? "TR1-3 only" : "Inside bricks/planks; 0% = off. Select: 30%";
        if(selected==5) return tr6 ? "TR1-3 only" : "Health on left wrist, ammo on right hand";
        if(selected==4) return tr6 ? "TR4/5 first-person arms only" : "Left/Right: 1%   Select: 100%";
        if(selected==3) return tr6 ? "TR4/5 first-person body only" : "Left/Right: 1 cm   Select: default";
        return selected==0 ? "Applies immediately; the view may blink" : selected==1 ? "Colors apply immediately" :
            tr6 ? "TR4/5 only; TR6 uses native controls" : "Third person only; applies immediately";
    }
};
}
