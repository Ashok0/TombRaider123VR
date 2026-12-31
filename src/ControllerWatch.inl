// Included in VRSystem.cpp inside namespace tr. Shared verbatim by both mods.
// Names the controllers in the log whenever they change, without being asked:
// a tester's log should say what they were holding. (OpenXR's profiles are
// logged by XrBackend as the runtime reports them.)
void VRSystem::WatchControllers() {
    const auto now=GetTickCount64();
    if(Cfg().controllerDiagnostics && !m_autoTrace && (m_controllerPoseValid[0] || m_controllerPoseValid[1])) {
        m_autoTrace=true;
        Log("input-probe: ControllerDiagnostics=1: logging every press until the game closes");
        m_trace.Begin(now,4000);
        LogControllerProbe(true);
    }
    if(!m_system || now-m_identityChecked<1000) return;
    m_identityChecked=now;
    const auto text=[&](vr::TrackedDeviceIndex_t device,vr::ETrackedDeviceProperty property,char (&out)[96]) {
        out[0]=0;m_system->GetStringTrackedDeviceProperty(device,property,out,sizeof(out),nullptr);out[95]=0;
    };
    for(int hand=0;hand<2;++hand) {
        const auto device=m_system->GetTrackedDeviceIndexForControllerRole(hand ? vr::TrackedControllerRole_RightHand : vr::TrackedControllerRole_LeftHand);
        if(device>=vr::k_unMaxTrackedDeviceCount || !m_system->IsTrackedDeviceConnected(device)) continue;
        char type[96],model[96],render[96],profile[96],headset[96],line[384];
        text(device,vr::Prop_ControllerType_String,type);text(device,vr::Prop_ModelNumber_String,model);
        text(device,vr::Prop_RenderModelName_String,render);text(device,vr::Prop_InputProfilePath_String,profile);
        text(vr::k_unTrackedDeviceIndex_Hmd,vr::Prop_ControllerType_String,headset);
        std::snprintf(line,sizeof(line),"type=%s model=%s render-model=%s profile=%s headset-type=%s",type,model,render,profile,headset);
        if(!std::strcmp(line,m_controllerIdentity[hand])) continue;
        std::snprintf(m_controllerIdentity[hand],sizeof(m_controllerIdentity[hand]),"%s",line);
        LogF("vr: %s controller %s; Controller Type setting=%s",hand ? "right" : "left",line,m_indexRunning ? "Valve Index" : "Meta Touch");
        // SteamVR may report a Frame controller to this kind of game as oculus_touch.
        if(std::strstr(line,"frame_controller"))
            LogF("vr: that is a Steam Frame controller%s",m_indexRunning ? "; Meta Touch is the recommended Controller Type for it" : ", played through SteamVR's Touch mapping");
    }
}
