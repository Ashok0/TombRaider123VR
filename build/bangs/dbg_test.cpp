// Bangs: detection on real head and outfit meshes, spring behaviour, and the production shader
// patch run on the GPU through transform feedback. Usage: test tomb123.exe meshes.bin out.bin
#include <windows.h>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include "../../src/GL.h"
#include "../../src/BangPhysics.h"
#include "../../src/HandSkin.h"
#include "../../src/BodyClearanceShader.h"
#include "../../src/WetSkinShader.h"
using namespace tr;
void Log(const char* s) { std::puts(s); }
void LogF(const char* f,...) { va_list a;va_start(a,f);std::vprintf(f,a);va_end(a);std::puts(""); }
int checks=0,failures=0;
void Check(bool ok,const char* label,double v=0) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s (%g)\n",label,v); } }

struct Mesh { std::string name;int joint;std::vector<float> p;std::vector<uint8_t> j,w;std::vector<uint32_t> i;std::vector<bangs::Strand> s; };
std::vector<bangs::Strand> Find(const Mesh& m) {
    return bangs::FindStrands(m.p.size()/3,m.i,[&](size_t i,float* p){std::memcpy(p,&m.p[i*3],12);},
        [&](size_t i){return m.w[i*3]>247 ? int(m.j[i*3]) : -1;});
}
void Identity(float m[12]) { for(int i=0;i<12;++i) m[i]=i%5==0 ? 1.f : 0.f; }
void Pitch(float m[12],float a) { Identity(m);m[5]=m[10]=std::cos(a);m[6]=-std::sin(a);m[9]=std::sin(a); }
float Len(const float* v) { return std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]); }

// Transform feedback entry points (not in GL.h).
template<class F> F Get(const char* n) { return reinterpret_cast<F>(wglGetProcAddress(n)); }
int main(int argc,char** argv) {
    if(argc<4) return 2;
    std::vector<Mesh> meshes;
    { std::ifstream f(argv[2],std::ios::binary);char name[48];uint32_t h[3];
      while(f.read(name,48) && f.read(reinterpret_cast<char*>(h),12)) {
        Mesh m;m.name=name;m.joint=h[0];m.p.resize(h[1]*3);m.j.resize(h[1]*3);m.w.resize(h[1]*3);m.i.resize(h[2]);
        f.read(reinterpret_cast<char*>(m.p.data()),h[1]*12);f.read(reinterpret_cast<char*>(m.j.data()),h[1]*3);
        f.read(reinterpret_cast<char*>(m.w.data()),h[1]*3);f.read(reinterpret_cast<char*>(m.i.data()),h[2]*4);meshes.push_back(std::move(m)); } }
    Check(meshes.size()>35,"outfit meshes loaded",double(meshes.size()));
    // --- detection
    int heads=0;
    for(auto& m:meshes) {
        LARGE_INTEGER a,b,q;QueryPerformanceFrequency(&q);QueryPerformanceCounter(&a);m.s=Find(m);QueryPerformanceCounter(&b);
        int moved=0;for(const auto& s:m.s) moved+=s.last-s.first+1;
        std::printf("%-22s strands %zu vertices %d of %zu, %.1f ms\n",m.name.c_str(),m.s.size(),moved,m.p.size()/3,1e3*double(b.QuadPart-a.QuadPart)/double(q.QuadPart));
        // Lara's one head model carries different names per game and cutscene.
        const bool lara=m.p.size()/3==4782;heads+=lara;
        if(lara) Check(m.s.size()==1 && m.s[0].side==-1 && std::fabs(m.s[0].tipY+263)<1,("her lock is found on "+m.name).c_str(),double(m.s.size()));
        else Check(m.s.empty(),("nothing moves on "+m.name).c_str(),double(m.s.size()));
        for(const auto& s:m.s) {
            Check(s.tipY-s.rootY>10 && std::fabs(s.nx*s.nx+s.nz*s.nz-1)<1e-3f,"strand shape is sane",s.tipY-s.rootY);
            for(int i=s.first;i<=s.last;++i) if(bangs::Weight(s,&m.p[i*3])>0 && (s.side==0 || bangs::Weight(s,&m.p[i*3])>.01f)) if(m.j[i*3]!=bangs::kFaceJoint || m.w[i*3]<=247) { Check(false,"only rigid head vertices move",i);break; }
        }
    }
    Check(heads>=18,"heads of all three games checked",heads);
    // --- spring
    const auto& strand=std::find_if(meshes.begin(),meshes.end(),[](const Mesh& m){return m.name=="1/HEAD_IDLE";})->s[0];
    float m[12],d[3],out[3];
    std::map<std::string,std::array<float,3>> pose,freePose;
    auto tip=[&](bangs::Solver& s,int k=0,float strength=1){s.Displacement(k,d);bangs::Shape(strand,d,strength,out);return Len(out);};
    for(float fps:{30.f,72.f,90.f,120.f}) {
        const float dt=1/fps;bangs::Solver s;Identity(m);
        for(int i=0;i<fps;++i) s.Step(m,dt);
        Check(tip(s)<1e-4f,"standing still is exactly the modelled pose",tip(s));
        // start running, 1400 units/s within 0.3 s, along her facing
        float z=0,v=0,peak=0,steady=0;
        for(int i=0;i<4*fps;++i) { v=std::min(1400.f,v+1400.f/.3f*dt);z+=v*dt;m[11]=z;s.Step(m,dt);const float t=tip(s);if(t>peak){peak=t;pose["run start"]={out[0],out[1],out[2]};freePose["run start"]={d[0],d[1],d[2]};} if(i>3*fps) steady=std::max(steady,t); }
        Check(peak>5.f && peak<20,"starting to run swings the bangs",peak);
        Check(steady>3.f && steady<12,"steady running keeps them streaming",steady);
        float stop=0,late=0;for(int i=0;i<4*fps;++i) { v=std::max(0.f,v-1400.f/.2f*dt);z+=v*dt;m[11]=z;s.Step(m,dt);const float t=tip(s);if(t>stop){stop=t;pose["stop"]={out[0],out[1],out[2]};freePose["stop"]={d[0],d[1],d[2]};} if(i>3*fps) late=std::max(late,t); }
        Check(stop>5.f && stop<20,"stopping swings them the other way",stop);Check(late<.3f,"they settle",late);
        // jump: up at 1500 u/s under gravity, land
        float y=0,vy=-1500,jump=0;bool air=true;
        for(int i=0;i<3*fps;++i) { if(air) { vy+=5400*dt;y+=vy*dt;if(y>=0){y=0;air=false;} } m[7]=y;s.Step(m,dt);const float t=tip(s);if(t>jump){jump=t;pose["jump"]={out[0],out[1],out[2]};freePose["jump"]={d[0],d[1],d[2]};} }
        Check(jump>5.f && jump<20,"jumping lifts them",jump);
        std::printf("%.0f fps: run %.1f steady %.2f stop %.1f jump %.1f\n",fps,peak,steady,stop,jump);
    }
    { // every fourth pose repeated, as measured in game: no buzz while running steadily
        bangs::Solver s,smooth;Identity(m);float buzz=0;
        for(int i=0;i<900;++i) { float n[12];Identity(n);n[11]=1400.f*float(i)/90.f;if(i%4!=3) m[11]=n[11];s.Step(m,1/90.f);smooth.Step(n,1/90.f);tip(s);const float a=out[2];tip(smooth);if(i>450) buzz=std::max(buzz,std::fabs(a-out[2])); }
        std::printf("repeated poses: difference from smooth poses %.3f\n",buzz);Check(buzz<.4f,"repeated poses do not make hair buzz",buzz); }
    { // integer camera position while the head is still: rounding must stay invisible
        bangs::Solver s;Identity(m);float worst=0;srand(3);
        for(int i=0;i<900;++i) { m[3]=float(rand()%100)/100-.5f;m[7]=float(rand()%100)/100-.5f;m[11]=float(rand()%100)/100-.5f;s.Step(m,1/90.f);if(i>90) worst=std::max(worst,tip(s)); }
        std::printf("camera rounding: %.3f\n",worst);Check(worst<.5f,"camera rounding is not visible",worst); }
    { bangs::Solver s;Pitch(m,1.2f);for(int i=0;i<200;++i) s.Step(m,1/90.f);tip(s);pose["look up"]={out[0],out[1],out[2]};freePose["look up"]={d[0],d[1],d[2]};
      Check(Len(out)>2 && out[2]<0,"looking up lets them fall back",out[2]);
      s.Reset();Pitch(m,-1.2f);for(int i=0;i<200;++i) s.Step(m,1/90.f);tip(s);pose["look down"]={out[0],out[1],out[2]};freePose["look down"]={d[0],d[1],d[2]};
      Check(out[2]>2,"looking down lets them hang away from her face",out[2]);
      m[3]+=5000;s.Step(m,1/90.f);const float t=tip(s);for(int i=0;i<10;++i) s.Step(m,1/90.f);Check(std::fabs(tip(s)-t)<1e-3f,"a teleport is not motion");
      m[3]=NAN;s.Step(m,1/90.f);Check(!s.Ready(),"a broken pose resets"); }
    // --- limits: whatever the motion, the tip stays off her face
    srand(1);
    for(int i=0;i<200000;++i) for(float strength:{1.f,2.f}) {
        const float r=float(rand()%3)*40+1;for(float& v:d) v=(float(rand())/RAND_MAX*2-1)*r;
        bangs::Shape(strand,d,strength,out);const float room=std::min(strength,1.25f);
        const float in=out[0]*strand.nx+out[2]*strand.nz;
        if(in<-1.2f*room-1e-3f || std::fabs(out[0]*strand.nz-out[2]*strand.nx)>14*room+1e-3f || out[1]>.8f*room+1e-3f || !(Len(out)<32)) { Check(false,"tip limits",in);break; } }
    ++checks;

    // --- GPU
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"Bangs";wc.style=CS_OWNDC;RegisterClassW(&wc);
    HWND w=CreateWindowW(L"Bangs",L"",WS_OVERLAPPED,0,0,64,64,nullptr,nullptr,wc.hInstance,nullptr);HDC dc=GetDC(w);
    PIXELFORMATDESCRIPTOR pfd{};pfd.nSize=sizeof(pfd);pfd.nVersion=1;pfd.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;pfd.cColorBits=32;SetPixelFormat(dc,ChoosePixelFormat(dc,&pfd),&pfd);
    HGLRC legacy=wglCreateContext(dc);wglMakeCurrent(dc,legacy);auto create=Get<HGLRC(WINAPI*)(HDC,HGLRC,const int*)>("wglCreateContextAttribsARB");
    const int at[]={0x2091,3,0x2092,2,0x9126,1,0};HGLRC core=create(dc,nullptr,at);wglMakeCurrent(dc,core);
    if(!gl::Load() || !gl::LoadedSkinApi()) { std::puts("no GL");return 1; }
    std::ifstream exe(argv[1],std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(exe)),{});std::vector<std::string> vs,fs;
    for(size_t p=0;(p=bytes.find("#version 150",p))!=std::string::npos;) { const auto e=bytes.find('\0',p);auto s=bytes.substr(p,e-p);p=e+1;
        if(s.find("p.z += dot(uJoints[index[2] + 2], coord) * weight;")!=std::string::npos) vs.push_back(s);
        else { auto copy=s;Check(!bangs::Patch(copy) && copy==s,"other shaders are left alone");if(s.find("gl_Position")==std::string::npos && s.find("void main()")!=std::string::npos) fs.push_back(s); } }
    Check(vs.size()==8,"eight skin shaders found",double(vs.size()));
    auto compile=[&](GLenum k,const std::string& s){const char* p=s.c_str();GLuint o=gl::CreateShader(k);gl::ShaderSource(o,1,&p,nullptr);gl::CompileShader(o);GLint ok=0;gl::GetShaderiv(o,GL_COMPILE_STATUS,&ok);if(!ok){char log[2048]{};gl::GetShaderInfoLog(o,2047,nullptr,log);std::puts(log);}Check(ok!=0,"compiles");return o;};
    auto link=[&](GLuint a,GLuint b,bool feedback){GLuint p=gl::CreateProgram();gl::AttachShader(p,a);if(b)gl::AttachShader(p,b);
        if(feedback){const char* v="gl_Position";Get<void(WINAPI*)(GLuint,GLsizei,const char* const*,GLenum)>("glTransformFeedbackVaryings")(p,1,&v,0x8C8C);}
        gl::LinkProgram(p);GLint ok=0;gl::GetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){gl::DeleteProgram(p);return GLuint(0);}return p;};
    std::vector<GLuint> fo;for(auto& f:fs) fo.push_back(compile(GL_FRAGMENT_SHADER,f));
    int pairs=0;for(auto& v:vs) { auto n=v;Check(bangs::Patch(n),"skin shader patched");GLuint a=compile(GL_VERTEX_SHADER,v),b=compile(GL_VERTEX_SHADER,n);
        for(auto f:fo) if(GLuint p=link(a,f,false)) { gl::DeleteProgram(p);p=link(b,f,false);Check(p!=0,"patched pair links");if(p) gl::DeleteProgram(p);++pairs; } }
    // In the order Detour_shader_init applies them: the bangs must neither block
    // another feature's patch nor break the finished pair.
    int chains=0;for(auto& v:vs) for(auto& f:fs) {
        GLuint pv=compile(GL_VERTEX_SHADER,v),pf=compile(GL_FRAGMENT_SHADER,f),p=link(pv,pf,false);gl::DeleteShader(pv);gl::DeleteShader(pf);
        if(!p) continue;gl::DeleteProgram(p);
        unsigned took[2]={};std::string cv,cf;
        for(int with=0;with<2;++with) { cv=v;cf=f;took[with]|=handskin::Patch(cv,cf);if(with) Check(bangs::Patch(cv),"bangs patch after the hand patch");
            took[with]|=unsigned(bodyclearance::Patch(cv,cf))<<3;took[with]|=unsigned(wetskin::Patch(cv,cf))<<4; }
        Check(took[0]==took[1],"no other skin patch is displaced",took[0]^took[1]);
        pv=compile(GL_VERTEX_SHADER,cv);pf=compile(GL_FRAGMENT_SHADER,cf);p=link(pv,pf,false);Check(p!=0,"full patch chain links");
        if(p) gl::DeleteProgram(p);gl::DeleteShader(pv);gl::DeleteShader(pf);++chains; }
    std::printf("%d full patch chains link\n",chains);
    std::printf("%d shipped shader pairs link\n",pairs);Check(pairs>0,"pairs tested");
    auto genB=Get<void(WINAPI*)(GLsizei,GLuint*)>("glGenBuffers");auto genV=Get<void(WINAPI*)(GLsizei,GLuint*)>("glGenVertexArrays");
    auto base=Get<void(WINAPI*)(GLenum,GLuint,GLuint)>("glBindBufferBase");auto begin=Get<void(WINAPI*)(GLenum)>("glBeginTransformFeedback");auto end=Get<void(WINAPI*)()>("glEndTransformFeedback");
    auto attrib=Get<void(WINAPI*)(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*)>("glVertexAttribPointer");auto enable=Get<void(WINAPI*)(GLuint)>("glEnableVertexAttribArray");
    std::ofstream file(argv[3],std::ios::binary);
    auto run=[&](GLuint prog,const Mesh& mesh,int count,const float move[3]) {
        const size_t n=mesh.p.size()/3;GLuint vao,b[4];genV(1,&vao);gl::BindVertexArray(vao);genB(4,b);
        auto put=[&](int k,const char* name,const void* data,size_t size,GLenum type,bool norm){gl::BindBuffer(GL_ARRAY_BUFFER,b[k]);gl::BufferData(GL_ARRAY_BUFFER,size,data,GL_STATIC_DRAW);const GLint l=gl::GetAttribLocation(prog,name);if(l>=0){enable(l);attrib(l,3,type,norm,0,nullptr);}};
        put(0,"aCoord",mesh.p.data(),mesh.p.size()*4,GL_FLOAT,false);put(1,"aLight",mesh.j.data(),mesh.j.size(),GL_UNSIGNED_BYTE,false);put(2,"aColor",mesh.w.data(),mesh.w.size(),GL_UNSIGNED_BYTE,true);
        gl::BindBuffer(0x8C8E,b[3]);gl::BufferData(0x8C8E,n*16,nullptr,GL_STATIC_DRAW);base(0x8C8E,0,b[3]);gl::UseProgram(prog);
        float joints[72*12];for(int j=0;j<72;++j) Identity(joints+j*12);
        // the head joint is turned a quarter about Y: the shift must turn with it
        float* h=joints+bangs::kFaceJoint*12;h[0]=0;h[2]=1;h[8]=-1;h[10]=0;
        gl::Uniform4fv(gl::GetUniformLocation(prog,"uJoints"),216,joints);
        float view[12];Identity(view);for(int r=0;r<3;++r) { const std::string u="uViewMatrix["+std::to_string(r)+"]";gl::Uniform4fv(gl::GetUniformLocation(prog,u.c_str()),1,view+r*4); }
        float id[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};gl::UniformMatrix4fv(gl::GetUniformLocation(prog,"uProjMatrix"),1,GL_FALSE,id);
        const GLint lc=gl::GetUniformLocation(prog,"uBangCount");
        if(lc>=0) { float s[64]={},v[64]={};for(size_t k=0;k<mesh.s.size();++k) { s[k*4]=float(mesh.s[k].first);s[k*4+1]=float(mesh.s[k].last);s[k*4+2]=mesh.s[k].rootY;s[k*4+3]=mesh.s[k].tipY;if(move) std::memcpy(v+k*4,move,12);v[k*4+3]=mesh.s[k].side; }
            gl::Uniform4fv(gl::GetUniformLocation(prog,"uBangStrand"),16,s);gl::Uniform4fv(gl::GetUniformLocation(prog,"uBangMove"),16,v);gl::Uniform1i(lc,count); }
        glEnable(0x8C89);begin(GL_POINTS);glDrawArrays(GL_POINTS,0,GLsizei(n));end();glDisable(0x8C89);
        std::vector<float> r(n*4);gl::GetBufferSubData(0x8C8E,0,n*16,r.data());return r; };
    for(size_t v=0;v<vs.size();++v) {
        auto patched=vs[v];bangs::Patch(patched);GLuint a=link(compile(GL_VERTEX_SHADER,vs[v]),0,true),b=link(compile(GL_VERTEX_SHADER,patched),0,true);
        if(!a || !b) { Check(false,"feedback program links");continue; }
        for(const auto& mesh:meshes) if(mesh.name=="1/HEAD_IDLE") {
            const float push[3]={3,-2,5};
            const auto orig=run(a,mesh,0,nullptr),off=run(b,mesh,0,push),on=run(b,mesh,int(mesh.s.size()),push);
            Check(std::memcmp(orig.data(),off.data(),orig.size()*4)==0,"off is bit-identical");
            int stray=0,wrong=0,full=0;
            for(size_t i=0;i<orig.size()/4;++i) { float t=0;bool own=false;for(auto& k:mesh.s) if(!own && int(i)>=k.first && int(i)<=k.last) { t+=bangs::Weight(k,&mesh.p[i*3]);own=k.side==0; }
                const float dx=on[i*4]-orig[i*4],dy=on[i*4+1]-orig[i*4+1],dz=on[i*4+2]-orig[i*4+2];
                if(t==0) { stray+=dx!=0 || dy!=0 || dz!=0;continue; }
                full+=t>.98f;
                wrong+=std::fabs(dx-5*t)>.02f || std::fabs(dy+2*t)>.02f || std::fabs(dz+3*t)>.02f;
                if(v==0 && (std::fabs(dx-5*t)>.02f || std::fabs(dz+3*t)>.02f)) std::printf("DBG %zu t=%.4f err %.3f %.3f %.3f w %d %d %d j %d %d %d\n",i,t,dx-5*t,dy+2*t,dz+3*t,mesh.w[i*3],mesh.w[i*3+1],mesh.w[i*3+2],mesh.j[i*3],mesh.j[i*3+1],mesh.j[i*3+2]); }
            Check(stray==0,"nothing but bangs moves",stray);Check(wrong==0,"bangs follow the head joint, roots fixed",wrong);Check(full>=int(mesh.s.size()),"every tip moves fully",full);
        }
    }
    Check(glGetError()==0,"no GL error");
    // Poses for the preview render.
    for(auto& kv:pose) { char name[24]{};strncpy_s(name,kv.first.c_str(),23);file.write(name,24);file.write(reinterpret_cast<char*>(kv.second.data()),12);std::printf("pose %-10s %.1f %.1f %.1f\n",name,kv.second[0],kv.second[1],kv.second[2]); }
    // Production displacement of whole meshes, for the preview and clearance scripts.
    std::ofstream disp(std::string(argv[3])+".disp",std::ios::binary);srand(5);
    for(auto& mesh:meshes) if(mesh.name=="1/HEAD_IDLE") {
        auto dump=[&](const std::string& label,const float* free,float strength) {
            std::vector<float> r(mesh.p.size());
            for(size_t i=0;i<r.size()/3;++i) for(auto& k:mesh.s) if(int(i)>=k.first && int(i)<=k.last) { float o[3];bangs::Shape(k,free,strength,o);const float t=bangs::Weight(k,&mesh.p[i*3]);for(int a=0;a<3;++a) r[i*3+a]+=o[a]*t;if(k.side==0) break; }
            char h[72]{};strncpy_s(h,48,mesh.name.c_str(),47);strncpy_s(h+48,24,label.c_str(),23);const uint32_t n=uint32_t(r.size()/3);
            disp.write(h,72);disp.write(reinterpret_cast<const char*>(&n),4);disp.write(reinterpret_cast<const char*>(r.data()),n*12); };
        for(auto& kv:freePose) dump(kv.first,kv.second.data(),1);
        for(int i=0;i<40;++i) { const float r=i%3==0 ? 5.f : i%3==1 ? 12.f : 60.f;float f[3];for(float& v:f) v=(float(rand())/RAND_MAX*2-1)*r;dump("random"+std::to_string(i),f,i&1 ? 2.f : 1.f); }
    }
    std::printf("%d checks, %d failures\n",checks,failures);return failures!=0;
}
