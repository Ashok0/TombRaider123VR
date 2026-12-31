// Included in VRSystem.cpp inside namespace tr. Shared verbatim by both mods.
//
// OpenVR accepts an action manifest only before a session's first event poll,
// so VR Options > Controller Type cannot simply flip a flag: the session is
// reopened in the other mode. The eye textures, recentering and calibration
// belong to the mod and carry over; SteamVR just shows a brief blink.
void VRSystem::SwitchControllers() {
    if(!m_system || !g_shutdownInternal) return;
    const auto now=GetTickCount64();
    if(m_indexTrialUntil) {
        // Never strand the player in a menu their controllers cannot operate.
        if(!m_indexRunning || m_indexSeen) m_indexTrialUntil=0;
        else if(m_input && !m_system->IsInputAvailable()) m_indexTrialUntil=std::max(m_indexTrialUntil,now+5000); // dashboard open
        else if(!m_input || now>=m_indexTrialUntil) {
            m_indexTrialUntil=0;
            Log("vr: no controller answered through the Index bindings; returning to Touch input");
            SetIndexControllers(false);
        }
    }
    const bool index=Cfg().valveIndexControllers;
    if(index==m_indexRunning) return;
    LogF("vr: controller type changed to %s; reopening the OpenVR session",index ? "Valve Index" : "Meta Touch");
    m_gunHaptics.Reset();
    m_input=nullptr;m_indexInput.Reset();m_indexReadError=vr::VRInputError_None;m_controllerProbe={};
    const auto dll=m_dll;
    g_shutdownInternal();
    m_system=nullptr;m_compositor=nullptr;m_compositorPaced=false;
    m_inputHeld=true;m_inputQuietSince=now;m_inputHeldUntil=now+3000;
    m_indexSeen=false;m_indexTrialUntil=index ? now+10000 : 0;
    const uint32_t w=m_eyeW,h=m_eyeH;
    if(Init()) { m_eyeW=w;m_eyeH=h; } // the eye textures already exist at this size
    else { m_poseValid=false;Log("vr: the session did not reopen; retrying"); }
    if(dll) FreeLibrary(dll); // Init took its own reference
}

void VRSystem::ReadControllers(HandState out[2]) const {
    ReadControllerState(out);
    if(m_trace.on) { const HandState seen[2]={out[0],out[1]};m_trace.Observe(seen,GetTickCount64()); }
    const bool valid=out[0].valid || out[1].valid;
    if(m_indexRunning && valid) m_indexSeen=true;
    if(!m_inputHeld) return;
    // The press that changed the setting is still down. Passed on, it would be
    // a fresh press in the new session and change the setting straight back.
    const auto now=GetTickCount64();
    bool busy=!valid;
    for(int i=0;i<2;++i) {
        const auto& h=out[i];
        busy|=h.btnLower || h.btnUpper || h.stickClick || h.trigger>.3f || h.grip>.5f ||
            std::fabs(h.stickX)>.3f || std::fabs(h.stickY)>.3f;
    }
    if(busy) m_inputQuietSince=now;
    if(now-m_inputQuietSince>=250 || (valid && now>=m_inputHeldUntil)) { m_inputHeld=false;return; }
    for(int i=0;i<2;++i) { const bool tracked=out[i].valid;out[i]=HandState();out[i].valid=tracked; }
}
