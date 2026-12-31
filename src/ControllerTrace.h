// What the game actually receives from each hand, for F7 captures and
// ControllerDiagnostics=1. Observes only. Shared verbatim by both mods.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "Log.h"

namespace tr {
struct ControllerTrace {
    enum { Lower,Upper,StickClick,Trigger,Grip,Stick,Count };
    static const char* Name(int hand,int i) {
        static const char* names[2][Count]={{"lower button (Touch X / Index A / Frame dpad-down)","upper button (Touch Y / Index B / Frame dpad-left/up/right)","stick click","trigger","grip","stick"},
            {"lower button (A)","upper button (B; Frame also X/Y)","stick click","trigger","grip","stick"}};
        return names[hand][i];
    }
    bool on=false;
    uint64_t started=0,polls=0,raw[2]{};
    int lines=0,limit=0;
    unsigned now_[2]{},seen[2]{};
    bool valid[2]{},everValid[2]{};
    float peakTrigger[2]{},peakGrip[2]{},peakStick[2]{};

    void Begin(uint64_t now,int maximum) { *this={};on=true;started=now;limit=maximum; }
    template<class Hand> void Observe(const Hand (&hands)[2],uint64_t now) {
        if(!on) return;
        ++polls;
        const auto ms=static_cast<unsigned long long>(now-started);
        for(int h=0;h<2;++h) {
            const auto& c=hands[h];const char* side=h ? "right" : "left";
            const float stick=std::max(std::fabs(c.stickX),std::fabs(c.stickY));
            peakTrigger[h]=std::max(peakTrigger[h],c.trigger);peakGrip[h]=std::max(peakGrip[h],c.grip);peakStick[h]=std::max(peakStick[h],stick);
            if(c.valid!=valid[h] && Room()) LogF("input-trace: +%llums %s hand %s",ms,side,c.valid ? "connected" : "gone (asleep, untracked, or a system menu is open)");
            valid[h]=c.valid;everValid[h]|=c.valid;
            const auto held=[&](int i,float v) { return v>(now_[h]>>i&1 ? .4f : .6f); }; // no chatter at the edge
            unsigned mask=(c.btnLower ? 1u<<Lower : 0)|(c.btnUpper ? 1u<<Upper : 0)|(c.stickClick ? 1u<<StickClick : 0)|
                (held(Trigger,c.trigger) ? 1u<<Trigger : 0)|(held(Grip,c.grip) ? 1u<<Grip : 0)|(held(Stick,stick) ? 1u<<Stick : 0);
            for(int i=0;i<Count;++i) if((mask^now_[h])>>i&1 && Room())
                LogF("input-trace: +%llums %s %s %s  stick=%.2f,%.2f trigger=%.2f grip=%.2f raw=%llx",ms,side,Name(h,i),
                    mask>>i&1 ? "PRESSED" : "released",c.stickX,c.stickY,c.trigger,c.grip,static_cast<unsigned long long>(c.rawPressed));
            // A raw bit without a game button is a physical control we do not map.
            if(mask==now_[h] && c.rawPressed!=raw[h] && Room())
                LogF("input-trace: +%llums %s raw buttons changed %llx -> %llx (no game button changed)",ms,side,
                    static_cast<unsigned long long>(raw[h]),static_cast<unsigned long long>(c.rawPressed));
            raw[h]=c.rawPressed;now_[h]=mask;seen[h]|=mask;
        }
    }
    void Summary() {
        if(!on) return;
        on=false;
        LogF("input-trace: SUMMARY polls=%llu%s",static_cast<unsigned long long>(polls),
            polls ? "" : " - the game never asked for input; check GamepadEnabled=1");
        for(int h=0;h<2 && polls;++h) {
            LogF("input-trace: %s connected=%d peaks: stick=%.2f trigger=%.2f grip=%.2f",h ? "right" : "left",everValid[h],peakStick[h],peakTrigger[h],peakGrip[h]);
            for(int i=0;i<Count;++i) if(!(seen[h]>>i&1)) LogF("input-trace: %s %s was NEVER received",h ? "right" : "left",Name(h,i));
        }
    }
private:
    bool Room() {
        if(lines>=limit) return false;
        if(++lines==limit) Log("input-trace: line limit reached; later presses only count in the summary");
        return true;
    }
};
}
