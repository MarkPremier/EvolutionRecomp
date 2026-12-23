# Native Linux port

This `linux-native` branch builds Turok: Evolution as a native Linux program,
separate from the Windows release (whose instructions and figures are in
README.md; Windows code paths are unchanged here). It uses the fork's
renderer, either its Direct3D 11 backend through DXVK-native (the default,
with vkd3d-shader to compile its shaders) or its own Vulkan backend (with
Microsoft's DirectX Shader Compiler), SDL2 for the window, sound and input,
and the DSP56300 audio engine.

Status: plays through menus, saves and levels, with the enhanced Options menu
(Video Options, PC Controls, PC Settings, Sound's Resampling) and disc image
import. On the development laptop (Ryzen 5 with integrated Radeon graphics)
the Chapter 1 jungle holds the 60 fps cap at 480p with the menu's default
enhancements (about 170 fps uncapped).

## Playing a release

Linux releases are tagged `linux-v*` on GitHub, as pre-releases beside the
Windows ones. Needs a 64-bit Linux with glibc 2.38 or newer (Ubuntu 24.04,
Fedora 39, Debian 13 or later), a Vulkan driver (Mesa RADV/ANV, or NVIDIA),
SDL2 and OpenSSL 3. On Ubuntu or Debian:

```sh
sudo apt install libsdl2-2.0-0 libssl3 mesa-vulkan-drivers python3
```

Extract the release and point it at your USA disc: the extracted folder (the
one with `default.xbe`) or a disc image of it (`.iso` or `.xiso`):

```sh
tar xf EvolutionRecomp-linux-x86_64-*.tar.gz
cd EvolutionRecomp-linux-x86_64-*/
./play.sh "/path/to/Turok - Evolution (USA)"
./play.sh "/path/to/Turok - Evolution (USA).iso"
```

A disc image is checked (its `default.xbe` must be the USA release's) and
imported once into `~/.local/share/evolutionrecomp/linux-native/disc-files`
(about 2.3 GB); later runs use that copy while the image file is unchanged.

The USA disc has English story movies. To add other languages from your
European Xbox disc image, pass `--movies-iso` after the USA disc path or set
`RECOMP_MOVIES_ISO` in your launch environment:

```sh
./play.sh "/path/to/USA.xiso" --movies-iso "/path/to/Europe.xiso"
```

The launcher caches the additional movies in its Linux state directory and
leaves the original disc files in place.

`play.sh` also starts without the disc argument. It then uses, in order:
- `RECOMP_DISC`
- the disc from its last run
- a disc folder or image next to `play.sh`
- a folder picker (kdialog or zenity): the disc folder, or the folder that
  holds the image

It remembers the disc in `~/.config/evolutionrecomp/linux-disc-path`. Each
run writes its output to `turok_linux.log` beside `play.sh`, and a start-up
error is shown in a dialog when there is no terminal.

For an applications-menu entry and icon, run
`python3 install_linux_desktop.py` in the release folder (or
`python3 tools/install_linux_desktop.py` from a source checkout). It installs
only for your user. Keep the release folder in place after installing it.

### Steam Deck / SteamOS

1. In Desktop Mode, extract the release (for example to `~/Games`).
2. Put the extracted disc folder or its `.iso` inside the release folder, or
   double-click `play.sh` once and choose the folder holding either.
3. To play in Game Mode, add `play.sh` to Steam as a non-Steam game (Steam,
   Games, Add a Non-Steam Game, Browse, and set the file type to All Files
   to see `play.sh`). Don't force a compatibility tool
   (Proton) on it: it is a native Linux program.

The Deck's controls reach the game through Steam Input's virtual gamepad.
In Desktop Mode, Steam maps them to keyboard and mouse until you choose a
gamepad layout for them. A real controller plugged in takes player one.

If it doesn't start, or the controls don't respond, send `turok_linux.log`
(its `[PAD]` lines list the controllers the game found).

Saves, the shader cache and a disc view of symlinks go to
`~/.local/share/evolutionrecomp/linux-native`, apart from any Windows saves.
The first visit to an area may hitch briefly while shaders compile; later
runs use the cache.

## Building from source

Use the matching `linux-native` branch of the toolkit
([MarkPremier/xboxrecomp](https://github.com/MarkPremier/xboxrecomp)) in a
folder named `xboxrecomp_fork` beside this one. The generated guest C
sources must already exist in `src/recomp/gen` (made from your own copy of
the XBE, not kept in the repository). Packages (Ubuntu 24.04):

```sh
sudo apt install build-essential cmake pkg-config libsdl2-dev libssl-dev \
    libvulkan-dev spirv-headers meson ninja-build glslang-tools bison flex libjson-perl patch python3
```

Build DXVK-native (v3.2) and vkd3d 1.19 into a local prefix, then the game.
For the Vulkan renderer, extract Microsoft's Linux release of DirectX Shader
Compiler v1.8.2505.1 (`linux_dxc_2025_07_14.x86_64.tar.gz`) into `../deps/dxc`
first; without it the game is built with DXVK alone.

```sh
PREFIX=$PWD/../deps/native
meson setup ../deps/build-dxvk ../deps/dxvk --buildtype release --prefix "$PREFIX"
ninja -C ../deps/build-dxvk install
patch -d ../deps/vkd3d-release-1.19 -p1 < tools/vkd3d-1.19-conservative-depth.patch
(mkdir -p ../deps/build-vkd3d && cd ../deps/build-vkd3d && \
 ../vkd3d-release-1.19/configure --prefix="$PREFIX" --disable-tests --disable-demos \
     --without-opengl --without-xcb --without-spirv-tools && make -j6 install)
export PKG_CONFIG_PATH=$PREFIX/lib/pkgconfig:$PREFIX/lib/x86_64-linux-gnu/pkgconfig
# Use the recompiler's Python environment (requires capstone).
python3 tools/generate_native.py "/path/to/Turok - Evolution (USA)/default.xbe"
cmake -S . -B build/linux-native -DCMAKE_BUILD_TYPE=Release -DXBOXRECOMP_GPU_NATIVE=ON -DRECOMP_REQUIRE_LIFTED=ON
cmake --build build/linux-native --parallel 6
python3 tools/run_linux.py "/path/to/Turok - Evolution (USA)"
```

Apply the vkd3d patch once before building the compiler. It lets the renderer
reject hidden pixels earlier in supported draws, such as layered foliage.
The game detects support at runtime and also works with an unpatched compiler.

`tools/package_linux.sh <version>` builds a release tarball (binary, the
DXVK, vkd3d and DXC libraries beside it in `lib/`, launcher and licenses).
It requires all 104 native function lifts. These are regenerated from your
USA XBE, like the ordinary guest C, and are excluded from git. Set
`RECOMP_NATIVE_LIFTED=0` to compare against the ordinary generated functions
(and `RECOMP_NATIVE_LIGHTING=0` for lighting).

The launcher creates a Linux-only disc view under
`$XDG_DATA_HOME/evolutionrecomp/linux-native` (normally
`~/.local/share/evolutionrecomp/linux-native`). It links the original disc
assets and keeps its own TDATA/UDATA saves and runtime cache there. The
Windows settings patch and Windows saves are excluded. Override the location
with `--state-dir`, or use `--executable` for a binary built elsewhere.

## Controls

Keyboard and mouse play as in the Windows build (`RECOMP_KBM`, on by
default), merged onto player one, so a controller keeps working beside them.
An SDL-compatible controller can be connected before or during play.
The launcher exposes four controller ports for split-screen. Set
`RECOMP_USB_PADS=1` to expose a single port.

Click in the window to capture the mouse (or touchpad): the pointer hides and
turns the view. Alt+Esc, or switching to another window, releases it; click
again to recapture. Keys are read only while the window has the focus.

| Keys / mouse | Action (Xbox control) |
|--------------|-----------------------|
| W A S D | Move (left stick) |
| Mouse / touchpad | Look (right stick) |
| Left mouse | Fire (right trigger) |
| Right mouse | Weapon mode (left trigger) |
| Space / Enter | Jump, menu select (A) |
| Backspace | Menu back (B) |
| E / wheel down, Q / wheel up | Next / previous weapon (X / Y) |
| Ctrl or C | Duck (white) |
| Middle mouse or Z | Zoom (right stick click) |
| Esc or Tab | Pause (Start); Esc is Back in menus |
| Arrow keys | Menu navigation |

Mouse speed: `RECOMP_KBM_SENS` is the mouse counts for a full turn rate
(default 80, lower is faster; a touchpad may want 30-40).
`RECOMP_KBM_INVERT_Y=1` inverts looking up and down. `RECOMP_KBM_MAP`
rebinds keys (see the toolkit's `src/input/xinput_device.c`). On GNOME,
Settings > Mouse & Touchpad > "Disable while typing" stops a touchpad from
turning while a movement key is held. `RECOMP_KBM=0` returns to the simple
keyboard pad (`RECOMP_KEYBOARD`): keypad 8/2/4/6 move, I/J/K/L look.

Use Options > PC Controls to change keyboard and mouse bindings. Closing the
window exits the game.

The mouse can point at and click menu rows, including the added Options
pages; the wheel adjusts a row or scrolls. Entering a menu releases mouse
capture. Video Options > Display and Alt+Enter toggle desktop fullscreen;
changing Aspect also fits the window to the selected shape when windowed.
Fullscreen and maximized windows retain their screen size.

## Settings

Most settings are in the game's own Options menu, as on Windows: Video
Options (resolution, aspect, frame limit, anisotropy, anti-aliasing, draw
distance, shadows, lighting), PC Controls (keyboard and mouse bindings), PC
Settings and Sound Options (output, resampling). Changes apply at once and
are kept in `~/.config/evolutionrecomp/turok_settings.ini` (separate from the
Windows file; `RECOMP_SETTINGS_INI` names another). Resolution starts at 480p
on Linux; raise it on a stronger GPU. The menu pages are made at start-up from
your disc into the Linux disc view's `patch0.tre`.

Video Options > Renderer chooses between `dxvk` (the default) and `vulkan`,
the game's own Vulkan renderer, from the next start. The Vulkan one is new on
Linux and needs a Vulkan 1.3 driver; the game starts on DXVK where it cannot
start. `RECOMP_RENDERER=vulkan` (or `d3d11`, for DXVK) overrides the menu, and
the `[GPU]` lines of `turok_linux.log` say which is in use.

Sound Options > Audio out takes effect at the next start. Linux supports
stereo, mono and 5.1/7.1 PCM. Surround falls back to a layout that SDL can
open on the current output. Auto uses the device's advertised layout if SDL
can query it, otherwise stereo. Video Options offers standard temporal AA.
An existing Linux `dlaa` setting loads as standard temporal AA.

Environment variables set by hand still win over the menu at start-up. Set
them in front of the launch command, for example
`RECOMP_RENDER_SCALE=2 ./play.sh "/path/to/disc"`:

| Variable | Effect |
|----------|--------|
| `RECOMP_RENDER_SCALE=<n>` | Internal resolution multiple, overriding Video Options > Resolution (1 is 480p) |
| `RECOMP_RENDERER=<name>` | `vulkan` for the game's own Vulkan renderer, `d3d11` for DXVK, overriding Video Options > Renderer |
| `RECOMP_GPU_ADAPTER=<name>` | The GPU with that in its name, for a computer with several |
| `RECOMP_FPS_CAP=0` | No 60 fps cap (`=<hz>` for a fixed rate) |
| `RECOMP_APU_RESAMPLE=high` | Higher quality sound resampling, overriding Sound Options > Resampling (about three times the audio CPU) |
| `RECOMP_VIDEO_OPTIONS=0` | The console's own menus, without the added pages |
| `RECOMP_KBM_SENS=<n>` | Mouse counts for a full turn rate (default 80, lower is faster) |
| `RECOMP_KBM_INVERT_Y=1` | Invert looking up and down |
| `RECOMP_FPS_LOG=5` | Log the frame rate every 5 seconds |
| `RECOMP_BLOCK_SLEEP=0` | Spin instead of sleeping while the frame cap holds a flip |
