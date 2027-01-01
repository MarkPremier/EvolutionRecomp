"""Run focused tests against the real source, without game data (Windows/MSVC).

    py -3 tools/test_stability.py

The renderer tests use D3D11 WARP, so they do not require a physical GPU.
"""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys


def function(source, signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


def generated_fixture(generated, signatures, tag, icall_body="(g_esp = (saved))"):
    integration = ""
    if generated.exists():
        lifted = generated.read_text(encoding="utf-8")
        integration = f'#define HAVE_GENERATED_{tag} 1\n#include "' + (generated.parent / "recomp_types.h").as_posix() + '"\n'
        integration += '''
#undef RECOMP_ABI_CALL
#define RECOMP_ABI_CALL(va, fn) (fn)()
#undef RECOMP_ICALL_SAFE_AT
#define RECOMP_ICALL_SAFE_AT(va, saved, site) (g_esp = (saved))
#pragma warning(push)
#pragma warning(disable:4102)
#define eax g_eax
#define ecx g_ecx
#define edx g_edx
#define esp g_esp
#define ebx g_ebx
#define esi g_esi
#define edi g_edi
'''
        integration = integration.replace("#define RECOMP_ICALL_SAFE_AT(va, saved, site) (g_esp = (saved))",
                                          "#define RECOMP_ICALL_SAFE_AT(va, saved, site) " + icall_body)
        # A function tools/find_lifts.py has listed since is generated as sub_X_gen.
        for signature in signatures:
            made = signature if signature + "\n" in lifted else signature.replace("(void)", "_gen(void)")
            integration += function(lifted, made).replace(made, signature)
        integration += '\n#pragma warning(pop)\n#undef eax\n#undef ecx\n#undef edx\n#undef esp\n#undef ebx\n#undef esi\n#undef edi\n'
    return integration


def settings_applied_at_start(settings):
    """A setting the renderer, the window or the sound is told about must also
    be told at start-up: ambient occlusion and water were not, so the saved
    choice did nothing until it was changed in the menu."""
    cases = function(settings, "static void apply_setting(int setting)\n{")
    start = function(settings, "void video_settings_start(const char *game_dir)\n{")
    # Told another way: the environment (settings_load), or apply_* there.
    elsewhere = {"SET_RESOLUTION", "SET_VSYNC", "SET_ASPECT", "SET_DISPLAY"}
    told = re.findall(r"case (SET_\w+):(?:(?!case SET_|break;).)*?\b(?:nv2a_gpu_set|xbox_|mcpx_|texture_pack_use)", cases, re.S)
    missing = [name for name in told if name not in elsewhere and f"apply_setting({name})" not in start]
    if len(told) < 14 or missing:
        raise SystemExit(f"FAIL: settings not applied at start-up: {missing} (of {len(told)})")
    print("PASS: every setting told to the renderer, window or sound is applied at start-up")


def game_functions(root, output):
    settings = (root / "src/video_settings.c").read_text(encoding="utf-8")
    settings_applied_at_start(settings)
    bridge = (root / "src/dlss_bridge.cpp").read_text(encoding="utf-8")
    (output / "dlss_bridge_under_test.inc").write_text(
        bridge[bridge.index("/* This application's NGX project id"):], encoding="utf-8")
    input_source = (root.parent / "xboxrecomp_fork/src/input/xinput_device.c").read_text(encoding="utf-8")
    (output / "controls_settings_under_test.inc").write_text(
        settings[settings.index("enum { SET_RESOLUTION"):settings.index("/* ── Archives")] +
        function(settings, "static void controls_set("), encoding="utf-8")
    (output / "controls_input_under_test.inc").write_text(
        input_source[input_source.index("extern int xbox_FramebufferMouseDelta"):input_source.index("/* The `nth` HID pad")],
        encoding="utf-8")
    (output / "crosshair_values_under_test.inc").write_text(
        settings[settings.index("static const char *const k_crosshairs[]"):settings.index("/* Resampling: how")],
        encoding="utf-8")
    (output / "crosshair_under_test.inc").write_text(
        settings[settings.index("/* ── Crosshair (issue #42)"):settings.index("static void apply_setting(")],
        encoding="utf-8")
    (output / "pc_icons_under_test.inc").write_text(
        settings[settings.index("/* ── PC button icons"):settings.index("/* ── The controllers' pictures")], encoding="utf-8")
    (output / "menu_input_under_test.inc").write_text(
        settings[settings.index("enum { SET_RESOLUTION"):settings.index("/* ── Archives")] +
        settings[settings.index("/* Menus act on the press (issue #63)"):settings.index("/* The game's language for Options.hst's item 6")] +
        settings[settings.index("/* ── The controllers' pictures"):settings.index("static void item_write(uint32_t items, int item, int value)\n{")],
        encoding="utf-8")
    (output / "video_settings_under_test.inc").write_text(
        settings[settings.index("enum { SET_RESOLUTION"):settings.index("/* Mouse look's state")] +
        settings[settings.index("#define TEXT_ENTRY"):settings.index("/* Then the controls page's:")] +
        function(settings, "static int value_index(") +
        settings[settings.index("#ifdef _WIN32\n#define VIDEO_ROWS"):settings.index("#define CONTROLS_STEP")] +
        settings[settings.index("static int s_flying_level;"):settings.index("/* Keep weapons: the weapons you own")] +
        settings[settings.index("static void apply_dlaa_scene("):settings.index("/* ── Menu pointer")],
        encoding="utf-8")
    (output / "scene_lines_under_test.inc").write_text(
        settings[settings.index("typedef struct Buffer {"):settings.index("static void buffer_text(")] +
        settings[settings.index("typedef struct Node Node;"):settings.index("static void set_text(")] +
        settings[settings.index("/* ── Lines the scenes cut short"):settings.index("static int write_patch(")], encoding="utf-8")
    (output / "weapon_wheel.h").write_text((root / "src/weapon_wheel.h").read_text(encoding="utf-8"), encoding="utf-8")
    (output / "weapon_wheel_under_test.inc").write_text(
        (root / "src/weapon_wheel.c").read_text(encoding="utf-8"), encoding="utf-8")
    for name in ("subtitles.h", "subtitles_text.inc", "subtitles_french.inc", "subtitles_german.inc", "subtitles_spanish.inc",
                 "subtitles_italian.inc"):
        (output / name).write_text((root / "src" / name).read_text(encoding="utf-8"), encoding="utf-8")
    (output / "subtitles_under_test.inc").write_text(
        (root / "src/subtitles.c").read_text(encoding="utf-8"), encoding="utf-8")
    (output / "weapon_pictures_under_test.inc").write_text(
        (root / "src/weapon_pictures.c").read_text(encoding="utf-8"), encoding="utf-8")
    source = (root / "src/recomp_manual.c").read_text(encoding="utf-8")
    (output / "movie_subtitles_under_test.inc").write_text(
        source[source.index("#define OVERLAY_KEEP_MS"):source.index("/* ── Controllers without the USB bus")] +
        source[source.index("/* ── Sound fades at any frame rate"):source.index("/* ── The voices' marks")] +
        source[source.index("/* How well a line is heard"):source.index("/* ── The weapon wheel (PC Settings")], encoding="utf-8")
    (output / "footsteps_under_test.inc").write_text(
        function(source, "static float guest_float(") + function(source, "static void put_guest_float(uint32_t va, float value)\n") +
        source[source.index("/* ── Walk bob (sub_00149BE0)"):source.index("/* ── Gun sway in the air")] +
        # A define only, for the test's stubs: the functions come after them.
        ("#define HAVE_GENERATED_BOB 1\n" if (root / "src/recomp/gen/recomp_0031.c").exists() else ""), encoding="utf-8")
    (output / "bodies_under_test.inc").write_text(
        (root / "src/bodies.c").read_text(encoding="utf-8").replace(
            '#include "bodies.h"', (root / "src/bodies.h").read_text(encoding="utf-8")), encoding="utf-8")
    (output / "sound_replay_under_test.inc").write_text(
        function(source, "static float guest_float(") +
        source[source.index("#define WATER_FULL"):source.index("extern void sub_000D5530(void);")] +
        source[source.index("/* ── A sound played again"):source.index("/* ── Sound fades at any frame rate")], encoding="utf-8")
    (output / "sound_fades_under_test.inc").write_text(
        source[source.index("/* ── Sound fades at any frame rate"):source.index("/* ── The voices' marks")], encoding="utf-8")
    sound_code = generated_fixture(root / "src/recomp/gen/recomp_0050.c",
                                   ["void sub_001B3BCA_gen(void)", "void sub_001B3F21_gen(void)"], "SOUND_REGISTERS")
    # The registers' own addresses go to the test's APU.
    sound_code = re.sub(r"MEM32\((-250\d+|0xFE82\w+)\) = ([^;]+);", r"APU_WRITE(\1, \2);", sound_code)
    sound_code = re.sub(r"MEM32\((-250\d+)\)", r"APU_READ(\1)", sound_code)
    (output / "sound_registers_generated.inc").write_text(sound_code, encoding="utf-8")
    (output / "native_input_under_test.inc").write_text(
        source[source.index("/* ── Controllers without the USB bus"):source.index("/* ── The sound chip's registers")], encoding="utf-8")
    (output / "sound_registers_under_test.inc").write_text(
        source[source.index("/* ── The sound chip's registers"):source.index("/* ── The sound without the sound chip")] +
        # That is only for the emulated chip: the test's is one.
        "int turok_native_sound(void) { return 0; }\n"
        "static void native_volumes(uint32_t self) { (void)self; }\n"
        "static void native_position(uint32_t self) { (void)self; }\n" +
        ("#define HAVE_GENERATED_SOUND_REGISTERS 1\n" if (root / "src/recomp/gen/recomp_0050.c").exists() else
         "void sub_001B3F21_gen(void) {}\nvoid sub_001B3BCA_gen(void) {}\nvoid sub_001B1FFE(void) {}\n"
         "void sub_001B2031(void) {}\nvoid sub_001B31CE(void) {}\nvoid sub_001B2E38(void) {}\n"), encoding="utf-8")
    (output / "footsteps_generated.inc").write_text(generated_fixture(
        root / "src/recomp/gen/recomp_0031.c", ["void sub_00149BE0_gen(void)"], "BOB"), encoding="utf-8")
    (output / "controller_aim_under_test.inc").write_text(
        function(source, "static float guest_float(") +
        source[source.index("extern void sub_00142280_gen(void);"):source.index("/* ── Native mouse look")],
        encoding="utf-8")
    (output / "controller_aim_generated.inc").write_text(generated_fixture(
        root / "src/recomp/gen/recomp_0031.c",
        ["void sub_00142280_gen(void)", "void sub_00144780(void)"], "AIM"), encoding="utf-8")
    (output / "pickup_distance_generated.inc").write_text(generated_fixture(
        root / "src/recomp/gen/recomp_0005.c",
        ["void sub_0003B110_gen(void)", "void sub_0003B1B0(void)"], "PICKUP"), encoding="utf-8")
    (output / "effect_part_generated.inc").write_text(generated_fixture(
        root / "src/recomp/gen/recomp_0016.c",
        ["void sub_000AF9A0_gen(void)"], "EFFECT_PART"), encoding="utf-8")
    (output / "particle_simulation_generated.inc").write_text(
        generated_fixture(root / "src/recomp/gen/recomp_0012.c",
                          ["void sub_0008A0E0(void)"], "PARTICLE_CULL") +
        generated_fixture(root / "src/recomp/gen/recomp_0013.c",
                          ["void sub_00094D00(void)"], "PARTICLE_UPDATE"), encoding="utf-8")
    (output / "weapon_emission_generated.inc").write_text(
        generated_fixture(root / "src/recomp/gen/recomp_0012.c",
                          ["void sub_0008A0E0(void)", "void sub_0008A430(void)", "void sub_0008D4C0(void)"],
                          "WEAPON_EMISSION", "test_indirect((va), (saved))") +
        generated_fixture(root / "src/recomp/gen/recomp_0016.c",
                          ["void sub_000AFF50_gen(void)"], "EMITTER_FLAG"), encoding="utf-8")
    (output / "weapon_emission_under_test.inc").write_text(
        source[source.index("/* ── Player-weapon emitter visibility"):source.index("/* ── Shotgun ballistic origin")],
        encoding="utf-8")
    (output / "shotgun_origin_under_test.inc").write_text(
        source[source.index("/* ── Shotgun ballistic origin"):source.index("/* ── Particle limit")],
        encoding="utf-8")
    (output / "shotgun_origin_generated.inc").write_text(generated_fixture(
        root / "src/recomp/gen/recomp_0005.c", ["void sub_000437E0(void)"], "SHOTGUN_ORIGIN"), encoding="utf-8")
    # The native lift of the update distance, with its support header inline
    # (the tests have no include path to the game's src).
    native = root / "src/native/sub_0003B110.c"
    lift = (root / "src/native/native_lift.h").read_text(encoding="utf-8").replace(
        '#include "recomp/gen/recomp_types.h"',
        '#include "' + (root / "src/recomp/gen/recomp_types.h").as_posix() + '"')
    (output / "pickup_distance_native.inc").write_text(
        ('#define HAVE_NATIVE_PICKUP 1\n' + native.read_text(encoding="utf-8").replace(
            '#include "native/native_lift.h"', lift))
        if native.exists() else "", encoding="utf-8")
    (output / "pickup_distance_under_test.inc").write_text(
        '#define FLYING_INDIGENOUS_AI_VTABLE 0x0021A240u\n' +
        source[source.index("extern void sub_0003B110_gen(void);"):source.index("/* ── Stick response curve")],
        encoding="utf-8")
    parts = [
        '#define TUROK_MEM32(va) (*(uint32_t *)(memory + (va)))\n',
        'typedef void (*recomp_func_t)(void);\n',
        'extern void sub_000AF2A0_gen(void), sub_000AF9A0_gen(void), sub_000B98D0_gen(void), sub_000B9D40_gen(void);\n',
        'extern int video_settings_keep_decals(void);\n',
        'recomp_func_t recomp_lookup(uint32_t va);\n',
        function(source, "recomp_func_t recomp_lookup_manual(uint32_t xbox_va)\n{"),
        function(source, "static float guest_float(uint32_t va)"),
        source[source.index("extern void sub_001B23DD_gen(void);"):source.index("void sub_001B23DD(void)")],
        function(source, "void sub_001B23DD(void)"),
        source[source.index("#define AIM_WOBBLE_RATE"):source.index("extern void sub_0011B220_gen")],
        source[source.index("#define KEEP_DECAL_SECONDS"):source.index("static int partdef_is_keepsake")],
        function(source, "void sub_000AF2A0(void)"),
        function(source, "static void keep_decals_emitter_parent("),
        function(source, "void sub_000AF9A0(void)"),
        function(source, "static void keep_decals_frame(void)"),
        source[source.index("#define PARTICLE_STAMPS"):source.index("static int32_t particle_capacity")],
    ]
    for signature in ("static int32_t particle_capacity(", "void sub_000B9D40(void)",
                      "static int particle_pool_small(", "static uint32_t *particle_stamp(", "void sub_000B98D0(void)",
                      "static int particle_kept(", "static int particle_kill(",
                      "static int kept_older(", "static void particle_trim("):
        parts.append(function(source, signature))
    (output / "game_overrides_under_test.inc").write_text("\n".join(parts), encoding="utf-8")


def main():
    root = Path(__file__).resolve().parents[1]
    output = root / "build" / "stability_tests"
    output.mkdir(parents=True, exist_ok=True)
    game_functions(root, output)
    environment = {key.upper(): value for key, value in os.environ.items()}
    if not shutil.which("cl.exe"):
        installer = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
        install = subprocess.check_output([str(installer), "-latest", "-products", "*", "-property", "installationPath"], text=True).strip()
        setup = Path(install) / "VC/Auxiliary/Build/vcvars64.bat"
        setup_script = output / "msvc_environment.cmd"
        setup_script.write_text(f'@echo off\ncall "{setup}" >nul\nset\n', encoding="utf-8")
        environment["PATH"] = str(installer.parent) + os.pathsep + environment.get("PATH", "")
        result = subprocess.check_output(["cmd.exe", "/d", "/c", ".\\" + setup_script.name],
                                         cwd=output, env=environment, text=True)
        for line in result.splitlines():
            key, separator, value = line.partition("=")
            if separator and key:
                environment[key.upper()] = value
    compiler = shutil.which("cl.exe", path=environment.get("PATH"))
    if not compiler:
        raise SystemExit("MSVC cl.exe was not found; install Desktop development with C++.")
    # The tests that include the renderer (nv2a_gpu.cpp) need what it
    # calls: its Direct3D 11 and 12 backends, and the Vulkan one's stand-in, so
    # that they build without Vulkan-Headers and DXC.
    kernel = root.parent / "xboxrecomp_fork/src/kernel"
    renderer = [str(kernel / part) for part in ("nv2a_gfx_d3d11.cpp", "nv2a_gfx_d3d12.cpp",
                                                "d3d12/nv2a_d3d12_engine.cpp", "vulkan/nv2a_vulkan_none.cpp",
                                                "texture_loader.cpp", "texture_image.c")]
    graphics = ["d3d11.lib", "d3d12.lib", "dxgi.lib", "d3dcompiler.lib", "user32.lib"]
    for name, libraries in (
        ("game_fixes.c", []),
        ("footsteps.c", []),
        ("sound_fades.c", []),
        ("sound_replay.c", []),
        ("bodies.c", []),
        ("scene_lines.c", []),
        ("sound_registers.c", []),
        ("native_input.c", []),
        ("game_files.c", ["user32.lib", "gdi32.lib"]),
        ("video_settings.c", ["user32.lib", "gdi32.lib"]),
        ("controls_startup.c", ["user32.lib"]),
        ("quick_save.c", []),
        ("pc_icons.c", ["user32.lib"]),
        ("menu_input.c", ["user32.lib"]),
        ("crosshair.c", []),
        ("controller_aim.c", []),
        ("pickup_distance.c", []),
        ("particle_simulation.c", []),
        ("weapon_emission.c", []),
        ("shotgun_origin.c", []),
        ("weapon_wheel.c", []),
        ("subtitles.c", []),
        ("movie_subtitles.c", []),
        ("weapon_pictures.c", []),
        ("texture_pack.c", []),
        ("gpu_shader_cache.cpp", graphics),
        ("gpu_dlss.cpp", graphics),
        ("gpu_shadow.cpp", graphics),
        ("gpu_widescreen.cpp", graphics),
        ("gpu_pipelines.cpp", []),
        ("dlss_bridge.cpp", []),
        ("gpu_heat_haze.cpp", graphics),
        ("apu_voices.c", [str(root / "build/xboxrecomp/src/apu/Release/xbox_apu.lib")]),
        ("native_sound.c", [str(root / "build/xboxrecomp/src/apu/Release/xbox_apu.lib")]),
    ):
        if len(sys.argv) > 1 and name not in sys.argv[1:]:
            continue
        source = root / "tools/stability" / name
        executable = output / (source.stem + ".exe")
        subprocess.run([compiler, "/nologo", "/W3", "/O2", "/Gy", "/MD", "/EHsc", "/std:c++17", "/utf-8",
                        "/D_CRT_SECURE_NO_WARNINGS", "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN",
                        "/D_USE_MATH_DEFINES", f"/I{root.parent / 'xboxrecomp_fork/src'}",
                        f"/I{output}", str(source), *(renderer if libraries is graphics else []), f"/Fe:{executable}",
                        "/link", "/OPT:REF", "/INCREMENTAL:NO", *libraries],
                       cwd=output, env=environment, check=True)
        subprocess.run([str(executable)], cwd=output, env=environment, check=True)


if __name__ == "__main__":
    main()
