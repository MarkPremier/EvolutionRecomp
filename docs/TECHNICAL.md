# Technical notes

[Back to the front page](../README.md)

How the program works, its source files and its switches. The behaviour and
performance figures here describe the Windows build.

- [What works, in detail](#what-works-in-detail)
- [Project files](#project-files)
- [Runtime switches](#runtime-switches)

## What works, in detail

- Boots through the Acclaim logo and the intro movie (full rate, ~59 fps) to
  the title screen and menus.
- New game reaches Chapter 1: terrain, jungle, weapon and HUD render at about
  58 fps, without flicker. Played through to the pteranodon flying level.
- Controller works (any XInput pad, tested in play), as controller 1: move,
  look, jump, fire, weapon switching, pause and rumble.
- PlayStation controllers work natively too (DualSense, DualSense Edge,
  DualShock 4; USB or Bluetooth, with rumble), read through HID with no
  Steam Input or DS4Windows: cross is A, circle B, square X, triangle Y,
  options Start, create/share Back. So does the Switch 2 Pro Controller over
  USB (with Steam closed: Steam holds its USB interface), its buttons placed
  by position as on an Xbox pad (the bottom one is A), plus Start, minus
  Back. `RECOMP_HID_PADS=0` turns this off. Both the DualSense and the
  Switch 2 Pro Controller are tested.
- Up to four controllers for split-screen, any mix of kinds (two DualSenses
  as well as an Xbox pad and a Switch 2 Pro Controller): the game sees all
  four controller ports, and XInput pads take controllers 1, 2... in
  Windows' order, then PlayStation and Switch 2 pads in the order they were
  connected. A pad keeps its number while connected. Each shows it: the
  DualSense's player lights, the DualShock 4's light bar (blue, red, green,
  pink) and the Switch 2's player lights. `RECOMP_USB_PADS=1` offers the game
  only controller 1.
- Keyboard and mouse work too, merged onto controller 1 (see [Controls](GUIDE.md#controls)).
- Dinosaurs and Turok cast shadows with filtered (PCF) edges. Video Options
  offers Original (the game's own) and Enhanced (the default).
  `RECOMP_SHADOWS=0` turns shadows off. Enhanced changes these things:
  - a 2048x2048 shadow map instead of the game's 512x512, drawn four times
    finer again on the GPU (8192 texels a side): sharp edges, no blocks;
  - exact (float) shadow depth instead of the Xbox's 16-bit: there one
    depth step is several units deep, deeper than a creature, so a wall or
    building just in front of a body took its shadow as streaks;
  - the shadow light's near plane a quarter of the way to the player instead
    of 0.1 units from the light, which stands 256 to 1005 units off: nearly
    all of the map's depth went to the empty space beside the light, and even
    float depth left half a unit between two steps at the creatures. Now it is
    a thousandth or less (`RECOMP_SHADOW_NEAR=<part>`, 0.25; 0 is the game's);
  - four times the reach: the map covers 64 units ahead of the camera, not
    16, and 12 around the player (32 in the indoor levels, pods 06 and
    10-12, where the map's edge beside you showed as a straight lit line on
    shadowed walls), so creatures beside and behind you (and at the sides
    of a widescreen view) cast them too;
  - creatures out of view cast theirs; the game drew only those of
    creatures on screen;
  - the ambient birds (FlyingIndigenousAI) cast none once more than 10 units
    above the player's height: their blobs landed far below them. Birds
    taking off nearby keep theirs.
  - the sky stays lit: past the end of the light's depth range (the sky,
    distant backdrops) the game's compare found nothing nearer than "no
    caster", and the far sky darkened in a trapezoid over the map's
    footprint.

  Enhanced also stops shadows at the level's own floors, walls and
  balconies. The game's shadow map holds only its creatures, so a shadow
  went on through everything behind them, onto the floor below or the next
  room's wall. The level is now drawn from the light as well, and a shadow
  ends at the first surface beyond its creature. Glass, water and leaves do
  not stop one, nor does a lift or a door while it moves.
  Things a level can move -- doors, slabs, the stone pillars of Through the
  Jungle -- stop one while they stand still, and a side turned from the light
  takes none through them (a shadow showed on a pillar's side from its top).
  The game's own shadow positions on a wall smear where part of the wall
  faces away from the light, which drew a creature's shadow out into a thin
  spike up the wall (on the console too). They are worked out per pixel
  instead, and the shadow fades where the wall turns away.
  Shiny floors (the wooden one in Halls of Battle) take shadows too: their
  four textures leave the console no room for the shadow map, so the game
  has none there.
  Near the player shadows are drawn some four times finer again, in a map of
  their own, and all their edges are smoothed: a texel of the one map for
  everything was about ten 4K pixels across on the ground at Turok's feet,
  which showed as steps. `RECOMP_SHADOW_FINE=0` has them as before, `1` only
  smooths the edges.
  `RECOMP_SHADOW_LEVEL=0` lets shadows through the level's surfaces again (they
  then fade well below the creature instead, in the indoor levels and pod 05,
  as before;
  `RECOMP_SHADOW_GROUNDED=0`, a diagnostic, fades all of them), and
  `RECOMP_SHADOW_LEVEL=show`, a diagnostic, leaves a hole where a shadow was
  ended. The map's size changes when the game next starts. The
  other changes apply immediately. `RECOMP_SHADOW_DISTANCE`, `RECOMP_SHADOW_AROUND`, `RECOMP_SHADOW_MAP`,
  `RECOMP_SHADOW_OFFSCREEN`, `RECOMP_SHADOW_EXACT`, `RECOMP_SHADOW_SCALE`,
  `RECOMP_SHADOW_FAR_LIT`, `RECOMP_SHADOW_BIRD_HEIGHT` and
  `RECOMP_SHADOW_BIRDS=1` tune Enhanced. `RECOMP_SHADOW_TOLERANCE=<units>` (a
  diagnostic) sets how far in front of the stored shadow caster a surface may
  lie and still count as touching it (0.25 by default).
- The window shows frames straight from the GPU through a swap chain, so it
  resizes and maximises freely (the frame stays 4:3, letterboxed), opens at
  the largest multiple of 640x480 that fits the screen, and **Alt+Enter**
  toggles borderless fullscreen. `RECOMP_VSYNC=1` presents on the monitor's
  refresh; `RECOMP_PRESENT=gdi` goes back to the old 640x480 window.
- On a laptop with two GPUs the game runs on the faster one (the NVIDIA or
  AMD card, not the integrated Intel graphics); `turok_log.txt` names the
  GPU it used on its `[GPU] adapter:` line.
- The game renders above its 640x480: by default at the whole multiple of
  480 lines that covers your monitor's height (3x, 1920x1440, on a 1440p
  screen). `RECOMP_RENDER_SCALE=<n>` sets it (1 to 8, fractions allowed; 1 is
  the Xbox's resolution). The shadow map keeps its own size.
- **Options > Video Options**, in the front end and in the pause menu, sets
  the resolution, widescreen (up to 21:9), fullscreen, VSync, a frame limit
  (up to 240 or off) and PC button icons while you play; see
  [Video Options](GUIDE.md#video-options).
- The menus take the mouse as the PC release's did (with its arrow, if you
  name a PC install), and the main menu ends in **Quit**; see
  [Mouse in menus](GUIDE.md#mouse-in-menus).
- Known issues: environment-map layers
  (water, Tek bow) and cave lighting are not yet compared with the console.

## Project files

Run `py -3 tools/test_stability.py` on Windows with MSVC installed for the
decal lifetime, split-screen wobble, particle cleanup, extraction failure,
shader-cache, heat-haze, controller aiming, pickup animation distance, settings migration and audio-voice
regression checks. Run after building the
Release runtime (the audio test links its resampler library). They need no
disc files; the renderer checks use D3D11 WARP, Microsoft's software device,
and the audio checks use generated PCM. When generated game code is present,
the controller checks also run its on-foot update around the native override,
and the pickup checks run the original visibility and update-distance gates.

| Path | What it is |
|------|------------|
| `src/main.c` | Host entry point: loads the XBE, sets the runtime defaults below, calls the game's entry point |
| `src/game_files.c` | Finds the player's USA disc files, checks `default.xbe`, and extracts a disc image (XDVDFS) into `game` |
| `src/quick_save.c` | Quick save and quick load (issue #62): when, where to, and what of this program's own goes with the game's memory (the toolkit's `kernel/state_save.h`) |
| `src/video_settings.c` | The Video Options page: builds `patch0.tre` from the disc's menus (its `.tre` and screen formats are described there), keeps `turok_settings.ini`, and applies the page's values through the history values the menu writes |
| `src/subtitles.c`, `src/subtitles_text.inc`, `src/subtitles_french.inc`, `_german`, `_spanish`, `_italian` | The subtitles' text by recording and language, their timing and their rows; `recomp_manual.c` finds what is being said and draws them through the overlay the weapon wheel uses |
| `src/weapon_wheel.c`, `src/weapon_pictures.c` | The weapon wheel's picking and picture, and the weapons' pictures: each pickup's model and textures read from the archives and drawn once at start-up (the model format is described there) |
| `src/recomp_manual.c` | Hand-written overrides: D3D's GetVisibilityTestResult (sub_00194B40) completes unfinished tests as visible; DirectSound's idle-voice handler (sub_001B23DD) ignores voices nobody owns (the emulated APU could report one, and quitting a level crashed); with enhanced shadows, the shadow manager's constructor (sub_0017D5C0) takes its map size from `RECOMP_SHADOW_MAP`, the light camera's fit (sub_0017DAF0, through the camera FOV setter sub_0001FD20) its distance and a wider area around the player, and its near plane (sub_0001FD60) a place nearer the player, and the shadow caster check (sub_000F21B0) passes creatures out of view; the box-in-view test (sub_00021A90) settles 95% of its calls natively, with the original's x87 roundings (`RECOMP_CULL_VERIFY=1` checks every answer against the original); D3D KickOff (sub_001984B0/sub_00198480) skips the write-combine flush handshake and the vblank handler (sub_0019D580) drops PMC_INTR's PCRTC bit before its acknowledge spin -- both waited on the toolkit's GPU thread; the movement integrator (sub_00042450) takes a flight path's orientation without rotation collision (Escape Flight's ships tumbled at the ceiling at 120 fps); the aim wobble of scoped guns (sub_0011B220) and drawn bows (sub_0011CD30, sub_0011E9E0, and the update sub_00122CD0 through the view turn sub_001421B0 and aim setter sub_00038E10) steps at most 60 times a second; above 60 fps, the swim states' velocity steering (sub_00148950) acts per second as at 60, and surfacing (the underwater test sub_00144B90 from 0x151D9D) lifts the player to a 60 fps clearance through the set-position sub_0003F380; on ladders, the view turn (sub_001435C0 from the climb sub_0014A920) holds its pitch target within 85 degrees, or with Ladder freelook turns the view as on foot, and the climb update (sub_0014D6A0) and climb exit (sub_0014D7D0) turn the body to the view on the way off; the walk bob (sub_00149BE0) sees the player's speed smoothed over a tenth of a second, so ground where collision moves the player only every other frame no longer shakes the gun up and down (`RECOMP_BOB_TRACE=1` logs it per frame), and above 60 fps a 60 fps frame's time and movement: it plays the player's footsteps, and sends enemies the noise of them, only when the player moved more than 0.1 units in the frame, so from about 80 fps up the steps were silent (issue #53; wading steps, which nothing spaces, are tried at most 60 times a second; its eases, sub_0017F8C0, keep the real time; `RECOMP_FOOTSTEP_FIX=0` as the original); the air states' updates (Jump sub_00142410, JumpBack sub_0014FA50, Fall sub_0014FA70) ease the gun's sideways offset (+0x408) back to the middle with a 0.15 s time constant -- the walk bob restarts its swing at every landing at the point that pushes the gun right, and only standing brought it back, so hopping again and again kept the gun pushed to the right (issue #49; any frame rate, on the Xbox too; `RECOMP_AIR_GUN_CENTRE=0` as the original); the drain of DirectSound's finished-voice list (the pop sub_001AE520 from 0x1B2334) skips an entry whose object is no longer a voice (freed and reused), which crashed in AddRef on the kernel thunk at 0xFE00019C; the scene walk's 4x3 matrix product (sub_000E7570, a fifth of the game thread in dense views) runs natively with the generated code's rounding of each step (`RECOMP_MATRIX_VERIFY=1` runs both and reports any difference); above 30 fps the on-foot movement's mid-fall stall check (sub_0014A020, which ends a fall when the player moved under 0.0005 units this frame) is measured over 1/30 s instead of a frame, through the method it calls just before (sub_001425C0, from 0x14A4CA; multiplayer players reach it through their own sub_001573D0) -- above ~150 fps it landed jumps in mid-air (the player hung for seconds), and Chapter 10's Senate Chambers elevator never reached the top; the earlier form held the check to 0.015 units a second, which a fall starting from rest does not reach above ~500 fps, so jumps hovered there and Withering Heights' trampolines buzzed without lifting the player; above 30 fps the player's ground test (sub_00142170 from 0x14ED9D: the touched surface's normal within 45 degrees of up) counts a too-steep surface as ground until it has been so for 1/30 s -- at high frame rates step edges dropped the player into the fall state at every step (stalls on the Senate's slatted stairs, the gun warping at the top of any staircase); `RECOMP_GROUND_GRACE=0` turns it off, `RECOMP_STATE_TRACE=1` logs the player's state changes (sub_00039FF0); with Keep weapons, the level-start inventory build (sub_00160BC0) marks every weapon SaveFile.hst says is owned as owned and appends the ones the level's weapon set lacks (sub_00160A50), in ID order, before its last step (sub_0015F400) pools the bows' arrows, reading the All Weapons cheat from Cheats.hst (the level start copies it to the player only after the build); FlyingEnemyAI's attack update (sub_0011A3B0, its fire sub_00119750 from 0x11A67F) and the turret fire toss (sub_001267D0) toss their per-frame fire chance (SHOOTFR, SFre) at most 60 times a second per enemy -- above 60 fps the flying levels' fighters and turrets fired ever faster (`RECOMP_ENEMY_FIRE_RATE=0` as the original); trigger zones' box test (sub_000B6490, called from the zone test at 0x832F0) holds a point within 0.01 of a face -- the Senate Chambers' end lift is started by a zone whose box ends exactly at the shaft wall, and a player riding against the wall sat 0.0001 inside going up and 0.0004 outside going down at 144 fps, so the zone's leave and enter events took turns closing and opening the lift and it bounced in the shaft short of the top (`RECOMP_ZONE_TOLERANCE=0` turns it off); above 60 fps the stuck-flier kill (sub_00148E30, from the player update at 0x14EB35 while flying: under 0.005 squared units moved since the last frame for half a second deals the health plus 1000) measures the step as over a 60th of a second -- the test is per frame, so above ~150 fps a pteranodon slowing, turning or just respawned was killed in mid-air on the Flight maps (issue #25; `RECOMP_STUCK_FIX=0` as the original); above 60 fps the "put on a path" event (sub_000A7F50) is not run again for the same actor while the path it started has run under a quarter of a second -- Withering Heights' trampolines (TreehouseJumpers) fire it on contact to carry the player up an arc, and at 400+ fps the first steps of the arc were small enough that the player still touched the pad, so the arc restarted dozens of times, holding the player there and killing them with "fall" damage from the snaps (`RECOMP_PATH_RESTART_FIX=0` runs every firing); above 60 fps the simple walk's "stuck" test (sub_00044580, through the mover sub_00041C90 from 0x4468D: two tries under a thousandth of the step, and the next is lifted 0.01) takes the fraction of a 60 fps step -- at 300+ fps a float's rounding of the position alone passed it, so cutscene actors walked in place on faint slopes (Through the Jungle's intro, past the gate; `RECOMP_STEP_LIFT_FIX=0` as the original); above 60 fps the minigun's update (sub_0011F020) moves its spin sound's pitch (+0x2F8) by the frame time instead of a fixed step a frame -- the change it made is rescaled where it reaches the sound (sub_00085370, from 0x11F17D), so the spin-up rose faster and higher the higher the frame rate (`RECOMP_MINIGUN_PITCH_FIX=0` as the original); the world rumble (sub_00054120, from the scripted Rumble event) measures a rumble from right at a single-player character -- its own held gun -- from its eyes (EYEHEIGHT, +0x860) instead of its feet: the pistol's rumble has a radius of 2 at the muzzle, 2.13 above the feet standing, so it rumbled in multiplayer (whose characters' position is high on the body) but not in single player (`RECOMP_GUN_RUMBLE_FIX=0` keeps the feet, `RECOMP_RUMBLE_TRACE=1` logs each rumble with every player's distance); a multiplayer character (vtable 0x225020) shrinks its gun offsets (+0x408, +0x40C, +0x1A70, +0x1A74) to 0.4 on every change of state (through the set-state sub_00039FF0), as single player's movement states do (sub_00145FE0) -- the walk bob eases the gun towards the start of its swing, the right, and switching between forward, strafe and attack faster than half a step kept it there, so the gun crept right until almost off screen (any frame rate, on the Xbox too); Club hold (PC Settings) "charge": the war club's attack-pressed method (sub_00123D10) does nothing from Idle, so a tap swings on release (its released method, sub_00123DC0) and a hold reaches the charged strike (its update, sub_00123B50, after a second) with no swing first (issue #22); Fall damage (PC Settings) changes the player's fall-damage speeds (+0x8B0, +0x8B4) for the duration of the landing (sub_0014B360) and the falling-scream check (sub_0014CA80), the only readers: Half doubles their span, Off puts them out of reach; Look limit (PC Settings) sets the game's pitch limit ([0x221420], read by the on-foot look, the other aiming states and Ladder freelook) to 70 or 85 degrees each frame; `RECOMP_FALL_TRACE=1` logs falls, every hit on a player with its caller (sub_00143C70, multiplayer sub_00155920), the pteranodon's world and actor collisions (sub_0014CC30, sub_0014CDE0), long falls frame by frame, the player's moves down through the set-position (sub_0003F380) and along paths (sub_00080EE0, restarts through sub_0007FA50) with the calling code, and, in multiplayer, traps writes to the player's health; D3D's BlockOnTime (sub_00198650) runs with a watcher (src/d3d_wait.c); XAPI's seven functions under XInputOpen, XInputGetState and XInputSetState take the pads straight from the host instead of from an emulated USB bus (`RECOMP_NATIVE_USB=0` as the original); DirectSound's twenty-seven functions that reached the sound chip set up the toolkit's own mixer instead, playing from the game's memory (sub_001B2A80 to sub_001B58D3; `RECOMP_NATIVE_SOUND=0` as the original, on the emulated chip, where the volumes, sub_001B3F21, and the playing position, sub_001B3BCA, still reach its registers by a call instead of a fault for each unless `RECOMP_APU_DIRECT=0`); `RECOMP_PATH_TRACE=1` logs path components' direction changes and door actions (lifts, doors) with the return addresses on the stack; `RECOMP_SPIDER_TRACE=1` logs the spider mine's state and physics at each jump press (the player's jump binding sub_0014E800, which refuses only while the spider is in its jump state, 6) and every 50 ms while it is steered (sub_00145BD0) |
| `src/dlss_bridge.cpp` | `dlss_bridge.dll`: NVIDIA DLSS as DLAA for Temporal AA's "dlaa" (NGX D3D11: initialise with a project id, check DLSS is available, create the DLAA feature at the scene's size, evaluate it with the scene's colour before the HUD, its depth as R32_FLOAT, the motion vectors and the jitter). On the toolkit's Direct3D 12 and Vulkan renderers it records in the renderer's own command list instead (Vulkan: built in when the SDK's and Khronos's Vulkan headers are there). Built only with NVIDIA's SDK; the renderer loads it when "dlaa" is chosen |
| `src/vy_watch.c` | Diagnostic: a CPU data breakpoint on one guest dword of the game thread, recording each writing instruction (resolve with the build's .map) and the values written; under `RECOMP_FALL_TRACE`, `RECOMP_VY_WATCH=1` watches the player's vertical speed, `=y` its height, `=p` its path position, `=g` the gun's sideways offset, reported every quarter second (`RECOMP_BOB_TRACE=1` also logs the walk bob's sideways target, sub_0017F8C0 from 0x149FB5) |
| `src/native_d3d.c` | The game's Direct3D library as native code: its functions keep the device object and render state where the game has them, and hand each draw to the renderer's thread through the toolkit's `gpu_queue`. Their originals in `src/recomp/gen` are renamed `_gen` when it is generated |
| `src/shadow_level.c` | The level's floors, walls and ceilings read from the game's memory, for the shadow map (Shadows "enhanced") |
| `src/bodies.c` | Keep bodies: a dead enemy's model and gear handed to plain actors as the game removes it, what shots do to them, their limit and their fade |
| `src/texture_pack.c`, `tools/export_textures.bat` | Texture export, and the player's files matched with the game's textures; the toolkit's `texture_image.c` reads and writes the pictures and `texture_loader.cpp` loads them in the background |
| `src/shader_seed.c`, `src/shader_seed.inc` | The pixel shaders to compile at a machine's first start |
| `src/d3d_wait.c` | D3D BlockOnTime's lost wake-up: it patches a software method into the fence slot it waits for and sleeps until the method runs, trusting the slot while DMA GET is 8 KB short of it; the executor left GET unpublished while it took a call to be open, which was most of the time, so the patch could land in a slot already read and the game froze with the GPU idle past the fence. The cause is fixed in the toolkit's walker (a called buffer's JUMP back to its CALL now closes the call, so GET is published through the walk; `RECOMP_PB_JUMP_RETURN=0` undoes it). As a backstop a watcher sets the wait's event once it has lasted 5 ms with the GPU past the time waited for on two looks running (`RECOMP_BLOCK_WATCH=0` turns it off, `RECOMP_BLOCK_WATCH_MS` sets the 5; `RECOMP_BLOCK_WATCH_TEST=<n>` loses every n-th wake-up to exercise it) |
| `seeds/manual_seeds.json` | Functions only reached through pointers (XPP init) |
| `seeds/recomp_extra_seeds.json` | Functions the disassembler misses, found by the upstream recompiler or at runtime (`tools.seed_from_log` on an `[ICALL] Failed to resolve` log). Includes the player-action thunks (`mov eax,[ecx]; mov [ecx+0x3A4],0; jmp [eax+N]`) reached only through runtime-built tables; without them fire, pause and previous weapon did nothing. `py -3 tools/scan_missed_functions.py <default.xbe> src/recomp/gen` lists code still missing (after switch tables, in gaps) to seed; its remaining five hits are data or interior addresses |
| `patches/xboxrecomp-aknavj-turok.patch` | The toolkit changes as one diff against aknavj 11a8aa1 |

## Runtime switches

`main.c` turns these on by default; set one yourself to override it.

| Variable | Why |
|----------|-----|
| `RECOMP_NATIVE_GPU=1` (the default) | Draws natively: no push buffer and no graphics chip. `0`: the game's own Direct3D library and the emulated chip, as before; `compare`: both, reporting any difference (slow) |
| `RECOMP_PB_EXEC=1` | Executes the GPU pushbuffer (with `RECOMP_NATIVE_GPU=0`; `RECOMP_NV2A_*` too only matter there) |
| `RECOMP_NATIVE_SOUND=1` (the default) | DirectSound plays through a mixer of ours. `0`: through the emulated sound chip, as before; the other `RECOMP_APU_*` switches that change how it is emulated only matter there |
| `RECOMP_AC97_READY=1` | Starts the emulated sound chip when it is asked for; the game's sound init spins forever without it |
| `RECOMP_FB_WINDOW=1` | Opens the game window |
| `RECOMP_NV2A_NATIVE_FENCES=1`, `RECOMP_VBLANK=1`, `RECOMP_TITLE_KEVENTS=1`, `RECOMP_HEAP_RECLAIM=1` | The fork's fence, vblank and event handling; D3D's waits hang without them |
| `RECOMP_PRESENT_SCANOUT=1` | Shows the display buffer the game registered, not whichever surface was drawn last |
| `RECOMP_FPS_CAP=vblank` | One flip per emulated vblank; the title overlay only draws on frames that saw one |
| `RECOMP_USB=1`, `RECOMP_USB_NDP=4`, `RECOMP_USB_PORT=2`, `RECOMP_XINPUT_SLOT=auto` | The emulated USB controller, fed by an XInput pad, on the root port XAPI calls controller 1; only used with `RECOMP_NATIVE_USB=0`, as the pads are otherwise read directly |

Native rewrites. A few of the game's hottest functions run as native code
instead of the generated code, each checked against the original over
millions of calls: animation-channel decoding (`sub_000765B0`), a 4x4 matrix
product (`sub_000230E0`) and object lighting (`sub_00036D00`, lifted again
from the game's instructions by `tools/x86_lift.py` with registers and x87
values in locals; the lifted file, like `src/recomp/gen`, is made from the
XBE and not kept here, and without it the generated code runs). Together a
sixth more frame rate where the game thread is the limit.

A second round (2026-11-23), from a profile of the game thread standing in
the Chapter 1 jungle: three leaf functions written natively the same way --
a 4x4 matrix product (`sub_00015DE0`), a bounding box moved by a matrix
(`sub_0017F940`) and a clamped running total (`sub_0001A980`) -- about 7%
more frame rate; and four more lifted by `tools/x86_lift.py` into
`src/native/` (`sub_00070930`, `sub_00022ED0`, `sub_0002FD10`,
`sub_00070DF0`; the commands are in `src/recomp_manual.c`, "Lifted
leaves"), about 4% more. At 480p the test scene went from about 177 to 199
fps. The three native ones were checked over 30 million calls with no
difference; the lifted ones from RAM snapshots, the only differences being
counters other threads advance meanwhile.

A third round (2026-11-25): twenty more lifted the same way, now that
`tools/x86_lift.py` also handles switch tables, indirect calls, integer x87
loads and stores, division and the x87 transcendentals -- the culling chain
(`sub_000200C0`..`sub_000223F0`), animation and skinning (`sub_000725F0`,
`sub_0008DD10`, `sub_0008E1D0`), the scene's mesh and actor walks
(`sub_000E8260`, `sub_000EE850`, `sub_000EEB10`, `sub_00032230`,
`sub_0003CFB0`) and others, together over 40% of the game thread. At 480p
the test scene went from about 195 to 245 fps; the GPU command executor,
not the game thread, is now the limit there. The RAM-snapshot check
(`RECOMP_LIFT_VERIFY`) found no more differences between the lifted and
generated code than between the generated code and itself
(`RECOMP_LIFT_VERIFY_SELF=1`).

The executor was then made cheaper (in xboxrecomp): index lists, inline
vertices and vertex-program and constant uploads are taken a packet at a
time instead of a word at a time; the frequent state methods (the
constant-load cursor alone is a quarter of them) jump straight to their
handlers instead of passing a hundred-odd tests first; the per-draw scans of
the vertex program are kept until a program word is loaded; and the check of
whether an address is contiguous memory keeps sixteen answers, for gaps
between blocks as well as for blocks, instead of scanning the block table
for most of them. The test scene at 480p went from 245 to 275-290 fps, and
the game thread is the limit again; at 2160p (about 120 fps) the graphics
card is.

Three more were lifted after that, the last of the busy ones the lifter had
refused: the actor draw (`sub_000448D0`), its distance fade
(`sub_0003C9E0`, which returns its factor on the x87 stack, as does a
virtual call inside it, and runs under the draw distance setting's
override) and an animation channel decoder (`sub_00076760`, whose square
roots are scalar SSE). 27 in all; the test scene at 480p is at about 298
fps, against 182 with `RECOMP_NATIVE_LIFTED=0`.

A fourth round lifted the next thirty by time on the game thread, among
them the in-view test's fallback (`sub_00021A90`), the update-distance
check (`sub_0003B110`) and the three earlier hand-written leaves
(`sub_00015DE0`, `sub_0017F940`, `sub_0001A980`), whose lifted bodies are
faster than the hand-written ones (those still run with
`RECOMP_NATIVE_LIFTED=0`). The ones with a wrapper of their own call the
lifted body through `sub_X_lifted`. `sub_00089580` stays generated (it
returns with four values on the x87 stack). 57 lifted; the test scene at
480p went from about 298 to 330 fps (195 with `RECOMP_NATIVE_LIFTED=0`).
`RECOMP_LIFT_VERIFY` found no difference beyond what the generated code
shows against itself (`RECOMP_LIFT_VERIFY_SELF=1`).

At 2160p the graphics card is the limit, and nearly all of its time went on
shading the foliage's pixels, about eleven layers deep: every pixel writes
its own depth (the NV2A's rounding, polygon offset and depth range), which
kept the card from rejecting a hidden pixel before shading it. The pixel
shaders now declare that the depth they write is never below the one the
card rasterises (the geometry shader puts that below the true depth by the
triangle's change across a few pixels), so hidden pixels are rejected first;
what is drawn is unchanged (checked per multisample with a shader that
marks any pixel breaking the promise, at 2x, 4x and 8x MSAA). Draws with a
polygon offset, or a depth range that clamps, keep the old way. The test
scene at 2160p went from 122 to 185 fps (210 to 295 with 3D width "screen";
1440p 238 to 283). `RECOMP_EARLY_DEPTH=0` turns it off.

A fifth round lifted 46 more: the next thirty of the game's by time, and
sixteen functions of the Xbox D3D library that write the GPU's commands
(texture and render state, draw calls). Those were left alone before,
because the GPU thread reads the commands while they are written; they are
now lifted with `--ordered`, which keeps every memory access in the
original order, as the generated code does. 103 lifted; the test scene at
480p went from about 308 to 324 fps, and then the GPU thread was the limit.
Most of that thread's lost time was in the kernel: it handed its queued
work to the driver (a D3D11 `Flush`) at every one of the game's GPU waits,
about thirty a frame. It now does so at every eighth, and before waiting on
one not yet handed over (`RECOMP_SYNC_FLUSH=<n>`, 1 for each). The test
scene went to about 419 fps at 480p, 340 to 357 at 1440p and 181 to 185 at
2160p. `RECOMP_LIFT_VERIFY` again found no difference beyond the generated
code against itself.

A sixth round (2026-12-26) lifted 285 more at once. What was left was spread
thin: the busiest was under 5% of the game thread, and 270 functions shared
the rest. `tools/find_lifts.py` takes a list of addresses (from a profile of
sixteen levels), works out by itself which calls leave a float on the x87
stack -- the one thing a lift had to be told -- and lists what it can lift in
`native_lifts.json` and `src/recomp_manual.c`. Nobody has read them, so they
keep the game's memory accesses in its order but for their own stack
(`--shared`). `RECOMP_LIFT_VERIFY` now also checks each function's 1st, 2nd,
4th, 8th... call, leaves out calls that reach the kernel, which cannot be
undone, and can start late (`RECOMP_LIFT_VERIFY_AFTER=<s>`) or take named ones
alone (`RECOMP_LIFT_VERIFY_ONLY=<names>`): over 40,000 checks in some fifteen
levels found nothing the generated code does not show against itself (three
tiny ones, `sub_00024AA0`, `sub_000B6490` and `sub_00104C8C`, never came up
and were read instead). 389 lifted.

Together with the profile-guided build ("Build", above), at 480p on DX12 with
no frame limit: Dark Jungle 4 went from 400 to 480 fps with the lifts and to
580 guided, the first combat flight from about 510 to 820 and 910, the bowl
of Enemy Patrols from 1000 to 1170 and 1230. Where the render thread is the
limit there is little (the T-Rex's area 615 to 650). A faster game thread
first made some of those slower: while the game waited for a fence, the
render thread set an event for every record it read, a third of its time. It
now sets one, at the record waited for (`gpu_queue.c`).

| Variable | What it does |
|----------|--------------|
| `RECOMP_NATIVE=0` | Runs the generated code for all of them (`run_original_code.bat`), to tell whether one is behind a problem |
| `RECOMP_NATIVE_ANIM=0`, `RECOMP_NATIVE_MATRIX4=0`, `RECOMP_NATIVE_LIGHTING=0`, `RECOMP_NATIVE_LEAF=0` (the three native leaves), `RECOMP_NATIVE_LIFTED=0` (the 389 lifted ones) | The same for one |
| `RECOMP_ANIM_VERIFY=1`, `RECOMP_MATRIX_VERIFY=1` (also the native leaves), `RECOMP_LIGHTING_VERIFY=<n>`, `RECOMP_LIFT_VERIFY=<n>` (the lifted leaves) | Run both and report any difference (lighting and lifted leaves: every nth call, from guest RAM snapshots; `RECOMP_LIGHTING_VERIFY_AFTER=<s>` starts it later, `RECOMP_LIGHTING_TRACE=1` with the traced copies from `tools/lift_trace.py` names the first differing block and store) |

Useful while debugging:

- `RECOMP_PAD_SCRIPT=62000:start,66000:start,...` presses buttons at set
  times (ms since the first controller poll)
- `RECOMP_FLIP_DUMP_DIR=<dir>` with `RECOMP_FLIP_DUMP_AFTER_SEC=<s>`,
  `_EVERY=<n>` and `_COUNT=<n>` saves consecutive frames as BMPs
- `py -3 ..\xboxrecomp_fork\tools\symbolize.py build\Release\turok_evolution.map <RIP>`
  on a `[CRASH]` line
- `RECOMP_HWWATCH=<guest address>` with `RECOMP_HWWATCH_SEC=<s>` sets a
  hardware watchpoint on one guest byte after that many seconds and prints
  each instruction that touches it (symbolize the RIPs as above)
- **F11** in the game window writes `capture_<n>.txt` (every GPU batch of
  the next frame: textures, combiners, depth/blend/fog state, screen extent)
  and `capture_<n>.bmp` beside the exe
- `RECOMP_HITCH_MS=20` logs every frame that took longer than 20 ms, with a
  timestamp and what the frame spent its time on: draw phases, shader
  compiles (count/ms), texture creation and uploads, GPU sync waits, new
  render targets, generic-shader and skipped draws, and the guest's file
  reads. `RECOMP_SHADER_GENERIC=1` draws everything with the generic pixel
  shader, to check it against the compiled ones. The periodic GPU report
  (`RECOMP_PB_REPORT_MS`) stalls ~0.5 s each time, so it is off by default
- `RECOMP_FPS_LOG=5` logs the frame rate and the worst frame every 5
  seconds. Use it to measure speed: a hitch threshold that most frames
  cross logs a line per frame, and those writes slow the game down
  considerably (a run that measured 40 fps that way ran at over 100)
- Geometry cache (toolkit, `nv2a_pb_exec.c` / `nv2a_gpu.cpp`): every
  vertex-program draw's vertices were converted to floats and uploaded on
  the GPU-command thread each time, and dense jungle at 4x draw distance
  draws the same plant meshes thousands of times a frame (Chapter 6: that
  thread at 93%, 44% of it converting; 54 fps). Each draw is now keyed by
  its vertex bytes (inline data by content, memory buffers also by
  address), formats and index list; a key seen twice is kept as an
  immutable D3D11 buffer and later draws bind it (99% hits, ~70 MB; the
  same spot ran at 120 fps). `RECOMP_GEOMETRY_CACHE=0` turns it off,
  `RECOMP_GEOMETRY_STATS=<s>` logs hits, entries and size
- `RECOMP_GPU_PROFILE=<s>` (toolkit) times draws on the GPU and logs the ten
  costliest kinds every <s> seconds -- combiner stages, textures, blending,
  pixels shaded. Point-blank rocket explosions turned out to be ~26 Mpix per
  sprite batch at 1920p: the game draws its 3D view into a surface twice the
  screen's width (its own anti-aliasing), so 4x scale renders 5120x1920.
  1440p roughly halves that cost.
- `RECOMP_DRAW_ONLY=<first>-<last>`, `RECOMP_BATCH_INFO=<s>:<first>-<last>`
  and `RECOMP_DEPTH_DUMP=<s>` isolate, describe and dump GPU batches
