# EvolutionRecomp

Each release has a Windows and a Linux build of the same source. Linux is
documented in [LINUX.md](LINUX.md); the behavior and performance figures below
describe the Windows build.

A static recompilation of **Turok: Evolution** (Xbox, USA) to native Windows,
built with the xboxrecomp toolkit
([sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp), with the
Direct3D 11 renderer from [aknavj's fork](https://github.com/aknavj/xboxrecomp)).

The game's x86 code is translated to C and compiled into a Windows `.exe`;
the Xbox kernel, GPU (NV2A) and audio (MCPX APU) are provided by the
xboxrecomp runtime. **No game code or data is in this repository.** You need
your own disc image, and the C code is generated from it on your machine.

This branch (`d3d11-fork-experiment`) renders on the GPU. `main` is the older
CPU-renderer build (about 9 fps on the title screen).

## Status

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
- Keyboard and mouse work too, merged onto controller 1 (see Controls).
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
  [Video Options](#video-options).
- The menus take the mouse as the PC release's did (with its arrow, if you
  name a PC install), and the main menu ends in **Quit**; see
  [Mouse in menus](#mouse-in-menus).
- Known issues: environment-map layers
  (water, Tek bow) and cave lighting are not yet compared with the console.

## Playing

You need your own copy of Turok: Evolution for the original Xbox, **USA**
release. Start `turok_evolution.exe`:

- Put your disc image (`.iso`, a full image of the disc, or a trimmed
  `.xiso`) beside the program, and it is extracted once into a `game` folder
  there (about 2.5 GB).
- Or, with no image beside it, the program asks for the image or for the
  `default.xbe` in a folder of already extracted files.

The folder is remembered in `turok_settings.ini` (`[paths] game_dir`), and the
game's `default.xbe` is checked to be the USA release's (SHA-1
`25e1d77b216a2e557d7a5de6266cda64ae62627b`): the recompiled code is that
executable's, so other releases are refused. `RECOMP_GAME_DIR` names the
folder by hand. Saves go in that folder's `udata`.

If the graphics driver stops working while the game runs (Windows resets it, or
it is updated), the game says so and closes. It used to quit without a word or
stay on its last frame (issue #44). The log has a `device lost` line with the
reason; `RECOMP_GPU_LOSE=<seconds>` tests it.

If the game crashes, the details are in `turok_log.txt` beside the program
(the run before is kept as `turok_log.prev.txt`, so starting again does not
lose it), and a crash dump in the `CrashDumps` folder beside it
(`turok_evolution_<date>_<time>.dmp`, under a megabyte: every thread's
registers and call stack). Please include both when reporting a crash. A run
with stderr redirected writes the log there instead.

The game's shaders are translated to HLSL and compiled as each one first
appears. Compiled shaders are kept in `%LOCALAPPDATA%\xboxrecomp\shadercache`,
so each one is compiled once per machine, and new ones compile in the
background rather than in the frame that needs them: until a pixel shader is
ready its draws use a slower generic shader, and a draw whose vertex shader is
still compiling is skipped for those few frames. The first time a scene is
ever seen may show that briefly; after that it plays without compiling at all.
`RECOMP_SHADER_CACHE=<folder>` moves the cache (`0` turns it off) and
`RECOMP_SHADER_ASYNC=0` compiles in the frame instead, as before.
The shaders this machine has used are also listed there
(`turok_evolution.variants`), and the 256 pixel and 256 vertex shaders used
most recently are loaded in the background when the game starts, so a
level's first frame no longer makes them (11 ms of it at the jungle's
start); after a shader change they are compiled then instead of in play.
`RECOMP_SHADER_PRELOAD=0` turns that off.
A machine's first run has no such list, so the game brings one
(`src/shader_seed.inc`, made by `tools/make_shader_seed.py`): the 203 pixel
shaders the whole game was seen to use, compiled in the background in the
first 20 seconds or so (`RECOMP_SHADER_SEED=0` turns that off). They are the
renderer's own settings. The vertex programs are the game's, built by it as it
runs, and are not included: those still compile when first needed. At
Chapter 10's start, with an empty cache, half of the new things were over
2.1 s late on Direct3D 12 and are now 0.2 to 0.4 s; on Vulkan 0.49 s became
0.34 s. The longest is still about 1 s. The renderer's own first shaders
compile side by side, so the first picture of a first run comes about 0.1 s
sooner.
On Direct3D 12 and Vulkan a draw also needs a pipeline, the driver's own
compile of its shaders and state. New ones are made in the background and the
draw is left out until then, so objects appeared a few frames late, some 300
draws at a level's start, in every run. The pipelines a run uses are now
listed beside the shaders (`turok_evolution.d3d12.pipelines`,
`turok_evolution.vulkan.pipelines`), and the next run makes them in the
background as their shaders load, the 1024 used most recently, ahead of the
draws (`RECOMP_PIPELINE_PRELOAD=0` turns that off). What a machine has never
drawn before can still appear late once. With `RECOMP_SHADER_ASYNC=0` a draw
waits for its pipeline too, so nothing is left out.
That once could be seconds: a new model waited for its vertex shader behind
the pixel shaders, then for a pipeline with the generic pixel shader (the
driver takes most of a second over each), and was left out again while its
own pipeline was made. Now vertex shaders go first, up to 6 threads compile
where it was 3, a draw keeps its generic pipeline until its own is ready, and
Vulkan compiles the generic shader once and links it into each pipeline
(`RECOMP_VULKAN_PIPELINE_LIBRARY=0` turns that off). In Chapter 10, with the
shaders on disk and no pipelines, nothing new was more than 0.2 s late; with
neither, most things are under 0.3 s and the longest about 1 s. The log has a
`late draw` line for anything over a quarter of a second (`RECOMP_LATE_LOG=1`
for all), and `RECOMP_STAND_IN=0` leaves draws out instead of using the
generic shader.
Vertex layouts are cached separately for each attribute mask. A shader
that fails compilation or creation is remembered for the rest of the run,
using the generic pixel shader where available, rather than retried on
every draw. Restart the program to retry after fixing the compiler or driver.
A pipeline the driver refuses to make on Direct3D 12 or Vulkan is likewise
replaced by the generic shader's, where there is one, instead of leaving its
draws out for the whole run (`RECOMP_PIPELINE_REFUSE=1` tests that with all of
them: slower, and the same picture).

On a PC with more than one GPU the game takes the high-performance one;
`RECOMP_GPU_ADAPTER=<part of its name>` (`AMD`, `Intel`, `RTX`...) takes
another. The log's `[GPU] adapter:` line names the GPU in use, its
vendor and device IDs and its driver version -- worth quoting with any
report of a rendering fault. A pixel's depth is worked out from values that
every driver interpolates alike, also on triangles it has to clip (the ground
at the player's feet); `RECOMP_DEPTH_INTERP=screen` goes back to the earlier
way, which is suspected of dropping such a triangle for a frame (black
flicker) on some AMD cards.

Audio voice updates synchronize with their own mixer slice: the mixer waits
while the game has a voice locked for a restart or data change. The game also
locks a playing sound to move it or set its volume. The mixer used to leave
such a sound out of that 0.7 ms slice, which clicked, several times a second
while walking (issue #51); it now plays the other sounds first and then waits
for the lock, up to 0.5 ms a slice (`RECOMP_APU_LOCK_WAIT`, in microseconds; 0
is the old way). `RECOMP_APU_DIAG=1` counts the waits. A one-shot
sound also drains its resampler before being reported finished, preserving
short effects and the ends of longer samples.
An idle notification that became stale after a voice restart is rejected
by the shared DirectSound completion handler, covering both interrupt and
synchronous servicing before either can unlink the new playback. This
matters for rapid repeated effects such as pistol shots. Set
`RECOMP_APU_EVENT_TRACE=1` to log starts, first mixed contributions and stale
idle notifications while diagnosing audio.
3D sounds are placed by the game's own filters, one for each ear, with the
delay between them. The code taken from xemu read the filters' bytes as two's
complement (they are sign and magnitude, so small negative values became
nearly full scale), brought both ears to the same loudness, and sent the left
ear's sound to both sides: every 3D sound was garbled and came from the
middle (issue #51). They now read as the game wrote them, keep their
difference in level and go to their own sides. How loud the console plays them
against 2D sounds is not known. At first they came out 2.5 to 3 dB louder than
they had always been here, and the music seemed too quiet; they are now on
average as loud as before (measured on the game's own sounds in two levels).
The game often stops one sound to play the next (steps, swings), or turns one
that is playing down to nothing. Both cut its wave off mid-swing, a faint tick,
some fifty in twenty seconds of fighting. A stopped sound now dies away within
a few milliseconds and a new volume is reached over 0.7 ms
(`RECOMP_APU_VOLUME_RAMP=0`: at once).
The sound is paced by the output queue as well as the clock: the APU thread
keeps about 43 ms of sound queued for XAudio2 (`RECOMP_APU_QUEUE`, in 5.3 ms
packets, default 8) and runs above the game's threads. With only the lead
the start happened to leave (about 21 ms) and the system timer at its default
15.6 ms, a game running uncapped at 600+ fps could drain the queue, and the
sound popped and crackled. `RECOMP_APU_DIAG=1` logs the queue once a second,
and `RECOMP_XA2_TEST_LOSS=<seconds>` drops the device that often, to test
reopening it.
The audio DSPs find their scratch and FIFO memory through page tables that
DirectSound keeps in contiguous memory. They are read the way the voice
processor reads its own tables: a live contiguous block owning the page wins
over a later ordinary use of the same page number. Read through the general
lookup, a table could come back as unrelated RAM above 60 fps in Flight
multiplayer (where the game reuses page numbers far more often); the DSPs then
mixed from nowhere (static until restart) and wrote their scratch over
whatever those garbage entries named, the pushbuffer among it (issue #25).

## What you need to build it

- An original Xbox disc image of Turok: Evolution (USA), XISO format
- Windows 10/11 with Visual Studio 2022 or later ("Desktop development with C++",
  which includes CMake)
- Python 3.10+ with `pip install capstone`
- [xdvdfs](https://github.com/antangelo/xdvdfs) or extract-xiso
- Optional, for Temporal AA's "dlaa": NVIDIA's DLSS SDK
  ([github.com/NVIDIA/DLSS](https://github.com/NVIDIA/DLSS), built against
  v310.9.16) -- `include/` (the `nvsdk_ngx*.h` headers),
  `lib/nvsdk_ngx_d.lib` (from `lib/Windows_x86_64/x64`) and
  `bin/nvngx_dlss.dll` (from `lib/Windows_x86_64/rel`) under `DLSS_SDK_DIR`
  (default `../sdk/dlss/v310.9.16`). It is NVIDIA's, under NVIDIA's RTX SDKs
  license, and is not part of this repository. Without it the build makes no
  `dlss_bridge.dll` and "dlaa" falls back to the recompilation's own TAA.
- Optional, for the Vulkan renderer: Khronos's
  [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) (built
  against v1.4.304) as `Vulkan-Headers/`, and Microsoft's
  [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases)
  release (v1.8.2505.1, `dxc_2025_07_14.zip`) unpacked as `dxc/`, both under
  `XBOXRECOMP_DEPS_DIR` (default: `deps/` beside the toolkit's folder).
  `dxcompiler.dll` and `dxil.dll` are copied beside the program. Without them
  the program has Direct3D 11 and 12 only, and starts on Direct3D 11 when
  Vulkan is chosen.

### NVIDIA DLSS

Temporal AA's "dlaa" uses NVIDIA DLSS (Deep Learning Super Sampling) as DLAA.
NVIDIA, DLSS and their logos are trademarks of NVIDIA Corporation. The DLSS
runtime, `nvngx_dlss.dll`, is NVIDIA's and ships beside the program under
NVIDIA's license (`NVIDIA_DLSS_LICENSE.txt` in the release). It is loaded
only through `dlss_bridge.dll` (`src/dlss_bridge.cpp`, the only code that
links NVIDIA's SDK), and only when "dlaa" is chosen.

DLSS on D3D11 faulted the GPU at random (an MMU fault in NVIDIA's own
kernels, and Windows reset the driver; issues #43 and #21), most often in
heavy frames: underwater, explosions, multiplayer. It happened with any
DLSS model, at either 3D width and with no motion given at all, and even
with the GPU idle before each call. Handing the queued GPU work to the
driver before and after each DLSS call (still done; `RECOMP_DLSS_FLUSH=0`
leaves it out) made it rarer, not gone. So the renderer stays on Direct3D
11 and DLSS runs through Direct3D 12: `dlss_bridge.dll` makes a small
Direct3D 12 device on the same graphics card, the two share four textures
(colour, depth, motion in; the result out) and a fence, and each frame the
renderer copies its inputs in and signals, DLSS's Direct3D 12 path runs, and
the renderer waits and copies the result out. At 7680x2160 that took 8.5 ms
a frame against 11 ms on Direct3D 11. `RECOMP_DLSS_D3D11=1` runs DLSS on
Direct3D 11 as before, and so does any failure to set Direct3D 12 up.
`tools/stability/dlss_d3d12_live.cpp` drives the bridge on a real RTX card
(not part of the suite). Motion that would reach a frame ago from outside the
image is also kept to the image's edge, and over-long or non-finite motion
is dropped. If the GPU is lost or the frames stop with DLAA on, the log
lists the last 48 DLSS calls.

## Setup

The layout this project expects, side by side:

```
Recomp/
  turok/Turok - Evolution (USA)/   extracted disc (default.xbe, supertree*.tre, Data/)
  xboxrecomp/                      sp00nznet/xboxrecomp: only its disassembler is used
  xboxrecomp_fork/                 MarkPremier/xboxrecomp, branch turok-evolution: the runtime
  turok_evolution/                 this repository, branch d3d11-fork-experiment
```

1. **Extract the disc**

   ```
   xdvdfs unpack "Turok - Evolution (USA).iso" "turok/Turok - Evolution (USA)"
   ```

   The code generation below reads `default.xbe` from this folder. At run
   time the program finds the files itself (see [Playing](#playing)); the
   folder in `src/main.c`'s `YOUR_GAME_DIR` is one it tries before asking.
   `RECOMP_GAME_SETUP=1` makes it look only beside the program, as a new
   install does.

2. **Get both toolkits**

   ```
   git clone https://github.com/sp00nznet/xboxrecomp.git xboxrecomp
   git -C xboxrecomp checkout f0f8a461496a4f23d9b0aeaa284b8d70ba7ab82b

   git clone -b turok-evolution https://github.com/MarkPremier/xboxrecomp.git xboxrecomp_fork
   ```

   `turok-evolution` is aknavj's `modded-software-aknavj-rebased` (11a8aa1)
   plus this game's fixes, one commit each: the utility-drive cluster size,
   RunPushBuffer handling in the DMA walker, USB address resolution, vblank-
   locked flips, anti-aliased surfaces and present, shadow-map stages, and
   unmapping dynamic buffers before drawing (the flicker fix).
   `patches/xboxrecomp-aknavj-turok.patch` holds the same changes as one diff
   against 11a8aa1, if you would rather apply them yourself.

   The upstream `xboxrecomp` clone stays as it is: don't patch it or build
   against it. Built with it, the game boots but has static for sound, no
   input and broken 3D, so the configure step refuses it.

3. **Generate the C code**

   The fork's own disassembler misses about a thousand functions, so the
   upstream one runs first and its output feeds the fork's later stages:

   ```powershell
   $xbe = "$PWD\turok\Turok - Evolution (USA)\default.xbe"
   $out = "$PWD\disasm_out"

   cd xboxrecomp
   py -3 -m tools.disasm $xbe --force -o $out `
       --seed-functions ..\turok_evolution\seeds\manual_seeds.json `
       --seed-functions ..\turok_evolution\seeds\recomp_extra_seeds.json
   Copy-Item "$out\*.json" ..\xboxrecomp_fork\tools\disasm\output\ -Force

   cd ..\xboxrecomp_fork
   py -3 -m tools.func_id $xbe
   py -3 -m tools.abi_analysis $xbe
   py -3 -m tools.recomp $xbe --all --split 250 `
       --gen-dir ..\turok_evolution\src\recomp\gen `
       --exclude-manual ..\turok_evolution\src\recomp_manual.c
   ```

   - Do **not** pass `--text-only` to `tools.disasm`. The Xbox libraries the
     game links (D3D, DSOUND, XPP, XMV) are barely swept without it.
   - `--exclude-manual` is required. Without it the hand-written overrides in
     `src/recomp_manual.c` conflict with the generated code.

4. **Build** (from `turok_evolution/`, in a Developer PowerShell for VS)

   ```
   cmake -S . -B build -DXBOXRECOMP_DIR=../xboxrecomp_fork
   cmake --build build --config Release --parallel
   ```

   With the PC release installed, `-DRECOMP_PC_EXE=<path>/Turok4.exe` gives
   the program and its window that release's icon, and the menus its mouse
   arrow (taken from your copy at configure time, the icon by
   `tools/extract_icon.py`; neither is in this repository).
   `py tools/strip_icon.py <exe>` removes the icon from a copy before it is
   shared; the arrow stays.

   Release builds use link-time code generation (`-DRECOMP_LTCG=OFF` turns
   it off): it inlines the generated functions' small callees across files
   and is worth about a quarter more frame rate in busy scenes.

   **Profile-guided build** (MSVC). The exe can also be laid out for
   what the game really runs: configure a folder of its own with
   `-DRECOMP_PROFILE=generate`, build, play that exe through a few levels
   (with Visual Studio's `pgort140.dll` on the PATH; it is several times
   slower), save its counts while it runs with
   `pgosweep turok_evolution.exe "build\turok_evolution!1.pgc"`, then
   configure with `-DRECOMP_PROFILE=use` and build again. The counts are made
   from the game's code, so they stay on your machine, and small changes to
   the source do not spoil them.

5. **Run**

   ```
   build\Release\turok_evolution.exe
   ```

   The log goes to `turok_log.txt` beside the program.

## Controls

A pad works as on the console. Keyboard and mouse (on by default,
`RECOMP_KBM=0` turns them off; Alt+Esc releases the mouse):

| Action | Default |
|--------|---------|
| Move / strafe | W A S D |
| Look | Mouse |
| Fire | Left mouse |
| Weapon mode | Right mouse |
| Jump | Space |
| Next / previous weapon | Wheel down / up |
| A weapon directly | 1 to 0 (see below) |
| Duck | Ctrl |
| Zoom | Middle mouse |
| Pause | Esc |
| Menu select / back | Enter or Space / Esc or Backspace |
| Menu up / down / left / right | Arrow keys |

By default, the number keys pick a weapon you have, with ammunition, the way the next
and previous weapon buttons would reach it. Press a slot's binding to select its
slot directly. Press it again to cycle only through that slot's weapons,
skipping any you do not have or cannot use. Holding the key does not cycle:

| Default key | Weapon slot |
|-----|--------|
| 1 | War Club |
| 2 | Bow, Tek Bow |
| 3 | Pistol |
| 4 | Shotgun |
| 5 | Rocket Launcher |
| 6 | Plasma Cannon (Tek Weapon) |
| 7 | Minigun |
| 8 | Flamethrower |
| 9 | Gravity Disruptor |
| 0 | Grenades, Spider Mines, Dark Matter Cube |

The Crossbow also shares the bows slot if available. The slots are rebindable
in PC Controls and work in single-player with `RECOMP_KBM` enabled. In
split-screen, change weapon with next and previous weapon.

### Steam Deck

Run it through Proton as a non-Steam game. In Game Mode, the Deck's controls
reach the game only through Steam Input, so leave Steam Input on and choose a
Gamepad layout in the game's controller settings (for example "Gamepad" or
"Gamepad with Mouse Trackpad"). The game can't choose that layout itself.

On a Deck, settings you haven't saved yet start lighter: original shadows, normal
draw distance and 4x anisotropy, with resolution on auto (the Deck's 800
lines). Higher resolutions such as 2160p cost a lot of frame rate there.

`turok_log.txt` records whether it ran on a Deck and in Game Mode, each
controller as it connects and its first input, and whether the game's window
has the focus. Steam sends the Deck's controls only to the game it thinks is
in front.

### Options are saved when you leave the menu

The game's own options (Control Setup's Invert Look, sound volumes, Game
Options) are written to its Options save whenever you back out of the
Options menu, from the front end or the pause menu. On the console they
were kept only if you chose SAVE OPTIONS, and anything left unsaved came
back as it was at the next start. That entry is no longer needed, so it has
been removed from the menu.

Set **Options > Game Options > Skip intro** to **On** to start at the main
menu on the next launch. This skips the startup logos, intro video and
Press Start screen. It defaults to **Off**. The opening movie when starting
a new game still plays.

### Menu response

On the console the game's menus act when a button is let go: that is how they
are written on the disc. Here they act as it is pressed. A button still held
when a menu closes is not passed on to the game until you let it go, so Resume
does not make you jump.

A menu's answer also reaches the screen in about 13 ms rather than the 60 ms it
took before: in a menu the game reads the controller just
before it draws, where it used to run up to three frames ahead of the screen.
Play itself is unchanged. `RECOMP_LATE_START=0` turns this off, and
`RECOMP_FRAME_TRACE=1` logs each frame's time from reading to showing.

### Language

**Options > Game Options > Language** chooses English, French, German,
Spanish or Italian. The USA disc already has the PAL release's text for all
five, but the game hid the row and always used English. The new language
takes effect when you leave Game Options and is kept in the Options save, so
it holds after a restart (the two start-up screens no longer put it back to
English after loading the save). With German, the Violence row is
hidden, as it was in the German release. The PC-only menu entries (Video
Options, PC Controls, PC Settings and their rows) stay in English. The
translated text also gets the GameCube release's layout fixes: line
breaks moved so the lines fit their boxes, and Spanish's opening `¡` and
closing `!`. Each fix applies only if the line on your disc matches the
expected one. The four story movies (the opening, Tarkeen, Tyrannus and the
ending) play in English unless that language's movie is in the game folder.
The European release had dubbed copies; the USA Xbox disc and the GameCube
disc don't. To use the dubbed movies, put the European Xbox disc image
(`.iso` or `.xiso`) beside the program, next to the USA one. At start-up,
the game copies each `Data\Video\<language>\` folder that the game folder
lacks, once, and those movies then play. Only an Xbox image works; the PS2
disc's movies are in another format. With two images beside the program,
the USA one is the one used for the game itself.

### PC Controls

**Options > PC Controls** (in the front end and the pause menu, under
Control Setup) binds each action in play to one key or mouse input. Press
Enter on a row, or click it, and it shows *Press a Key*: the next key, mouse
button (including the side buttons) or wheel notch is its new one. A key
another action had swaps over to the row's old key; six seconds with no
press keeps the old one. Left and right step through the keys, and a right
click on a row unbinds it. The on-screen Back prompt highlights under the
pointer and can be clicked. Scroll down with the wheel or move the selection
with the arrow keys to reach the weapon slots. The choices are kept in `turok_settings.ini`
under `[controls]` (key names as the page shows them, e.g. `jump=Space`,
`fire=Mouse 1`).

### Quick save, Save and Load

**F5** saves the game as it stands, anywhere in a level, and **F9** goes back
to it: the same place, enemies, ammunition and moment. F9 also works from the
pause menu and after dying. The keys are **Quick Save** and **Quick Load**, the
last rows of PC Controls.

Each of the game's four files (Game 1 to Game 4) has its own quick save; F5
replaces it. At the title, where no file is chosen yet, F9 loads the newest
quick save of all, so after a restart it goes straight back into the level.

The pause menu's **Save** and **Load** list the quick save and ten more places
for the file being played, each with its level and when it was made. Choosing a
place on Save closes the menu and saves; one already used asks first (select it
again to replace it).

- Not in a cutscene, a video or a loading screen, nor in multiplayer: the
  screen says *Cannot save here*. F5 does not work in menus.
- The game's own saves and progress are separate and never touched by saving
  this way. After a load the game goes on from the progress it had then, and
  its next save writes that.
- New Game over a used file puts that file's quick save aside
  (`quick.sav.old`). The places on the Save page stay.
- Settings stay as they are now, whatever they were at the save.
- The files are in `saves` beside `turok_settings.ini`, a folder for each game
  file (`game1` to `game4`, `nofile` for a game played without saving), about
  55 MB a save: a file with all its places used takes about 650 MB. Delete the
  ones not wanted there. The quick save before the last is kept as
  `quick.sav.old`.
- These saves can stop working in a later version of this program, and one made
  on Windows does not load on Linux or the other way round, so rely on the
  game's own saves for keeping. If the menus have changed since the save, a
  load leaves a small `patch0.tre.saved1` (up to `saved3`) in the game's
  folder, which can be deleted while the game is closed.

**Options > PC Settings**, under PC Controls, holds the mouse's settings:
Mouse look, Mouse speed, Flight mouse, Flight speed and Flight invert (see
the settings table below).

Menus keep Enter/Space to select, Esc/Backspace to go back and the arrow
keys to move whatever the actions are bound to. In play the arrow keys are
the pad's d-pad unless an action uses one.

The game's own **Options > Control Setup > Advanced > Invert Look** turns the
mouse as it does the pad. The disc has it on; the patch makes it off for a
new player (ControlSetup.hst), and options saved before keep what they had,
so switch it off there once if the mouse feels upside down.
`RECOMP_KBM_INVERT_Y=1` inverts the mouse against it in "stick" mouse look.
`RECOMP_KBM_SENS` sets the mouse counts for a full turn rate in "stick" mouse
look (default 80, lower is faster). `RECOMP_KBM_MAP` sets the toolkit's
starting keys for the pad inputs (e.g. `B=Back,BLACK=G`); PC Controls'
bindings replace it for the actions they cover.

### Mouse in menus

In any menu (the front end and the pause menu) the mouse is let go and works
as a pointer, as in the PC release:

| Mouse | In a menu |
|-------|-----------|
| Move over an entry | focuses it |
| Left click | chooses it; on an option row, the next value (after the last, the first, on the recompilation's own rows) |
| Right click | on an option row, the previous value (before the first, the last, on the recompilation's own rows); elsewhere Back (resume on the pause menu, as Esc) |
| Wheel | over an option row, its value; elsewhere up / down |

Leaving the menu for play takes the mouse back for look. The arrow shows once
the mouse moves and hides again when the keys or a pad move the highlight. It
is the PC release's `cursor.dds`, read from the PC install named by
`pc_game_dir` (see Button icons below), or else the copy a build made with
`RECOMP_PC_EXE` carries; without either it is Windows' own.

How it works: the screen loader's `this` (`sub_00054A60`) is the screen; its
actors are a tree from +0x9C (walked as `sub_0009C1C0` does), each widget's
rectangle on the 640x480 screen is at +0x2C4, and +0x244 bit 0 says it can
take the focus. Hovering hands the controller from the old entry to the new
one and calls the screen's SetFocus (`sub_000544D0`), as the menu's own up
and down (`sub_000A86A0`) do. Clicks are pad presses. Option rows are the
screen's SelectionMenuWidgets without an A-button link, read from its `.ati`.
Only the recompilation's own rows (Video Options, PC Settings, Audio out)
go round from one end to the other; the game's own rows stop at the ends as
on the console. Their rules watch the value as the game sets it, and a
wrap made past them broke the multiplayer menu: deathmatch round to Flight
left the deathmatch map names showing, and back again Flight's, blank past
its two maps.

The main menu gains the PC release's **Quit** below Cheats. It asks "are you
sure?" with the pause menu's own question, and yes leaves the game
(`XBOX:DASH`, the console's return to the dashboard).

The Options pages (the front end's and the pause menu's) are laid out anew:
smaller text, rows in groups, and the same places in every language. Each line
is measured as it is drawn, with the game's own letter widths, and one too
long for its place is drawn narrower, so nothing overlaps or leaves the panel.
The other menus are as on the disc.

## Video Options

A page in the game's own Options menu, in the slot the console version left
empty below SOUND OPTIONS (the pause menu's Options has it too). Changes take
effect at once and are kept in `turok_settings.ini` beside the exe:

| Row | Values | Same as |
|-----|--------|---------|
| Renderer | dx11, dx12, vulkan (dx12 by default, but a settings file from an earlier version keeps the renderer saved in it: what the game is drawn through, Direct3D 11, Direct3D 12 or Vulkan; applies at the next start, and until then the page says "Restart the game to apply". The picture is meant to be the same on each; if the chosen one cannot start, the game starts on Direct3D 11. Should the game not show at all, set `renderer=dx11` in `turok_settings.ini`) | `RECOMP_RENDERER` (`d3d11`, `d3d12`, `vulkan`) |
| Resolution | auto, 480p, 720p, 960p, 1440p, 1920p, 2160p (lines; the width follows the aspect; auto is the monitor's own: 720 on a 720p laptop, 1080 on 1080p, 800 on a Steam Deck, 2160 on 4K) | `RECOMP_RENDER_SCALE` |
| Aspect ratio | 4:3, 16:10, 16:9, 21:9, auto (the monitor's) | |
| Cutscenes | original, wide (original by default: the in-engine cutscenes stay 4:3, as they were framed, with the game's own bars above and below. "wide" gives them the aspect ratio's wider view, as in play; the wider view can show what the camera was meant to leave out of shot) | |
| Display | windowed, fullscreen (borderless) | Alt+Enter |
| VSync | off, on | `RECOMP_VSYNC` |
| Frame limit | 30, 60, 120, 144, 240, display (its refresh rate), off | |
| Anisotropy | off, 2x, 4x, 8x, 16x (16x by default) | |
| MSAA | off, 2x, 4x, 8x | |
| Foliage AA | off, on (on by default; with MSAA, the edges of grass, leaves and other cut-out textures are smoothed too; about 5% of the frame rate when the GPU is the limit) | |
| Temporal AA | off, on, dlaa (off by default; experimental. "on" steadies the shimmer inside grass, leaves and fine textures that MSAA does not reach by blending each frame with the ones before, then sharpens lightly: a little softer while turning, about 10% of the frame rate. "dlaa" is NVIDIA DLSS as DLAA, on NVIDIA RTX graphics cards: anti-aliasing at native resolution, not an upscaler, so it costs frame rate rather than saving it (more at very high resolutions); MSAA is off while it is chosen, and without an RTX card or its files it falls back to "on". DLSS runs through Direct3D 12 (see NVIDIA DLSS below). The HUD is drawn after either and stays sharp) | `RECOMP_TAA` (1, 2 for DLAA, or 0, at start); `RECOMP_DLSS_PRESET=<letter>` (NVIDIA's model; the NVIDIA App's DLSS Override wins over it), `RECOMP_DLSS_JITTER_SIGN=-1`, `RECOMP_DLSS_NGX_LOG=1` (NVIDIA's own DLSS log lines in the log; 2 verbose), `RECOMP_DLSS_D3D11=1` (DLSS on Direct3D 11, as before Beta v0.7.49), `RECOMP_DLSS_FLUSH=0` (no hand-off of the queued GPU work around DLSS), `RECOMP_DLSS_MV_LIMIT=<screens>` (motion longer than this is not given to DLSS; 2 by default, 0 none at all) and `RECOMP_DLSS_MV_EDGE=0` (motion reaching past the image edge given as drawn), both for testing |
| 3D width | double, screen (double by default. The game draws its 3D view twice the screen's width and squeezes it, as on the console: two samples per pixel across, its own anti-aliasing, at twice the GPU work for every 3D draw. "screen" draws it at the screen's width, with any anti-aliasing: the render scale, MSAA or temporal AA take the place of the game's two samples, and it is a little softer across, mostly in foliage. Where the GPU is the limit it is much faster: 2160p with 4x MSAA went from 92 to 167 fps, and 1440p with DLAA from 110 to 185. It began as DLAA width, and a saved `dlaa_width` is still read) | `RECOMP_SCENE_HALF_WIDTH=1` (at start) |
| Button icons | xbox, pc, auto, modern, playstation, nintendo (xbox by default: the disc's own. The pictures of the controller and its buttons on Control Setup and of the menus' A and B; see Button icons below) | |
| Audio out | auto, stereo, 5.1, 7.1, mono (stereo by default; on the game's Sound Options page, under music volume; applies at the next start; see below) | `RECOMP_AUDIO_OUTPUT` |
| Mouse look | raw, stick (raw falls back to stick in vehicles and turrets; on the PC Settings page, kept with these settings) | |
| Mouse speed | 1 to 10 (5 by default; each step 1.4x; on the PC Settings page, kept with these settings) | |
| Flight mouse | on, off (the mouse steers the pteranodon; on the PC Settings page, kept with these settings) | |
| Flight speed | 1 to 10 (5 by default; each step 1.4x; the pteranodon's mouse steering; on the PC Settings page, kept with these settings) | |
| Flight invert | off, on (the mouse up the screen dives instead of climbing; on the PC Settings page, kept with these settings) | |
| Pad aim | original, modern (original by default; on the PC Settings page) | |
| Ladder freelook | off, on (off by default; the right stick looks around freely on ladders; on the PC Settings page) | |
| Look limit | original, extended (original by default: the game's 70 degrees up or down; extended lets the view look up or down to 85 degrees, for enemies below or above; on the PC Settings page) | |
| Club hold | original, charge (original by default: with the war club a press swings at once and, held a second, the charged strike follows the swing; "charge" makes a tap swing when released -- a moment later -- and a hold go straight to the charged strike, with no swing first; combos are unchanged; on the PC Settings page) | |
| Keep weapons | off, on (off by default; weapons you own stay yours from level to level; on the PC Settings page) | |
| Weapon wheel | off, on (off by default; hold the left bumper and point the right stick at a weapon; on the PC Settings page; see below) | |
| Fall damage | original, half, off (original by default; on Game Options; see below) | |
| Style (crosshair) | original, cross, dot, x, circle (original by default; on Game Options, under the game's own Crosshair on/off; see below) | |
| Size (crosshair) | tiny, small, medium, full (full by default: a quarter, half, three quarters or all of the game's crosshair; on Game Options) | |
| Menus | original, wide (wide by default; on Game Options. At 4:3 the two are the same. "original" keeps the front end's menus at 4:3 as on the console; "wide" widens their jungle scene to the screen, its trees, cliffs and plants moved out to the sides rather than stretched, the menus keeping their shape. The scene is built when the game starts: until a restart after changing this, or after changing Aspect ratio with it on, the scene is only as wide as it was built, with black at its sides) | |
| Resampling | standard, high (standard by default; on the game's Sound Options page, under Audio out; how sounds are converted to 48 kHz, see below) | `RECOMP_APU_RESAMPLE` (`fast`, `high`) |
| Subtitles | off, story, all (off by default; on the game's Sound Options page, under Resampling; what is said, as text, see below) | |
| Dialogue | original, centre (original by default, as on the console; on the game's Sound Options page, at the end; the story's lines from the centre speaker, see below) | |
| Draw distance | normal, 2x, 4x, 8x (2x by default) | |
| LOD range | original, 2x, 4x, max (original by default: characters and other models switch to their less detailed versions at the game's own distances. 2x and 4x keep the detailed ones twice or four times as far, max at any distance, for a little frame rate: about 8% at max in the Chapter 1 jungle. A model with only one version does not change; issue #34's distant guard was one, its lighting coarse because the game lights per vertex. `RECOMP_LOD_TRACE=1` logs what the two detail choices see) | |
| Heat haze | off, xbox, enhanced, gamecube (enhanced by default; off removes distortion; xbox keeps the original effect; enhanced refracts the full-resolution scene with filtered offsets and feathered edges; gamecube recreates the GameCube release's haze, see below) | |
| Effect order | original, fixed (fixed by default: what is in front covers what is behind it. The game draws its lamps after its explosions and its particles after its water, so wall lamps showed through rocket fire, and blood, bullet holes, gibs and dust showed crisp over rivers, waterfalls and mist, as they do on the Xbox; it also draws blood and bullet holes without the level's fog, so far off they stood out of it, and here they fade with the ground they lie on. "original" keeps all that) | `RECOMP_PARTICLES_LAST` (`0` original, `1` fixed), `RECOMP_SEE_THROUGH_FADE=0` (only the fade behind water off), `RECOMP_DECAL_FOG=0` (only the fog on blood and bullet holes off) |
| Keep bodies | off, on (off by default, as on the Xbox; always off in the flying levels) | `RECOMP_KEEP_BODIES`, `RECOMP_BODIES` (how many, default 40) |
| Keep decals | original, 1 min, 10 min (1 min by default; the game's own in the flying levels) | |
| Shadows | original, enhanced (default; sharper, farther, and they stop at floors and walls). Settings saved as xbox or enhanced+ carry over | `RECOMP_SHADOW_LEVEL`, `RECOMP_SHADOW_EXACT`, `RECOMP_SHADOW_SCALE`, `RECOMP_SHADOW_FAR_LIT` override parts |
| PPL (per-pixel lighting) | off (default), on. The game lights its models per vertex, so on a low-polygon character large areas of the arms and head share a few lighting values, which jump together as it moves or a light comes into range (issue #34). On lights creatures and people per pixel: the GPU runs the game's own lighting program again for each pixel, from the vertices' position and normal, so the lights, falloff and highlights are the game's, only smooth. No measurable cost. The scenery stays per vertex: its lights were placed for that, and per pixel a light's pool ends partway across a wall | `RECOMP_PIXEL_LIGHTING=0/1` overrides |
| Ambient occlusion | off, subtle, medium, strong (off by default, as on the Xbox, which has none; issue #60). Corners, the feet of walls, trees and rocks, and the gaps between plants get a soft shade, worked out from the picture's depth (GTAO). It goes on the solid world before the water, mist, smoke, your weapon and the HUD are drawn, so none of those is darkened, and fades with the level's fog. It costs graphics card time, more at high resolutions | `RECOMP_AO` (0 to 3); `RECOMP_AO_RADIUS=<metres>` (1 by default), `RECOMP_AO_STRENGTH=<power>` and `RECOMP_AO_SHOW=1` (only the shade), for testing |
| Water | original (default), enhanced, realistic (issue #59). Original is the Xbox's: a flat sheet with a rippling picture on it. Enhanced keeps the game's own colours and adds moving waves, clear shallows, a soft edge where the water meets the shore, and a sheen of sky. Realistic mirrors the world in the water, bends what is under the surface, and darkens it with depth. From under water, enhanced bends the world above with the waves; realistic shows it only in a window overhead and mirrors the water below in the rest of the surface. Both work with every renderer. They cost graphics card time, realistic the more of the two. A mirror can only show what is somewhere in the picture; the rest is filled with sky the game has already shown | `RECOMP_WATER` (0 to 2); `RECOMP_WATER_WAVES=<height>` (0.5 by default) |
| Custom textures | off, on (default). Draws your own pictures, from a folder named `textures` beside the game, in place of the game's. Nothing changes without one. Turning it off and on again reads the folder afresh, so you can see a changed picture without a restart. See [Custom textures](#custom-textures) (issue #61) | `RECOMP_TEXTURE_FILES_MB=<MB>`: the most graphics memory for them (half of the card's by default, 4096 at most) |

The page shows ten rows at a time and scrolls: it follows the highlight as you move up and down, and the mouse wheel scrolls it (click a row, or press left and right, to change its value).

**Heat haze: GameCube** recreates how the GameCube release draws its haze
(issue #31), read from that release's executable. Both versions ship the
same distortion art and the same haze particles; only the drawing differs.
The Xbox samples a 256x256 copy of the screen with a sharp 128x128 map,
which turns blocky. The GameCube draws the particles into an offset map and
warps a full-resolution copy of the scene with it, through its indirect
texture matrix (0.05 x 2, up to 12.7 pixels of a 640x480 frame), and keeps
the map at 64x64: broad, soft ripples of a fixed reach. This mode reads the
Xbox map at that half resolution and moves the full-resolution scene by the
GameCube's reach, scaled to the screen, in the direction the Xbox particle
gives it. No GameCube files are needed. `run_heat_trace.bat` logs the first
haze draws to `heat_log.txt`.

All three haze modes also move the picture both ways now, as the console
does. The Xbox sets the haze's bump matrix to 0.02 on both axes, but the
GPU takes its four values in the order 00, 01, 11, 10, and the renderer
read them in plain order: the haze only ever pushed the picture sideways.
`RECOMP_BUMP_ORDER=0` restores the old reading.

`RECOMP_PRESENT_DUMP=<file.bmp>` saves the picture shown on screen at its render resolution, `RECOMP_PRESENT_DUMP_SEC` seconds (default 60) after the first frame, for comparing settings (F11 and F12 save the console's 640x480 frame).

For high resolutions, use **Heat haze: Enhanced**. Its signed distortion
offsets are decoded before filtering, so small ripples do not turn into
abrupt jumps across texture cells. The filtered refraction movement is
boosted to keep explosions visible. Each particle fades out towards its edge
instead of pasting a square of a low-resolution screen copy over the scene.
Enhanced omits the dark matter cube's legacy dark overlay, including its
halo, because that layer exposes a large rectangular backdrop in the final
flash. Its heat distortion follows the game's original lifetime without an
extra early fade. The explosion's bright particles and lighting remain.
Xbox retains the full original effect. Weapon heat keeps its original animated warp and opacity,
including the rocket launcher's barrel haze.
**Off** removes the screen distortion while keeping the flames, smoke,
explosion particles and lighting. The setting applies immediately and is
saved between runs. `RECOMP_HEAT_TRACE=1` logs the first refraction batches
for diagnostics.
Older `original` settings load as Xbox; `smooth` and `sharp` load as Enhanced.

An environment variable set by hand still wins at start-up.

**Pad aim: Modern**, under **Options > PC Settings**, replaces the
on-foot camera's per-axis deadzone and stepped response with a 15% circular
deadzone and a linear response. It preserves the stick's direction and
removes the original per-axis easing. The game's look sensitivity, zoom
scaling, Invert Look and pitch limits still apply, including in split-screen.
The setting applies immediately and is saved as `controller_aim=modern` in
`turok_settings.ini`. Original retains the console behaviour and is the default
for existing and new settings. Movement, flying and raw mouse look keep their
existing controls; Mouse look: Stick uses the selected controller response.

**Ladders.** On a ladder the game aims the view up the ladder and adds the
right stick to that aim without a limit, so pushing the stick up (with Invert
Look off) took the view over the top and turned it upside down, on the Xbox
too. The aim now stops at 85 degrees either way, short of vertical; otherwise
ladders look as they did. **Ladder freelook: On**, under **Options > PC
Settings**, makes the right stick turn the view on ladders as it does on foot
(the same deadzone, response, speeds, sensitivity, Invert Look, Pad aim and raw
mouse look), and the view stays where you leave it: up and down within the
on-foot limit, sideways within the game's own ladder limit. Climbing off at
the top or the bottom keeps the view where it was looking. It is saved as
`ladder_freelook=on` in `turok_settings.ini`.

**Weapons between levels.** Each level hands out weapons from its own set of
eight, and you keep a weapon only if that level also starts you with it. So
levels take weapons away (often weapons you will find ammunition for), never
give them back, and the All Weapons cheat gives only the level's eight. That
is how the Xbox game plays, and stays the default. **Keep weapons: On**, under
**Options > PC Settings**, keeps every weapon your save says you own: a weapon
the level has stays yours, and one it lacks is added back with its saved
ammunition and upgrades. The bow stays beside the Tek Bow (they share
arrows); with the All Weapons cheat all fourteen weapons are in, with all their attachments and full ammunition, so each is there to pick at the level's start (Unlimited Ammo on its own adds none). Not in the flying
levels. It takes effect when a level starts or a save loads; the game then
saves the kept weapons with your progress as it saves any weapon. Saved as
`keep_weapons=on` in `turok_settings.ini`.

**Weapon wheel.** With **Weapon wheel: On**, under **Options > PC Settings**,
holding the left bumper (Black, which the game's Normal controls leave free)
or Q shows the weapons you own in a ring, each by its picture with its
ammunition. Point the right stick or the mouse at one and let go to switch to
it; let go without pointing to keep the one in hand. The one pointed to lights
up amber and shows its colours, with its name in the middle; a white mark is
at the one in hand; one with no ammunition is faint, its count red, and is not
switched to. The game keeps running, blurred, while the wheel is open, and the
view stays still. While the option
is on, the left bumper does nothing else. The pictures are drawn at start-up
from the weapon models on your own disc. Single player, on foot: not in the
flying levels, at a turret or while steering a Spider Mine. The key is
**Weapon Wheel**, under the weapon slots in PC Controls; choosing one there turns the
wheel on. Saved as `weapon_wheel=on` in
`turok_settings.ini`.

**Fall damage.** A landing faster than the player's minimum fall-damage
speed takes health in proportion, up to all of it at the maximum speed (the
one where the falling scream starts). **Fall damage**, the last row of
**Options > Game Options**, is **Original** by default, as on the Xbox. **Half** takes half
as much from any landing, so the fall that kills is one twice as fast (the
scream moves with it); **Off** takes none and drops the scream. It takes
effect at the next landing. Saved as
`fall_damage=half` or `off` in `turok_settings.ini` (issue #40).

**Crosshair.** **Options > Game Options** has the game's own **Crosshair**
row (on or off) and, under it, its **Style** and **Size**.
Style is **Original** by default: the game's red crosshair, the same for
every weapon. **Cross**, **Dot**, **X** and **Circle** draw a plain one in its
colour instead. **Size** is **Full** by default; **Medium**, **Small** and
**Tiny** shrink it to three quarters, half and a quarter of the game's, the original and the rocket launcher's reticle
too; lines keep their width.
Both take effect at once. Saved as `crosshair_style=` and `crosshair_size=` in
`turok_settings.ini` (issue #42). They replace the crosshair's image, known
to the renderer by a hash of the game's own (osg_dl_maintarget, the rocket's
osg_bg_rocketret, read from the archives for resizing), so it never grows
past the game's square.

- **Widescreen** widens the view rather than stretching it (Hor+): the game's
  3D programs project through c96 (rigid) or c187 (skinned), and that row is
  narrowed for draws to the screen. Bullet sparks are the game's own
  fixed-function draws, whose matrix already ends in pixels: theirs is
  narrowed about the view's centre, or they burst left of the crosshair
  (issue #52). 2D draws stay at 4:3 in the middle unless
  they reach the screen's edge (fades, the damage flash), so the HUD keeps its
  shape. The scopes of the sniper pistol and the tek bow are pictures over the
  whole screen, which that rule stretched: they are drawn from wide copies
  made at the start, the game's picture at its 4:3 shape with black beside it
  (`RECOMP_WIDE_SCOPE=0` for the stretched ones). The front end, movies, loading screens and in-engine cutscenes (framed
  for 4:3, with their own bars; StartCinema/EndCinema, `sub_00164230`/
  `sub_001642A0`) stay 4:3, unless Cutscenes is set to wide. A level is 4:3 from its load until its loading
  screen comes down (`sub_000FFF20`), so that screen holds one size. The window
  opens at the chosen shape.
- **Loading screens** stay up at least 3 seconds (`RECOMP_LOADING_HOLD_MS`,
  0 for none): levels load here in under a second, so the chapter picture
  and its text otherwise flash past. The game redraws its loading screen
  every 0.2 s; a level's is redrawn here at up to the display's rate (125
  frames a second at most), with the spinner still turning at the Xbox's pace
  (`RECOMP_LOADING_REDRAW=0` for the Xbox's 5 frames a second). Each redraw
  waits for the display and the loader ticks after every file, so redraws
  get at most half of the loader's time (the next is due no sooner after the
  last ended than that one took); front end screens, which are not held and
  tick some 600 times in half a second, keep the Xbox's 0.2 s (redrawing
  each of those ticks had made them take 4-10 s). The loader's longest
  stretch without a tick, building the level's vertex shaders with XGraphics
  (`sub_001ABF4D`, a dozen at 5-17 ms each), held one frame for 130-150 ms; a
  tick is now made between those builds when a redraw is due, on the
  loader's own thread, with the guest's registers and FPU state put back
  afterwards. `RECOMP_LOADING_LOG=1` prints how long each loading screen was
  up.
  Behind a level's loading screen its textures and the DLAA targets are made
  ready, and for the last 0.7 s the graphics card is kept at speed, so that the
  level starts without a stutter (`RECOMP_PREPARE_LEVEL=0` turns this off).
- **Frame limit**: the game steps by a measured clock (`sub_00028B40`), so it
  runs at the right speed at any rate. The front end stays at 60, as its
  movies are paced by the vertical blank. The aim wobble of scoped weapons
  and fully drawn bows was the exception: it stepped once a frame, so above
  60 fps it wandered faster and further the higher the rate (impossible to
  aim at 120 and up, the pistol scope worst). It now steps at most 60 times
  a second per weapon instance, including in split-screen; at 60 fps and
  below it is as before. Swimming had two more: the water slowed the player
  by a fixed fraction every frame, so above 60 fps a plunge stopped dead at
  the surface; and a swimmer floated exactly where the last frame of the
  climb left them, so at high rates the head barely cleared the waterline,
  bobbed under and sank again (Chapter 1's third lake). Above 60 fps the
  water's drag now acts per second as at 60, and surfacing leaves the head
  as far above the water as at 60. The player's footsteps were lost too: a
  step sounded only when the player moved more than a tenth of a unit in one
  frame, which running does up to about 80 fps. They now sound at any rate,
  and enemies hear them as they do at 60. Sound fades (the end of a held
  sound, the wind in flight) ran fast: the sound engine takes one step of a
  fade a frame, so at 240 fps they took a quarter of the time they do at 60. Above 60 fps
  they now last as long as at 60 (`RECOMP_SOUND_FADE_FIX=0` for the old way).
- **Whole lines in Chapter 5** (issue #54): two of its scenes start the next
  line in the middle of one, on the disc itself and in the PC version too, so
  the sergeant never got to show his soldiers what happens to those who sound
  false alarms, nor the Wise Father to warn that the guards were about to
  change. What follows now waits for them, so the scenes run 2 and 5 seconds
  longer. Two more lines lost their last word or two only in dubs longer than
  the English, the stealth level's first alarm (German and Spanish) and a
  rider's in Dark Jungle (German), and they too now end
  (`RECOMP_FULL_LINES=0` as the disc has them).
- **Audio out**: the console's own audio setting.
  - **5.1** sets the console to Dolby Digital. The game then mixes six
    channels for the console's AC-3 encoder, and they go to Windows as 5.1
    sound instead. Each channel plays on its own speaker, with the rears on
    side speakers when there are no rear ones. On stereo speakers or
    headphones the six are folded to two as the console does for its stereo
    outputs (centre and rears at -3 dB, no subwoofer).
  - **7.1** is the same 5.1 mix with each surround channel played on both
    the side and the rear speaker of its side, at -3 dB each. The game mixes
    no more than 5.1, so the two pairs play the same sound; this fills a 7.1
    setup's speakers instead of leaving the side pair silent. Without side
    and rear pairs it plays as 5.1.
  - **Auto** picks 7.1 when the Windows output device has eight speakers,
    5.1 when it has front, centre, subwoofer and a rear or side pair, and
    stereo otherwise.
  - **Mono** sets the console to mono and plays the average of left and
    right on both sides.
  - The game reads the setting as it starts, so a change applies at the
    next start.
  - Whatever the setting, if the audio device goes (unplugged, or an HDMI
    display changing mode), or Windows switches to another default device,
    the sound follows: the device is reopened at once and then once a second
    until one is there.
- **Resampling**: how each sound is converted to the
  48 kHz it plays at. Most of the game's sounds are 11 to 32 kHz Xbox ADPCM.
  **Standard** is xemu's band-limited sinc (libsamplerate's fastest), which
  keeps about 72% of a sound's own frequency range untouched and is down
  3 dB at 80%. **High** is a longer sinc that keeps about 92%, so a little
  more of the top end of low-rate sounds, for about three times the audio
  CPU (about 0.7% of a core per playing sound). The change is small: an
  11 kHz sound has nothing above 5.5 kHz either way. It applies as each
  sound next starts.
- **Dialogue**: with 5.1 or 7.1 the game's story lines come from the
  front left and right speakers together, or from where the speaker stands.
  **Centre** gives them to the centre speaker alone, as loud as they were (with
  stereo, to both sides alike, so only the lines spoken from a place change).
  The soldiers' calls stay where the soldiers are, and the story videos, whose
  sound is stereo, are as they were.
- **Subtitles**: the console game has none, on the disc or on the screen; these
  were written down from its recordings, one line a row, easily corrected:
  English in `src/subtitles_text.inc`, and French, German, Spanish and Italian
  from the disc's own dubbed voices in `src/subtitles_french.inc` and so on.
  They follow the voice that plays, so the game's language setting changes
  both. The four dubs were written down by speech recognition and corrected
  against the English, not by native speakers. In the story videos they are
  in the chosen language even where the video itself is the English one (the
  opening's and the ending's are translations; the disc has no dub of them).
  **Story** shows what is said to you and around
  you in the levels, the cutscenes and the four story videos; **all** adds the
  soldiers' calls. Who speaks is in gold. A line too far off to follow is left
  out. They are in the letters
  of the game's own prompts, above the health and ammunition, or in the black
  bar under a cutscene.
- **Button icons, auto**: Control Setup shows the kind of controller you use,
  with its own button names, and the menus' prompts follow whatever you used
  last: the controller's buttons, or Enter and Esc for the keyboard. It knows
  Xbox, PlayStation and Nintendo controllers. One that reaches the game through
  Steam Input or a similar program looks like an Xbox controller to it: choose
  **playstation** or **nintendo** yourself then (**modern** is today's Xbox
  controller). The pictures are drawn by the program (`src/pad_pictures.c`).
- **Button icons, pc**: the menus' A and B prompts become Enter and Esc
  keycaps. Built-in prompts work with an Xbox-only installation. The PC
  release's icons can optionally be read from a PC install, which you name in
  `turok_settings.ini`: `[paths]` then `pc_game_dir=<folder with data\Textures>`
  (or `RECOMP_PC_GAME_DIR`). They are swapped in the renderer, by a hash of
  the Xbox textures. In menus Escape is Back (and resumes from the pause
  menu); in play it pauses (`RECOMP_KBM_MENU_MAP`).

- **PC Controls**: saved bindings apply before the first input poll,
  including fire, weapon mode, jump, duck, weapon cycling, zoom and pause.
  Arrow keys navigate menus independently; in gameplay they only perform
  an action if you assign them to it in PC Controls.

- **Mouse look, raw** (native mouselook): the view turns by the mouse's
  counts alone, at any frame rate, with no acceleration. The look stick goes
  through a 0.3 deadzone, a response curve (`sub_00142280`: x0.25 under half
  deflection, x0.3 under 0.9, squared above it, so turning jumps from 0.27 to
  0.81) and an easing towards larger values before the controller turns by
  it; the mouse skips all of that and is added in the turn functions
  themselves (`sub_00144430` yaw, `sub_00144560` pitch), so it keeps what the
  game does there: slower when zoomed, the pitch limits, and Invert Look
  (which turns the mouse and the pad alike). Up and across turn alike per
  count. "stick" is the old behaviour, tuned by `RECOMP_KBM_SENS`.
- **Flight mouse** (on by default): on the pteranodon the mouse steers it,
  whichever Mouse look is chosen: moving it pushes a stick of its own that
  springs back to the centre in about a sixth of a second, added to the
  flight's stick axes (`sub_001424B0`). The mouse up the screen climbs, as it
  looks up on foot (**Flight invert** turns that over). **Flight speed** sets
  how far a move steers (at 5, about 500 counts push the stick all the way);
  Mouse speed does not apply.
- **MSAA** applies to the screen's targets (multisampled copies resolved
  whenever the game reads them); it combines with the render scale.
  **Anisotropy** applies to mipmapped textures.
- **Draw distance**: grass, plants and other actors with a fade distance
  (A_NDD where they start to fade, A_MDD where they are gone: 15 to 25 units
  for grass) are drawn that many times further. The fade (`sub_0003C9E0`)
  reads the two from a block at actor +0x1CC; they are scaled while it runs.
  Butterflies' update distance (AU_D, actor +0x1D0, tested in
  `sub_0003B110`), out to which an actor animates and moves, is scaled with
  it, so they are not drawn frozen. Visible weapon and item pickups keep
  updating at every draw-distance setting, so their rotation and bobbing do
  not freeze beyond the original short update radius. So does on-screen
  wildlife (IndigenousAI, AquaticIndigenousAI, FlyingIndigenousAI, AnimalAI,
  GroupAnimalAI): the frogs, fish and other critters often have an update
  distance shorter than where they are drawn even at the original draw
  distance, so the Xbox showed them frozen mid-hop a few metres away.
  The game also stops anything more than 60 units away that is not in front of
  the camera by compass direction, so when looking up, far birds near the top of
  the screen hung still; drawn wildlife and pickups are let past that as well
  (`RECOMP_UPDATE_FAR=0` for the original, `RECOMP_UPDATE_TRACE=1` logs it).
  Off-screen pickups and wildlife, and all enemies, retain their original
  update limits. Any other class seen frozen on screen is named once in the
  log (`[UPDATE] drawn but beyond its update distance`).
- **Keep decals**: blood splats, bullet holes, scorch marks and gibs
  last a minute (or ten) instead of the game's 3 to 20 seconds. They are particles,
  each kind a PARTDEF text the particle system parses as a level loads
  (`sub_000B0110`); its eighth value, the life in seconds, is stored by
  `sub_000AF2A0`. Definitions whose texture or mesh is a splat, bullet hole,
  scorch or gore piece get the longer life, except camera-facing (`SCREEN`)
  sprites. A blood spurt from a wound can land standing up and then stays
  as long: its definition is the same as the blood pools'.
  `RECOMP_PARTICLE_TRACE=1` lists the definitions. Effect parts with attached emitters keep their original
  lifetime (`sub_000AF9A0`): some steam controllers reuse a bullet-hole
  texture, and extending them made pipe steam accumulate and overlap.
  Explosion fireballs (`1txt_fireB3_.tga`) are not extended: they play their
  texture over their life. In the flying levels (the "flight" chapters, pod
  02, 09, 13 and 17) decals keep the game's lives.
- **Keep bodies** (`src/bodies.c`): the dead stay where they fell. The game
  fades a dead enemy (`sub_0013D000`), hides it in the state "Limbo" five
  seconds after its death and deletes it, and much of it waits for that: the
  stealth level's alarms (`sub_00128380` counts the Slegs left near an alarm
  box), and generators, which send the next enemy only once the last is gone
  (the Senate Chambers' roof drop, whose door opens after 24). An earlier
  option held the enemy itself and softlocked those. This one lets it go on
  time, without the fade, and hands its model, in the pose it lies in, with
  what it wore and held, to a plain actor that nothing counts. 40 stay
  (`RECOMP_BODIES`); beyond that the oldest fades. Enemies blown apart and
  those that come back leave none, and the flying levels keep none. What is
  left counts for nothing in the game, but shots hit it as they hit the
  dead: it bleeds and a soldier's twitches, but no part comes off and it is
  not blown apart, which looked odd on one that had lain a while (in the
  first five seconds the dead are still the game's own, and both happen as
  on the Xbox). Nobody walks
  into a body and nobody's sight stops at one. A plain actor's model is
  never posed again, so a twitching body's is, each frame, with what it wears
  and holds. The game moves a twitch on by one of its 49 steps a frame, the
  living's too; above 60 fps that is now 60 a second. `RECOMP_KEEP_BODIES=0` or `1`
  overrides the option, `RECOMP_BODY_TRACE=1` logs each body.
  `RECOMP_CORPSE_TRACE=1` logs deaths, fades and actor changes;
  `RECOMP_DEBUG_KILL=<s>[,<units>]` kills the enemies near the player from
  that long into a level.
- **Particle limit**: a level's particle manager holds at least
  `RECOMP_PARTICLES` particles (default 4000, 1000 to 20000; the game asks
  for 1000). Before an effect is emitted (`sub_000B9700`) the game drops it
  by chance once the particles out pass its priority's share (40 to 70% of
  the limit), so kept decals used to stop new effects, such as the blood from
  a severed neck. Now, as an effect nears its share, the oldest kept decals
  and gibs are removed first (`sub_000B98D0` stamps each particle as it is
  added). The candidates are scanned and sorted at most once per frame,
  including when none can be removed; further emission requests reuse that
  result. A new particle at a recycled address is left alone. Definition
  tracking is cleared when changing worlds, and a reparsed definition
  replaces its old record. The log reports removals and refusals at most
  every ten seconds. An effect the game draws into its own small texture has
  a pool of its own for 64 particles; it grows by the same factor (256 by
  default, 64 with `RECOMP_PARTICLES=1000`), through the constructor
  `sub_000B9D40`.
- **Close-range shots (issue #11)**: the original
  emitter scheduler can suppress pellets and casings when their source fails
  the camera visibility check, even when the parent effect keeps updating.
  Emitters referencing the player-weapon resource namespace (`marc\\weapons\\`)
  now use the original `NoCull` emission flag. A generated-code regression
  reproduces delayed creation and verifies immediate creation with this flag.
  Emission rates, distance limits, particle budgets and render clipping remain
  in effect. Gameplay testing confirmed that shots and casings now work at
  point-blank range. That emission fix leaves collision and impact placement
  unchanged; the shotgun alignment correction is described below.
- **Shotgun impact alignment**: the original
  pellet effect inherits the held gun's offset from the aim camera. This can
  put point-blank hits below and beside the crosshair. Shotgun ballistic
  effects now start at their player's camera position, retaining their
  original orientation and pellet spread. The single shot and two-, three-
  and four-shell attacks share this correction. Shells, muzzle flashes and
  impact effects keep their original positions. A regression runs the real
  actor spawn routine and verifies the origin and guest calling convention.
  Gameplay testing against the reported wall confirmed the impact pattern
  is now centred around the crosshair.
- **Widescreen culling**: the game culls against its 4:3 camera, so blood,
  bullet holes and other effects past the 4:3 edges vanished while on screen.
  While the camera's view planes (`sub_00020EE0`) and the in-view test run, the
  horizontal cotangent `sub_00020030` returns is divided by the widescreen
  factor; the projection keeps the camera's own.
- **Press Start** takes any button (the screen's link is given the button mask
  of its own any-button link).

The widescreen findings (c96/c187, the screen loader at USA `sub_00054A60`,
the timing at `sub_00028B40`) come from phobos665's
[turok-evolution-recomp](https://github.com/phobos665/turok-evolution-recomp)
(PAL), reimplemented here.

The page is game data, built at start-up from your own disc: the game reads
`patch0.tre` beside its `supertree*.tre` archives if there is one, and its
files replace the supertrees' copies. `src/video_settings.c` writes that file
into the game folder, with the Options screens gaining the entry and a
Video Options page derived from Game Options, the main menu its Quit entry
(from the pause menu's pieces), Game Options its Language row and the
translated text its layout fixes; nothing from the disc is in
this repository. `RECOMP_VIDEO_OPTIONS=0` removes it and leaves the menus as
the disc has them. A `patch0.tre` that something else wrote is left alone.

Placed sounds: a level's waterfalls, rivers and machines loop on objects that
start them, and silence them past their range, when they update. A few of
those objects update within less than the sound's range -- Chapter 4 Level 2's
waterfall within 15 units, for a sound that carries 120 -- so it was silent
until close by, came on at full volume and was never silenced after. They now
update out to the sound's range, so it fades in and out with distance like the
same waterfalls in Chapter 1. This is in the Xbox game's own data and code;
`RECOMP_SOUND_REACH=0` restores it. 120 units is nearly all of that level, so
its waterfall, river and shore also fade out from 20 units on, to silence at
60; `RECOMP_WATER_FADE=0` keeps them audible out to 120.

A sound stopped at the edge of its range and played again while it was still
fading out sank to silence while playing, and stayed silent for the rest of the
level. The fade is now turned round. This is the Xbox game's own fault too;
`RECOMP_SOUND_REPLAY_FIX=0` restores it.

## Custom textures

The game's textures can be written out as pictures, changed, and drawn in
their place (issue #61). The game's own files are not touched.

1. **Export.** On Windows double-click `export_textures.bat` (or run
   `turok_evolution.exe --export-textures`); on Linux run
   `./play.sh --export-textures`. It writes about 3,300 PNG files, under the
   names the game's makers gave them, to a folder named `texture_export`,
   which takes about ten seconds. The levels' light maps are left out;
   `--export-textures=all` writes those too.
2. **Change** the ones you want, at any size up to 8192x8192: two or four times the
   original's width and height is usual. Keep its proportions.
3. **Import.** Put them in a folder named `textures` in the same place, with
   the same folders and names: `texture_export\textures\weapons\x.png` becomes
   `textures\textures\weapons\x.png`. `textures\weapons\x.png` works as well, and
   so does either inside a folder of a pack's name (`textures\My pack\...`).
   Only the changed ones need to be there.

On Windows both folders are beside `turok_evolution.exe`; on Linux they are
beside `turok_settings.ini`, in `~/.config/evolutionrecomp`.

- **PNG or DDS.** A PNG's smaller versions for the distance are made as it
  loads, with leaves and grilles kept as solid as they were. A DDS (BC1, BC2,
  BC3, BC7 or 32-bit) is used as it is, so save it with mipmaps. For a large
  pack BC7 needs a quarter of the graphics memory.
- **Transparency.** A PNG saved without an alpha channel keeps the
  original's, enlarged to fit. Some textures use alpha for shine instead.
- **Crosshair and scopes.** Your own `osg_dl_maintarget`, `osg_bg_rocketret`,
  `osg_dl_sniperview` and `osg_sb_tekbowview` are used at every Crosshair size
  and on wide screens (issue #64), where the game draws a resized copy. Save
  these as PNG: a BC7 DDS cannot be resized, and is used only where no copy is
  needed. A drawn Crosshair style (cross, dot and so on) replaces yours.
- **Memory.** When the pictures drawn at once do not fit, the rest stay
  the game's own, and the log says so.
- A file that matches no texture, or cannot be read, is named in the log
  (`turok_log.txt`, or `turok_linux.log` on Linux).
- `rock.tgax.png` is there beside `rock.png` where the game has two different
  textures of one name. Bump maps (the water's) are not exported.

Exported pictures are the game's own artwork: share your own work, not those.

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
