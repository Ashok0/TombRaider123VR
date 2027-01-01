// Draws blood and a bullet hole with the real src/BulletDecals.cpp renderer on
// a hidden window: a floor, a wall and a box standing in the pool. Checks that
// the surfaces are stained, the box is not, and GL reports no error.
//   blood_gl_test [out.bmp]     (build: see tools/build_blood_gl_test.cmd)
#include "../src/BulletDecals.cpp"
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <vector>
namespace tr { Config config;const Config& Cfg() { return config; } }
void Log(const char* s) { std::puts(s); }
void LogF(const char* f,...) { va_list a;va_start(a,f);std::vprintf(f,a);va_end(a);std::puts(""); }
using namespace tr;using namespace tr::bulletdecals;
static int checks=0,failures=0;
static void Check(bool ok,const char* why) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",why); } }
static const int W=1280,H=800;
int main(int argc,char** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"BloodTest";wc.style=CS_OWNDC;RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPED,0,0,64,64,nullptr,nullptr,wc.hInstance,nullptr);
    HDC dc=GetDC(window);PIXELFORMATDESCRIPTOR pf{};pf.nSize=sizeof(pf);pf.nVersion=1;pf.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;pf.cColorBits=32;pf.cDepthBits=24;
    SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf);HGLRC legacy=wglCreateContext(dc);wglMakeCurrent(dc,legacy);
    auto create=reinterpret_cast<HGLRC(WINAPI*)(HDC,HGLRC,const int*)>(wglGetProcAddress("wglCreateContextAttribsARB"));
    const int attributes[]={0x2091,3,0x2092,2,0x9126,1,0};HGLRC core=create ? create(dc,nullptr,attributes) : nullptr;
    Check(core && wglMakeCurrent(dc,core) && gl::Load(),"core GL");
    GLuint color=0,depth=0,fbo=0;
    glGenTextures(1,&color);glBindTexture(GL_TEXTURE_2D,color);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,W,H,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glGenTextures(1,&depth);glBindTexture(GL_TEXTURE_2D,depth);glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,W,H,0,0x1902,GL_UNSIGNED_INT,nullptr);
    gl::GenFramebuffers(1,&fbo);gl::BindFramebuffer(GL_FRAMEBUFFER,fbo);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);gl::FramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth,0);
    Check(gl::CheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"scene target");
    Check(Create(),"decal program compiles and links");
    // World: TR units, Y down. Camera 700 up, 1300 back, looking 25 degrees down.
    const float p=.44f,cp=std::cos(p),sp=std::sin(p);Affine view{};const Vec3 cam{0,-750,-1300};
    const float R[3][3]={{1,0,0},{0,-cp,sp},{0,-sp,-cp}};
    for(int i=0;i<3;++i) { for(int j=0;j<3;++j) view.r[i][j]=R[i][j];view.r[i][3]=-(R[i][0]*cam.x+R[i][1]*cam.y+R[i][2]*cam.z); }
    const float zn=16,zf=32768,f=1.3f;mat4 proj{};proj.m[0]=f*H/W;proj.m[5]=f;proj.m[10]=-(zf+zn)/(zf-zn);proj.m[11]=-1;proj.m[14]=-2*zf*zn/(zf-zn);
    // Scene geometry in view space.
    std::vector<float> g;auto quad=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 d,float shade) { for(Vec3 q:{a,b,c,c,b,d}) { const Vec3 e=ToView(view,q);for(float x:{e.x,e.y,e.z,q.x,q.y,q.z,shade}) g.push_back(x); } };
    quad({-2000,0,-1200},{2000,0,-1200},{-2000,0,900},{2000,0,900},.55f);quad({-2000,-1800,900},{2000,-1800,900},{-2000,0,900},{2000,0,900},.45f);
    const float b=70,h=140;quad({-b,-h,-b},{b,-h,-b},{-b,-h,b},{b,-h,b},.8f);quad({-b,-h,-b},{b,-h,-b},{-b,0,-b},{b,0,-b},.7f);
    const char* vs="#version 150\nin vec3 p;in vec3 w;in float s;out vec3 vw;out float vs;uniform mat4 m;void main(){vw=w;vs=s;gl_Position=m*vec4(p,1);}";
    const char* fs="#version 150\nin vec3 vw;in float vs;out vec4 c;void main(){vec3 q=floor((vw+4096.5)/128.0);float k=mod(q.x+q.y+q.z,2.0)*0.06;c=vec4(vec3(vs-k)*vec3(1.0,0.95,0.85),1);}";
    GLuint sp2=gl::CreateProgram();gl::AttachShader(sp2,bulletdecals::Shader(GL_VERTEX_SHADER,vs));gl::AttachShader(sp2,bulletdecals::Shader(GL_FRAGMENT_SHADER,fs));gl::LinkProgram(sp2);
    GLuint a=0,buf=0;gl::GenVertexArrays(1,&a);gl::BindVertexArray(a);gl::GenBuffers(1,&buf);gl::BindBuffer(GL_ARRAY_BUFFER,buf);gl::BufferData(GL_ARRAY_BUFFER,g.size()*4,g.data(),GL_STATIC_DRAW);
    const char* an[]={"p","w","s"};const int as[]={3,3,1};int off=0;for(int i=0;i<3;++i) { const GLint l=gl::GetAttribLocation(sp2,an[i]);gl::EnableVertexAttribArray(l);gl::VertexAttribPointer(l,as[i],GL_FLOAT,GL_FALSE,28,reinterpret_cast<void*>(size_t(off)*4));off+=as[i]; }
    glViewport(0,0,W,H);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDisable(GL_CULL_FACE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    gl::UseProgram(sp2);gl::UniformMatrix4fv(gl::GetUniformLocation(sp2,"m"),1,GL_FALSE,proj.m);glDrawArrays(GL_TRIANGLES,0,GLsizei(g.size()/7));
    std::vector<uint8_t> before(W*H*4),after(W*H*4);glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,before.data());
    // Stains, placed by the real maths.
    auto solid=[](Vec3 q){ return q.y>=0 || q.z>=900 || q.y<-1800; };Surface s;
    auto add=[&](Vec3 from,Vec3 dir,float radius,Stain k,uint32_t seed) { Check(LocateAlong(from,dir,2048,solid,s),"surface found");Decal d=MakeDecal(s,radius,0,seed);d.stain=k;if(k==kPool) d.born=GetTickCount64()-60000;
        if(k==kHole) g_decals.Add(d,64);else g_blood.Add(d,64); };
    add({0,-64,0},{0,1,0},230,kPool,1234);
    for(int i=0;i<6;++i) add({-700.f+i*110,-300,-350.f+(i%3)*140},{0,1,0},25.f+i*9,kFloorStain,i*7919+13);
    for(int i=0;i<6;++i) add({-620.f+i*260,-420.f-(i%2)*190,300},{0,0,1},45.f+i*9,kWallStain,i*104729+77);
    add({900,-500,300},{0,0,1},18,kHole,99);
    Check(CopyDepth(g_eyesDepth,fbo,W,H),"depth copy");gl::BindFramebuffer(GL_FRAMEBUFFER,fbo);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
    gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);gl::ActiveTexture(GL_TEXTURE0+kUnit);glBindTexture(GL_TEXTURE_2D,g_eyesDepth.tex);gl::Uniform1i(depthUniform,kUnit);
    const float viewport[4]={0,0,float(W),float(H)};Check(DrawDecals(view,nullptr,0,proj,viewport)>0,"decals submitted");
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,after.data());Check(glGetError()==GL_NO_ERROR,"no GL error");
    auto at=[&](const std::vector<uint8_t>& im,Vec3 q) { const Vec3 e=ToView(view,q);const int x=int((proj.m[0]*e.x/-e.z*.5f+.5f)*W),y=int((proj.m[5]*e.y/-e.z*.5f+.5f)*H);return &im[(y*W+x)*4]; };
    auto red=[&](Vec3 q) { auto* o=at(before,q);auto* n=at(after,q);return n[0]<o[0] && n[1]<o[1]/3 && n[0]>n[1]*2; };
    auto same=[&](Vec3 q) { auto* o=at(before,q);auto* n=at(after,q);return o[0]==n[0] && o[1]==n[1] && o[2]==n[2]; };
    Check(red({110,0,-60}) && red({0,0,-110}),"the floor around the box is stained");
    Check(same({0,-140,0}) && same({0,-70,-70}) && same({30,-40,-70}),"the box standing in the pool is clean");
    Check(same({600,0,-600}) && same({0,-250,900}),"clean surfaces are untouched");
    Check(red({-620,-420,900}),"the wall is stained");
    { auto* n=at(after,{900,-500,900});Check(n[0]<20 && n[1]<20,"the bullet hole is still black"); }
    if(argc>1) { FILE* out=fopen(argv[1],"wb");BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};ih.biSize=40;ih.biWidth=W;ih.biHeight=H;ih.biPlanes=1;ih.biBitCount=32;fh.bfType=0x4d42;fh.bfOffBits=54;fh.bfSize=54+W*H*4;
        for(size_t i=0;i<after.size();i+=4) std::swap(after[i],after[i+2]);fwrite(&fh,14,1,out);fwrite(&ih,40,1,out);fwrite(after.data(),1,after.size(),out);fclose(out); }
    std::printf("%s: %d/%d blood render checks\n",failures?"FAIL":"PASS",checks-failures,checks);ExitProcess(failures?1:0); // skip destructors of parts that are not linked
}
