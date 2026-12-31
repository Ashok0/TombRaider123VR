// Drives the production OpenXR backend against openxr_mock_runtime.cpp with a
// real OpenGL context. No headset, runtime or game is needed.
#include "../src/XrBackend.cpp"
#include "openxr_mock.h"
#include <cstdarg>
#include <string>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")
static std::string logged;
void Log(const char* m) { logged+=m;logged+='\n'; }
void LogF(const char* f,...) { char b[1024];va_list a;va_start(a,f);vsnprintf(b,sizeof(b),f,a);va_end(a);Log(b); }
using namespace tr;using namespace tr::xrb;
static int checks;
static void Check(bool ok,const char* what) { ++checks;if(!ok) { std::printf("FAIL: %s\n%s",what,logged.c_str());std::exit(1); } }
static bool Near(float a,float b,float e=1e-4f) { return std::fabs(a-b)<e; }
static MockControl* mock;
static void Quat(float* p,float x,float y,float z,float degrees,float px,float py,float pz) {
    const float h=degrees*3.14159265f/360,v[7]={x*std::sin(h),y*std::sin(h),z*std::sin(h),std::cos(h),px,py,pz};std::memcpy(p,v,sizeof(v)); }
static void Input(int slot,const char* path,float x,float y=0) { strcpy_s(mock->inputs[slot].path,path);mock->inputs[slot].value[0]=x;mock->inputs[slot].value[1]=y; }
static GLuint Source(int w,int h,GLint format) {
    // Distinct colour per eye and per vertical half.
    std::vector<uint8_t> px(size_t(w)*2*h*4);
    for(int y=0;y<h;++y) for(int x=0;x<w*2;++x) { auto* p=&px[size_t(y*w*2+x)*4];p[0]=x<w ? 200 : 40;p[1]=y<h/2 ? 90 : 170;p[2]=17;p[3]=255; }
    GLuint t=0;glGenTextures(1,&t);glBindTexture(GL_TEXTURE_2D,t);glTexImage2D(GL_TEXTURE_2D,0,format,w*2,h,0,GL_RGBA,GL_UNSIGNED_BYTE,px.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glBindTexture(GL_TEXTURE_2D,0);return t;
}
static void CheckImage(bool flipped,const char* what) {
    for(int eye=0;eye<2;++eye) {
        std::vector<uint8_t> px(size_t(mock->width)*mock->height*4);
        glBindTexture(GL_TEXTURE_2D,mock->submitted[eye]);glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,px.data());glBindTexture(GL_TEXTURE_2D,0);
        for(unsigned y:{0u,mock->height-1}) for(unsigned x:{0u,mock->width-1}) {
            const auto* p=&px[size_t(y*mock->width+x)*4];const bool low=(y==0)!=flipped;
            Check(p[0]==(eye ? 40 : 200) && p[1]==(low ? 90 : 170) && p[2]==17,what);
        }
    }
}
static int Exit(const char* how) {
    // One child process per way the game can go away around a live session.
    char exe[MAX_PATH];GetModuleFileNameA(nullptr,exe,MAX_PATH);std::string line=std::string("\"")+exe+"\" "+how;
    STARTUPINFOA si{sizeof(si)};PROCESS_INFORMATION pi{};
    if(!CreateProcessA(nullptr,line.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) return -1;
    DWORD code=999;if(WaitForSingleObject(pi.hProcess,20000)==WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess,&code);else TerminateProcess(pi.hProcess,998);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return int(code);
}
static BOOL (WINAPI* volatile unhookedDelete)(HGLRC)=nullptr;
static int ExitCase(const std::string& how,HWND window,HDC dc,HGLRC rc) {
    Settings settings{};Frame f{};uint32_t w=0,h=0;
    if(Init(settings,f,w,h)!=Start::Ready) return 2;
    BeginFrame(false,f); // exits usually interrupt a frame
    const int before=mock->sessionsDestroyed;
    if(how=="window") { DestroyWindow(window);if(mock->sessionsDestroyed!=before+1) return 3; }
    else if(how=="context") { wglMakeCurrent(nullptr,nullptr);wglDeleteContext(rc);if(mock->sessionsDestroyed!=before+1) return 4;DestroyWindow(window); }
    else if(how=="late") { wglMakeCurrent(nullptr,nullptr);unhookedDelete(rc);Shutdown();if(mock->sessionsDestroyed!=before || !g_abandoned) return 5; }
    else if(how=="exit") { (void)dc; }
    if(mock->errors) { std::printf("%s: %s\n",how.c_str(),mock->firstError);std::fflush(stdout);return 6; }
    ExitProcess(42);
}
int main(int argc,char** argv) {
    unhookedDelete=reinterpret_cast<BOOL(WINAPI*)(HGLRC)>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"),"wglDeleteContext"));
    if(argc<2) for(const char* how:{"exit","window","context","late"}) { const int code=Exit(how);if(code!=42) std::printf("exit case %s: code %d\n",how,code);Check(code==42,"the game can exit without hanging or misusing the runtime"); }
    HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,16,16,nullptr,nullptr,nullptr,nullptr);HDC dc=GetDC(window);
    PIXELFORMATDESCRIPTOR pf{sizeof(pf),1,PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER,PFD_TYPE_RGBA,32};
    SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf);HGLRC rc=wglCreateContext(dc);Check(wglMakeCurrent(dc,rc)!=0,"OpenGL context");
    HMODULE dll=LoadLibraryW(L"openxr_loader.dll");Check(dll!=nullptr,"mock runtime loads");
    mock=reinterpret_cast<MockControl*(*)()>(GetProcAddress(dll,"MockGet"))();
    const float d=3.14159265f/180;
    Quat(mock->head,0,1,0,30,.1f,.2f,.3f);Quat(mock->localInStage,0,1,0,0,0,1.5f,0);
    // Eyes 64 mm apart along the turned head's own right axis.
    for(int e=0;e<2;++e) { const float side=e ? .032f : -.032f;Quat(mock->eye[e],0,1,0,30,.1f+side*std::cos(30*d),.2f,.3f-side*std::sin(30*d)); }
    const float fov[2][4]={{-54*d,40*d,44*d,-55*d},{-40*d,54*d,44*d,-55*d}};std::memcpy(mock->fov,fov,sizeof(fov));
    mock->handTracked[0]=mock->handTracked[1]=1;

    if(argc>1) return ExitCase(argv[1],window,dc,rc);
    Settings settings{};Frame f{};uint32_t w=0,h=0;
    mock->noOpenGl=1;Check(Init(settings,f,w,h)==Start::Unavailable,"no OpenGL support hands over to OpenVR");mock->noOpenGl=0;
    mock->headsetMissing=1;Check(Init(settings,f,w,h)==Start::Retry,"missing headset is retried");mock->headsetMissing=0;
    settings.superSample=2;
    Check(Init(settings,f,w,h)==Start::Ready && w==100 && h==96,"eye size is scaled and clamped to the runtime limit");
    Shutdown();s.nextRestart=0;g_thread=0;settings.superSample=1;
    mock->noFrameProfile=1;Check(Init(settings,f,w,h)==Start::Ready,"runtimes without the Steam Frame profile still work");Shutdown();s.nextRestart=0;g_thread=0;mock->noFrameProfile=0;
    Check(Init(settings,f,w,h)==Start::Ready && w==64 && h==48,"starts at the recommended size");
    Check(f.headValid && f.eyesValid,"poses available when Init returns");
    Check(Near(f.head.m[0][3],.1f) && Near(f.head.m[1][3],1.7f) && Near(f.head.m[2][3],.3f),"standing head height is measured from the floor");
    // Turned 30 degrees left: forward (-Z) becomes (-sin, 0, -cos).
    Check(Near(-f.head.m[0][2],-std::sin(30*d)) && Near(-f.head.m[2][2],-std::cos(30*d)),"head orientation");
    for(int e=0;e<2;++e) {
        Check(Near(f.eyeToHead[e].m[0][3],e ? .032f : -.032f) && Near(f.eyeToHead[e].m[1][3],0) && Near(f.eyeToHead[e].m[2][3],0) &&
            Near(f.eyeToHead[e].m[0][0],1) && Near(f.eyeToHead[e].m[2][0],0),"eye offset is in head space");
        Check(Near(f.tangents[e][0],std::tan(fov[e][0])) && Near(f.tangents[e][1],std::tan(fov[e][1])) && f.tangents[e][2]<0 &&
            Near(f.tangents[e][2],std::tan(-55*d)) && Near(f.tangents[e][3],std::tan(44*d)),"tangents follow GetProjectionRaw's order and signs");
    }

    for(GLint format:{0x8058,0x8C43}) for(bool flip:{false,true}) for(bool blit:{false,true}) for(bool steal:{false,true}) {
        s.copyImage=!blit && gl.CopyImageSubData;mock->stealContext=steal;
        const GLuint t=Source(64,48,format);glEnable(GL_SCISSOR_TEST);glScissor(0,0,1,1);glEnable(kFramebufferSrgb);glColorMask(0,1,1,1);
        BeginFrame(false,f);Submit(t,64,48,flip);
        GLboolean mask[4];glGetBooleanv(GL_COLOR_WRITEMASK,mask);GLint fbo=-1;glGetIntegerv(kDrawBinding,&fbo);
        Check(wglGetCurrentContext()==rc && glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(kFramebufferSrgb) && !mask[0] && !fbo,"game's OpenGL state survives");
        glDisable(GL_SCISSOR_TEST);glDisable(kFramebufferSrgb);glColorMask(1,1,1,1);
        Check(mock->layers==1,"frame reaches the headset");CheckImage(flip,"each eye gets its own half, upright, with unchanged colours");
        glDeleteTextures(1,&t);
    }
    mock->stealContext=0;
    const GLuint image=Source(64,48,0x8058);
    { const GLuint big=Source(128,96,0x8058);BeginFrame(false,f);Submit(big,128,96,false);CheckImage(false,"a different size is scaled");glDeleteTextures(1,&big); }

    // The raw device pose recovered from a grip that SteamVR would derive from it.
    for(int index=0;index<2;++index) {
        mock->index=index;mock->profileChanged=1;
        for(int hand=0;hand<2;++hand) {
            const float side=hand ? -1.f : 1.f,degrees=index ? 15.392f : 20.6f;
            if(index) continue; // composed Euler angles; exercised for round trip below
            Quat(mock->grip[hand],1,0,0,degrees,.3f+.007f*side,-.4f-.00182941f,-.5f+.1019482f);
        }
        BeginFrame(false,f);
        for(int hand=0;hand<2;++hand) {
            Check(f.handValid[hand],"hand tracked");
            const auto back=Mul(f.hand[hand],GripInRaw(index ? Index : Touch,hand));auto grip=FromPose({{mock->grip[hand][0],mock->grip[hand][1],mock->grip[hand][2],mock->grip[hand][3]},{mock->grip[hand][4],mock->grip[hand][5],mock->grip[hand][6]}});grip.m[1][3]+=1.5f;
            for(int r=0;r<3;++r) for(int k=0;k<4;++k) Check(Near(back.m[r][k],grip.m[r][k]),"raw pose and grip agree");
            if(!index) {
                Check(Near(f.hand[hand].m[0][3],.3f) && Near(f.hand[hand].m[1][3],1.1f) && Near(f.hand[hand].m[2][3],-.5f),"Touch raw origin matches SteamVR");
                Check(Near(f.hand[hand].m[1][2],0) && Near(f.hand[hand].m[2][2],1),"Touch raw orientation matches SteamVR");
            }
        }
        Submit(image,64,48,false);
    }
    mock->index=0;mock->profileChanged=1;
    mock->handTracked[0]=0;BeginFrame(false,f);Check(!f.handValid[0] && f.handValid[1],"one lost controller does not drop the other");Submit(image,64,48,false);mock->handTracked[0]=1;

    Input(0,"/user/hand/left/input/thumbstick",-.5f,.75f);Input(1,"/user/hand/right/input/trigger/value",.6f);Input(2,"/user/hand/left/input/squeeze/value",.4f);
    Input(3,"/user/hand/right/input/a/click",1);Input(4,"/user/hand/left/input/y/click",1);Input(5,"/user/hand/right/input/thumbstick/click",1);
    Hand hands[2];BeginFrame(false,f);ReadHands(hands);Submit(image,64,48,false);
    Check(hands[0].valid && Near(hands[0].stickX,-.5f) && Near(hands[0].stickY,.75f) && Near(hands[0].grip,.4f) && hands[0].upper && !hands[0].lower && !hands[0].stickClick,"left Touch controls");
    Check(hands[1].valid && Near(hands[1].trigger,.6f) && hands[1].lower && !hands[1].upper && hands[1].stickClick && hands[1].stickX==0,"right Touch controls");
    mock->unfocused=1;BeginFrame(false,f);ReadHands(hands);Submit(image,64,48,false);
    Check(!hands[1].lower && !hands[1].valid && hands[0].stickX==0,"runtime menu releases every button");mock->unfocused=0;
    Haptic(1,3999);Check(mock->haptics[1]==1 && mock->haptics[0]==0 && Near(mock->amplitude[1],1),"full-strength pulse on the right hand");
    Haptic(0,700);Check(mock->amplitude[0]>.1f && mock->amplitude[0]<.3f,"soft pulse stays soft");

    // Steam Frame: every button Valve groups, and the grip tilt that differs from Touch.
    mock->index=2;mock->profileChanged=1;for(auto& in:mock->inputs) in={};
    const struct { const char* path;int hand;bool lower,upper,trigger; } frame[]={
        {"/user/hand/right/input/a/click",1,true,false,false},{"/user/hand/right/input/b/click",1,false,true,false},{"/user/hand/right/input/x/click",1,false,true,false},
        {"/user/hand/right/input/y/click",1,false,true,false},{"/user/hand/right/input/bumper/click",1,false,false,true},{"/user/hand/left/input/dpad_down/click",0,true,false,false},
        {"/user/hand/left/input/dpad_left/click",0,false,true,false},{"/user/hand/left/input/dpad_up/click",0,false,true,false},{"/user/hand/left/input/dpad_right/click",0,false,true,false},
        {"/user/hand/left/input/bumper/click",0,false,false,true},{"/user/hand/left/input/trigger/value",0,false,false,true}};
    for(int hand=0;hand<2;++hand) Quat(mock->grip[hand],1,0,0,2.8091f,.3f+(hand ? .003117f : -.003117f),-.4f-.004277f,-.5f+.099501f);
    for(const auto& t:frame) {
        Input(0,t.path,1);BeginFrame(false,f);ReadHands(hands);Submit(image,64,48,false);
        Check(hands[t.hand].lower==t.lower && hands[t.hand].upper==t.upper && (hands[t.hand].trigger==1)==t.trigger && !hands[t.hand].index,t.path);
        Check(!hands[1-t.hand].lower && !hands[1-t.hand].upper && hands[1-t.hand].trigger==0,"and only on its own hand");
    }
    for(int hand=0;hand<2;++hand) Check(Near(f.hand[hand].m[0][3],.3f) && Near(f.hand[hand].m[2][3],-.5f) && Near(f.hand[hand].m[1][2],0),"Frame hands sit and point as under SteamVR");
    logged.clear();LogInput();
    for(const char* text:{"Steam-Frame-extension=1","valve/frame_controller_valve","upper <- /user/hand/left/input/dpad_up/click","Mock headset"}) Check(logged.find(text)!=std::string::npos,"diagnostics name the Frame setup");
    logged.clear();mock->index=3;mock->profileChanged=1;BeginFrame(false,f);Submit(image,64,48,false);LogInput();
    Check(logged.find("example/unknown (not one of ours")!=std::string::npos && logged.find("bound to NOTHING")!=std::string::npos,"an unknown controller is called out");
    mock->index=0;mock->profileChanged=1;for(auto& in:mock->inputs) in={};

    BeginFrame(true,f);Check(Near(f.head.m[1][3],.2f),"seated origin is eye level");Submit(image,64,48,false);
    BeginFrame(false,f);Check(!f.recentered,"no phantom recentre");Submit(image,64,48,false);
    Quat(mock->localInStage,0,1,0,40,.5f,1.4f,0);BeginFrame(false,f);Check(f.recentered && Near(f.head.m[1][3],1.6f),"unannounced recentre is noticed, floor height follows");Submit(image,64,48,false);
    BeginFrame(false,f);Check(!f.recentered,"recentre reported once");Submit(image,64,48,false);
    mock->announceRecenter=1;int seen=0,at=0;for(int i=0;i<6;++i) { BeginFrame(false,f);if(f.recentered) { ++seen;at=i; }Submit(image,64,48,false); }
    Check(seen==1 && at==2,"announced recentre applies once, when it takes effect");

    int before=mock->frames;BeginFrame(false,f);BeginFrame(false,f);Check(mock->frames==before+1 && mock->layers==0,"an unpresented frame is closed empty");Submit(image,64,48,false);
    before=mock->frames;Submit(image,64,48,false);Check(mock->frames==before,"a second submit is ignored");
    mock->hidden=1;BeginFrame(false,f);Submit(image,64,48,false);Check(mock->layers==0 && f.headValid,"hidden frames skip the copy");mock->hidden=0;
    mock->headLost=1;BeginFrame(false,f);Submit(image,64,48,false);Check(!f.headValid && !f.eyesValid && mock->layers==0,"lost head tracking is reported");mock->headLost=0;
    mock->stop=1;BeginFrame(false,f);Check(!f.paced && !f.headValid,"headset taken off");Submit(image,64,48,false);BeginFrame(false,f);
    mock->resume=1;BeginFrame(false,f);Check(f.paced && f.headValid,"headset put back on");Submit(image,64,48,false);
    BeginFrame(false,f);Submit(image,64,48,false);
    mock->loseSession=1;BeginFrame(false,f);Check(!f.headValid,"lost session");BeginFrame(false,f);Check(!f.headValid && !s.session,"reconnect waits");
    s.nextRestart=0;for(int i=0;i<3 && !f.headValid;++i) BeginFrame(false,f);
    Check(f.headValid,"session is recreated");Submit(image,64,48,false);CheckImage(false,"image after reconnect");

    HANDLE thread=CreateThread(nullptr,0,[](void*)->DWORD { Shutdown();return 0; },nullptr,0,nullptr);WaitForSingleObject(thread,INFINITE);CloseHandle(thread);
    Check(s.session!=XR_NULL_HANDLE,"another thread cannot tear the session down");
    Check(g_exitProcess!=nullptr && g_deleteContext!=nullptr,"game exit is observed");
    const int destroyed=mock->sessionsDestroyed;Shutdown();Check(mock->sessionsDestroyed==destroyed+1 && !s.instance,"clean shutdown");
    BeginFrame(false,f);Check(!f.paced && !s.session,"nothing restarts after shutdown");
    if(mock->errors) std::printf("FAIL: runtime saw %d misuse(s), first: %s\n",mock->errors,mock->firstError);
    Check(!mock->errors,"no call order violations");
    std::printf("PASS: %d OpenXR backend checks (direct copy %s)\n",checks,gl.CopyImageSubData ? "available" : "unavailable");
}
