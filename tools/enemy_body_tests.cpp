// cl /nologo /std:c++17 /EHsc /I..\src enemy_body_tests.cpp && enemy_body_tests
#include "EnemyBodyMath.h"
#include <cstdio>
using namespace tr::bodies;
static int failures=0,checks=0;
static void Check(bool ok,const char* label) { ++checks;if(!ok) { ++failures;std::printf("FAIL: %s\n",label); } }
int main() {
    Keeper<16> k;bool isNew=false;using K=Keeper<16>;
    Check(k.Visit(3,false,true,isNew)==Action::None && !isNew,"a living creature is ignored");
    Check(k.Visit(3,true,false,isNew)==Action::None && isNew,"a body the game keeps is only noted");
    Check(k.Visit(3,true,false,isNew)==Action::None && !isNew && k.held==0,"and noted once");
    Check(k.Visit(3,true,true,isNew)==Action::Hold && !isNew && k.held==1,"held once the game would remove it");
    Check(k.Visit(3,true,false,isNew)==Action::Hold && k.held==1,"stays held after its timer was reset");
    Check(k.Visit(3,false,false,isNew)==Action::None && k.held==0,"respawned: forgotten");
    Check(k.Visit(3,true,true,isNew)==Action::Hold && isNew,"dies again: new and held");
    for(int i=5;i<9;++i) k.Visit(i,true,true,isNew);
    Check(k.held==5 && k.ReleaseOldest(5)==-1,"at the limit nothing is released");
    Check(k.ReleaseOldest(4)==3 && k.held==4,"over it the longest-dead goes first");
    Check(k.Visit(3,true,true,isNew)==Action::None && k.state[3]==K::Released,"a released body is not picked up again");
    Check(k.ReleaseOldest(2)==5 && k.ReleaseOldest(2)==6 && k.ReleaseOldest(2)==-1,"down to a lowered limit");
    k.Visit(5,false,false,isNew);Check(k.held==2,"a removed released body does not change the count");
    Check(k.Visit(-1,true,true,isNew)==Action::None && k.Visit(16,true,true,isNew)==Action::None,"out of range is safe");
    k.Clear();Check(k.held==0 && k.Visit(7,true,true,isNew)==Action::Hold && isNew,"cleared on a new level");
    int16_t next[8];auto at=[&](int i) -> int16_t& { return next[i]; };
    for(auto& n:next) n=-1;
    int16_t head=2;next[2]=5;next[5]=1;next[1]=7;
    Check(UnlinkBodies(head,8,at,[](int i) { return i==2 || i==1; })==2 && head==5 && next[5]==7 && next[7]==-1,"first and middle links removed");
    Check(UnlinkBodies(head,8,at,[](int) { return true; })==2 && head==-1,"all removed");
    Check(UnlinkBodies(head,8,at,[](int) { return true; })==0,"an empty list is fine");
    head=3;next[3]=4;next[4]=3;UnlinkBodies(head,8,at,[](int) { return false; });Check(true,"a looped list ends");
    head=99;Check(UnlinkBodies(head,8,at,[](int) { return true; })==0 && head==99,"a link out of range is left alone");
    std::printf("%s: %d/%d enemy body checks\n",failures ? "FAIL" : "PASS",checks-failures,checks);return failures ? 1 : 0;
}
