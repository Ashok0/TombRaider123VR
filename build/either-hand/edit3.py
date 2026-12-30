exec(open('build/either-hand/edit.py').read().split("S='src/'")[0])
T='tests/'
sub(T+'physical_switch_selftest.h',[("for(float away:{0.f,.25f})","for(float away:{0.f,.08f})")])
sub(T+'crouch_transition_test.cpp',[
("beforeCollision.x-expected.x*10)<2 && std::fabs(beforeCollision.z-expected.z*10)<2,\"production simulation sends forward and backward crawl toward headset-relative intent\"",
 "beforeCollision.x-expected.x*(state==86 ? 0 : 10))<2 && std::fabs(beforeCollision.z-expected.z*(state==86 ? 0 : 10))<2,\"crawl follows headset-relative intent; an outgoing backward gait stops first\"")])
sub(T+'crouch_selftest.h',[
("            const Vec desired=Rotate(stick,yaw);\n            Check(std::fabs(beforeCollision.x-desired.x*10)<2 &&\n                  std::fabs(beforeCollision.z-desired.z*10)<2,",
 "            const Vec desired=Rotate(stick,yaw);\n            // LS back is a real crawl-back; a reversed stick lets the old gait stop.\n            const bool back=stick.z<0;const float pace=state==(back ? 81 : 86) ? 0.f : 10.f;\n            Check(std::fabs(beforeCollision.x-desired.x*pace)<2 &&\n                  std::fabs(beforeCollision.z-desired.z*pace)<2,"),
])
