exec(open('C:/dev/TombRaider123VR/build/jump-glide/apply.py').read().split("H='''")[0])
for g,r in ((1,R1),(4,R4)):
    skip=r+('src/JumpParity.inl' if g==1 else 'src/FirstPerson.cpp')
    sub(skip,[("    if(!g_haveManualInput || g_shifted || Length(g_manualLocal)<=.0001f ||\n","    if(Length(g_lateStick)<=.0001f ||\n"),
     ("    const auto direction=MovementAction(g_manualLocal,true)&Directions;\n    const int leap","    const auto direction=MovementAction(g_lateStick,true)&Directions;\n    const int leap"),
     ("travel=MovementYaw(g_manualLocal,head);","travel=MovementYaw(g_lateStick,head);"),
     ("    if(g_jumpBodyBlend.valid) g_jumpBodyBlend.mode=-1;","    auto* analog=Ptr<int16_t>(g_boundDll->analogInput);\n    analog[2]=analog[3]=Angle(head); // steer the leap from this view, as at takeoff\n    if(g_jumpBodyBlend.valid) g_jumpBodyBlend.mode=-1;")])
    sub(r+'src/FirstPerson.cpp',[
     ("bool g_jumpPressed = false;\n","bool g_jumpPressed = false;\nlocomotion::Vec g_lateStick{}; // LS during an upright jump, which otherwise ignores it\n"),
     ("    g_shifted = shifted;\n    g_jumpPressed = jumpPressed;\n","    g_shifted = shifted;\n    g_jumpPressed = jumpPressed;\n    g_lateStick = {};\n"),
     (("    const bool wade = CanWade(item);\n    if (!ground &&" if g==1 else "    // VR already integrates RS above. Do not also send it to native crouch\n"),
      "    if (state==28 && !shifted && Length(Vec{leftX,leftY})>=0.20f) g_lateStick={leftX,leftY};\n"+("    const bool wade = CanWade(item);\n    if (!ground &&" if g==1 else "    // VR already integrates RS above. Do not also send it to native crouch\n"))])
sub(R4+'tools/instant_jump_regression.inl',[("    for(Vec direction:{Vec{0,1},Vec{0,-1},Vec{-1,0},Vec{1,0}})","    for(locomotion::Vec direction:{locomotion::Vec{0,1},locomotion::Vec{0,-1},locomotion::Vec{-1,0},locomotion::Vec{1,0}})"),
 ("poll(tap ? Vec{} : direction,false)","poll(tap ? locomotion::Vec{} : direction,false)")])
import re
p=R4+'tools/instant_jump_regression.inl';b=open(p,'rb').read().decode()
b=b.replace("[&](Vec stick,","[&](locomotion::Vec stick,").replace("MovementAction(stick,true)&Directions","locomotion::MovementAction(stick,true)&locomotion::Directions").replace("=MovementYaw(","=locomotion::MovementYaw(")
open(p,'wb').write(b.encode())
