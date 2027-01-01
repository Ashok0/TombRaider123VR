#pragma once
// Which defeated enemies to keep, independent of the game so it can be tested.
//
// The games remove a dead creature in two ways. TR4/5 start a fade countdown
// on every body; TR2/3 remove only bodies the level marks for clean-up. Each
// frame the game-side code describes every item to Visit() and applies the
// returned action, so a body is kept by stopping that removal, never by
// inventing a new state. Bodies the game keeps by itself are left alone.
#include <cstdint>
#include <cstring>

namespace tr::bodies {

enum class Action : uint8_t { None, Hold };

template<int Capacity>
struct Keeper {
    enum : uint8_t { Gone, Natural, Held, Released };
    uint8_t state[Capacity]{};
    uint32_t order[Capacity]{};
    uint32_t sequence=0;
    int held=0;

    void Clear() { std::memset(state,0,sizeof(state));std::memset(order,0,sizeof(order));sequence=0;held=0; }

    // `dead`: a creature that finished dying and is no longer simulated.
    // `removable`: the game is about to remove this body by itself.
    // `isNew` reports a body seen for the first time.
    Action Visit(int i,bool dead,bool removable,bool& isNew) {
        isNew=false;
        if(i<0 || i>=Capacity) return Action::None;
        uint8_t& s=state[i];
        if(!dead) { if(s==Held) --held;s=Gone;return Action::None; }
        if(s==Gone) { s=Natural;isNew=true; }
        if(s==Natural && removable) { s=Held;order[i]=++sequence;++held; }
        return s==Held ? Action::Hold : Action::None;
    }

    // Over the limit: the longest-dead held body goes back to the game's own
    // removal. Returns its index, or -1.
    int ReleaseOldest(int limit) {
        if(held<=limit) return -1;
        int best=-1;
        for(int i=0;i<Capacity;++i)
            if(state[i]==Held && (best<0 || order[i]<order[best])) best=i;
        if(best>=0) { state[best]=Released;--held; }
        return best;
    }
};

// Unlinks the items `drop(index)` selects from a singly linked int16 list, such
// as the TR2/3 body bag. `next(index)` returns a reference to the item's link.
template<class Next,class Drop>
int UnlinkBodies(int16_t& head,int count,Next next,Drop drop) {
    int removed=0;int16_t* link=&head;
    for(int guard=0;guard<count && *link>=0 && *link<count;++guard) {
        const int16_t i=*link;
        int16_t& after=next(i);
        if(drop(i)) { *link=after;after=-1;++removed; }
        else link=&after;
    }
    return removed;
}

} // namespace tr::bodies
