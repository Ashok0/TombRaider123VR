#include "BulletDecals.h"
#include "BulletDecalMath.h"
#include "GameDll.h"
#include "Config.h"
#include "Engine.h"
#include "StereoMath.h"
#include "GL.h"
#include "VRSystem.h"
#include "StereoRenderer.h"
#include "InlineHook.h"
#include "Log.h"
#include "FirstPerson.h"
#include "SceneCamera.h"
#include "RifleScope.h"
#include <intrin.h>
#include <cstring>

// Bullet holes, ported from the TR4-5 mod. The placement maths
// (BulletDecalMath.h) and the deferred renderer are the same; what differs is
// where the wall hit comes from and how the scene camera is read.
//
// THE WALL HIT. Lara's shots go FireWeapon -> GetTargetOnLOS. When LOS stops at
// room geometry and ObjectOnLOS2 finds no item or static (999), GetTargetOnLOS
// pulls the stop point back by 1/32 of the shot and makes sparks there: TR1 and
// TR2 call Richochet(GAME_VECTOR*), TR3 calls TriggerRicochetSpark(GAME_VECTOR*,
// angle, size). Those functions have other callers (enemy shots, darts, items),
// so only the call that returns into GetTargetOnLOS's wall branch counts.
//
// THE CAMERA. SceneCamera.h: the scene's w2v_matrix as captured right after
// phd_GenerateW2V built it, since later callers (muzzle flash, shadows)
// overwrite the global during the frame.

namespace tr {
namespace bulletdecals {

// stamp, ricochet function, return address of its wall-branch call inside
// GetTargetOnLOS, GetCeiling. PDB rows by name from PDB\; the gold and October
// retail rows matched by function shape and re-checked by
// tools\verify_bullet_decals.py against the installed DLLs.
struct Build { uint32_t stamp,ricochet,wallReturn,getCeiling; };
constexpr Build builds[]={
    {0x6A4B48FF,0x13FF0,0x28F7F,0x0AAD0}, // tomb1 PDB
    {0x6A4B4915,0x1E030,0x4CCF4,0x0F4A0}, // tomb2 PDB
    {0x6A4B490D,0xF7600,0x6AAA5,0x240D0}, // tomb3 PDB
    {0x6A4B7C28,0x14020,0x2911F,0x0AB00}, // tomb1 gold
    {0x6A4B7C3F,0x1E060,0x4CD24,0x0F4B0}, // tomb2 gold
    {0x6A4B7C37,0xF93D0,0x6ADA7,0x24160}, // tomb3 gold
    {0x6AA1567E,0x14280,0x293AF,0x0AD00}, // tomb1 October retail
    {0x6AA15696,0x1DB90,0x4C9C4,0x0EF50}, // tomb2 October retail
    {0x6AA1568D,0xFA0D0,0x6B297,0x24210}, // tomb3 October retail
};
// mov [rsp+8],rbx (Richochet) / mov [rsp+18h],rbx (TriggerRicochetSpark):
// position independent, identical across builds of the same game.
constexpr uint8_t kRicochetPrologue12[]={0x48,0x89,0x5c,0x24,0x08};
constexpr uint8_t kRicochetPrologue3[]={0x48,0x89,0x5c,0x24,0x18};
constexpr uint8_t kCeilingPrologue12[]={0x40,0x53,0x55,0x56,0x41,0x57};
constexpr uint8_t kCeilingPrologue3[]={0x40,0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x55};
constexpr int kCapacity=256;
constexpr int16_t kNoHeight=-32512;
constexpr uint32_t kItemPos=88;   // ITEM_INFO::pos (PHD_3DPOS), x/y/z int32

struct GameVector { int32_t x,y,z;int16_t room,box; };
struct Pending { Vec3 pulled,source;int16_t room; };

hook::InlineHook g_hook;
const Build* g_build=nullptr;
const GameDllLayout* g_dll=nullptr;
uint64_t g_base=0,g_failedBase=0;
uint64_t g_roomArray=0;
Pending g_pending[24];int g_pendingCount=0;
Vec3 g_source{};uint64_t g_sourceTick=0;bool g_sourceValid=false;
DecalRing<kCapacity> g_decals;
uint32_t g_seed=1;int g_validateCursor=0;
bool g_loggedFirst=false,g_loggedDraw=false;

// One signature for both: Richochet reads only the first argument and
// TriggerRicochetSpark the first three; the rest pass through untouched.
using Fn_Ricochet=void (__cdecl*)(GameVector*,int64_t,int64_t,int64_t);
using Fn_Floor=void* (__cdecl*)(int32_t,int32_t,int32_t,int16_t*);
using Fn_Height=int32_t (__cdecl*)(void*,int32_t,int32_t,int32_t);

void __cdecl Detour_Ricochet(GameVector* pos,int64_t a,int64_t b,int64_t c) {
    const uint64_t caller=reinterpret_cast<uint64_t>(_ReturnAddress());
    g_hook.Original<Fn_Ricochet>()(pos,a,b,c);
    if(!pos || !g_build || caller-g_base!=g_build->wallReturn) return;
    if(g_pendingCount>=int(sizeof(g_pending)/sizeof(g_pending[0]))) return;
    Pending p;p.pulled={float(pos->x),float(pos->y),float(pos->z)};p.room=pos->room;
    if(g_sourceValid && GetTickCount64()-g_sourceTick<250) p.source=g_source;
    else {
        // No muzzle recorded (tracked-gun hook unavailable): FireWeapon's own
        // origin, 650 units above Lara's feet.
        auto* item=*reinterpret_cast<uint8_t**>(g_base+g_dll->laraItem);
        if(!item) return;
        const auto* xyz=reinterpret_cast<const int32_t*>(item+kItemPos);
        p.source={float(xyz[0]),float(xyz[1]-650),float(xyz[2])};
    }
    g_pending[g_pendingCount++]=p;
}

bool Solid(Vec3 p,int16_t room,int16_t* outRoom=nullptr) {
    const int32_t x=int32_t(std::lround(p.x)),y=int32_t(std::lround(p.y)),z=int32_t(std::lround(p.z));
    int16_t r=room;
    void* floor=reinterpret_cast<Fn_Floor>(g_base+g_dll->getFloor)(x,y,z,&r);
    if(!floor) return true;
    const int32_t h=reinterpret_cast<Fn_Height>(g_base+g_dll->getHeight)(floor,x,y,z);
    if(h==kNoHeight || y>=h) return true;
    const int32_t c=reinterpret_cast<Fn_Height>(g_base+g_build->getCeiling)(floor,x,y,z);
    if(c==kNoHeight || y<=c) return true;
    if(outRoom) *outRoom=r;
    return false;
}

void Unbind() {
    g_hook.Remove();g_build=nullptr;g_dll=nullptr;g_base=0;
    g_pendingCount=0;g_decals.Clear();g_sourceValid=false;
}

bool BindHook() {
    const auto* dll=GameDllBound();const uint64_t base=GameDllBase();
    const bool want=Cfg().enabled && Cfg().bulletHoles && dll && base &&
        dll->getFloor && dll->getHeight && dll->laraItem && dll->room && dll->w2vMatrix;
    if(g_dll && (!want || dll!=g_dll || base!=g_base)) Unbind();
    if(!want) return false;
    if(g_dll) return true;
    if(base==g_failedBase) return false;
    const Build* build=nullptr;
    for(const auto& b:builds) if(b.stamp==dll->timestamp) build=&b;
    const bool tr3=dll->module[4]==L'3';
    const uint8_t* ricochetPrologue=tr3 ? kRicochetPrologue3 : kRicochetPrologue12;
    const uint8_t* ceilingPrologue=tr3 ? kCeilingPrologue3 : kCeilingPrologue12;
    const size_t ceilingSize=tr3 ? sizeof(kCeilingPrologue3) : sizeof(kCeilingPrologue12);
    const auto* image=reinterpret_cast<const uint8_t*>(base);
    // The wall-hit call must still be a direct call to the ricochet function.
    bool ok=build && std::memcmp(image+build->getCeiling,ceilingPrologue,ceilingSize)==0;
    if(ok) {
        const auto* call=image+build->wallReturn-5;int32_t delta=0;std::memcpy(&delta,call+1,4);
        ok=call[0]==0xe8 && int64_t(build->wallReturn)+delta==int64_t(build->ricochet);
    }
    g_build=build;g_dll=dll;g_base=base;
    if(ok) ok=g_hook.Install(reinterpret_cast<void*>(base+build->ricochet),reinterpret_cast<void*>(&Detour_Ricochet),
        5,ricochetPrologue,5,"BulletHoleRicochet");
    if(!ok) {
        LogF("bulletholes: unsupported %S build 0x%08X; bullet holes disabled",dll->module,dll->timestamp);
        g_build=nullptr;g_dll=nullptr;g_base=0;g_failedBase=base;return false;
    }
    g_roomArray=0;
    LogF("bulletholes: wall-impact hook ready in %S",dll->module);
    return true;
}

void ProcessPending() {
    const float units=LiveWorldUnitsPerMetre();
    const float radius=std::clamp(.035f*units,4.f,64.f);
    for(int i=0;i<g_pendingCount;++i) {
        const auto& p=g_pending[i];
        Surface s{};
        if(!LocateSurface(p.pulled,p.source,[&](Vec3 q){ return Solid(q,p.room); },s)) continue;
        int16_t room=p.room;
        if(Solid(s.point+s.normal*8.f,p.room,&room)) continue;
        g_seed=g_seed*1664525u+1013904223u;
        g_decals.Add(MakeDecal(s,radius,room,g_seed>>8),Cfg().bulletHoleLimit);
        { const float hole[3]={s.point.x,s.point.y,s.point.z};FirstPersonAimCheckHole(hole); }
        if(!g_loggedFirst) {
            g_loggedFirst=true;
            LogF("bulletholes: first hole at (%.0f,%.0f,%.0f) normal (%.2f,%.2f,%.2f) room %d",
                 s.point.x,s.point.y,s.point.z,s.normal.x,s.normal.y,s.normal.z,int(room));
        }
    }
    g_pendingCount=0;
}

void Validate() {
    // A few per frame: opened doors, flipmaps and moved blocks drop holes.
    for(int n=0;n<4 && g_decals.count>0;++n) {
        g_validateCursor%=g_decals.count;
        const auto& d=g_decals.items[g_validateCursor];
        if(!StillAttached(d.surface,[&](Vec3 q){ return Solid(q,d.room); })) g_decals.RemoveAt(g_validateCursor);
        else ++g_validateCursor;
    }
}

// --- rendering -------------------------------------------------------------
//
// Deferred decals. The HD room meshes do not sit exactly on the collision
// surfaces the hole was placed from, so a flat quad floats in front of (or
// sinks behind) the visible wall. Instead each hole is a thin box around the
// collision point; the fragment shader reconstructs the ACTUAL rendered
// surface from the scene depth and paints the hole onto it.
constexpr float kThickness=64.f;        // world units either side of the plane
constexpr GLenum kDepthComponent=0x1902; // GL_DEPTH_COMPONENT
constexpr GLenum kSamplerBinding=0x8919; // GL_SAMPLER_BINDING
constexpr GLenum kCompareMode=0x884C;    // GL_TEXTURE_COMPARE_MODE
constexpr int kUnit=7;
GLuint program=0,vao=0,vbo=0;
GLint projectionUniform=-1,inverseUniform=-1,viewportUniform=-1,depthUniform=-1;
// Scene depth copies: both eyes (double-wide), and the MP5 scope lens.
struct DepthCopy { GLuint tex=0,fbo=0;uint32_t w=0,h=0; } g_eyesDepth,g_lensDepth;
bool failed=false;
void (APIENTRY* BindSampler)(GLuint,GLuint)=nullptr;
struct Vertex { float px,py,pz,cx,cy,cz,ux,uy,uz,vx,vy,vz,nx,ny,nz,seed; };
Vertex g_vertices[kCapacity*18];

GLuint Shader(GLenum kind,const char* source) {
    const auto s=gl::CreateShader(kind);gl::ShaderSource(s,1,&source,nullptr);gl::CompileShader(s);
    GLint ok=0;gl::GetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok) { char info[1024]{};gl::GetShaderInfoLog(s,sizeof(info)-1,nullptr,info);LogF("bulletholes: shader failed: %s",info);gl::DeleteShader(s);return 0; }
    return s;
}
void DeleteDepth(DepthCopy& d) {
    if(d.fbo) gl::DeleteFramebuffers(1,&d.fbo);
    if(d.tex) glDeleteTextures(1,&d.tex);
    d={};
}
void DeleteDepth() { DeleteDepth(g_eyesDepth);DeleteDepth(g_lensDepth); }
void Delete() {
    if(vbo) gl::DeleteBuffers(1,&vbo);
    if(vao) gl::DeleteVertexArrays(1,&vao);
    if(program) gl::DeleteProgram(program);
    vbo=vao=program=0;DeleteDepth();
}
bool Create() {
    if(program) return true;
    if(failed) return false;
    if(!BindSampler) BindSampler=reinterpret_cast<void (APIENTRY*)(GLuint,GLuint)>(wglGetProcAddress("glBindSampler"));
    if(!gl::LoadedShaderApi() || !gl::Uniform4fv || !BindSampler) {
        failed=true;Log("bulletholes: GL entry points missing; renderer unavailable");return false;
    }
    const char* vs="#version 150\n"
        "in vec3 point;in vec3 center;in vec3 axisU;in vec3 axisV;in vec3 axisN;in float seed;\n"
        "flat out vec3 vC;flat out vec3 vU;flat out vec3 vV;flat out vec3 vN;flat out float vSeed;\n"
        "uniform mat4 projection;\n"
        "void main(){vC=center;vU=axisU;vV=axisV;vN=axisN;vSeed=seed;gl_Position=projection*vec4(point,1);}";
    // A procedural hole: a near-black core with a jagged edge, a chipped rim
    // and a soft scorch, all darkening whatever the wall is lit as.
    const char* fs="#version 150\n"
        "flat in vec3 vC;flat in vec3 vU;flat in vec3 vV;flat in vec3 vN;flat in float vSeed;\n"
        "uniform sampler2D sceneDepth;uniform mat4 inverseProjection;uniform vec4 eyeViewport;\n"
        "out vec4 color;\n"
        "void main(){\n"
        " float d=texelFetch(sceneDepth,ivec2(gl_FragCoord.xy),0).r;\n"
        " vec2 ndc=(gl_FragCoord.xy-eyeViewport.xy)/eyeViewport.zw*2.0-1.0;\n"
        " vec4 h=inverseProjection*vec4(ndc,d*2.0-1.0,1.0);vec3 P=h.xyz/h.w;\n"
        // Derivatives before any discard, while all neighbours are live.
        " vec3 sn=cross(dFdx(P),dFdy(P));float sl=length(sn);\n"
        " if(d>=1.0)discard;\n"
        " vec3 rel=P-vC;\n"
        " if(abs(dot(rel,vN))>64.0)discard;\n"
        " if(sl>0.0 && abs(dot(sn/sl,vN))<0.5)discard;\n"
        " vec2 uv=vec2(dot(rel,vU)/dot(vU,vU),dot(rel,vV)/dot(vV,vV));\n"
        " float r=length(uv);if(r>1.0)discard;\n"
        " float a=atan(uv.y,uv.x),s=vSeed*97.0;\n"
        " float jag=0.10*sin(a*5.0+s)+0.06*sin(a*11.0+s*1.7)+0.04*sin(a*23.0+s*2.3);\n"
        " float rr=r*(1.0-jag);\n"
        " float core=1.0-smoothstep(0.20,0.26,rr);\n"
        " float rim=smoothstep(0.22,0.30,rr)*(1.0-smoothstep(0.32,0.44,rr));\n"
        " float scorch=1.0-smoothstep(0.28,1.0,rr+0.12*sin(a*3.0+s*0.5));\n"
        " float alpha=max(core*0.97,max(rim*0.65,scorch*0.5));\n"
        " vec3 c=mix(vec3(0.045,0.04,0.035),vec3(0.008),core);\n"
        " color=vec4(c*alpha,alpha);}";
    const auto vertex=Shader(GL_VERTEX_SHADER,vs),fragment=Shader(GL_FRAGMENT_SHADER,fs);
    GLint ok=0;
    if(vertex && fragment) {
        program=gl::CreateProgram();gl::AttachShader(program,vertex);gl::AttachShader(program,fragment);gl::LinkProgram(program);
        gl::GetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok) { char info[1024]{};gl::GetProgramInfoLog(program,sizeof(info)-1,nullptr,info);LogF("bulletholes: link failed: %s",info); }
    }
    if(vertex) gl::DeleteShader(vertex);
    if(fragment) gl::DeleteShader(fragment);
    if(ok) {
        const char* names[]={"point","center","axisU","axisV","axisN","seed"};
        GLint loc[6];for(int i=0;i<6;++i) loc[i]=gl::GetAttribLocation(program,names[i]);
        projectionUniform=gl::GetUniformLocation(program,"projection");
        inverseUniform=gl::GetUniformLocation(program,"inverseProjection");
        viewportUniform=gl::GetUniformLocation(program,"eyeViewport");
        depthUniform=gl::GetUniformLocation(program,"sceneDepth");
        for(GLint l:loc) ok&=l>=0;
        ok&=projectionUniform>=0 && inverseUniform>=0 && viewportUniform>=0 && depthUniform>=0;
        if(ok) {
            gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);gl::GenBuffers(1,&vbo);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
            gl::BufferData(GL_ARRAY_BUFFER,sizeof(g_vertices),nullptr,GL_STATIC_DRAW);
            const int sizes[6]={3,3,3,3,3,1};int offset=0;
            for(int i=0;i<6;++i) {
                gl::EnableVertexAttribArray(loc[i]);
                gl::VertexAttribPointer(loc[i],sizes[i],GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(size_t(offset)*sizeof(float)));
                offset+=sizes[i];
            }
        }
    }
    if(!ok) { Delete();failed=true;Log("bulletholes: renderer unavailable"); }
    else Log("bulletholes: deferred decal renderer ready");
    return ok!=0;
}
// Copy a target's scene depth so the shader can find the real surface.
bool CopyDepth(DepthCopy& d,GLuint source,uint32_t w,uint32_t h) {
    if(!w || !h) return false;
    if(!d.tex || d.w!=w || d.h!=h) {
        DeleteDepth(d);
        glGenTextures(1,&d.tex);glBindTexture(GL_TEXTURE_2D,d.tex);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,GLsizei(w),GLsizei(h),0,kDepthComponent,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,kCompareMode,GL_NONE);
        gl::GenFramebuffers(1,&d.fbo);gl::BindFramebuffer(GL_FRAMEBUFFER,d.fbo);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,d.tex,0);
        glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
        const GLenum status=gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
        if(status!=GL_FRAMEBUFFER_COMPLETE) {
            LogF("bulletholes: depth copy target incomplete (0x%04X)",status);DeleteDepth(d);failed=true;return false;
        }
        d.w=w;d.h=h;
    }
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER,source);gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,d.fbo);
    glDisable(GL_SCISSOR_TEST);
    gl::BlitFramebuffer(0,0,GLint(w),GLint(h),0,0,GLint(w),GLint(h),GL_DEPTH_BUFFER_BIT,GL_NEAREST);
    return true;
}
Vec3 ToView(const Affine& view,Vec3 p) {
    return {view.r[0][0]*p.x+view.r[0][1]*p.y+view.r[0][2]*p.z+view.r[0][3],
            view.r[1][0]*p.x+view.r[1][1]*p.y+view.r[1][2]*p.z+view.r[1][3],
            view.r[2][0]*p.x+view.r[2][1]*p.y+view.r[2][2]*p.z+view.r[2][3]};
}
Vec3 ToViewDir(const Affine& view,Vec3 p) {
    return {view.r[0][0]*p.x+view.r[0][1]*p.y+view.r[0][2]*p.z,
            view.r[1][0]*p.x+view.r[1][1]*p.y+view.r[1][2]*p.z,
            view.r[2][0]*p.x+view.r[2][1]*p.y+view.r[2][2]*p.z};
}
bool Invert(const float m[16],float out[16]) {
    float inv[16];
    inv[0]=m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4]=-m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8]=m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12]=-m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1]=-m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5]=m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9]=-m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13]=m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2]=m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6]=-m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10]=m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14]=-m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3]=-m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7]=m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11]=-m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15]=m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    const float det=m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
    if(!std::isfinite(det) || std::fabs(det)<1e-20f) return false;
    for(int i=0;i<16;++i) out[i]=inv[i]/det;
    return true;
}
struct State {
    GLint read,draw,viewport[4],scissor[4],program,vao,buffer,depthFunc,src,dst,active,texture,sampler;
    GLboolean scissorOn,depth,blend,cull,depthWrite,mask[4];
    State() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer);
        glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
        glGetIntegerv(GL_BLEND_SRC,&src);glGetIntegerv(GL_BLEND_DST,&dst);
        glGetIntegerv(GL_ACTIVE_TEXTURE,&active);gl::ActiveTexture(GL_TEXTURE0+kUnit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(kSamplerBinding,&sampler);
        gl::ActiveTexture(GLenum(active));
        scissorOn=glIsEnabled(GL_SCISSOR_TEST);depth=glIsEnabled(GL_DEPTH_TEST);blend=glIsEnabled(GL_BLEND);cull=glIsEnabled(GL_CULL_FACE);
    }
    ~State() {
        gl::ActiveTexture(GL_TEXTURE0+kUnit);glBindTexture(GL_TEXTURE_2D,GLuint(texture));
        if(BindSampler) BindSampler(kUnit,GLuint(sampler));
        gl::ActiveTexture(GLenum(active));
        gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,buffer);gl::UseProgram(program);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER,read);gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);
        glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);
        glDepthFunc(depthFunc);glDepthMask(depthWrite);glColorMask(mask[0],mask[1],mask[2],mask[3]);
        glBlendFunc(src,dst);
        Set(GL_SCISSOR_TEST,scissorOn);Set(GL_DEPTH_TEST,depth);Set(GL_BLEND,blend);Set(GL_CULL_FACE,cull);
    }
    static void Set(GLenum key,bool value) { if(value) glEnable(key);else glDisable(key); }
};
bool RoomDrawn(int16_t room,const int16_t* list,int count) {
    if(!list || count<=0 || count>200) return true;
    for(int i=0;i<count;++i) if(list[i]==room) return true;
    return false;
}
// The faces of the decal box that face away from the eye: each covered pixel
// is shaded once, and the eye may be inside the box.
int BackFaces(Vec3 c,Vec3 u,Vec3 v,Vec3 n,const Vertex& tmpl,Vertex* out) {
    const Vec3 axes[3]={u,v,n};int count=0;
    for(int a=0;a<3;++a) for(float sign:{-1.f,1.f}) {
        const Vec3 f=axes[a]*sign,p=axes[(a+1)%3],q=axes[(a+2)%3];
        const Vec3 fc=c+f;
        if(Dot(fc,f)<=0) continue; // front-facing
        const Vec3 corners[4]={fc-p-q,fc+p-q,fc-p+q,fc+p+q};
        const int order[6]={0,1,2,2,1,3};
        for(int k=0;k<6;++k) { Vertex w=tmpl;w.px=corners[order[k]].x;w.py=corners[order[k]].y;w.pz=corners[order[k]].z;out[count++]=w; }
    }
    return count;
}
// Every stored hole in a drawn room, as decal boxes in the given view space.
int BuildVertices(const Affine& view,const int16_t* list,int count) {
    int n=0;
    for(int i=0;i<g_decals.count;++i) {
        const auto& d=g_decals.items[i];
        if(!RoomDrawn(d.room,list,count)) continue;
        Vertex tmpl{};
        const Vec3 c=ToView(view,d.surface.point),u=ToViewDir(view,d.u),v=ToViewDir(view,d.v);
        Vec3 nrm=ToViewDir(view,d.surface.normal);Normalize(nrm);
        if(c.z>2*kThickness) continue; // wholly behind the eye
        tmpl.cx=c.x;tmpl.cy=c.y;tmpl.cz=c.z;tmpl.ux=u.x;tmpl.uy=u.y;tmpl.uz=u.z;
        tmpl.vx=v.x;tmpl.vy=v.y;tmpl.vz=v.z;tmpl.nx=nrm.x;tmpl.ny=nrm.y;tmpl.nz=nrm.z;
        tmpl.seed=float(d.seed%1000u)*.001f;
        n+=BackFaces(c,u,v,nrm*kThickness,tmpl,g_vertices+n);
    }
    return n;
}
bool Submit(int n,const mat4& projection,const float viewport[4]) {
    mat4 inverse{};
    if(!n || !Invert(projection.m,inverse.m)) return false;
    gl::UniformMatrix4fv(projectionUniform,1,GL_FALSE,projection.m);
    gl::UniformMatrix4fv(inverseUniform,1,GL_FALSE,inverse.m);
    gl::Uniform4fv(viewportUniform,1,viewport);
    gl::BufferData(GL_ARRAY_BUFFER,n*sizeof(Vertex),g_vertices,GL_STATIC_DRAW);glDrawArrays(GL_TRIANGLES,0,n);
    return true;
}

unsigned g_lensDraws=0;
void Draw() {
    if(!g_decals.count) return;
    Affine world{};
    if(!SceneCameraView(world) &&
       !SceneViewFromW2V(reinterpret_cast<const int32_t*>(g_base+g_dll->w2vMatrix),world)) return;
    const State saved;
    if(!Create()) return;
    float zn=16,zf=32768;ExtractNearFar(Proj()[1],zn,zf);
    if(Cfg().nearClip>0) zn=Cfg().nearClip;
    if(Cfg().farClip>0) zf=Cfg().farClip;
    const int count=*reinterpret_cast<const int32_t*>(g_base+g_dll->numberDrawRooms);
    const auto* list=reinterpret_cast<const int16_t*>(g_base+g_dll->drawRooms);
    // The MP5 scope lens is its own render of the same scene from the scope
    // camera: capture its depth too, before anything is drawn.
    unsigned lensFbo=0;int lensSize=0;Affine lensDelta{};mat4 lensProjection{};
    const bool lens=RifleScopeDecalTarget(lensFbo,lensSize,lensDelta,zn,zf,lensProjection) &&
        CopyDepth(g_lensDepth,lensFbo,uint32_t(lensSize),uint32_t(lensSize));
    if(!CopyDepth(g_eyesDepth,Stereo().fbo(),Stereo().eyeWidth()*2,Stereo().eyeHeight())) return;
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glEnable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
    gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);
    gl::ActiveTexture(GL_TEXTURE0+kUnit);BindSampler(kUnit,0);
    gl::Uniform1i(depthUniform,kUnit);
    if(lens) {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,lensFbo);glBindTexture(GL_TEXTURE_2D,g_lensDepth.tex);
        glViewport(0,0,lensSize,lensSize);glScissor(0,0,lensSize,lensSize);
        const float viewport[4]={0,0,float(lensSize),float(lensSize)};
        if(Submit(BuildVertices(Mul(lensDelta,world),list,count),lensProjection,viewport) && ++g_lensDraws==1)
            Log("bulletholes: drawn in the MP5 scope lens");
    }
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER,Stereo().fbo());glBindTexture(GL_TEXTURE_2D,g_eyesDepth.tex);
    const float eyeW=float(Stereo().eyeWidth()),eyeH=float(Stereo().eyeHeight());
    // The same head-translation rule the scene's per-eye views use.
    const bool headTranslation=!FirstPersonActive() || Cfg().firstPersonHeadTranslation;
    int drawn=0;
    for(int eye=0;eye<2;++eye) {
        const Eye e=eye ? Eye::Right : Eye::Left;
        const int n=BuildVertices(Mul(VR().EyeView(e,headTranslation),world),list,count);
        if(!n) continue;
        mat4 projection{};VR().EyeProjection(e,zn,zf,projection);
        Stereo().SetEyeViewport(eye);
        const float viewport[4]={eye*eyeW,0,eyeW,eyeH};
        if(Submit(n,projection,viewport)) drawn+=n;
    }
    if(drawn && !g_loggedDraw) {
        g_loggedDraw=true;
        LogF("bulletholes: first composite, %d hole(s), near/far %.1f/%.0f",g_decals.count,zn,zf);
    }
}

} // namespace bulletdecals

void BulletDecalShotSource(int32_t x,int32_t y,int32_t z) {
    bulletdecals::g_source={float(x),float(y),float(z)};
    bulletdecals::g_sourceTick=GetTickCount64();bulletdecals::g_sourceValid=true;
}

void BulletDecalsPresent(bool videoOnScreen) {
    using namespace bulletdecals;
    if(!BindHook()) return;
    // A new level (or a reloaded one) reallocates the room array.
    const uint64_t rooms=*reinterpret_cast<const uint64_t*>(g_base+g_dll->room);
    if(rooms!=g_roomArray || InTitle()) { g_roomArray=rooms;g_decals.Clear();g_pendingCount=0; }
    if(!rooms) return;
    ProcessPending();
    Validate();
    if(!Cfg().duplicateDraws || !Cfg().perEyeView || Cfg().perEyeProjection!=1 ||
       !VR().active() || !VR().poseValid() || !Stereo().valid() ||
       InInventory() || InTitle() || videoOnScreen) return;
    Draw();
}

void BulletDecalsShutdown() {
    using namespace bulletdecals;
    if(wglGetCurrentContext() && gl::Loaded()) Delete();
    failed=false;Unbind();g_failedBase=0;
}

} // namespace tr
