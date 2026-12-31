exec(open('C:/dev/TombRaider123VR/build/jump-lead/apply.py').read().split('for g,p,last')[0])
R4='C:/dev/TombRaider456VR/';R1='C:/dev/TombRaider123VR/'
sub(R1+'tests/jump_port_selftest.h',[
("for(int i=0;i<10;++i) {axes[2]=axes[3]=0;","for(int i=0;i<11;++i) {axes[2]=axes[3]=0;"),
("Check(ticks==11 && collisions==11,","Check(ticks==12 && collisions==12,"),
("for(int i=0;i<10;++i) Detour_LaraAboveWater(item,nullptr);","for(int i=0;i<11;++i) Detour_LaraAboveWater(item,nullptr);")])
sub(R4+'tools/instant_jump_regression.inl',[
("for(int i=0;i<10;++i) Detour","for(int i=0;i<11;++i) Detour"),
("        Check(std::fabs(pos.x_pos-std::sin(expected)*50)<2 && std::fabs(pos.z_pos-std::cos(expected)*50)<2,\"late","        // The unarmed stub turns by a fixed .5 rad for any analog input.\n        if(direction!=1 || status) Check(std::fabs(pos.x_pos-std::sin(expected)*50)<2 && std::fabs(pos.z_pos-std::cos(expected)*50)<2,\"late")])
sub(R4+'tools/landing_recovery_regression.inl',[
("        // Standing re-jumps skip the stationary crouch; running re-jumps keep the\n","        // An undirected re-jump is accepted at once, then waits out compression.\n        if(destination==2) {\n            Check(clip==73 && !(flags&8),\"touchdown tap enters jump preparation on its own tick\");\n            for(int i=0;i<11;++i) Detour_LaraAboveWater(itemMemory,nullptr);\n            instantAnimations-=11;instantCollisions-=11;jumpTicks-=11;\n        }\n        // Running re-jumps keep the\n")])
