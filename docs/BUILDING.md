# Building EvolutionRecomp

[Back to the front page](../README.md)

This is for building the program on Windows from its source. To play, download
[a release](https://github.com/MarkPremier/EvolutionRecomp/releases) instead. For
Linux see [LINUX.md](../LINUX.md).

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
   time the program finds the files itself (see [Playing](GUIDE.md#playing)); the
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
