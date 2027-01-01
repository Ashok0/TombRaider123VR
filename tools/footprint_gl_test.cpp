// Draws shoe prints with the real src/BulletDecals.cpp renderer on a hidden
// window: a trail of fading prints on snow beside a box standing on one.
//   footprint_gl_test [out.bmp]     (build: see tools/build_footprint_tests.cmd)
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
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"PrintTest";wc.style=CS_OWNDC;RegisterClassW(&wc);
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
    quad({-2000,0,-1200},{2000,0,-1200},{-2000,0,900},{2000,0,900},.8f);quad({-2000,-1800,900},{2000,-1800,900},{-2000,0,900},{2000,0,900},.45f);
    const float b=70,h=140;quad({-b,-h,-b},{b,-h,-b},{-b,-h,b},{b,-h,b},.8f);quad({-b,-h,-b},{b,-h,-b},{-b,0,-b},{b,0,-b},.7f);
    const char* vs="#version 150\nin vec3 p;in vec3 w;in float s;out vec3 vw;out float vs;uniform mat4 m;void main(){vw=w;vs=s;gl_Position=m*vec4(p,1);}";
    const char* fs="#version 150\nin vec3 vw;in float vs;out vec4 c;void main(){vec3 q=floor((vw+4096.5)/128.0);float k=mod(q.x+q.y+q.z,2.0)*0.02;c=vec4(vec3(vs-k)*vec3(0.97,0.98,1.0),1);}";
    GLuint sp2=gl::CreateProgram();gl::AttachShader(sp2,bulletdecals::Shader(GL_VERTEX_SHADER,vs));gl::AttachShader(sp2,bulletdecals::Shader(GL_FRAGMENT_SHADER,fs));gl::LinkProgram(sp2);
    GLuint a=0,buf=0;gl::GenVertexArrays(1,&a);gl::BindVertexArray(a);gl::GenBuffers(1,&buf);gl::BindBuffer(GL_ARRAY_BUFFER,buf);gl::BufferData(GL_ARRAY_BUFFER,g.size()*4,g.data(),GL_STATIC_DRAW);
    const char* an[]={"p","w","s"};const int as[]={3,3,1};int off=0;for(int i=0;i<3;++i) { const GLint l=gl::GetAttribLocation(sp2,an[i]);gl::EnableVertexAttribArray(l);gl::VertexAttribPointer(l,as[i],GL_FLOAT,GL_FALSE,28,reinterpret_cast<void*>(size_t(off)*4));off+=as[i]; }
    glViewport(0,0,W,H);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDisable(GL_CULL_FACE);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    gl::UseProgram(sp2);gl::UniformMatrix4fv(gl::GetUniformLocation(sp2,"m"),1,GL_FALSE,proj.m);glDrawArrays(GL_TRIANGLES,0,GLsizei(g.size()/7));
    std::vector<uint8_t> before(W*H*4),after(W*H*4);glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,before.data());
    // Prints walking away: fresh in front, nearly gone at the back.
    config.snowFootprintSeconds=100;g_printClock=100;
    const Surface floor{{0,0,0},{0,-1,0}};
    for(int i=0;i<12;++i) { Print p;Surface f=floor;f.point={(i%2 ? 60.f : -60.f)-500,0,-900.f+i*150};MakePrint(f,{0,0,1},i%2==0,0,100-i*8.5,p);g_prints.Add(p); }
    for(int i=0;i<5;++i) { Print p;Surface f=floor;f.point={250.f+i*170,0,-760};MakePrint(f,{std::sin(i*1.25f),0,std::cos(i*1.25f)},i%2==0,0,100,p);g_prints.Add(p); }
    { Print p;Surface f=floor;f.point={0,0,-120};MakePrint(f,{0,0,1},false,0,100,p);g_prints.Add(p); }
    Check(CopyDepth(g_eyesDepth,fbo,W,H),"depth copy");gl::BindFramebuffer(GL_FRAMEBUFFER,fbo);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
    gl::UseProgram(program);gl::BindVertexArray(vao);gl::BindBuffer(GL_ARRAY_BUFFER,vbo);gl::ActiveTexture(GL_TEXTURE0+kUnit);glBindTexture(GL_TEXTURE_2D,g_eyesDepth.tex);gl::Uniform1i(depthUniform,kUnit);
    const float viewport[4]={0,0,float(W),float(H)};Check(DrawDecals(view,nullptr,0,proj,viewport)>0,"decals submitted");
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,after.data());Check(glGetError()==GL_NO_ERROR,"no GL error");
    auto at=[&](const std::vector<uint8_t>& im,Vec3 q) { const Vec3 e=ToView(view,q);const int x=int((proj.m[0]*e.x/-e.z*.5f+.5f)*W),y=int((proj.m[5]*e.y/-e.z*.5f+.5f)*H);return &im[(y*W+x)*4]; };
    auto change=[&](Vec3 q) { float d=0;int n=0;for(int i=-3;i<=3;++i) for(int j=-3;j<=3;++j) { const Vec3 w=q+Vec3{i*6.f,0,j*12.f};d+=std::fabs(float(at(after,w)[1])-at(before,w)[1]);++n; }return d/n; };
    auto middle=[](int i) { return Vec3{(i%2 ? 60.f : -60.f)-500,0,-900.f+i*150+kBootCentre}; };
    std::printf("change per print, newest first:");for(int i=0;i<12;++i) std::printf(" %.1f",change(middle(i)));std::puts("");
    Check(change(middle(0))>12,"a fresh print shows");
    Check(change(middle(0))>change(middle(5))+2 && change(middle(5))>change(middle(10))+2,"older prints are fainter");
    Check(change(middle(11))<4,"the oldest is almost gone");
    auto same=[&](Vec3 q) { auto* o=at(before,q);auto* n=at(after,q);return std::abs(o[0]-n[0])<2 && std::abs(o[1]-n[1])<2 && std::abs(o[2]-n[2])<2; };
    Check(same({0,-140,0}) && same({0,-70,-70}) && same({30,-50,-70}),"what stands on the snow is untouched");
    Check(same({-200,0,-700}) && same({0,-250,900}),"snow without prints is untouched");
    { float low=999;for(int i=-9;i<=9;++i) low=std::min(low,float(at(after,middle(0)+Vec3{i*3.f,0,0})[1]));Check(low>45,"a dent, not a black hole"); }
    if(argc>1) { FILE* out=fopen(argv[1],"wb");BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};ih.biSize=40;ih.biWidth=W;ih.biHeight=H;ih.biPlanes=1;ih.biBitCount=32;fh.bfType=0x4d42;fh.bfOffBits=54;fh.bfSize=54+W*H*4;
        for(size_t i=0;i<after.size();i+=4) std::swap(after[i],after[i+2]);fwrite(&fh,14,1,out);fwrite(&ih,40,1,out);fwrite(after.data(),1,after.size(),out);fclose(out); }
    std::printf("%s: %d/%d shoe print render checks\n",failures?"FAIL":"PASS",checks-failures,checks);ExitProcess(failures?1:0); // skip destructors of parts that are not linked
}
