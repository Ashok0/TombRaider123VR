#include "WetDrips.h"
#include "WetLight.h"
#include "Config.h"
#include "Engine.h"
#include "FirstPerson.h"
#include "GameDll.h"
#include "GL.h"
#include "Log.h"
#include "SceneCamera.h"
#include "StereoMath.h"
#include "StereoRenderer.h"
#include "VRSystem.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace tr {
namespace {

// Lara's mesh order: 0 hips, 1-3 left leg, 4-6 right leg, 7 torso,
// 8-10 right arm, 11-13 left arm, 14 head.
constexpr uint32_t kItemRoom=28,kItemPos=88;
// ITEM_INFO::il: the ambient cube and the lights, tomb1/2/3.dll alike.
constexpr uint32_t kItemCube=228,kItemLights=324,kRoomStride=168;
constexpr int kJoints=15;
constexpr int16_t kNoHeight=-32512;
constexpr int kCapacity=384;
constexpr float kGravity=3200.f;   // world units / s^2
constexpr float kMaxLife=1.6f;     // seconds

using Fn_Joint=void (__cdecl*)(uint8_t*,int32_t*,int32_t);
using Fn_Floor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
using Fn_Height=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);

// The limb each joint's drips run down to (-1: drip around the joint itself),
// and how much of Lara that joint stands for.
constexpr int kChild[kJoints]={-1,2,3,-1,5,6,-1,14,9,10,-1,12,13,-1,-1};
constexpr float kReach[kJoints]={1,1,1,1,1,1,1,.45f,1,1,1,1,1,1,1};
constexpr float kWeight[kJoints]={1.3f,1.f,.8f,.5f,1.f,.8f,.5f,1.4f,.6f,.6f,.9f,.6f,.6f,.9f,1.5f};

struct Drop { float x,y,z,vy,floor,age; };
Drop g_drops[kCapacity];
int g_count=0;
float g_wet[kJoints]{},g_spawn[kJoints]{};
bool g_under[kJoints]{};
uint64_t g_lastCounter=0,g_rooms=0;
uint32_t g_seed=0x9E3779B9u;
bool g_loggedFirst=false;
bool g_dryOff=false; // a save was loaded; applied again once play resumes

float Random() { g_seed^=g_seed<<13;g_seed^=g_seed>>17;g_seed^=g_seed<<5;return float(g_seed&0xFFFFFF)/float(0x1000000); }
float Signed() { return Random()*2.f-1.f; }

// ---------------------------------------------------------------------------
// Renderer
// ---------------------------------------------------------------------------
GLuint program=0,vao=0,vbo=0;
GLint uProjection=-1,uTint=-1;
bool failed=false;
struct Vertex { float x,y,z,u,v; };
Vertex g_vertices[kCapacity*6];

GLuint Compile(GLenum kind,const char* source) {
    const GLuint s=gl::CreateShader(kind);gl::ShaderSource(s,1,&source,nullptr);gl::CompileShader(s);
    GLint ok=0;gl::GetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok) { char info[1024]{};gl::GetShaderInfoLog(s,sizeof(info)-1,nullptr,info);LogF("wetdrips: shader failed: %s",info);gl::DeleteShader(s);return 0; }
    return s;
}
void Delete() {
    if(vbo) gl::DeleteBuffers(1,&vbo);
    if(vao) gl::DeleteVertexArrays(1,&vao);
    if(program) gl::DeleteProgram(program);
    vbo=vao=program=0;
}
bool Create() {
    if(program) return true;
    if(failed || !gl::LoadedShaderApi()) return false;
    const char* vs="#version 150\n"
        "in vec3 point;in vec2 coord;out vec2 vCoord;uniform mat4 projection;\n"
        "void main(){vCoord=coord;gl_Position=projection*vec4(point,1);}";
    // x across the streak (-1..1), y along it (0 tail .. 1 head). A bright,
    // round leading bead with a fading tail, premultiplied.
    const char* fs="#version 150\n"
        "in vec2 vCoord;out vec4 color;uniform vec4 tint;\n"
        "void main(){\n"
        " float across=1.0-vCoord.x*vCoord.x;if(across<=0.0)discard;\n"
        " float along=clamp(vCoord.y,0.0,1.0);\n"
        " float a=tint.a*across*mix(.12,1.0,along*along);\n"
        " vec3 c=tint.rgb*(.75+.45*across*along);\n"
        " color=vec4(c*a,a);}";
    const GLuint v=Compile(GL_VERTEX_SHADER,vs),f=v ? Compile(GL_FRAGMENT_SHADER,fs) : 0;
    GLint ok=0;
    if(v && f) {
        program=gl::CreateProgram();gl::AttachShader(program,v);gl::AttachShader(program,f);gl::LinkProgram(program);
        gl::GetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok) { char info[1024]{};gl::GetProgramInfoLog(program,sizeof(info)-1,nullptr,info);LogF("wetdrips: link failed: %s",info); }
    }
    if(v) gl::DeleteShader(v);
    if(f) gl::DeleteShader(f);
    if(ok) {
        const GLint point=gl::GetAttribLocation(program,"point"),coord=gl::GetAttribLocation(program,"coord");
        uProjection=gl::GetUniformLocation(program,"projection");uTint=gl::GetUniformLocation(program,"tint");
        ok=point>=0 && coord>=0 && uProjection>=0 && uTint>=0;
        if(ok) {
            GLint oldVao=0,oldBuffer=0;
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&oldBuffer);
            gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);gl::GenBuffers(1,&vbo);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
            gl::BufferData(GL_ARRAY_BUFFER,sizeof(g_vertices),nullptr,GL_STATIC_DRAW);
            gl::EnableVertexAttribArray(point);gl::VertexAttribPointer(point,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
            gl::EnableVertexAttribArray(coord);
            gl::VertexAttribPointer(coord,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(3*sizeof(float)));
            gl::BindVertexArray(oldVao);gl::BindBuffer(GL_ARRAY_BUFFER,oldBuffer);
        }
    }
    if(!ok) { Delete();failed=true;Log("wetdrips: renderer unavailable"); }
    else Log("wetdrips: drip renderer ready");
    return ok!=0;
}

struct State {
    GLint read,draw,viewport[4],scissor[4],program,vao,buffer,depthFunc,src,dst;
    GLboolean scissorOn,depth,blend,cull,depthWrite,mask[4];
    State() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
        glGetIntegerv(GL_BLEND_SRC,&src);glGetIntegerv(GL_BLEND_DST,&dst);
        scissorOn=glIsEnabled(GL_SCISSOR_TEST);depth=glIsEnabled(GL_DEPTH_TEST);blend=glIsEnabled(GL_BLEND);cull=glIsEnabled(GL_CULL_FACE);
    }
    ~State() {
        gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,buffer);gl::UseProgram(program);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER,read);gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
        glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);
        glDepthFunc(depthFunc);glDepthMask(depthWrite);glColorMask(mask[0],mask[1],mask[2],mask[3]);
        glBlendFunc(src,dst);
        Set(GL_SCISSOR_TEST,scissorOn);Set(GL_DEPTH_TEST,depth);Set(GL_BLEND,blend);Set(GL_CULL_FACE,cull);
    }
    static void Set(GLenum key,bool value) { if(value) glEnable(key);else glDisable(key); }
};

struct V3 { float x,y,z; };
V3 Sub(V3 a,V3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
V3 Add(V3 a,V3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
V3 Scale(V3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
float Dot(V3 a,V3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V3 Cross(V3 a,V3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
float Length(V3 a) { return std::sqrt(Dot(a,a)); }
V3 ToView(const Affine& m,V3 p) {
    return {m.r[0][0]*p.x+m.r[0][1]*p.y+m.r[0][2]*p.z+m.r[0][3],
            m.r[1][0]*p.x+m.r[1][1]*p.y+m.r[1][2]*p.z+m.r[1][3],
            m.r[2][0]*p.x+m.r[2][1]*p.y+m.r[2][2]*p.z+m.r[2][3]};
}

// One camera-facing streak per drop, from its leading bead back along its
// motion. Looking straight down a falling drop collapses the streak, so its
// on-screen length never drops below its width: it reads as a bead instead.
int BuildEye(const Affine& view) {
    int n=0;
    for(int i=0;i<g_count;++i) {
        const Drop& d=g_drops[i];
        const V3 head=ToView(view,{d.x,d.y,d.z});
        if(head.z>-4.f) continue; // at or behind the eye
        const float distance=Length(head);
        const float half=std::max(.9f,distance*.0011f);
        const float streak=std::max(3.f,d.vy*.02f);
        const V3 dir=Scale(head,1.f/distance);
        V3 axis=ToView(view,{d.x,d.y-streak,d.z});axis=Sub(axis,head); // toward the tail
        axis=Sub(axis,Scale(dir,Dot(axis,dir)));
        float length=Length(axis);
        if(length<1e-3f) { axis=Cross(dir,{1,0,0});if(Length(axis)<1e-3f) axis=Cross(dir,{0,1,0});length=0; }
        axis=Scale(axis,1.f/Length(axis));
        length=std::max(length,half*2.f);
        V3 side=Cross(axis,dir);side=Scale(side,half/Length(side));
        const V3 front=Sub(head,Scale(axis,half)),back=Add(head,Scale(axis,length));
        const Vertex a{front.x-side.x,front.y-side.y,front.z-side.z,-1,1},b{front.x+side.x,front.y+side.y,front.z+side.z,1,1},
                     c{back.x+side.x,back.y+side.y,back.z+side.z,1,0},e{back.x-side.x,back.y-side.y,back.z-side.z,-1,0};
        g_vertices[n++]=a;g_vertices[n++]=b;g_vertices[n++]=c;
        g_vertices[n++]=a;g_vertices[n++]=c;g_vertices[n++]=e;
    }
    return n;
}

// What the water on her shows up in, from the lighting the game uses for her.
float LightOnLara(const GameDllLayout& dll,uint64_t base) {
    const auto* item=*reinterpret_cast<const uint8_t* const*>(base+dll.laraItem);
    if(!item) return 1.f;
    const auto* pos=reinterpret_cast<const int32_t*>(item+kItemPos);
    const float at[3]={float(pos[0]),float(pos[1]-512),float(pos[2])}; // where the game measures it
    if(AppFlag(drva::app_off::cfg_flags)&1) // Remastered graphics
        return wetlight::Fade(wetlight::Hd(item+kItemCube,item+kItemLights,4,at));
    const auto* rooms=*reinterpret_cast<const uint8_t* const*>(base+dll.room);
    const int room=*reinterpret_cast<const int16_t*>(item+kItemRoom);
    if(!rooms || room<0) return 1.f;
    return wetlight::Fade(wetlight::Classic(rooms+size_t(room)*kRoomStride,dll.module[4]==L'3',at));
}

void Draw(const GameDllLayout& dll,uint64_t base) {
    if(!g_count) return;
    Affine world{};
    if(!SceneCameraView(world) &&
       !SceneViewFromW2V(reinterpret_cast<const int32_t*>(base+dll.w2vMatrix),world)) return;
    const State saved;
    if(!Create()) return;
    float zn=16,zf=32768;ExtractNearFar(Proj()[1],zn,zf);
    if(Cfg().nearClip>0) zn=Cfg().nearClip;
    if(Cfg().farClip>0) zf=Cfg().farClip;
    gl::BindFramebuffer(GL_FRAMEBUFFER,Stereo().fbo());
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);
    glEnable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
    gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
    const float tint[4]={.78f,.86f,.95f,.6f*LightOnLara(dll,base)};gl::Uniform4fv(uTint,1,tint);
    // The same head-translation rule the scene's per-eye views use.
    const bool headTranslation=!FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    for(int eye=0;eye<2;++eye) {
        const Eye e=eye ? Eye::Right : Eye::Left;
        const int n=BuildEye(Mul(VR().EyeView(e,headTranslation),world));
        if(!n) continue;
        mat4 projection{};VR().EyeProjection(e,zn,zf,projection);
        Stereo().SetEyeViewport(eye);
        gl::UniformMatrix4fv(uProjection,1,GL_FALSE,projection.m);
        gl::BufferData(GL_ARRAY_BUFFER,n*sizeof(Vertex),g_vertices,GL_STATIC_DRAW);
        glDrawArrays(GL_TRIANGLES,0,n);
    }
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------
float FloorBelow(const GameDllLayout& dll,uint64_t base,const V3& p,int16_t room,float fallback) {
    if(!dll.getFloor || !dll.getHeight) return fallback;
    const int32_t x=int32_t(std::lround(p.x)),y=int32_t(std::lround(p.y)),z=int32_t(std::lround(p.z));
    int16_t r=room;
    void* floor=reinterpret_cast<Fn_Floor>(base+dll.getFloor)(x,y,z,&r);
    if(!floor) return fallback;
    const int32_t h=reinterpret_cast<Fn_Height>(base+dll.getHeight)(floor,x,y,z);
    if(h==kNoHeight || h<y-64 || h>y+4096) return fallback;
    return float(h);
}

void Spawn(const V3& at,float floor) {
    if(g_count>=kCapacity || !(floor>at.y+4.f)) return;
    g_drops[g_count++]={at.x,at.y,at.z,40.f+Random()*80.f,floor,0};
}

void Simulate(const GameDllLayout& dll,uint64_t base,float dt) {
    auto* item=*reinterpret_cast<uint8_t**>(base+dll.laraItem);
    if(!item) { g_count=0;return; }
    const int status=LaraWaterStatus();
    const bool swimming=status==1 || status==2;

    // Fall first, so a drop spawned this frame is drawn where it was born.
    for(int i=0;i<g_count;) {
        Drop& d=g_drops[i];
        d.age+=dt;d.vy+=kGravity*dt;d.y+=d.vy*dt;
        if(d.y>=d.floor || d.age>kMaxLife) { d=g_drops[--g_count];continue; }
        ++i;
    }

    const float dry=std::max(1.f,Cfg().wetDripSeconds);
    bool any=false;
    for(int j=0;j<kJoints;++j) {
        // Wading (shallow water, TR3 quicksand) never wets her; only a swim
        // does. Already-wet legs keep drying while she wades.
        g_under[j]=swimming;
        if(g_under[j]) g_wet[j]=1.f;
        else g_wet[j]=std::max(0.f,g_wet[j]-dt/dry);
        any|=g_wet[j]>0 && !g_under[j];
    }
    if(!any || swimming || !Cfg().wetDrips || !dll.getJointAbsPosition) return;

    const auto joint=reinterpret_cast<Fn_Joint>(base+dll.getJointAbsPosition);
    V3 at[kJoints]{};
    for(int j=0;j<kJoints;++j) {
        int32_t p[3]{};joint(item,p,j);at[j]={float(p[0]),float(p[1]),float(p[2])};
    }
    const float feet=float(*reinterpret_cast<const int32_t*>(item+kItemPos+4));
    const int16_t room=*reinterpret_cast<const int16_t*>(item+kItemRoom);

    // First person: the head is the camera, and the arms are drawn from the
    // controllers, so their drips come from the tracked hands instead.
    const bool firstPerson=FirstPersonActive();
    bool tracked[2]{};V3 hand[2]{};
    if(firstPerson) for(int h=0;h<2;++h) {
        float p[3]{};tracked[h]=FirstPersonTrackedHandWorld(h,p);hand[h]={p[0],p[1],p[2]};
    }
    const float rate=3.f*std::clamp(Cfg().wetDripAmount,0.f,4.f);
    for(int j=0;j<kJoints;++j) {
        if(g_wet[j]<=0 || g_under[j]) { g_spawn[j]=0;continue; }
        if(firstPerson && j==14) continue;
        const int side=(j>=8 && j<=10) ? 1 : ((j>=11 && j<=13) ? 0 : -1);
        if(side>=0 && tracked[side] && j!=10 && j!=13) continue;
        g_spawn[j]+=rate*kWeight[j]*g_wet[j]*g_wet[j]*dt;
        while(g_spawn[j]>=1.f) {
            g_spawn[j]-=1.f;
            V3 p=at[j];float radius=20.f;
            if(side>=0 && tracked[side]) { p=hand[side];radius=24.f; }
            else if(kChild[j]>=0) { p=Add(p,Scale(Sub(at[kChild[j]],p),Random()*kReach[j]));radius=11.f; }
            p=Add(p,{Signed()*radius,Signed()*radius*.5f,Signed()*radius});
            Spawn(p,FloorBelow(dll,base,p,room,feet));
        }
    }
    if(!g_loggedFirst && g_count) { g_loggedFirst=true;LogF("wetdrips: first drips (%d live)",g_count); }
}

void Clear() {
    g_count=0;
    std::fill(std::begin(g_wet),std::end(g_wet),0.f);
    std::fill(std::begin(g_spawn),std::end(g_spawn),0.f);
    std::fill(std::begin(g_under),std::end(g_under),false);
}

} // namespace

void WetDripsPresent(bool videoOnScreen) {
    LARGE_INTEGER counter{},frequency{};QueryPerformanceCounter(&counter);QueryPerformanceFrequency(&frequency);
    const float dt=g_lastCounter ? std::clamp(float(double(counter.QuadPart-g_lastCounter)/double(frequency.QuadPart)),0.f,.1f) : 0.f;
    g_lastCounter=counter.QuadPart;
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    if(!Cfg().enabled || !dll || !base || !dll->lara || !dll->laraItem || !dll->room) { g_count=0;return; }
    const uint64_t rooms=*reinterpret_cast<const uint64_t*>(base+dll->room);
    if(rooms!=g_rooms || InTitle() || !rooms) {
        g_rooms=rooms;Clear();
        if(!rooms) return;
    }
    // Paused: nothing falls and nobody dries.
    if(InInventory() || videoOnScreen) return;
    if(g_dryOff) { g_dryOff=false;Clear(); }
    Simulate(*dll,base,dt);
    if(Cfg().monoTracking || !Cfg().duplicateDraws || !Cfg().perEyeView || Cfg().perEyeProjection!=1 ||
       !VR().active() || !VR().poseValid() || !Stereo().valid()) return;
    Draw(*dll,base);
}

bool WetSkinLevels(float out[15]) {
    const float strength=std::clamp(Cfg().wetSkin,0.f,2.f);
    // Under the surface there is no sheen to see.
    const bool underwater=LaraWaterStatus()==1;
    bool any=false;
    for(int j=0;j<15;++j) {
        // Ease out: she stays glossy for a while, then dulls as she dries.
        const float w=underwater ? 0.f : std::clamp(g_wet[j],0.f,1.f);
        out[j]=strength*w*(2.f-w);any|=out[j]>0;
    }
    return any;
}

void WetDripsReset() {
    Clear();g_dryOff=true;
    Log("wetdrips: save loaded, Lara starts dry");
}

void WetDripsShutdown() {
    if(wglGetCurrentContext() && gl::Loaded()) Delete();
    failed=false;g_count=0;g_rooms=0;g_lastCounter=0;
}

} // namespace tr
