#pragma once
// Blood stains and bullet holes that outlive a save and load, independent of the game so it can
// be tested.
//
// Nothing is added to the game's saves. Each list of stains is kept in a file
// of the mod's own, filed under a fingerprint of the level state the game wrote
// into the save at that moment. Loading hands the same bytes back, so the list
// is found whatever slot, file or hub level they come from.
#include "BulletDecalMath.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>

namespace tr::bulletdecals {

struct StainRecord {
    Vec3 point,normal,u,v;
    int16_t room;uint8_t stain,unused;
    uint32_t seed;
    float size;
    uint32_t age;       // ms, so that a pool still spreading carries on
};
static_assert(sizeof(StainRecord)==64);

// Oldest first, so that reading them back keeps the order they go in.
template<int Capacity>
std::vector<StainRecord> PackStains(const DecalRing<Capacity>& ring,int limit,uint64_t now) {
    std::vector<StainRecord> out;
    const int start=ring.count>=std::clamp(limit,1,Capacity) ? ring.next : 0;
    for(int i=0;i<ring.count;++i) {
        const Decal& d=ring.items[(start+i)%ring.count];
        out.push_back({d.surface.point,d.surface.normal,d.u,d.v,d.room,d.stain,0,d.seed,d.size,
            uint32_t(std::min<uint64_t>(now-d.born,3600000))});
    }
    return out;
}

inline bool ValidStain(const StainRecord& r) {
    const float u=Length(r.u),v=Length(r.v),n=Length(r.normal);
    return Finite(r.point) && u>1 && u<1000 && v>1 && v<1000 && n>.9f && n<1.1f &&
        r.size>.5f && r.size<4 && r.room>=0 && r.stain<=kPool;
}

// One list holds both: `holes` picks the bullet holes, otherwise the blood.
template<int Capacity>
void UnpackStains(const std::vector<StainRecord>& in,int roomCount,int limit,uint64_t now,DecalRing<Capacity>& ring,bool holes=false) {
    ring.Clear();
    for(const auto& r:in) {
        if(!ValidStain(r) || r.room>=roomCount || (r.stain==kHole)!=holes) continue;
        Decal d;d.surface={r.point,r.normal};d.u=r.u;d.v=r.v;d.room=r.room;d.stain=r.stain;
        d.seed=r.seed;d.size=r.size;d.born=now-r.age;
        ring.Add(d,limit);
    }
}

class BloodStore {
public:
    static constexpr int kMaxLevels=1024,kMaxStains=512,kMaxData=0xA000;
    struct Entry { uint32_t length=0;uint64_t key=0;std::vector<StainRecord> stains; };

    // Reads the file once. A damaged part is dropped and the rest kept.
    void Open(const std::wstring& path) {
        if(path==m_path) return;
        m_path=path;m_entries.clear();
        FILE* f=_wfopen(path.c_str(),L"rb");
        if(!f) return;
        bool damaged=false;Header h;
        for(size_t got;(got=std::fread(&h,1,sizeof(h),f))!=0;) {
            Entry e;
            if(got!=sizeof(h) || h.magic!=kMagic || h.count>kMaxStains) { damaged=true;break; }
            e.length=h.length;e.key=h.key;e.stains.resize(h.count);
            if(h.count && std::fread(e.stains.data(),sizeof(StainRecord),h.count,f)!=h.count) { damaged=true;break; }
            if(h.check!=Check(e)) { damaged=true;break; }
            Insert(std::move(e));
        }
        std::fclose(f);
        if(Trim() || damaged) Rewrite();
    }

    // `data`: the level state just written to a save. False: could not be stored.
    bool Put(const uint8_t* data,int size,std::vector<StainRecord> stains) {
        if(!data || size<=0 || size>kMaxData) return false;
        if(stains.size()>kMaxStains) stains.erase(stains.begin(),stains.end()-kMaxStains);
        Entry e;e.length=uint32_t(size);e.key=Hash(kSeed,data,size_t(size));e.stains=std::move(stains);
        // No stains needs no entry, unless it replaces one.
        if(e.stains.empty() && !Known(e)) return true;
        Insert(e);
        if(Trim()) return Rewrite();
        FILE* f=_wfopen(m_path.c_str(),L"ab");
        if(!f) return false;
        const bool ok=Write(f,e);
        return std::fclose(f)==0 && ok;
    }

    // `data`: the level state a save holds, which may be followed by anything.
    const Entry* Find(const uint8_t* data,int available) const {
        if(!data || available<=0) return nullptr;
        std::vector<std::pair<uint32_t,const Entry*>> byLength;
        for(const auto& e:m_entries) if(e.length && e.length<=uint32_t(available)) byLength.push_back({e.length,&e});
        std::sort(byLength.begin(),byLength.end());
        uint64_t h=kSeed;uint32_t at=0;const Entry* best=nullptr;
        for(const auto& [length,e]:byLength) {
            h=Hash(h,data+at,length-at);at=length;
            if(h==e->key) best=e;
        }
        return best;
    }
    size_t size() const { return m_entries.size(); }

private:
    static constexpr uint32_t kMagic=0x31534254;    // "TBS1"
    static constexpr uint64_t kSeed=14695981039346656037ull;
    struct Header { uint32_t magic,count,length,check;uint64_t key; };
    static_assert(sizeof(Header)==24);

    static uint64_t Hash(uint64_t h,const void* data,size_t size) {
        const auto* p=static_cast<const uint8_t*>(data);
        for(size_t i=0;i<size;++i) h=(h^p[i])*1099511628211ull;
        return h;
    }
    static uint32_t Check(const Entry& e) {
        return uint32_t(Hash(e.key^e.length,e.stains.data(),e.stains.size()*sizeof(StainRecord))>>16);
    }
    bool Known(const Entry& e) const {
        for(const auto& o:m_entries) if(o.key==e.key && o.length==e.length) return true;
        return false;
    }
    void Insert(Entry e) {
        for(size_t i=0;i<m_entries.size();++i)
            if(m_entries[i].key==e.key && m_entries[i].length==e.length) { m_entries.erase(m_entries.begin()+i);break; }
        m_entries.push_back(std::move(e));
    }
    // Past the limit a quarter goes at once, so the file is seldom rewritten.
    bool Trim() {
        if(m_entries.size()<=size_t(kMaxLevels)) return false;
        m_entries.erase(m_entries.begin(),m_entries.end()-kMaxLevels*3/4);
        return true;
    }
    static bool Write(FILE* f,const Entry& e) {
        const Header h{kMagic,uint32_t(e.stains.size()),e.length,Check(e),e.key};
        return std::fwrite(&h,sizeof(h),1,f)==1 &&
            std::fwrite(e.stains.data(),sizeof(StainRecord),e.stains.size(),f)==e.stains.size();
    }
    bool Rewrite() {
        const std::wstring part=m_path+L".new";
        FILE* f=_wfopen(part.c_str(),L"wb");
        if(!f) return false;
        bool ok=true;
        for(const auto& e:m_entries) ok=ok && Write(f,e);
        ok=std::fclose(f)==0 && ok;
        return ok && MoveFileExW(part.c_str(),m_path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }

    std::wstring m_path;
    std::vector<Entry> m_entries;
};

} // namespace tr::bulletdecals
