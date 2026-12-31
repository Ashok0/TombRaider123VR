// BangPhysics.h -- secondary motion for Lara's bangs in TR1-3.
//
// The three games share one HD head mesh, drawn apart from the outfit. Its bangs
// are one long lock welded into the hair cap. Heads that build them from
// separate strips, as TR4/TR5's do, are recognised too, for outfit mods.
//
// A welded lock is moved by position, fading out toward the cap.
//
//   FindStrands  picks those strips out of a skin mesh by connectivity, shape
//                and weighting, never by a fixed vertex index per outfit.
//   Solver       a damped spring per strand group, driven by how the head
//                really moves through the world.
//   Patch        shifts the strips in bind space BEFORE skinning, so the head
//                joint of each draw carries the result into the world view,
//                mirrors and shadows alike.
//
// Bind space here is the HD model's: +Y down, +Z out of her face.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace tr::bangs {

constexpr int kMaxStrands = 16;   // uBangStrand / uBangMove array size
constexpr int kSprings = 3;       // strands share these, so they do not move as one
constexpr int kHeadJoint = 14;    // body palette; the head mesh has its own bones
constexpr int kFaceJoint = 2;

struct Strand {
    int first = 0, last = -1;     // gl_VertexID range
    float rootY = 0, tipY = 0;    // no motion at or above the root, full at the tip
    float nx = 0, nz = 1;         // horizontal direction away from the face at the tip
    float side = 0;               // 0: a separate strip. -1/+1: the part of the hair cap
                                  // hanging in front of the ear on that side of her head
};

// How far a vertex of the strand's range follows its tip. The shader does the same.
inline float Weight(const Strand& s,const float p[3]) {
    float hang=std::clamp((p[1]-s.rootY)/(s.tipY-s.rootY),0.f,1.f);
    hang*=hang;
    if (s.side!=0) {
        const auto ramp=[](float a,float b,float v) { const float t=std::clamp((v-a)/(b-a),0.f,1.f);return t*t*(3-2*t); };
        hang*=p[1]>s.tipY+.5f ? 0.f : ramp(8.f,16.f,p[2])*ramp(20.f,29.f,s.side*p[0]);
    }
    return hang;
}

// position(i,xyz), rigid(i) = the joint a vertex is wholly weighted to, or -1.
template<class Position,class Rigid>
std::vector<Strand> FindStrands(size_t count,const std::vector<uint32_t>& index,Position position,Rigid rigid) {
    std::vector<uint32_t> parent(count);
    for (size_t i=0;i<count;++i) parent[i]=uint32_t(i);
    auto find=[&](uint32_t a) { while (parent[a]!=a) a=parent[a]=parent[parent[a]]; return a; };
    auto unite=[&](uint32_t a,uint32_t b) { a=find(a);b=find(b); if (a!=b) parent[std::max(a,b)]=std::min(a,b); };
    std::vector<float> pos(count*3);
    std::unordered_map<uint64_t,uint32_t> weld;
    weld.reserve(count);
    for (size_t i=0;i<count;++i) {
        position(i,&pos[i*3]);
        uint32_t bits[3];std::memcpy(bits,&pos[i*3],sizeof(bits));
        const uint64_t key=(uint64_t(bits[0])*0x9E3779B97F4A7C15ull)^(uint64_t(bits[1])*0xC2B2AE3D27D4EB4Full)^bits[2];
        const auto it=weld.find(key);
        if (it!=weld.end()) unite(uint32_t(i),it->second); else weld.emplace(key,uint32_t(i));
    }
    for (size_t t=0;t+2<index.size();t+=3) {
        if (index[t]>=count || index[t+1]>=count || index[t+2]>=count) return {};
        unite(index[t],index[t+1]);unite(index[t+1],index[t+2]);
    }
    struct Part { int joint=-2,n=0,runs=0,last=-2,first=0,head=0; float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f}; std::vector<Strand> ranges; };
    std::unordered_map<uint32_t,Part> parts;
    for (size_t i=0;i<count;++i) {
        auto& p=parts[find(uint32_t(i))];
        const int joint=rigid(i);
        p.joint=p.n++==0 || p.joint==joint ? joint : -1;
        for (int k=0;k<3;++k) { p.lo[k]=std::min(p.lo[k],pos[i*3+k]);p.hi[k]=std::max(p.hi[k],pos[i*3+k]); }
        if (int(i)!=p.last+1) { if (++p.runs<=3) { Strand s;s.first=int(i);p.ranges.push_back(s); } }
        if (p.n==1) p.first=int(i);
        p.head+=joint==kFaceJoint;
        p.last=int(i);
        if (p.runs<=3) p.ranges.back().last=int(i);
    }
    std::vector<Strand> out,cap;
    for (auto& kv:parts) {
        Part& p=kv.second;
        // The hair cap: whatever of it hangs below the brow in front of an ear.
        if (p.n>400 && p.head>p.n*9/10 && p.lo[1]<-330.f && p.hi[1]>-250.f) for (int side=-1;side<=1;side+=2) {
            const uint32_t root=kv.first;
            float tip[3]={},low=-1e9f;int n=0;
            const auto hangs=[&](int i) { const float* v=&pos[size_t(i)*3];return v[1]>-292.f && v[1]<-250.f && v[2]>12.f && side*v[0]>26.f && find(uint32_t(i))==root && rigid(size_t(i))==kFaceJoint; };
            for (int i=p.first;i<=p.last;++i) if (hangs(i)) low=std::max(low,pos[size_t(i)*3+1]);
            if (low<-275.f) continue;
            for (int i=p.first;i<=p.last;++i) if (hangs(i) && pos[size_t(i)*3+1]>low-6.f) { for (int k=0;k<3;++k) tip[k]+=pos[size_t(i)*3+k];++n; }
            const float nx=(tip[0]/n+1.f)/(36.f*36.f),nz=(tip[2]/n-8.f)/(42.f*42.f),length=std::sqrt(nx*nx+nz*nz);
            if (length<1e-5f) continue;
            Strand s;s.first=p.first;s.last=p.last;s.rootY=-318.f;s.tipY=low;s.nx=nx/length;s.nz=nz/length;s.side=float(side);cap.push_back(s);
        }
        // A thin strip on the head that starts at the hairline and hangs past
        // the brow, wholly in front of the ears. Hair swept back over the skull,
        // glasses, headsets and earrings all fail at least one of these.
        if ((p.joint!=kHeadJoint && p.joint!=kFaceJoint) || p.n<60 || p.n>400 || p.runs>3) continue;
        if (p.lo[1]>-303.f || p.lo[1]<-345.f || p.hi[1]<-292.f || p.hi[1]>-250.f ||
            p.lo[2]<.5f || p.hi[2]<33.f || p.hi[2]>56.f) continue;
        float tip[3]={};int tips=0;
        for (const auto& r:p.ranges) for (int i=r.first;i<=r.last;++i)
            if (pos[size_t(i)*3+1]>p.hi[1]-6.f) { for (int k=0;k<3;++k) tip[k]+=pos[size_t(i)*3+k];++tips; }
        for (float& v:tip) v/=float(tips);
        // The temple is close to an ellipse seen from above; its normal at the
        // tip separates motion along the skin from motion into it.
        float nx=(tip[0]+1.f)/(36.f*36.f),nz=(tip[2]-8.f)/(42.f*42.f);
        const float length=std::sqrt(nx*nx+nz*nz);
        if (length<1e-5f) continue;
        for (auto r:p.ranges) {
            r.rootY=std::max(p.lo[1]+2.f,-318.f);r.tipY=p.hi[1];r.nx=nx/length;r.nz=nz/length;out.push_back(r);
        }
    }
    if (out.size()+cap.size()>size_t(kMaxStrands)) return {};   // not a head this knows
    std::sort(out.begin(),out.end(),[](const Strand& a,const Strand& b) { return a.first<b.first; });
    // Last: its range spans strips that have their own entry.
    out.insert(out.end(),cap.begin(),cap.end());
    return out;
}

inline float Limit(float v,float limit) { return v/std::sqrt(1.f+(v/limit)*(v/limit)); }

// Where a strand's tip goes for a free displacement d (head frame).
inline void Shape(const Strand& s,const float d[3],float strength,float out[3]) {
    // Short wisps under a hat swing in proportion to their length.
    const float length=s.tipY-s.rootY,reach=std::clamp(length/36.f,.2f,1.f);
    strength*=reach;
    const float room=std::min(strength,1.25f*reach);
    float away=d[0]*s.nx+d[2]*s.nz,along=d[0]*s.nz-d[2]*s.nx,down=d[1];
    along=Limit(along*strength,14.f*room);
    // Hair does not stretch: it can hardly drop, and lifting swings it outward.
    down=Limit(down*strength,down>0 ? .8f*room : 9.f*room);
    away=Limit(away*strength,away>0 ? 11.f*room : 1.2f*room);
    if (down<0) away-=.5f*down;
    down-=along*along/(2.f*std::max(length,10.f));   // swinging sideways shortens the drop
    out[0]=away*s.nx+along*s.nz;out[1]=down;out[2]=away*s.nz-along*s.nx;
}

// The spring runs in world space on the distance between a strand and where the
// head carries it, excited by changes of the head's velocity. On top of that the
// air she moves through sweeps the hair back and makes it flutter, so it stays
// alive at a steady run and lifts in a fall.
class Solver {
public:
    void Reset() { *this=Solver{}; }
    bool Ready() const { return m_live; }
    unsigned Cuts() const { return m_cuts; }   // poses treated as a teleport
    // head: 3x4 skinning matrix (rows), already moved from camera to world space.
    void Step(const float head[12],float dt) {
        for (int i=0;i<12;++i) if (!std::isfinite(head[i])) { Reset();return; }
        if (!std::isfinite(dt) || dt<=0) return;
        const float rest[3]={-20.f,-295.f,40.f};
        float at[3];
        for (int r=0;r<3;++r) at[r]=head[r*4]*rest[0]+head[r*4+1]*rest[1]+head[r*4+2]*rest[2]+head[r*4+3];
        m_wait+=dt;m_time=std::fmod(m_time+dt,1000.f);
        const float move[3]={at[0]-m_at[0],at[1]-m_at[1],at[2]-m_at[2]};
        const float moved=std::sqrt(move[0]*move[0]+move[1]*move[1]+move[2]*move[2]);
        // A cut, load or teleport is not motion.
        if (!m_live || moved>std::max(400.f,m_wait*9000.f) || dt>.25f) {
            const unsigned cuts=m_cuts+(m_live ? 1u : 0u);
            Reset();m_cuts=cuts;std::memcpy(m_at,at,sizeof(at));std::memcpy(m_head,head,sizeof(m_head));m_live=true;return;
        }
        // The game repeats some poses between rendered frames. A repeat is not
        // a stop: hold the velocity until a new pose arrives or time says it is.
        const bool repeated=std::memcmp(m_head,head,sizeof(m_head))==0;
        if (!repeated || m_wait>.08f) {
            for (int k=0;k<3;++k) m_raw[k]=move[k]/m_wait;
            std::memcpy(m_at,at,sizeof(at));m_wait=0;
        }
        std::memcpy(m_head,head,sizeof(m_head));
        const int steps=std::max(1,int(std::ceil(dt*240.f)));
        const float h=dt/float(steps),follow=1.f-std::exp(-h/.05f);
        static constexpr float kHz[kSprings]={2.2f,2.7f,3.2f};
        for (int n=0;n<steps;++n) for (int k=0;k<3;++k) {
            const float change=(m_raw[k]-m_velocity[k])*follow;
            m_velocity[k]+=change;
            for (int s=0;s<kSprings;++s) {
                const float w=6.2831853f*kHz[s];
                m_v[s][k]+=(-w*w*m_x[s][k]-.5f*w*m_v[s][k])*h-change;   // damping ratio 1/4
                m_x[s][k]+=m_v[s][k]*h;
            }
        }
    }
    // Free displacement of one spring in the head's own frame, bind-space units.
    void Displacement(int spring,float out[3]) const {
        const float* m=m_head;
        const float* x=m_x[spring];
        constexpr float kMotion=.6f,kHang=8.f,kRun=1400.f;
        const float speed=std::sqrt(m_velocity[0]*m_velocity[0]+m_velocity[1]*m_velocity[1]+m_velocity[2]*m_velocity[2]);
        const float air=std::min(speed/kRun,1.5f),sweep=speed>1.f ? 5.f*air/speed : 0.f;
        // Two unrelated rates per spring: no visible loop, no strands in step.
        const float a=m_time*(17.f+2.3f*float(spring))+float(spring)*2.1f,b=m_time*(26.f-1.9f*float(spring))+float(spring);
        float world[3];
        for (int k=0;k<3;++k) world[k]=kMotion*x[k]-m_velocity[k]*sweep*(1.f+.45f*std::sin(a)+.25f*std::sin(b));
        for (int k=0;k<3;++k) out[k]=m[k]*world[0]+m[4+k]*world[1]+m[8+k]*world[2];
        out[0]+=air*(1.6f*std::sin(b)+.8f*std::sin(a*.6f));   // sideways flutter
        // Tilted head: hair hangs toward the ground. Upright is the modelled pose.
        out[0]+=kHang*m[4];out[1]+=kHang*(m[5]-1.f);out[2]+=kHang*m[6];
    }
private:
    bool m_live=false;
    unsigned m_cuts=0;
    float m_time=0,m_wait=0,m_at[3]={},m_raw[3]={},m_velocity[3]={},m_head[12]={};
    float m_x[kSprings][3]={},m_v[kSprings][3]={};
};

// Zero uBangCount (the default) leaves every vertex exactly as it was.
inline bool Patch(std::string& vertex) {
    const char* line="vec4 coord = vec4(aCoord, 1.0);";
    const auto at=vertex.find(line),main=vertex.find("void main()"),version=vertex.find("#version");
    if (at==std::string::npos || main==std::string::npos || main>at || version==std::string::npos ||
        std::atoi(vertex.c_str()+version+8)<130 || vertex.find(line,at+1)!=std::string::npos ||
        vertex.find("vec4 j = aLight;")==std::string::npos ||
        vertex.find("p.z += dot(uJoints[index[2] + 2], coord) * weight;")==std::string::npos ||
        vertex.find("uBangCount")!=std::string::npos) return false;
    vertex.insert(at+std::strlen(line),
        "\n    for (int bang = 0; bang < uBangCount; ++bang) {\n"
        "        vec4 strand = uBangStrand[bang];\n"
        "        if (gl_VertexID >= int(strand.x) && gl_VertexID <= int(strand.y)) {\n"
        "            float hang = clamp((aCoord.y - strand.z) / (strand.w - strand.z), 0.0, 1.0);\n"
        "            hang *= hang;\n"
        "            float side = uBangMove[bang].w;\n"
        "            if (side != 0.0) hang *= aCoord.y > strand.w + 0.5 ? 0.0 : smoothstep(8.0, 16.0, aCoord.z) * smoothstep(20.0, 29.0, side * aCoord.x);\n"
        "            coord.xyz += uBangMove[bang].xyz * hang;\n"
        "            if (side == 0.0) break;\n"
        "        }\n"
        "    }\n");
    vertex.insert(main,"uniform int uBangCount;\nuniform vec4 uBangStrand[16];\nuniform vec4 uBangMove[16];\n");
    return true;
}
} // namespace tr::bangs
