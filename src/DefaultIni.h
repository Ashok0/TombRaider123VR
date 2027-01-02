// DefaultIni.h -- the stock TombRaiderVR.ini, embedded.
//
// GENERATED FILE. Do not edit by hand: change TombRaiderVR.ini in the repo root
// and run  python tools\gen_default_ini.py
//
// The DLL writes this out when no ini exists beside it, so a fresh install gets
// the documented, working configuration rather than bare struct defaults -- the
// comments in the template carry most of what was learned tuning this thing,
// and a generated key=value dump would throw all of it away.
//
// Source: TombRaiderVR.ini, 49752 bytes, 1017 lines.
#pragma once

namespace tr {

// Newlines are LF here; the writer expands them to CRLF on the way out.
// Split into adjacent literals only because MSVC caps one at 16380 bytes;
// the concatenation is a single continuous string and the seams carry no bytes.
inline const char* DefaultIniText() {
    return R"INI(; TombRaiderVR.ini -- place next to TombRaiderVR.dll
;
; If the very first run looks wrong, the fix is almost always one of the two
; sign toggles below. The engine renders Y-flipped (ogl_setPersp writes
; e11 = -1/tanY) and TR world space is Y-down, while OpenVR is Y-up. That is two
; independent flips, so they are exposed rather than hard-coded.
;
;   image upside down in the headset ....... FlipProjectionY
;   world tilts the wrong way when you lean  FlipViewY
;   depth inverted / eyes crossed .......... SwapEyes

; Defaults synchronized with the active Steam INI on 2026-11-27.
[VR]
; First-person arm fit, independent of body height. Live in VR Options.
; 80..120 percent; default 80. Connected arms extend freely to the controllers.
FirstPersonArmLengthPercent=80
Enabled=1
; Built-in stock-texture effect enhancement. No EffectRetex DDS installation.
; Set to 0 to restore native appearance; restart the game after changing.
EnhancedEffects=1
; Bullet holes where shots hit walls, floors and ceilings, in first or third
; person. BulletHoleLimit (1-256) caps how many stay; the oldest goes first.
BulletHoles=1
BulletHoleLimit=64
; Blood marks the floor and the walls where it lands and stays, and a pool
; spreads under enemies that bled. BloodStainLimit (1-256) caps how many stay;
; the oldest goes first.
BloodStains=1
BloodStainLimit=128
; Lara leaves shoe prints in snow. They fade away slowly, over this many seconds
; (up to 600); 0 turns them off.
SnowFootprintSeconds=90
; Defeated enemies stay where they fell. Ones that explode, crumble or dissolve
; still do. Past EnemyBodyLimit (1-256) the longest-dead body goes first.
KeepEnemyBodies=1
EnemyBodyLimit=32
; After Lara leaves the water she stays wet and drips from wherever she was
; under water, drying over WetDripSeconds. WetDripAmount scales the drip rate
; (0 = no drips).
WetDrips=1
WetDripSeconds=30
WetDripAmount=1.0
; WetSkin: strength of the wet sheen on her skin and clothes while she dries
; (0 = off, up to 2).
WetSkin=1.0
; Water surfaces mirror what stands around them, bend the view through them
; and ripple around Lara, and a net of light plays under the surface.
; WaterEffects=0 restores the original water (takes effect on restart).
; WaterReflections draws the scene once more, mirrored, whenever water is in
; view; WaterReflectionScale (0.2-1) is its resolution as a fraction of an eye
; -- lower it if water costs too much frame rate. WaterReflectionStrength,
; WaterRefraction, WaterWaves and WaterCaustics range 0-3 (WaterCaustics=0
; keeps the original underwater shimmer). WaterRipples: rings around Lara and
; your hands where they break the surface.
; BigSplash (0-3): Lara's splash grows with the height she fell from, once she
; drops more than 1.5 blocks. 1 = normal, 0 = the original splash.
WaterEffects=1
WaterReflections=1
WaterReflectionScale=0.5
WaterReflectionStrength=1.0
WaterRefraction=1.0
WaterWaves=1.0
WaterRipples=1
BigSplash=1.0
WaterCaustics=1.0
; Parallax gives flat walls and floors depth: darker detail in a texture
; (mortar, cracks, gaps between tiles) sinks in, seen from each eye. The games
; have no height maps, so depth is read from the texture's own shading.
; Parallax=0 turns it off (takes effect on restart). ParallaxDepth: deepest
; groove in world units (1024 = one block; 0-64). ParallaxDistance: it fades
; out by this distance. ParallaxShade (0-1): darkening at the bottom of grooves.
Parallax=1
ParallaxDepth=36
ParallaxDistance=6144
ParallaxShade=0.4
; ParallaxStrength: depth of the detail inside bricks and planks, in percent
; (0-200; 0 turns parallax off). ParallaxOutline: depth of the dark grid
; around them (mortar, gaps between planks), in percent (0-200). Both are in
; VR Options as "Parallax Strength" and "Parallax Outlines".
; Surface types are recognised as each level loads, and shift the inner depth
; by percentage points: ParallaxBrickOffset (bricks, stone blocks, tiles),
; ParallaxRockOffset (rough rock, cave walls), ParallaxSmoothOffset (metal,
; plaster). ParallaxDecals: depth painted signs and symbols keep (0 = flat,
; the default; 1 = full: signs are found by colour, so if real walls go flat
; in places, raise it). ParallaxObjects: doors, crates, push-blocks and statues too
; (never Lara or enemies; takes effect on restart).
ParallaxStrength=30
ParallaxOutline=50
ParallaxBrickOffset=-10
ParallaxRockOffset=15
ParallaxSmoothOffset=-20
ParallaxDecals=0
ParallaxObjects=1
; ParallaxDepthWrite: grooves recede in depth too, so bullet holes sit inside
; mortar and gaps.
ParallaxDepthWrite=1
; ParallaxDebug (also in VR Options): 1 colours surfaces by type -- red brick,
; green rough rock, blue smooth, yellow painted decal, grey other (wood...);
; 2 shows the depth map -- red inner detail, green outline grid, blue cavity.
; Magenta = no depth map built for that texture. 0 = off.
ParallaxDebug=0
; ParallaxMaps builds a depth map for each texture page as a level loads:
; mortar, gaps and cracks sink and faces stay flat. 0 = estimate live instead.
ParallaxMaps=1
; Sounds pan with your head: left/right and distance come from where the
; headset is and which way it faces, not the game camera. 0 = native panning.
HeadRelativeAudio=1

; VRRuntime = OpenVR | OpenXR. Restart the game after changing it.
; OpenVR runs through SteamVR. OpenXR talks directly to the headset's own runtime
; (Virtual Desktop, Meta Link, SteamVR...), whichever Windows has set as active.
; It needs openxr_loader.dll beside TombRaiderVR.dll, and falls back to OpenVR
; if the active runtime cannot run OpenGL games.
VRRuntime=OpenVR
; Render scale for OpenXR only. SuperSample below applies to OpenVR only: the two
; recommend different base sizes, so one number cannot suit both.
OpenXRSuperSample=1.0
; Degrees to tilt both hands under OpenXR if guns point a little high (negative
; lowers them) or low (positive raises them). 0 matches SteamVR's Touch layout.
OpenXRHandPitch=0

; Mode = mono | stereo
;
; mono is the bring-up mode. It composes the head pose onto the game camera and
; renders normally to the monitor: no stereo target, no draw duplication, no
; compositor submission, and the engine keeps its own projection so the field of
; view is unchanged. OpenVR runs as a Background app, so SteamVR just needs to be
; running and tracking -- the game does not become the VR scene application.
;
; Prove tracking, handedness and world scale here first, then switch to stereo.
Mode=stereo

; Rotation-only head tracking. The safe first test: the camera can pivot but
; never be displaced, so a wrong WorldUnitsPerMetre cannot put you inside a wall.
; Set to 1 once looking around behaves correctly.
PositionalTracking=1

; Seated tracking origin rather than standing. Standing space is absolute room
; coordinates -- your head at ~1.6 m becomes ~680 TR units of camera offset
; before you have moved at all. Leave this at 1.
SeatedOrigin=1

; Stop the tracked head rising through the ceiling in low tunnels and
; crawlspaces. 1 = on and the default; 0 = the stock uncapped head.
;
; The game camera already sits near the ceiling in those places, and the
; positional offset pushes the eye straight through it.
;
; This CLAMPS, it never moves you. The head's height is capped so the eye stays
; CeilingMarginUnits below the room's ceiling, and everything below that cap
; behaves exactly as before -- ducking, leaning and every rotation pass through
; untouched. That is deliberate: a camera that drops to torso height on its own
; would be unrequested vertical motion, which is a comfort problem, and a clamp
; can only ever subtract motion you would have had.
;
; The headroom comes from the camera room's BOUNDING BOX, so it is exact in a
; uniformly low room -- which is where a head clips through in the first place
; -- and over-generous in a low pocket off a tall hall, where the clamp simply
; does not engage. Wrong in the safe direction: it can fail to clamp, but it can
; never clamp somewhere roomy.
;
; Logs once the first time it bites:
;   vr: ceiling clamp active -- headroom 892 units, head capped at 0.24 m ...
CeilingClearance=1

; How close the eye may get to the ceiling, in world units. 128 is about 0.30 m
; at the default scale. Raise it if you still clip through, lower it if the cap
; feels like it arrives too early.
CeilingMarginUnits=128

; --- room culling -----------------------------------------------------------
;
; THE PROBLEM. The engine decides what to draw by walking portals out from the
; room the GAME CAMERA is in, carrying a screen rectangle that is clipped at
; every doorway. A room is submitted only if some chain of doorways lands on the
; game camera's screen. That is exactly right for a monitor and exactly wrong
; for a headset: you see wider than the game camera, and you can look somewhere
; it is not pointing at all. Turn far enough and the geometry that should be
; there was never drawn.
;
; THE FIX. The same traversal is run a second time from the tracked HEAD, in
; world space, with the headset's frustum, and anything it finds is appended.
; At every doorway the frustum is clipped to the opening -- the portal quad is
; cut against the incoming planes and a new plane is built from the head through
; each surviving edge -- so a room is added only if it can really be seen
; through that chain of doorways.
;
; Nothing the engine listed is ever removed, so PortalCulling=0 gives the stock
; behaviour exactly, and with your head aligned to the game camera the result is
; what the engine would have drawn anyway.
;
; HOW THIS DIFFERS FROM THE TR4-6 MOD, which had PortalHops and DrawAllRooms
; here: that one expanded the list by N doorways in every direction, with no
; visibility test. N is not a visibility criterion -- too small and rooms are
; still missing, too large and the whole level is drawn -- and because it added
; rooms the traversal had not reached, it also added flip-map STORAGE rooms
; (the inactive half of a flooded/drained or collapsed pair, which sits at the
; same world position as its live twin) and needed a hand-maintained exclusion
; list to stop them being drawn over the real geometry. A real traversal cannot
; reach a storage room -- no live room's portals name one -- so there is no
; exclusion list here, and no hop count.
;
; Watch it work in TombRaiderVR.log:
;   cull: hooked tomb1.dll (Tomb Raider I)
;   cull: head-frustum portal traversal live on Tomb Raider I -- ...
;   cull: 12.4 rooms/frame from the engine + 3.1 added by the head frustum, ...
PortalCulling=1

; Angle added to each half of the culling frustum, in degrees.
;
; Covers two small things: the traversal runs once from the head rather than
; once per eye, so the couple of degrees a canted display puts between the two
; frusta has to be allowed for, and the pose that culls a frame is a few
; milliseconds older than the pose that renders it.
;
; Raise it if geometry pops in at the very edge of vision when you turn quickly.
; Every degree costs a little more draw.
CullFovMarginDegrees=8

; How many doorways deep the traversal may go, and how many portals it may look
; at in one frame.
;
; NEITHER IS A VISIBILITY CRITERION. The frustum shrinking at every doorway is
; what stops the traversal; these only bound the worst case so a pathological
; level cannot spend the whole frame in here. If the log ever says
;   *** A BUDGET WAS HIT -- raise CullMaxPortals/CullMaxDepth ***
; during normal play, raise them.
CullMaxDepth=16
CullMaxPortals=4096

; Optional distance limit in world units, 0 for none. One sector is 1024.
;
; Off by default on purpose. The engine's own phd_zfar is 65536 units, which
; culls nothing, and a room you can see down a long corridor is a room you
; should be able to see. This is a frame-rate lever, not a fix -- set it and
; distant rooms will pop.
CullFarUnits=0

; Widen every listed room's clip rectangle to the whole target. Leave at 1.
;
; The engine keeps a per-room screen rect, clipped at each doorway, and turns it
; into a scissor box -- so a room reached down a corridor is pixel-clipped to
; where the GAME CAMERA saw its doorway. The stereo path already replaces the
; scissor per draw, so on the modern renderer this is belt and braces; on the
; classic renderer, where the same rect drives vertex clipping, it is what makes
; the added rooms actually appear.
CullWidenBounds=1

; Extend the same fix to items: furniture, enemies, pickups, statics.
;
; The engine rejects an item whose bounding box misses the game camera's screen
; rect or sits behind its near plane -- which is every item in every room this
; feature adds. With CullObjects=0 the rooms behind you draw, but empty.
;
; Answers are only ever promoted from "invisible" to "visible, clip it", never
; the other way, and never in the inventory or on the title screen.
CullObjects=1

; Virtual-key code that dumps the current draw list to the log, 0 = disabled.
; 0x68 = numpad 8. Prints which rooms the engine found and which the head
; frustum added, starred -- the first thing worth knowing about any culling
; glitch, because it turns "that wall is missing" into a room number.
CullDumpKey=0

; TR world units per metre -- the main scale control.
;
; RAISE IT if the world feels too big and depth feels flat. Those are the same
; symptom: your IPD is fixed, so a world rendered too large leaves the eye
; separation proportionally too small, which reads as both "enormous" and
; "no depth". Lowering it grows the world and weakens depth.
;
; 423 comes from Lara's 762-unit height at ~1.8 m, which is a starting point,
; not gospel. Tune it live with the hotkeys below and copy back what feels right.
;
; NOTE: "too big and flat" was ALSO the signature of the uViewMatrix translation
; bug -- see EyeOffsetMode below. Rule that out before chasing this number.
WorldUnitsPerMetre=423

; Multiplier on eye separation only, leaving world size alone. Use this only if
; the size feels right but depth still reads flat. 1.0 = physically honest.
IpdScale=1.0

; Live tuning hotkeys, logged so you can copy the final value back here.
;   numpad +      SMALLER world, STRONGER depth   (raises WorldUnitsPerMetre)
;   numpad -      BIGGER world, WEAKER depth
;   numpad * / /  IpdScale up / down
;   numpad 0      reset both to the values in this file
;
; Step per press. 1.25 = 25%, so three presses roughly double. Scale differences
; are hard to judge below about 2x, which is why this is not a fine adjustment.
ScaleStep=1.25
ScaleUpKey=0x6B
ScaleDownKey=0x6D
IpdUpKey=0x6A
IpdDownKey=0x6F
ResetTuningKey=0x60

; 0 = use the size OpenVR recommends.
EyeWidth=0
EyeHeight=0
SuperSample=1.0

FlipProjectionY=1
FlipViewY=1
SwapEyes=0

; Vertically flip the eye texture when handing it to the compositor.
; Leave at 0. The engine's Y-negated projection already cancels TR's Y-down
; world, so the eye texture is an ordinary GL render and the compositor wants
; default V bounds.
;   upside down in the HMD but fine on the monitor .. set this to 1
)INI"
           R"INI(;   upside down in BOTH ......................... change FlipProjectionY instead
FlipSubmitV=0

; VR Options > Color Scheme: 0=Dark (original VR look), 1=Brighter.
; Brighter restores native sRGB rendering, as in the October 26 color fix.
; Takes effect on the next frame when changed in VR Options.
VRBrighterColors=0

; --- per-eye rendering ------------------------------------------------------

; Where the per-eye TRANSLATION is applied. Leave this at 3.
;
;   0 = uViewMatrix translation column. BROKEN: 38 of the engine's 125 vertex
;       shaders transform position as dot(uViewMatrix[i].xyz, p.xyz) -- rotation
;       ONLY, never reading the translation column. Invisible to them, so: no
;       parallax, no depth, everything at infinity (reads oversized), and dead
;       IpdScale / WorldUnitsPerMetre keys.
;   1 = uModelMatrix translation column. ALSO BROKEN: skinned geometry goes
;       through uJoints[72*3], not uModelMatrix, so characters do not move with
;       the world and float outside the map.
;   2 = uProjMatrix + translate(d). Depth and scale work, but the world swims
;       when you rotate your head: d = (R_e - I)*t_g + t_e, and t_g is ~82000
;       units, so any head rotation makes the first term thousands of units.
;   3 = uProjMatrix composed with the WHOLE eye transform, view matrix left
;       untouched. THE FIX. Untouched, both shader families agree on the
;       view-space position; E is metres-scale so head rotation cannot blow up.
EyeOffsetMode=3

; Draw the HD sky at optical infinity. 1 = on and the default.
;
; DrawSkyHD already zeros the camera translation of the matrix stack so the
; sky dome stays centred on the game camera -- that is "at infinity" on a
; monitor. The stereo path then composes the eye transform, whose translation
; is IPD plus any 6DOF head offset, and the dome gets stereo disparity equal
; to its mesh radius: a painted sphere a few metres away, sitting in front of
; distant geometry.
;
; On: those draws use the rotation of the eye transform only (looking around
; still turns the sky; leaning and IPD do not) and the fragments are pushed
; to the far plane so they never occlude the world. Off: stock finite-dome
; stereo, for A/B.
SkyAtInfinity=1

; ---------------------------------------------------------------------------
; FIRST PERSON
; ---------------------------------------------------------------------------
;
; Put the camera in Lara's head instead of behind her shoulder.
;
; This is not simply a closer camera. Tomb Raider animates Lara's whole body
; through every roll, swan dive and grab, and in first person those animations
; move YOUR head -- which the game was never designed to do. Treat it as a
; different way to play rather than a better camera, and stop early the first
; time it does not agree with you.
;
; How it works: the scene camera's pose is replaced with the world position of
; Lara's animated head joint just before the view matrix is built. Everything
; else follows from that -- stereo, the head-frustum culling, item visibility,
; both renderers. The engine owns movement collision and triggers; fixed and
; cinematic cameras keep their framing, because
; those shots are placed deliberately by the level.
;
; Turning uses a stable VR heading; looking and leaning come from the
; headset. Her head's own animated pitch and roll are discarded on purpose, so
; an animation that tilts her head cannot tilt your horizon.
;
; The game always starts in its original third-person view. Press Y + LT to
; toggle this complete first-person camera, roomscale, rotation and directional
; movement package during play. FirstPerson is retained only so old INI files
; remain readable; its value no longer changes the startup view.
; The head and hair are hidden while first person is active.
FirstPerson=0

; Which joint is the head, and where inside it the viewpoint sits.
;
; Joint 14 is the head in all three games. The offset is in world units in the
; joint's own frame, relative to its neck pivot: -Y is up and +Z is forward.
; The forward default brings Lara's visible torso underneath the player.
; Raise -Y if the view feels too low; increase +Z to move the body farther back
; relative to the viewpoint, or decrease it to move the body forward.
;
; A joint index that is not the head is caught: if the resolved point lands
; more than four sectors from Lara the frame falls back to the game camera and
; the log says so.
FirstPersonJoint=14
FirstPersonAnchorX=0
FirstPersonAnchorY=-32
FirstPersonAnchorZ=144

; Hanging, climbing and push/pull animations hold Lara directly against a wall
; or block.
; During those interactions only, retract the forward avatar-fit offset to this
; in-head position so the viewpoint stays outside the contacted geometry.
; This cannot move a custom FirstPersonAnchorZ farther forward.
FirstPersonInteractionAnchorZ=16

; First person uses a stable tracking-to-world heading. Physical turns and the
; right stick steer that heading; the chase camera cannot steer it back.
; Legacy FirstPersonYawFromLara is ignored by this path.
FirstPersonYawFromLara=0

; Translation is relative to the head position captured on entry. END retakes
; it without changing your world heading. Rotation is always tracked.
FirstPersonHeadTranslation=1
FirstPersonRecenterKey=0x23

; Body following is limited to ground locomotion so interactions retain their
; authored facing. Zero deadzone keeps Lara aligned to the HMD. The legacy
; per-frame rate is interpreted at 60 Hz and scaled by elapsed time.
FirstPersonBodyFollowsHead=1
FirstPersonBodyDeadzoneDegrees=0
FirstPersonBodyTurnDegreesPerFrame=4

; Smooth right-stick turning, independent of rendering/input polling rate.
FirstPersonTurnDegreesPerSecond=120
FirstPersonTurnDeadzone=0.25
; Snap turning (also in VR Options): each flick of the right stick turns the
; first-person view by this many degrees at once, e.g. 30 or 45. Let the stick
; return to the middle before the next turn. 0 = smooth turning as set above.
FirstPersonSnapTurnDegrees=0

; Smooth the native gait's horizontal root motion toward stick direction and
; cancel residual walking motion immediately when the stick is released.
FirstPersonMovementStabilization=1
; Ease the camera handoff from a crate/ledge mount to standing, in seconds.
; Only the animation offset is blended; head tracking and movement stay live.
; 0 disables; positive values are limited to 0.03..0.40 seconds.
FirstPersonMountSmoothingSeconds=0.16
; Camera and body dip on a soft first-person landing, scaled by impact speed.
; 1 is the default depth, 0 disables, up to 3 for a heavier landing.
FirstPersonLandingDip=1

; HD motion guns are enabled by default. Each controller places its hand; shots
; use that controller's barrel. In first person, press LT to equip when
; unarmed; LT never holsters. Press Y to holster. With dual guns ready,
; LT/RT fire left/right on press; hold either or both for continuous fire.
; Releasing a trigger cancels held repeats. Long guns keep RT.
; Requires first person, HD graphics and positional tracking.
FirstPersonMotionGuns=1
; Shotgun: Lara holds the forend with her left hand. After each shot, push the
; left controller briefly forward to pump before the right trigger fires again.
FirstPersonShotgunPump=1
; M16, MP5, grenade launcher, rocket launcher and harpoon gun fire from the
; drawn muzzle along the drawn barrel, without target assist.
; TR3 MP5: bring the scope's eyepiece to your eye to look through a 3x lens
; that shows the crosshair at the point of impact, bullet holes included.
FirstPersonRifleScope=1
FirstPersonMotionGunGripForwardMetres=0.1778
FirstPersonMotionGunRaiseMetres=-0.06985
FirstPersonMotionGunRightMetres=0
FirstPersonMotionGunPitchDegrees=-30
FirstPersonMotionGunYawDegrees=0
FirstPersonMotionGunRollDegrees=0

; Manual movement follows HMD world heading after physical and stick turns.
; Forward uses Lara's forward gait, back uses backpedal, and horizontal input
; uses her native sidestep animations. Diagonals use their dominant axis.
FirstPersonMoveWithHead=1

; Physical movement directly drags Lara through native collision queries.
; It never generates analog-stick input or walking animations. Both control
; schemes support sideways/diagonal drag and simultaneous manual movement.
; Translation must be on; the deadzone allows a small amount of leaning.
FirstPersonRoomscaleMove=1
FirstPersonRoomscaleDeadzoneMetres=0.02
; Legacy stick-ramp setting, ignored by direct body drag.
FirstPersonRoomscaleFullMetres=0.45
; Estimated horizontal neck-to-head distance. Prevents turning in place from
; producing a roomscale step or duplicating Lara's animated head arc in the
; first-person camera; 0 disables the correction.
FirstPersonRoomscaleNeckMetres=0.15

; Optional simulation heading, jump-state and requested/accepted drag log.
FirstPersonDriftLog=1
FirstPersonHideHead=1
; Tracked unarmed arms/hands. 0 restores native arms and the look-down visibility rule.
FirstPersonUnarmedIK=1

; Apply the per-eye view matrix at all. 0 leaves the game's own camera in both
; eyes, so the only remaining difference is the frustum shear -- a constant
; sideways shift that carries no depth. Diagnostic only.
PerEyeView=1

; Per-eye projection:
;   0 = the engine's own. NOT a clean control -- it also drops the HMD field of
;       view and squeezes a 1.78-aspect frustum into a 0.93-aspect viewport, so
;       it changes two things at once.
;   1 = the HMD's true asymmetric frustum. Correct. Leave it here.
;   2 = HMD field of view, symmetrised: same total extent per axis, shear forced
;       to zero. Single-variable test for the shear. Expect double vision -- the
;       headset optics assume the asymmetric render and misplace each eye by
;       ~15 degrees without it.
PerEyeProjection=1

; --- diagnostics (all off) --------------------------------------------------

; Red bar burned into the left half of the eye target, blue into the right.
; Reads eye mapping directly:
;   red left, blue right ... halves map to eyes correctly
;   both bars in both eyes . submit bounds are being ignored
;   same colour both eyes .. both eyes are getting the same half
;   no bars at all ......... what you see is not this texture
EyeMarkers=0

; Yaw the RIGHT eye's view by this many degrees. 0 = off.
; Tests whether the view matrix drives rendering at all, with an effect far too
; large to mistake for subtlety. At 20 the two eyes visibly look in different
; directions. Rotation is honoured by every shader; translation is not.
DebugEyeYawDegrees=0

; Leave the 2D layer (HUD, menus, subtitles, fades) on the flat path. It is
; still drawn into both eyes, just without per-eye matrices.
FlatHud=1

; Distance in metres at which the flat 2D panel sits. Raise it to push the HUD
; and menus further away.
;
; 0 = leave the layer exactly as the engine drew it, which double-visions: the
; 2D layer uses the engine's ortho projection, identical in both eyes, but the
; headset optics apply a fixed ~15-degree per-eye correction assuming an
; asymmetric render, so an unshifted image gets pulled apart.
HudDepthMetres=4.0

; Horizontal angular width of the 2D panel in degrees, as seen from the game
; camera. The engine's 2D layer fills the flat screen; across the headset's ~94
; degree field of view that would be overwhelming, so it goes on a panel this
; wide instead. Vertical follows the screen aspect. Raise for a bigger panel,
; lower for a smaller one. Ignored when HudLockToHead=1.
HudSizeDegrees=55.0

; 0 = the 2D layer is a quad fixed in the GAME camera's frame, so it stays put
;     in the world while your head turns. This is what you want.
; 1 = old behaviour: welded to your head, swings with every rotation.
HudLockToHead=0

; Negate Y when lifting the 2D layer onto the panel. Leave at 1.
; The engine's ortho already flips Y (TR 2D space is Y-down), and the per-eye
; projection expects Y-DOWN input, so without this the layer is flipped twice.
; That inverts it AND reverses triangle winding, so backface culling removes the
; whole HUD -- leaving only elements drawn with culling off, upside down.
HudFlipY=1

; --- wrist HUD (prototype) --------------------------------------------------

; Draw the health bar on the back of your LEFT wrist, like a watch, and the
; ammo counter over your RIGHT hand, instead of on the flat HUD layer. They are
; real 3D geometry attached to the controllers, so they tilt and move with your
; hands. Turn the watch face toward your eyes and the health bar is shown even
; when the game would normally hide it. Also in VR Options as "Hand HUD".
; 0 = health and ammo stay on the normal HUD layer.
WristHud=1

; Where the bar sits relative to the left controller, in metres, in the
; controller's own axes: X right, Y up (thumb side), Z back toward the elbow.
WristHudOffsetX=-0.035
WristHudOffsetY=-0.010
WristHudOffsetZ=0.130

; Extra rotation of the bar, in degrees, on top of the default (face pointing
; out of the back of the hand, bar running along the forearm toward the
; fingers). Pitch tips it about its length, yaw turns it about its height,
; roll spins it on the wrist.
WristHudPitch=0
WristHudYaw=0
WristHudRoll=0

; Bar width on the wrist, metres. Its height keeps the bar's own proportions.
WristHudWidthMetres=0.080

; Show the bar whenever the watch face is within this many degrees of facing
; your eyes. 0 = only show it when the game would anyway.
WristHudShowDegrees=50

; Where the ammo counter sits relative to the RIGHT controller, metres, in its
; own axes (X right, Y up, Z back toward the elbow). It mirrors the wrist
; panel, and the WristHudPitch/Yaw/Roll keys apply to it mirrored.
AmmoHudOffsetX=0.035
AmmoHudOffsetY=-0.010
AmmoHudOffsetZ=0.130

; Ammo counter width, metres. Its height keeps the text's proportions.
AmmoHudWidthMetres=0.050

; --- placement carried in the projection ------------------------------------

; Carry the engine's own projection OFFSET through the per-eye substitution.
;
; e02/e12 are the two shear terms of the projection. A shear of s shifts the
; image by -s at every depth, so it is a way for an engine to place a draw on
; screen without moving its geometry.
;
; ON TR1-3 THIS IS EXPECTED TO DO NOTHING AT ALL, and you can leave it alone.
; The setting exists because the code path is cheap and correct, not because
; this game needs it:
;
;   * TR4-6 had a vid_setPerspOffset function whose whole job was writing these
;     two terms, and it laid the inventory out with them. TR1-3 has NO SUCH
;     FUNCTION -- there is no engine-side shear lever anywhere in tomb123.exe.
;   * ogl_setPersp zeroes mProj[1].e02 and .e12 explicitly every time it builds
;     the perspective matrix (verified in the disassembly at RVA 0x0000FAD0).
;
; So the guard never fires. If the projoffset= counter in the health report is
; ever non-zero, something is writing a shear that this analysis says cannot
)INI"
           R"INI(; exist, and the log line names the shader so it can be looked at.
;
; What the code does IF it ever fires, recorded because both halves were got
; wrong the first time on TR4-6 and both were visible on a headset:
;
;   * The offset is re-applied as a SKEW of the ENGINE's camera space, not as a
;     shift of the headset's NDC, and it goes innermost -- AFTER the per-eye
;     transform. A projection carrying shear s equals the same projection
;     without it applied to space pre-skewed by (s/scale)*z, so the skew
;     reproduces the placement whatever else has been done to the matrix.
;     Adding the shear onto the eye frustum instead puts it on the far side of
;     the head transform, and the offset then swings with head orientation.
;   * It is converted ANGLE to ANGLE by dividing through the engine's own
;     m00/m11, not copied as a raw NDC value. The frustums differ: measured on
;     TR4-6, engine tanX 1.119 vs eye 1.108, but engine tanY 0.629 vs eye 1.197.
;     Copying the NDC threw the vertical placement 1.9x too far, out into the
;     lens distortion. That was the fishbowl.
;
; 0 = do not re-apply it, for A/B.
PreserveProjOffset=1

; Trim on the whole offset, and inert for the same reason as the setting above.
; 1.0 reproduces the engine's layout exactly; lower values pull a shear-placed
; row in toward the centre; 0 collapses it into one stack.
ProjOffsetScale=1.0

; --- the ortho-3D layer (the inventory) -------------------------------------

; vid_setOrtho3D copies mProj[0] -- the ORTHO matrix -- into mProj[1] and
; repoints vid_state.proj at it, so by pointer alone (which is all the world/2D
; test has) such a pass looks world-space. Handing it a perspective frustum
; would divide an ortho layout by a depth it was never built for.
;
; Unlike PreserveProjOffset above, this one IS expected to fire here:
; vid_setOrtho3D is a real 78-byte function in tomb123.exe (RVA 0x0000A590) and
; the game calls it. On TR4-6 the equivalent path never fired once across a TR4
; and a TR5 session. The ortho3D= counter in the health report says what it is
; actually doing on the screen in front of you.
;
; 1 = also check the matrix itself (e32/e33 tell ortho from perspective apart)
;     and keep the engine's own projection for those passes.
; 0 = old behaviour, for A/B.
Ortho3D=1

; Distance in metres at which the ortho-3D layer converges. 0 = no shift at all:
; the layer is left exactly as the engine drew it, which still fixes the
; stacking but double-visions the way an untouched HUD does.
Ortho3DDepthMetres=2.0

; 1 = head-locked convergence, and the default HERE even though the HUD defaults
;     the other way. An ortho projection has no perspective divide, so shifting
;     it is pure convergence: relative x, y AND z all survive untouched. The
;     HUD's world-locked panel discards its z input, which is harmless for flat
;     overlays and wrong for these -- they are meshes with real depth, and
;     flattening them makes every item z-fight with itself.
; 0 = world-locked panel, same construction as the HUD's but with the z column
;     filled in so ortho depth lands in a slab instead of on one plane.
Ortho3DLockToHead=0

; Horizontal angular width of the world-locked panel, in degrees. Ignored when
; Ortho3DLockToHead=1.
Ortho3DSizeDegrees=55.0

; Thickness of the world-locked panel's depth slab, in metres: ortho depth maps
; onto Ortho3DDepthMetres plus or minus half of this. Too thin and the item
; meshes z-fight; too thick and they visibly separate in depth. Ignored when
; Ortho3DLockToHead=1.
Ortho3DSlabMetres=0.5

; Distance in metres for full-screen passes that bypass uProjMatrix entirely.
; Five of the engine's shaders write gl_Position = vec4(aCoord, 1.0) -- straight
; to clip space, no matrix at all -- and pre-rendered video runs through that
; path. No matrix can move them, so the viewport is shifted per eye instead.
; 0 disables the shift entirely.
VideoDepthMetres=6.0

; 0 = the video panel is anchored to the GAME camera, so it stays put in the
;     world while your head turns, and leaves view if you turn away.
; 1 = welded to your head.
VideoLockToHead=0

; Horizontal angular width of the video panel in degrees, seen from the game
; camera. Also controls how flat it looks: the panel's four corners are
; projected and the viewport fitted to their bounding box, which gives correct
; position and perspective SIZE. What is left is keystone -- an off-axis quad
; should go trapezoidal and a bounding box stays rectangular -- and that error
; grows with width. 50-70 is a good cinema size; above ~90 it shows at the edges.
VideoSizeDegrees=60.0

; 1 = capture the video pass into an offscreen texture and replay it as a REAL
;     quad. Removes keystone entirely: it foreshortens, keystones and rolls like
;     the world does, because it is world geometry. Costs one framebuffer bind
;     and two quad draws per video frame, and only during video -- the branch
;     never runs in gameplay. It also rasterises the video once instead of
;     twice, so it nearly pays for itself.
; 0 = viewport fit (corner bounding box). Correct position and size, residual
;     keystone off-axis.
VideoOffscreen=1

; Flip the captured video vertically on replay. Only if it comes out upside down.
VideoFlipV=0


; --- controllers ------------------------------------------------------------

; Present the Oculus Touch controllers to the game as an Xbox pad.
;
; The game resolves XInput through GetProcAddress into a function-pointer
; global, so there is no import to hook and no virtual-pad driver (ViGEm etc.)
; needed -- we overwrite that pointer. inputUpdate() polls it every frame and
; switches to INPUT_TYPE_XB on the first input, so the game adopts the Xbox
; control scheme and button prompts on its own. A real pad, if plugged in, is
; merged rather than replaced.
;
;   Move    left stick              Jump    A  (right hand, LOWER)
;   Look    right stick             Roll    B  (right hand, UPPER)
;   Action  Y  (left hand, UPPER)   System  X  (left hand, LOWER)
;           LB + RB (both grips)
;   Walk    left stick + RIGHT GRIP Duck    LEFT GRIP
;   Equip   left trigger (FP: tap)  Shoot   right trigger
;   Holster Y (first person, armed)
;   Sprint  left stick click        Photo   L3 + R3
;   View    Y + LT                  Graphics Y + RT
;   D-pad   R3 + left stick
;
; Walk is the right grip rather than a face button so it can be held while the
; left thumb keeps moving. The game binds Walk to XInput X, so the grip emits X
; -- and RIGHT_SHOULDER as well, keeping the optional RT+RB pitch chord usable.
; During gameplay, holding both grips sends Action (Y) instead of Walk and Duck,
; which leaves the left thumb free to push or pull blocks. It does not activate
; the Y+trigger view or graphics chords.
; Photo Mode receives the game's native L3+R3 chord. During gameplay, Y+RT is
; translated to the native Xbox Menu/Start graphics toggle and Y+LT switches
; first/third person. Y/trigger input is left untouched in menus and cutscenes.
GamepadEnabled=1

; Hybrid Modern/Tank Controls: 0 = Off (default), 1 = On. Restart after editing.
; Off: Walk + stick down uses native controls (towards the camera in Modern).
; On: Walk + stick down requests a Lara-relative backward hop in third person
; in TR1-5. First-person movement/crawling and TR6 native controls are unchanged.
HybridModernTankControls=0

; Holding Jump on the controller while running: 0 = jump at once, like Space
; (default); 1 = wait for the next ledge and take off on the last stride, for
; the longest gaps. With 1, tap Jump for raised platforms. TR1-5. Restart after
; editing.
RunningLedgeJump=0

; 1 = log every controller press and release for the whole session, plus which
; controllers were found. For reporting input problems, for example with Steam
; Frame controllers: play a minute, quit, and send TombRaiderVR.log. F7 records
; the same for 20 seconds without this setting.
ControllerDiagnostics=0

; 1 = Valve Index controllers, also in Options > VR Options. Uses explicit
; SteamVR Input bindings to separate A/B, thumbstick clicks and grip squeeze.
; Keep the TombRaiderVRBindings folder beside TombRaiderVR.dll.
; 0 retains the existing Touch-style legacy input for other controllers.
ValveIndexControllers=0
; Grip force thresholds (0..1). Lower Press for a lighter squeeze. Release must
; be below Press; the gap prevents chatter. Resting fingers alone do not grip.
ValveIndexGripPress=0.55
ValveIndexGripRelease=0.35

; Log raw legacy masks (or mapped button masks in Index mode) when they change. Touch's button
; ids differ between runtimes, so if a button lands in the wrong place this says
; which mask it actually set. Leave at 0 for normal play.
GamepadLogButtons=0

; Right stick turns only. Its vertical axis is dropped, so the game camera never
; pitches from the stick. 1 = on and the default; 0 = the stock two-axis stick.
;
; In VR the headset already owns pitch: you look up by looking up. Stick pitch is
; then a second source for the same axis, fighting the first, and it is the
; uncomfortable one -- a vertical rotation your inner ear did not ask for is the
; strongest simulator-sickness trigger there is, worse than yaw. Yaw is left
; alone because turning on the spot with the stick is how you play seated.
;
; It does genuinely take something away: the engine aims and reads its look
; camera from the pitch this suppresses, so a shot lined up by tilting the stick
; has to be lined up by tilting your head instead. It is ON by default anyway,
; because DecoupledPitchChord below hands the stick pitch back whenever you hold
; RT+RB -- nothing is out of reach, and comfort is the right default in a
; headset. Set this to 0 for the stock two-axis stick.
;
; Applied to whatever right stick reaches the game, including a physical pad
; merged in alongside the Touch controllers. The binding line in the log says
; "look=Rstick(yaw only; hold RT+RB for pitch)" when both are on.
DecoupledPitch=1

; Hold RT + RB to get stick pitch BACK for as long as both are held. 1 = on,
; and it costs nothing when unused.
;
; This only ever hands pitch back -- it never takes it away. With
; DecoupledPitch=0 the stick already pitches and the chord does nothing at all;
; with DecoupledPitch=1 you keep the comfortable head-only default and can still
; reach for the stick for the one shot that wants it, then let go.
;
; A momentary control has to mean ONE thing. An earlier version inverted the
; setting instead, which made the same chord decouple pitch or restore it
; depending on a value you cannot see while playing.
;
; KNOW WHAT RB IS HERE. Touch has no physical shoulder buttons: the RIGHT GRIP
; synthesises XB_X and XB_RIGHT_SHOULDER together, because X is what the game
; binds Walk to and RIGHT_SHOULDER is what makes this pitch chord reachable.
; So this chord is right grip + right trigger, which in play reads as
; "walk and shoot" -- a combination people genuinely use, on a ledge especially,
; and it WILL engage the chord. Set this to 0 if you would rather walk-and-shoot
; leave pitch alone.
;
; The chord only ever ADDS the suppression. Shoot and Walk still do their jobs
; while it is held; nothing is taken away to pay for it.
DecoupledPitchChord=1

; Hold R3 (right stick click) to turn the LEFT stick into a D-pad. L3+R3 takes
; priority and activates the game's native Photo Mode instead.
;
; R3 is the modifier rather than L3 because L3 is Sprint, and sprint here is
; held WHILE running forward -- "hold L3, push the stick forward" is already a
; gesture in play, so reusing it for D-pad up would mean choosing between them.
; R3 was otherwise the only spare input on the pad.
;
; A plain R3 click does nothing in gameplay: the game's native R3 Look mode
; freezes Lara and is meaningless in VR, so it is blocked. Menus still receive
; R3. The D-pad only appears once the left stick is actually deflected. The
; left stick's movement axes are
; zeroed while shifted, so you do not walk and press a direction at once.
;
; Only the dominant axis fires, so a flick cannot emit up and left together and
; move a menu selection twice.
DpadShift=1

; How far the left stick must travel before a shifted press registers, 0-1.
; Raise it if directions trigger too easily, lower it if they feel stiff.
DpadShiftDeadzone=0.5

; Which XInput button the left hand's LOWER face button sends.
;   1 = BACK  -- the System menu. Default.
;   0 = START -- the pause/inventory menu.
; inputUpdate() decodes BACK to internal key 0x62 and START to 0x63; which one a
; given screen treats as System lives in the game DLLs, so this stays switchable.
GamepadMenuUsesBack=1

; --- reverse engineering ----------------------------------------------------

; Log the DLL-side return address of each distinct call into vid_setPass and
; ogl_drawVB, as "module+RVA".
;
; The game DLLs ship without PDBs, so this is how we find their render code
; without searching ~1800 unnamed functions: the DLL must call across into the
; engine to draw, and the return address at our hook is a code address inside
; the DLL. One gameplay frame gives exact RVAs to open in Ghidra.
;
; Deduplicated and capped at 64 sites per hook, but still verbose. Off for play.
LogCallsites=0

; --- one thing NOT to try again ----------------------------------------------
;
; Room culling is under PortalCulling above; it is done, and it is done in the
; game DLL where the culling actually lives.
;
; What is worth recording is the approach that was MEASURED not to work, on both
; engines: widening the projection the exe hands the game changes NOTHING about
; what is culled. TR4-6 swept it to 200% of screen each way and 20x on TR6 and
; got neither extra geometry nor a frame-rate change. The DLL builds its cull
; planes from its own matrices and never consults the projection matrix at all,
; and on TR1-3 a portal beside or behind the camera fails the near-plane test in
; SetRoomBounds before any rectangle is looked at. Do not re-run that
; experiment.

; Issue every draw twice, once per eye. Turn off to keep matrix injection but
; draw once -- useful for telling a matrix problem from a duplication problem.
DuplicateDraws=1

MirrorToWindow=1
; 0 = VR runs at the headset's refresh rate. 1 = also wait for the desktop
; monitor, which locks VR to 60 fps on a 60 Hz monitor.
DesktopVsync=0

; 0 = keep whatever near/far the current pass set.
NearClip=0
FarClip=0

; Log the first injected projection and view to TombRaiderVR.log.
VerboseFirstFrame=1

; Frame-graph trace. Logs every render-target transition and the world/2D draw
; counts against each. This is what tells us where the 3D scene is actually
; drawn -- the one thing stereo depends on.
;
; Set TraceFrames=0, get into ACTUAL GAMEPLAY (not a menu or loading screen),
; then press the TraceKey. A menu frame has a handful of draws; gameplay has
; hundreds, and the log says so if it looks like a menu.
TraceFrames=0

)INI"
           R"INI(; Virtual-key code for the capture hotkey. 0x79 = F10, 0x78 = F9, 0x7A = F11.
TraceKey=0x79

; Optional frame-number trigger instead of the hotkey. 0 = hotkey only.
TraceStartFrame=0







; Per-draw state dump: which matrix carries the difference between one drawn
; element and the next -- projection, view, or model. Get the screen in
; question up, then press DumpKey. One line per draw, logged before any of our
; substitutions, so what appears is what the ENGINE set. 0 = disabled.
DumpDraws=0

; Virtual-key code that arms the dump. 0x78 = F9.
DumpKey=0x78

; Chest physics (HD Lara, TR1/TR2/TR3; retail and Gold).
; Same spring and chest-region defaults as the TR4/5 mod.
; DynamicBones=0 disables all physics. ChestStrength scales the visible bounce.
; DriveMode=1 responds to landings; 0 uses filtered torso acceleration.
; Shader=1 moves the chest per vertex; 0 uses the whole-torso debug fallback.
; Apply=0 keeps measurements only. RegionDebug=30 shows the selected area.
DynamicBones=1
DynamicBonesTorsoJoint=7
DynamicBonesAnchorX=34.0
DynamicBonesAnchorY=-170.0
DynamicBonesAnchorZ=45.0
DynamicBonesStiffness=630.0
DynamicBonesDamping=9.5
DynamicBonesGravity=5400.0
DynamicBonesDriveScale=1.0
DynamicBonesDriveDeadzone=4000.0
DynamicBonesDriveMode=1
DynamicBonesAirGravity=1.0
DynamicBonesLandImpulse=0.2
DynamicBonesDriveSmoothing=0.25
DynamicBonesDriveMax=20000.0
DynamicBonesAxis=1
DynamicBonesShader=1
DynamicBonesForwardSign=0
DynamicBonesChestStrength=2.5
DynamicBonesChestTop=0.18
DynamicBonesChestBottom=0.52
DynamicBonesChestDepth=0.6
DynamicBonesChestWidth=0.34
DynamicBonesChestBand=0.65
DynamicBonesRegionDebug=0.0
DynamicBonesApply=1
DynamicBonesDebugScale=1.0
DynamicBonesSeparation=12.0
DynamicBonesMaxDisplace=40.0
DynamicBonesTeleport=900.0
; Lara's bangs swing as she runs, falls, lands and tilts her head (Remastered
; graphics). Percent of the normal motion: 0 = off, 100 = normal, 200 = strongest.
; Needs DynamicBones=1. Turning it on from 0 takes effect after a restart.
BangPhysics=100
DynamicBonesReportFrames=900
DynamicBonesLogJoints=0

; Additional tuning from the user-approved TombRaiderVR.ini.good.
FirstPersonRoomscaleDriftMetres=0.004

; Legacy values retained from that profile for compatibility/history.
; These keys are not read by the current TR1-3 VR implementation.
FirstPersonBodyDeadzoneMovingDegrees=0
FirstPersonBodyTurnMovingScale=3
FirstPersonHeadSmoothing=0.06
FirstPersonSteerWithController=1
FirstPersonSteerHand=0
FirstPersonStickTurnDegreesPerFrame=2.5
FirstPersonRoomscaleStickDriftMetres=0.05
MenuChordSeconds=1.0
MenuChordPressSeconds=0.15
FirstPersonMotionControls=1
FirstPersonVRIK=1
FirstPersonAimPitchDegrees=0
FirstPersonHandOffsetX=0
FirstPersonHandOffsetY=0
FirstPersonHandOffsetZ=0

; TR4/5 collection parity: full-body fitting and physical duck (TR3 only).
FirstPersonFullBodyIK=1
; Visual first-person body offset: 0 is the default fit; VR Options adjusts it
; from -20 (back) to 20 (forward) cm.
FirstPersonBodyForwardCm=0
FirstPersonBodyYawSlackDegrees=45
FirstPersonBodyLeanRadiusMetres=0.15
FirstPersonBodyFollowSpeedMetres=0.9
FirstPersonBodyHandYawWeight=0.15
FirstPersonBodyScale=0
; Legs bend during a partial squat; native crouch starts at a 55 cm height drop.
; Rise within 23 cm of calibrated standing height to release; ceilings still apply.
; Requires full-body IK above. Set 0 for button-only native crouching.
FirstPersonPhysicalCrouch=1
; Jump for real in first person: when your head rises quickly above where you
; were standing still, Lara jumps (the stick still picks the direction). Clear
; the space around you first. Set 0 to jump with the button only.
FirstPersonPhysicalJump=1
; Base eye clearance always applies; 0 permits physical leaning through walls, 1 also clamps leaning.
FirstPersonWallCollision=0
WorldInventory=1

)INI";
}

} // namespace tr
