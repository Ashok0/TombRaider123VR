exec(open('build/either-hand/edit.py').read().split("S='src/'")[0])
sub('README.md',[
("- **Wall levers (TR1-3).** Hold RG near the handle and move it along its arc.\n","- **Either hand, any squeeze.** LG, RG, LT or RT beside a lever, wheel, button,\n  pickup, keyhole or other Action icon uses it. Crouched Lara can pick things up too.\n- **Wall levers (TR1-3).** Squeeze near the handle and move it along its arc.\n"),
("- **Push buttons (TR2/3).** Touch the visible face with either controller.\n","- **Push buttons (TR2/3).** Touch the visible face, or squeeze beside it. The hand\n  that pressed vibrates.\n"),
("| Pull a lever, small switch or airlock wheel | Hold RG on the handle or rim, then move it |","| Pull a lever, small switch or airlock wheel | Hold LG, RG, LT or RT within about 30 cm of the handle or rim, then move that hand |"),
("| Press a push button | Touch it with either controller | TR2/3 FP, weapons holstered |\n","| Press a push button | Touch it with either controller, or squeeze within about 25 cm | TR2/3 FP, weapons holstered |\n| Pick up / use beside an Action icon | Squeeze LG, RG, LT or RT with that hand near it | FP, weapons holstered; crouched, reach anywhere below the icon |\n| Hang from a vent ledge | Crawl back with LS down, then RT at the edge | TR3 FP |\n"),
("levers support direct RG grabs without","levers support direct grabs with either hand's grip or trigger, without"),
("| Hold RG on the handle/rim and move the right controller; release/regrab to continue. |","| Hold either grip or trigger near the handle/rim and move that controller; release/regrab to continue. |"),
("| Touch the face with either controller, then withdraw before pressing again. |","| Touch the face with either controller, then withdraw before pressing again; or squeeze beside it. |"),
("80 ms vibration on the **right controller**, even when the left hand presses.\n","80 ms vibration on **the controller that pressed it**.\n"),
("| Right Grip near the visible handle, then move along its arc.","| Either grip or trigger near the visible handle, then move along its arc."),
("hold **Right Grip** with the right hand near it. Move\nyour hand","hold **either hand's grip or trigger** with that hand near it. Move\nyour hand"),
("travel while RG keeps the hand attached","travel while the held button keeps the hand attached"),
("Right Grip still means Walk away from a lever.","every button keeps its usual meaning away from a lever."),
("Squeezing Right Grip\nqueries nearby wall levers directly using the visible calibrated palm (18 cm to grab),","Squeezing a grip or trigger\nqueries nearby wall levers directly using that hand's calibrated palm (30 cm to grab),"),
("Lara must remain within 90 cm horizontally of the\nlever's mesh","Lara must remain within 1.5 m horizontally of the\nlever's mesh"),
("A clear line\nfrom the eye to the hand is required.","A clear line\nfrom the eye to the hand or handle is required."),
("""RG takes priority over RT at supported levers, small switches and airlock wheels:
RT neither cancels the grab nor draws/fires a weapon during it. RG within 10 cm
of a supported push-button face also consumes RT while touch operates the button.
Away from these interactions, RT and RG retain their usual functions.
LT, System, Photo Mode and Action still cancel a grab.
""","""The hand that is grabbing owns both of its buttons, so its trigger neither cancels
the grab nor draws/fires a weapon. A squeeze within 25 cm of a push-button face
presses it. Beside any other Action icon (pickups, keyholes, sockets) a squeeze
acts as native Action: within 45 cm of the icon standing, or anywhere below it and
within 60 cm sideways while crouched, crawling or physically squatting.
Away from these interactions every button retains its usual function.
Drawing a weapon, System, Photo Mode and Action still cancel a grab.
"""),
("wall levers retain their existing Right Grip interaction. Small lever switches and airlock wheels have dedicated Right Grip interactions;","wall levers, small lever switches and airlock wheels have their own grab interactions, with either hand;"),
("grab a small wall switch handle with\nRight Grip and move","grab a small wall switch handle with\neither grip or trigger and move"),
("grab the rim with Right Grip and rotate your hand around","grab the rim the same way and rotate your hand around"),
("continuous backward walking, including with RG held. Vent crawling is unchanged.","continuous backward walking, including with RG held. In TR3 vents LS back crawls\nfeet first, so RT at the edge can lower Lara into a hang."),
])
