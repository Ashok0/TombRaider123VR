// Links the wet look (src/WetSkinShader.h) into every character shader of the
// real game executable and renders one of them: dry, wet without the darkness
// fade, and wet as shipped, in daylight, dim light and the dark.
//   wet_skin_gl_test game.exe [out.bmp]
#include "../src/GL.h"
#include "../src/WetSkinShader.h"
#include "../src/WetLight.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdarg>
void Log(const char*) {} void LogF(const char*,...) {}
static int checks=0,failures=0;
static void Check(bool ok,const char* why) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",why); } }
static GLuint Shader(GLenum kind,const std::string& text) {
    const char* p=text.c_str();GLuint s=gl::CreateShader(kind);gl::ShaderSource(s,1,&p,nullptr);gl::CompileShader(s);GLint ok=0;gl::GetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok) { char log[900]{};gl::GetShaderInfoLog(s,899,nullptr,log);std::printf("%s\n",log); } return ok ? s : 0;
}
static GLuint Link(const std::string& v,const std::string& f) {
    const GLuint a=Shader(GL_VERTEX_SHADER,v),b=Shader(GL_FRAGMENT_SHADER,f);if(!a || !b) return 0;
    GLuint p=gl::CreateProgram();gl::AttachShader(p,a);gl::AttachShader(p,b);gl::LinkProgram(p);GLint ok=0;gl::GetProgramiv(p,GL_LINK_STATUS,&ok);return ok ? p : 0;
}
// A ball in view space (y down, camera at the origin) feeding exactly the inputs the fragment shader declares.
static std::string BallVertex(const std::string& f) {
    std::string out="#version 150\n",set;const size_t end=f.find("void main()");
    for(size_t at=f.find("in ");at<end;at=f.find("in ",at+3)) {
        if(at && !std::strchr("\n\t ;",f[at-1])) continue;
        char type[16]{},name[32]{};if(std::sscanf(f.c_str()+at,"in %15[a-z0-9] %31[A-Za-z0-9];",type,name)!=2 || name[0]!='v') continue;
        out+=std::string("out ")+type+" "+name+";\n";const std::string n=name,t=type;
        set+=n=="vNormal" ? "vNormal=vec3(p,-sqrt(max(0.0,1.0-dot(p,p))));" : n=="vPos" ? "vPos=vec3(0,0,600)+vec3(p,-sqrt(max(0.0,1.0-dot(p,p))))*100.0;" :
            n=="vFog" ? "vFog=1.0;" : n=="vWetSkin" ? "vWetSkin=wetness.x;" : n+"="+t+(n=="vLayer" ? "(0.0);" : "(1.0);");
    }
    return out+"uniform vec4 wetness;void main(){vec2 c=vec2(gl_VertexID%97,gl_VertexID/97)/96.0*2.0-1.0;float m=max(abs(c.x),abs(c.y)),r=length(c);vec2 p=r>0.0 ? c*m/r*0.999 : c;"+set+"gl_Position=vec4(p.x*.95,-p.y*.95,0,1);}";
}
int main(int argc,char** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    std::ifstream in(argv[1],std::ios::binary);const std::string exe((std::istreambuf_iterator<char>(in)),{});Check(!exe.empty(),"game executable read");
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"WetTest";wc.style=CS_OWNDC;RegisterClassW(&wc);
    HDC dc=GetDC(CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPED,0,0,64,64,nullptr,nullptr,wc.hInstance,nullptr));PIXELFORMATDESCRIPTOR pf{};pf.nSize=sizeof(pf);pf.nVersion=1;pf.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;pf.cColorBits=32;
    SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf);wglMakeCurrent(dc,wglCreateContext(dc));
    auto create=reinterpret_cast<HGLRC(WINAPI*)(HDC,HGLRC,const int*)>(wglGetProcAddress("wglCreateContextAttribsARB"));const int attributes[]={0x2091,3,0x2092,2,0x9126,1,0};
    Check(create && wglMakeCurrent(dc,create(dc,nullptr,attributes)) && gl::Load() && gl::LoadedShaderApi(),"core GL");
    std::set<std::string> vs,fs;
    for(size_t at=exe.find("#version");at!=std::string::npos;at=exe.find("#version",at+8)) { std::string s(exe.c_str()+at);
        if(s.find("gl_Position")!=std::string::npos) vs.insert(s);else if(s.find("fragColor")!=std::string::npos) fs.insert(s); }
    int linked=0;std::string body;
    for(const auto& f:fs) { bool matched=false;
        for(const auto& v:vs) { std::string pv=v,pf2=f;if(!tr::wetskin::Patch(pv,pf2)) continue;
            matched=true;if(!Link(v,f)) continue; // not a pair the game uses
            Check(Link(pv,pf2)!=0,"a patched game shader pair links");++linked; }
        if(matched && (body.empty() || f.size()<body.size())) body=f; }
    std::printf("%d patched shader pairs link\n",linked);Check(linked>0 && !body.empty(),"the game has body shaders to patch");
    std::string v=*std::find_if(vs.begin(),vs.end(),[](const std::string& s){ std::string a=s;std::string b;return s.find("vec4 j = aLight;")!=std::string::npos && s.find("index[3]")==std::string::npos; }),shipped=body;
    Check(tr::wetskin::Patch(v,shipped),"patch applies");std::string old=shipped;const auto fade=old.rfind(" * wetLit;");Check(fade!=std::string::npos,"fade found");old.replace(fade,10,";");
    std::string meter=shipped;meter.insert(meter.find("fragColor = d;"),"d = vec4(wetMeter,wetMeter,wetMeter,1.0);\n    ");
    meter.insert(meter.find("void main()"),"float wetMeter = 0.0;\n");meter.insert(meter.find("d.rgb += wetAdd"),"wetMeter = wetLit;\n        ");
    const GLuint programs[3]={Link(BallVertex(old),old),Link(BallVertex(shipped),shipped),Link(BallVertex(meter),meter)};Check(programs[0] && programs[1] && programs[2],"ball programs link");
    const int N=200;GLuint color=0,fbo=0,vao=0,tex[2]{};
    glGenTextures(1,&color);glBindTexture(GL_TEXTURE_2D,color);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,N*3,N*3,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    gl::GenFramebuffers(1,&fbo);gl::BindFramebuffer(GL_FRAMEBUFFER,fbo);gl::FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);gl::GenVertexArrays(1,&vao);gl::BindVertexArray(vao);
    using TexImage3D=void(APIENTRY*)(GLenum,GLint,GLint,GLsizei,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*);const auto image3=reinterpret_cast<TexImage3D>(wglGetProcAddress("glTexImage3D"));
    const float skin[4]={.62f,.45f,.36f,1},lit=1;glGenTextures(2,tex);
    for(int i=0;i<2;++i) { gl::ActiveTexture(GL_TEXTURE0+i);glBindTexture(0x8C1A,tex[i]);std::vector<float> ones(6,lit);
        if(i) image3(0x8C1A,0,0x81A6,1,1,6,0,0x1902,GL_FLOAT,ones.data());else image3(0x8C1A,0,0x8814,1,1,1,0,GL_RGBA,GL_FLOAT,skin);
        glTexParameteri(0x8C1A,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(0x8C1A,GL_TEXTURE_MAG_FILTER,GL_NEAREST);if(i) { glTexParameteri(0x8C1A,0x884C,0x884E);glTexParameteri(0x8C1A,0x884D,0x0203); } }
    std::vector<unsigned> index;for(unsigned y=0;y<96;++y) for(unsigned x=0;x<96;++x) { const unsigned a=y*97+x;for(unsigned q:{a,a+1,a+97,a+97,a+1,a+98}) index.push_back(q); }
    GLuint ebo=0;gl::GenBuffers(1,&ebo);gl::BindBuffer(0x8893,ebo);gl::BufferData(0x8893,index.size()*4,index.data(),GL_STATIC_DRAW);
    glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glViewport(0,0,N*3,N*3);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
    struct Scene { float ambient,sun,lamp,far_; } scenes[3]={{.34f,.8f,0,1},{.10f,0,1.2f,420},{.035f,0,1.5f,1100}};
    float drips[3]{};
    const auto draw=[&](int row,int col,bool meterPass) {
        const GLuint p=programs[meterPass ? 2 : col==2];gl::UseProgram(p);const auto& s=scenes[row];
        const auto set=[&](const char* name,std::vector<float> value) { const GLint at=gl::GetUniformLocation(p,name);if(at>=0) gl::Uniform4fv(at,GLsizei(value.size()/4),value.data()); };
        std::vector<float> amb;for(float k:{1.f,1.f,.6f,1.4f,1.f,1.f}) for(float c:{1.f,1.f,1.1f,0.f}) amb.push_back(s.ambient*k*c);
        std::vector<float> pos(16,0.f),light(16,0.f);pos[0]=-.5f;pos[1]=-.7f;pos[2]=-.5f;light[0]=light[1]=light[2]=s.sun;
        const float away=s.far_;pos[4]=.55f*away;pos[5]=-.6f*away;pos[6]=600-.58f*away;pos[7]=1;light[4]=s.lamp;light[5]=s.lamp*.85f;light[6]=s.lamp*.6f;
        set("uAmbient",amb);set("uLightPos",pos);set("uLightCol",light);set("uParams",{1,1,1,2});set("uFogPlane",{1,1,1,1});set("uBrightness",{1,1,1,1});set("uColor",{1,1,1,1});
        { // the same lighting as the game stores it on her item, for the drips
            std::vector<uint8_t> item(96+8*40,0);std::memcpy(item.data(),amb.data(),96);const float at[3]={0,0,500}; // the front of the ball
            for(int i=0;i<4;++i) { std::memcpy(&item[96+i*40+8],&pos[i*4],16);std::memcpy(&item[96+i*40+24],&light[i*4],12); }
            drips[row]=tr::wetlight::Fade(tr::wetlight::Hd(item.data(),item.data()+96,4,at));
        }
        gl::Uniform1i(gl::GetUniformLocation(p,"sTex0"),0);gl::Uniform1i(gl::GetUniformLocation(p,"sShadow"),1);set("wetness",{col ? 1.f : 0.f,0,0,0});
        glViewport(col*N,(2-row)*N,N,N);glDrawElements(GL_TRIANGLES,GLsizei(index.size()),GL_UNSIGNED_INT,nullptr);
    };
    for(int row=0;row<3;++row) { draw(row,2,true);uint8_t q[4]{};glReadPixels(2*N+N/2,(2-row)*N+N/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,q);
        std::printf("light %d: sheen %.3f, drips %.3f\n",row,q[0]/255.f,drips[row]);Check(std::fabs(q[0]/255.f-drips[row])<.01f,"drips fade with the sheen"); }
    Check(drips[0]==1.f && drips[1]<1.f && drips[2]<drips[1]*.5f,"drips: full in daylight, faint in the dark");
    glClear(GL_COLOR_BUFFER_BIT);for(int row=0;row<3;++row) for(int col=0;col<3;++col) draw(row,col,false);
    std::vector<uint8_t> px(N*3*N*3*4);glReadPixels(0,0,N*3,N*3,GL_RGBA,GL_UNSIGNED_BYTE,px.data());Check(glGetError()==0,"no GL error");
    for(int row=0;row<3;++row) { float peak[3]{},mean[3]{};int worst=0;
        for(int y=0;y<N;++y) for(int x=0;x<N;++x) { float c[3];for(int k=0;k<3;++k) { const auto* q=&px[(((2-row)*N+y)*N*3+k*N+x)*4];c[k]=(q[0]+q[1]+q[2])/3.f;peak[k]=std::max(peak[k],c[k]);mean[k]+=c[k]/(N*N); } worst=std::max(worst,int(std::fabs(c[1]-c[2])+.5f)); }
        std::printf("%-8s brightest: dry %.0f, wet before %.0f, wet now %.0f   average: %.1f, %.1f, %.1f\n",row==0 ? "daylight" : row==1 ? "dim" : "dark",peak[0],peak[1],peak[2],mean[0],mean[1],mean[2]);
        if(row==0) Check(worst==0,"daylight is pixel for pixel what it was");
        if(row==0) Check(peak[2]>peak[0]*.72f+5,"daylight still shines");
        if(row==2) { Check(peak[1]>peak[0]*1.8f,"the old film outshone dark skin");Check(peak[2]<peak[0]*1.3f,"the film no longer outshines dark skin");Check(mean[2]<=mean[0],"wet is not brighter than dry in the dark"); }
        if(row) Check(peak[2]>mean[2]*1.05f,"she still looks wet");
    }
    if(argc>2) { FILE* out=fopen(argv[2],"wb");BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};ih.biSize=40;ih.biWidth=ih.biHeight=N*3;ih.biPlanes=1;ih.biBitCount=32;fh.bfType=0x4d42;fh.bfOffBits=54;fh.bfSize=DWORD(54+px.size());
        for(size_t i=0;i<px.size();i+=4) std::swap(px[i],px[i+2]);fwrite(&fh,14,1,out);fwrite(&ih,40,1,out);fwrite(px.data(),1,px.size(),out);fclose(out); }
    std::printf("%s: %d/%d wet skin checks\n",failures?"FAIL":"PASS",checks-failures,checks);return failures!=0;
}
