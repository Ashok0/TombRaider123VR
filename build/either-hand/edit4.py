exec(open('build/either-hand/edit.py').read().split("S='src/'")[0])
new="const auto base=reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr)); // below every fixture function and object"
sub('tests/special_switch_selftest.cpp',[("const auto base=std::min(reinterpret_cast<uint64_t>(module),reinterpret_cast<uint64_t>(&SpecialMatrices))&~0xffffull;",new),
("g_switchGripDown=g_switchGripClaimed=false;\n","g_switchGripDown=g_switchGripClaimed=false;g_interactHand=1;g_handInteraction={};\n"),
('Check(false,"Right Grip acquires','Check(false,"a hand acquires')])
sub('tests/button_touch_selftest.cpp',[("const auto base=std::min(reinterpret_cast<uint64_t>(module),reinterpret_cast<uint64_t>(&FakeButtonMatrices))&~0xffffull;",new)])
