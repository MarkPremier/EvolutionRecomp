/**
 * Video Options: a page in the game's own Options menu, and the settings file
 * behind it.
 *
 * The page is game data, made at start-up from the player's own disc. Turok
 * mounts supertree0..5.tre and then looks for patch0.tre beside them, and a
 * file in that archive replaces the one in the supertrees. The menus are
 * WorldBuilder "levels" of widget actors, so the page is built the way the
 * console's other options pages are:
 *
 *   - Options.ati (the Options screen) gains a VIDEO OPTIONS entry, a copy of
 *     SOUND OPTIONS, in the gap the console version left between SOUND OPTIONS
 *     and SAVE OPTIONS (where the PC version kept a control-setup entry).
 *     SAVE OPTIONS itself goes: leaving the menu saves them.
 *   - VideoOptions.ati is GameOptions.ati with its rows renamed: RESOLUTION,
 *     DISPLAY and VSYNC, each showing and adjusting one item of a new history
 *     file, Video.hst, registered in history.txt.
 *   - The strings go into Options.txm (keys 5 on): a text file the game has
 *     not heard of is never loaded.
 *
 * Options.hst itself is left alone: sub_000FF610 packs the Options and
 * ControlSetup history values into the save game's 256-byte options block in
 * that order, so a key added to Options.hst would shift every saved control
 * setting.
 *
 * A thread watches the Video.hst values in guest memory and applies a change
 * as the player makes it: the render scale (nv2a_gpu_set_render_scale), the
 * borderless window (Alt+Enter does the same, and the page follows it) and
 * VSync. turok_settings.ini beside the program keeps them between runs; an
 * environment variable set by hand (RECOMP_RENDER_SCALE, RECOMP_VSYNC) still
 * wins at start-up.
 */

#ifdef _WIN32
#include <windows.h>
#define HOST_SEP "\\"
#else
#include "video_settings_posix.h"   /* the Linux GPU build */
#include "kernel/kernel.h"
#define HOST_SEP "/"
#endif
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "video_settings.h"
#include "weapon_wheel.h"
#include "texture_pack.h"
#include "pad_pictures.h"
#include "quick_save.h"
#include "kernel/state_save.h"

extern ptrdiff_t g_xbox_mem_offset;
extern void nv2a_gpu_set_render_scale(float scale);
extern void xbox_FramebufferSetFullscreen(int on);
extern int xbox_FramebufferFullscreen(void);
extern void xbox_SetPresentInterval(int interval);
extern void nv2a_gpu_set_wide_factor(float factor);
extern void nv2a_gpu_set_projection_registers(const int *registers, int count);
extern void nv2a_gpu_set_fog_register(int constant);
extern void shader_seed_start(void);   /* shader_seed.c */
extern void xbox_Nv2aSetVblankRate(double hz);
extern void xbox_SetFlipUnlimited(int on);
extern void xbox_FramebufferSetWindowAspect(float aspect);
extern void xbox_KbmSetRawMouse(int on);
extern int xbox_FramebufferMouseDelta(int *dx, int *dy);
extern void nv2a_gpu_replace_texture(uint64_t hash, const uint32_t *bgra, uint32_t width, uint32_t height);
extern void nv2a_gpu_set_texture_replacements(int on);
extern void nv2a_gpu_set_texture_override(uint64_t hash, const uint32_t *bgra, uint32_t width, uint32_t height,
                                          uint32_t levels);
extern void nv2a_gpu_set_anisotropy(int level);
extern void nv2a_gpu_set_msaa(int samples);
extern void nv2a_gpu_set_heat_haze(int mode);
extern void nv2a_gpu_set_alpha_coverage(int on);
extern void nv2a_gpu_set_taa(int on);
extern void nv2a_gpu_set_shadow_scale(int factor);
extern void nv2a_gpu_set_shadow_mode(int mode);
extern void nv2a_gpu_set_shadow_indoor(int indoor);
extern void nv2a_gpu_set_pixel_lighting(int mode);
extern void nv2a_gpu_set_ambient_occlusion(int level);
extern void nv2a_gpu_set_water(int style);
extern void nv2a_gpu_allow_dlaa(int allowed);
extern void nv2a_gpu_prepare_scene(float wide);
extern void nv2a_gpu_set_scene_width(int screen);
extern void mcpx_apu_set_resample_quality(int high);
extern void nv2a_gpu_overlay_image(const uint32_t *bgra, uint32_t width, uint32_t height);

/* ── Settings ─────────────────────────────────────────────────── */

/* The page's rows, in order; row n is Video.hst item n + 1. Each steps
 * through its values (shown, and written in turok_settings.ini, as their
 * text). */
enum { SET_RESOLUTION, SET_ASPECT, SET_CUTSCENES, SET_DISPLAY, SET_VSYNC, SET_FRAMES, SET_ANISOTROPY, SET_MSAA, SET_FOLIAGE_AA,
       SET_TAA, SET_SCENE_WIDTH, SET_DRAW_DISTANCE, SET_LOD_RANGE,
       SET_HEAT_HAZE, SET_SHADOWS, SET_LIGHTING, SET_ICONS,
       SET_MOUSE_LOOK, SET_MOUSE_SPEED, SET_FLIGHT_MOUSE, SET_FLIGHT_SPEED, SET_FLIGHT_INVERT,
       SET_CONTROLLER_AIM, SET_LADDER_FREELOOK, SET_LOOK_LIMIT, SET_CLUB_HOLD, SET_KEEP_WEAPONS,
       SET_WEAPON_WHEEL, SET_FALL_DAMAGE, SET_CROSSHAIR, SET_CROSSHAIR_SIZE, SET_AUDIO_OUTPUT, SET_RESAMPLING, SET_SKIP_INTRO,
       SET_MENUS, SET_RENDERER, SET_EFFECT_ORDER, SET_SUBTITLES, SET_DIALOGUE,
       SET_KEEP_BODIES, SET_KEEP_DECALS, SET_OCCLUSION, SET_TEXTURES, SET_WATER, SETTING_COUNT };
/* PC Settings' rows end here; Fall damage, the crosshair, Skip intro and Menus are
 * on Game Options (add_game_rows), Audio out, Resampling, Subtitles and
 * Dialogue on Sound Options (add_audio_rows). */
#define SETTINGS_ROWS_END SET_FALL_DAMAGE

typedef struct VideoSetting {
    const char *key, *label;
    const char *const *values;
    int count, fallback;
} VideoSetting;

/* Renderer: the graphics API the game is drawn through, read at start-up (the
 * device is made once). Each draws the same picture; where the chosen one
 * cannot start, the toolkit starts Direct3D 11 (RECOMP_RENDERER, which wins
 * over this when set by hand: nv2a_gpu_available). Linux has Vulkan alone, so
 * its Video Options has no Renderer row (VIDEO_ROWS). */
#ifdef _WIN32
static const char *const k_renderers[] = {"dx11", "dx12", "vulkan"};
static const char *const k_renderer_names[] = {"d3d11", "d3d12", "vulkan"};
#define DEFAULT_RENDERER 1              /* Direct3D 12 */
#else
static const char *const k_renderers[] = {"vulkan"};
static const char *const k_renderer_names[] = {"vulkan"};
#define DEFAULT_RENDERER 0
#endif
/* "auto" is the monitor's own lines (the toolkit's automatic_render_scale).
 * 720p, a 720p laptop's own, without the shrinking 960p takes (issue #37). */
static const char *const k_resolutions[] = {"auto", "480p", "720p", "960p", "1440p", "1920p", "2160p"};
/* Each as the render scale: lines over the console's 480 (0 automatic). */
static const float k_resolution_scales[] = {0, 1, 1.5f, 2, 3, 4, 4.5f};
static const char *const k_aspects[] = {"4:3", "16:10", "16:9", "21:9", "auto"};
/* Cutscenes (the in-engine ones, StartCinema to EndCinema): "original" shows
 * them in 4:3, as they were framed, with the game's own bars above and below
 * and the screen's sides black; "wide" gives them the aspect ratio's wider
 * view, as play has (apply_aspect). The wider view can show what the camera
 * was meant to leave out of shot. */
static const char *const k_cutscenes[] = {"original", "wide"};
/* LOD range: how much further than the game's own distances characters and
 * meshes keep their detailed models (video_settings_lod_factor; the level of
 * detail is chosen in recomp_manual.c's sub_0001FE00). */
static const char *const k_lod_ranges[] = {"original", "2x", "4x", "max"};
static const char *const k_displays[] = {"windowed", "fullscreen"};
static const char *const k_subtitle_names[] = {"off", "story", "all"};
static const char *const k_switches[] = {"off", "on"};
static const char *const k_frames[] = {"30", "60", "120", "144", "240", "display", "off"};
static const char *const k_anisotropy[] = {"off", "2x", "4x", "8x", "16x"};
static const char *const k_msaa[] = {"off", "2x", "4x", "8x"};
static const char *const k_distances[] = {"normal", "2x", "4x", "8x"};
/* "gamecube": as the GameCube release draws it (nv2a_gpu_set_heat_haze 4). */
static const char *const k_hazes[] = {"off", "xbox", "enhanced", "gamecube"};
/* The renderer's API retains its older mode numbers. */
static const int k_haze_modes[] = {3, 0, 2, 4};
static const char *const k_shadow_modes[] = {"original", "enhanced"};
/* PPL, per-pixel lighting: the game lights its models per vertex, so a
 * low-polygon character's arms and head share a few values that jump
 * together as it moves or a light comes into range (issue #34). "on"
 * lights creatures and people per pixel -- the GPU runs the game's own
 * lighting program for each pixel (nv2a_gpu_set_pixel_lighting). Not the
 * scenery: its lights were placed for per-vertex lighting, and per pixel a
 * light's pool ended partway across a wall, at half the frame rate. (Beta
 * v0.7.42 called it Character lighting, original / per pixel: still read;
 * the longer name ran into its value in the menu.) */
static const char *const k_lightings[] = {"off", "on"};
/* The disc's own, the keyboard's, those of what is in use, or a pad's by name
 * ("modern": today's Xbox one). */
static const char *const k_icons[] = {"xbox", "pc", "auto", "modern", "playstation", "nintendo"};
enum { ICONS_DISC, ICONS_PC, ICONS_AUTO, ICONS_MODERN, ICONS_PLAYSTATION, ICONS_NINTENDO };
static const char *const k_mouse_looks[] = {"stick", "raw"};
static const char *const k_controller_aims[] = {"original", "modern"};
/* Look limit: how far the view looks up or down -- the game's 70 degrees, or
 * 85 (video_settings_look_limit). */
static const char *const k_look_limits[] = {"original", "extended"};
/* Temporal AA: off, the recompilation's own ("on", kept from when it was a
 * switch), or "dlaa": NVIDIA DLSS as DLAA, anti-aliasing at native resolution,
 * not an upscaler -- named so (dlss_bridge.dll, which runs DLSS through
 * Direct3D 12 since its Direct3D 11 path faulted the GPU, issue #43;
 * nv2a_gpu_set_taa). */
static const char *const k_taa_modes[] = {
    "off", "on",
#ifdef _WIN32
    "dlaa",
#endif
};
/* 3D width: the 3D view at the game's double width (as the console draws
 * it: two samples per pixel across, squeezed to the screen) or at the
 * screen's width, for about half the GPU's work -- the render scale, MSAA
 * or temporal AA take the place of the game's two samples; a little softer
 * across (nv2a_gpu_set_scene_width). With any anti-aliasing; it began as
 * DLAA's alone ("dlaa_width", still read). */
static const char *const k_scene_widths[] = {"double", "screen"};
/* Club hold (the war club): the game's (a press swings at once; held a second, the
 * charged strike follows the swing) or "charge" (a tap swings when released,
 * a hold goes straight to the charged strike; video_settings_club_charge). */
static const char *const k_club_holds[] = {"original", "charge"};
/* Fall damage (issue #40): the game's, half of it, or none (recomp_manual.c,
 * sub_0014B360 and sub_0014CA80; video_settings_fall_damage). */
static const char *const k_fall_damages[] = {"original", "half", "off"};
/* Crosshair style (issue #42): the game's, or a drawn one in its colour (the
 * game's own Crosshair row turns it off); and its size within the game's
 * square, a quarter, half, three quarters or all of it (apply_crosshair).
 * Words, not numbers: the font's digits stand taller than its letters. On
 * Game Options right under the game's Crosshair row, so "style" and "size". */
static const char *const k_crosshairs[] = {"original", "cross", "dot", "x", "circle"};
static const char *const k_crosshair_sizes[] = {"tiny", "small", "medium", "full"};
/* Resampling: how the emulated audio chip takes each sound (most are 11 to
 * 32 kHz) to 48 kHz. "standard" is xemu's, libsamplerate's fastest sinc,
 * flat to about 72% of a sound's own top frequency; "high" a longer sinc
 * (the toolkit's tools/gen_sinc_coeffs.py), flat to about 92%, for about
 * three times the audio CPU (mcpx_apu_set_resample_quality). */
static const char *const k_resamplings[] = {"standard", "high"};
/* Audio output, read at start-up (main.c): its index is the toolkit's
 * XA2_OUTPUT_* -- auto (7.1 or 5.1 when the Windows device has the
 * speakers), stereo, 5.1 (the console set to Dolby Digital, its six channels
 * as PCM), 7.1 (those six, the surrounds on the side and back pairs) or mono
 * (the console's mono). */
static const char *const k_audio_outputs[] = {"auto", "stereo", "5.1", "7.1", "mono"};
static const char *const k_speeds[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
static const char *const k_effect_orders[] = {"original", "fixed"};
static const char *const k_decal_lives[] = {"original", "1 min", "10 min"};
/* Ambient occlusion (issue #60): not the console's, so off unless chosen
 * (nv2a_gpu_set_ambient_occlusion). */
static const char *const k_occlusions[] = {"off", "subtle", "medium", "strong"};
/* Water (issue #59): the console's own unless chosen (nv2a_gpu_set_water). */
static const char *const k_waters[] = {"original", "enhanced", "realistic"};
static const char *const k_dialogues[] = {"original", "centre"};
#define COUNT(array) ((int)(sizeof array / sizeof *array))

static const VideoSetting k_settings[SETTING_COUNT] = {
    {"resolution", "resolution", k_resolutions, COUNT(k_resolutions), 0},
    {"aspect", "aspect ratio", k_aspects, COUNT(k_aspects), 0},
    {"cutscenes", "cutscenes", k_cutscenes, COUNT(k_cutscenes), 0},
    {"display", "display", k_displays, COUNT(k_displays), 0},
    {"vsync", "vsync", k_switches, COUNT(k_switches), 0},
    {"frame_limit", "frame limit", k_frames, COUNT(k_frames), 1},
    {"anisotropy", "anisotropy", k_anisotropy, COUNT(k_anisotropy), 4},
    {"msaa", "msaa", k_msaa, COUNT(k_msaa), 0},
    /* With MSAA: alpha-tested edges (grass, leaves, fences) antialiased too
     * (nv2a_gpu_set_alpha_coverage; ~5% of a GPU-bound frame). */
    {"foliage_aa", "foliage aa", k_switches, COUNT(k_switches), 1},
    /* Temporal AA (nv2a_gpu_set_taa): the shimmer inside grass and leaves
     * that MSAA does not reach, steadied over frames. Off by default: it
     * costs frame rate and softens a little in motion. */
    {"temporal_aa", "temporal aa", k_taa_modes, COUNT(k_taa_modes), 0},
    {"scene_width", "3d width", k_scene_widths, COUNT(k_scene_widths), 0},
    {"draw_distance", "draw distance", k_distances, COUNT(k_distances), 1},
    {"lod_range", "lod range", k_lod_ranges, COUNT(k_lod_ranges), 0},
    {"heat_haze", "heat haze", k_hazes, COUNT(k_hazes), 2},
    {"shadows", "shadows", k_shadow_modes, COUNT(k_shadow_modes), 1},
    {"per_pixel_lighting", "ppl", k_lightings, COUNT(k_lightings), 0},
    {"button_icons", "button icons", k_icons, COUNT(k_icons), 0},
    {"mouse_look", "mouse look", k_mouse_looks, COUNT(k_mouse_looks), 1},
    {"mouse_speed", "mouse speed", k_speeds, COUNT(k_speeds), 4},
    {"flight_mouse", "flight mouse", k_switches, COUNT(k_switches), 1},
    {"flight_speed", "flight speed", k_speeds, COUNT(k_speeds), 4},
    {"flight_invert", "flight invert", k_switches, COUNT(k_switches), 0},
    {"controller_aim", "pad aim", k_controller_aims, COUNT(k_controller_aims), 0},
    {"ladder_freelook", "ladder freelook", k_switches, COUNT(k_switches), 0},
    {"look_limit", "look limit", k_look_limits, COUNT(k_look_limits), 0},
    {"club_hold", "club hold", k_club_holds, COUNT(k_club_holds), 0},
    {"keep_weapons", "keep weapons", k_switches, COUNT(k_switches), 0},
    /* Issue #45: left bumper (Black) or its key held shows the weapons in a
     * ring, the right stick or the mouse picks (recomp_manual.c). */
    {"weapon_wheel", "weapon wheel", k_switches, COUNT(k_switches), 0},
    {"fall_damage", "fall damage", k_fall_damages, COUNT(k_fall_damages), 0},
    /* On Game Options (add_game_rows). */
    {"crosshair_style", "style", k_crosshairs, COUNT(k_crosshairs), 0},
    {"crosshair_size", "size", k_crosshair_sizes, COUNT(k_crosshair_sizes), COUNT(k_crosshair_sizes) - 1},
    /* On Sound Options. Stereo by default, as the console's own default. */
    {"audio_output", "audio out", k_audio_outputs, COUNT(k_audio_outputs), 1},
    /* On Sound Options, under Audio out. */
    {"audio_resampling", "resampling", k_resamplings, COUNT(k_resamplings), 0},
    {"skip_intro", "skip intro", k_switches, COUNT(k_switches), 0},
    /* The front end's menus at 4:3, as the console's, or (the default) before a
     * stage as wide as the screen, built at the next start ("The menus' stage";
     * issue #38). On Game Options, at the end (add_game_rows). */
    {"menus", "menus", k_cutscenes, COUNT(k_cutscenes), 1},
    /* Video Options' first row (video_row_setting); applies at the next start. */
    {"renderer", "renderer", k_renderers, COUNT(k_renderers), DEFAULT_RENDERER},
    /* On Video Options, under Heat haze (video_row_setting). Fixed: what is in
     * front covers what is behind -- fire over lamps, water and mist over blood,
     * gibs and dust (recomp_manual.c, "Fire over the lamps"). */
    {"effect_order", "effect order", k_effect_orders, COUNT(k_effect_orders), 1},
    /* On Sound Options, under Resampling (issue #39): what is said, as text
     * (subtitles.c). Story: the story's lines, not the soldiers' calls. */
    {"subtitles", "subtitles", k_subtitle_names, COUNT(k_subtitle_names), 0},
    /* The last of Sound Options (issue #39): the story's lines from the
     * centre (recomp_manual.c, "The voices' marks"). */
    {"dialogue", "dialogue", k_dialogues, COUNT(k_dialogues), 0},
    /* On Video Options, under Effect order: the dead stay where they fell
     * (bodies.c), and how long blood, bullet holes, scorch marks and gibs last. */
    {"keep_bodies", "keep bodies", k_switches, COUNT(k_switches), 0},
    {"keep_decals", "keep decals", k_decal_lives, COUNT(k_decal_lives), 1},
    /* On Video Options, under PPL. */
    {"ambient_occlusion", "ambient occlusion", k_occlusions, COUNT(k_occlusions), 0},
    /* On Video Options, under Keep decals: the player's own textures, in
     * the textures folder (texture_pack.c, issue #61). None there, none drawn. */
    {"custom_textures", "custom textures", k_switches, COUNT(k_switches), 1},
    /* On Video Options, under Ambient occlusion. */
    {"water", "water", k_waters, COUNT(k_waters), 0},
};

static int s_values[SETTING_COUNT];
/* The renderer asked for at start-up (Renderer, or RECOMP_RENDERER set by
 * hand): Video Options' note says to restart while Renderer is another. */
static int s_started_renderer;
/* Mouse look's state (video_settings_mouse_look). */
static DWORD s_turn_seen;              /* when a turn function last asked (on foot) */
static DWORD s_flight_seen;            /* when the pteranodon's flight last asked */
static int s_mouse_raw = -1;           /* what the input layer was last told */

/* ── PC controls ──────────────────────────────────────────────────
 *
 * A page of its own, PC CONTROLS, under CONTROL SETUP: each keyboard and
 * mouse action on one key or mouse input, chosen by pressing it (Enter or a
 * click on the row, then the key) or stepped through with left and right.
 * Row n is PCControls.hst item n + 1, its value an index into k_keys, whose
 * names are what the rows show. The first rows drive the pad overlay. The
 * weapon slots are read directly by the inventory. All use [controls]. */
#define KEY_MOUSE_L    0x101      /* the toolkit's mouse codes (xinput_device.c) */
#define KEY_MOUSE_R    0x102
#define KEY_MOUSE_M    0x103
#define KEY_WHEEL_UP   0x104
#define KEY_WHEEL_DOWN 0x105
#define KEY_MOUSE_4    0x106
#define KEY_MOUSE_5    0x107

typedef struct KeyName {
    int code;
    const char *name;
} KeyName;

/* F11 and F12 are the window's own (captures). The last is what a row shows
 * while it waits for its key. */
static const KeyName k_keys[] = {
    {0, "none"},
    {KEY_MOUSE_L, "mouse 1"}, {KEY_MOUSE_R, "mouse 2"}, {KEY_MOUSE_M, "mouse 3"},
    {KEY_MOUSE_4, "mouse 4"}, {KEY_MOUSE_5, "mouse 5"}, {KEY_WHEEL_UP, "wheel up"}, {KEY_WHEEL_DOWN, "wheel down"},
    {'A', "A"}, {'B', "B"}, {'C', "C"}, {'D', "D"}, {'E', "E"}, {'F', "F"}, {'G', "G"}, {'H', "H"}, {'I', "I"},
    {'J', "J"}, {'K', "K"}, {'L', "L"}, {'M', "M"}, {'N', "N"}, {'O', "O"}, {'P', "P"}, {'Q', "Q"}, {'R', "R"},
    {'S', "S"}, {'T', "T"}, {'U', "U"}, {'V', "V"}, {'W', "W"}, {'X', "X"}, {'Y', "Y"}, {'Z', "Z"},
    {'0', "0"}, {'1', "1"}, {'2', "2"}, {'3', "3"}, {'4', "4"}, {'5', "5"}, {'6', "6"}, {'7', "7"}, {'8', "8"}, {'9', "9"},
    {VK_SPACE, "space"}, {VK_RETURN, "enter"}, {VK_TAB, "tab"}, {VK_ESCAPE, "escape"}, {VK_BACK, "backspace"},
    {VK_SHIFT, "shift"}, {VK_CONTROL, "ctrl"}, {VK_MENU, "alt"}, {VK_CAPITAL, "caps lock"},
    {VK_UP, "up"}, {VK_DOWN, "down"}, {VK_LEFT, "left"}, {VK_RIGHT, "right"},
    {VK_INSERT, "insert"}, {VK_DELETE, "delete"}, {VK_HOME, "home"}, {VK_END, "end"},
    {VK_PRIOR, "page up"}, {VK_NEXT, "page down"},
    {VK_F1, "F1"}, {VK_F2, "F2"}, {VK_F3, "F3"}, {VK_F4, "F4"}, {VK_F5, "F5"},
    {VK_F6, "F6"}, {VK_F7, "F7"}, {VK_F8, "F8"}, {VK_F9, "F9"}, {VK_F10, "F10"},
    {VK_NUMPAD0, "num 0"}, {VK_NUMPAD1, "num 1"}, {VK_NUMPAD2, "num 2"}, {VK_NUMPAD3, "num 3"}, {VK_NUMPAD4, "num 4"},
    {VK_NUMPAD5, "num 5"}, {VK_NUMPAD6, "num 6"}, {VK_NUMPAD7, "num 7"}, {VK_NUMPAD8, "num 8"}, {VK_NUMPAD9, "num 9"},
    {VK_ADD, "num plus"}, {VK_SUBTRACT, "num minus"}, {VK_MULTIPLY, "num times"}, {VK_DIVIDE, "num divide"},
    {VK_DECIMAL, "num point"},
    {VK_OEM_1, "semicolon"}, {VK_OEM_PLUS, "equals"}, {VK_OEM_COMMA, "comma"}, {VK_OEM_MINUS, "minus"},
    {VK_OEM_PERIOD, "period"}, {VK_OEM_2, "slash"}, {VK_OEM_3, "tilde"}, {VK_OEM_4, "l bracket"},
    {VK_OEM_5, "backslash"}, {VK_OEM_6, "r bracket"}, {VK_OEM_7, "quote"},
    {-1, "press a key"},
};
#define KEY_COUNT COUNT(k_keys)
#define KEY_PRESS (KEY_COUNT - 1)

/* Turok's own pad layout (Control Setup's default), as the keyboard and
 * mouse take it. */
enum { BIND_FORWARD, BIND_BACK, BIND_LEFT, BIND_RIGHT, BIND_FIRE, BIND_MODE, BIND_JUMP, BIND_DUCK,
       BIND_NEXT, BIND_PREVIOUS, BIND_ZOOM, BIND_PAUSE, BIND_WEAPON_FIRST,
       BIND_WHEEL = BIND_WEAPON_FIRST + VIDEO_WEAPON_SLOTS, BIND_QUICK_SAVE, BIND_QUICK_LOAD, BIND_COUNT };
static const struct {
    const char *key, *label, *target;
    int code;
} k_binds[BIND_COUNT] = {
    {"forward", "forward", "MOVE_UP", 'W'}, {"back", "back", "MOVE_DOWN", 'S'},
    {"strafe_left", "strafe left", "MOVE_LEFT", 'A'}, {"strafe_right", "strafe right", "MOVE_RIGHT", 'D'},
    {"fire", "fire", "RT", KEY_MOUSE_L}, {"weapon_mode", "weapon mode", "LT", KEY_MOUSE_R},
    {"jump", "jump", "A", VK_SPACE}, {"duck", "duck", "WHITE", VK_CONTROL},
    {"next_weapon", "next weapon", "X", KEY_WHEEL_DOWN}, {"previous_weapon", "prev weapon", "Y", KEY_WHEEL_UP},
    {"zoom", "zoom", "RTHUMB", KEY_MOUSE_M}, {"pause", "pause", "START", VK_ESCAPE},
    {"weapon_1", "war club", NULL, '1'}, {"weapon_2", "bows", NULL, '2'},
    {"weapon_3", "pistol", NULL, '3'}, {"weapon_4", "shotgun", NULL, '4'},
    {"weapon_5", "rocket launcher", NULL, '5'}, {"weapon_6", "plasma cannon", NULL, '6'},
    {"weapon_7", "minigun", NULL, '7'}, {"weapon_8", "flamethrower", NULL, '8'},
    {"weapon_9", "gravity disruptor", NULL, '9'}, {"weapon_0", "explosives", NULL, '0'},
    {"weapon_wheel", "weapon wheel", NULL, 'Q'},   /* held, with Weapon wheel on */
    {"quick_save", "quick save", NULL, VK_F5}, {"quick_load", "quick load", NULL, VK_F9},   /* quick_save.c */
};
static int s_binds[BIND_COUNT];       /* each a k_keys index */
static volatile int s_wheel_asked;    /* a key was chosen for the weapon wheel: it goes on (video_watch) */
static char s_ini_path[MAX_PATH];
static volatile int s_front_end = 1;     /* the title is in its 4:3 front end */
static volatile int s_pause_menu;        /* the last screen up was the pause menu's first */
static volatile int s_cinema;            /* an in-engine cutscene is playing */
static volatile int s_loading;           /* a level is loading: its loading screen is up */
static volatile int s_in_menu = 1;       /* FrontEnd.hst's FE Flag: not in play */

static int clamp(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static void settings_save(void)
{
    int s;
    for (s = 0; s < SETTING_COUNT; s++)
        WritePrivateProfileStringA("video", k_settings[s].key, k_settings[s].values[s_values[s]], s_ini_path);
}

static int key_index(int code)
{
    int k;
    for (k = 0; k < KEY_PRESS; k++)
        if (k_keys[k].code == code) return k;
    return 0;
}

static int key_named(const char *name)
{
    int k;
    for (k = 0; k < KEY_PRESS; k++)
        if (!_stricmp(k_keys[k].name, name)) return k;
    return -1;
}

static void controls_save(void)
{
    int b;
    for (b = 0; b < BIND_COUNT; b++)
        WritePrivateProfileStringA("controls", k_binds[b].key, k_keys[s_binds[b]].name, s_ini_path);
}

/* Only the configured actions reach gameplay. Arrows still navigate menus
 * through their separate RECOMP_KBM_MENU_MAP bindings. */
extern void xbox_KbmSetBinding(const char *target, const int *keys, int count);

static void apply_bindings(void)
{
    static const char *const dpad[] = {"UP", "DOWN", "LEFT", "RIGHT"};
    int b, d;
    for (b = 0; b < BIND_WEAPON_FIRST; b++) {
        int code = k_keys[s_binds[b]].code;
        xbox_KbmSetBinding(k_binds[b].target, &code, code > 0);
    }
    for (d = 0; d < COUNT(dpad); d++) {
        xbox_KbmSetBinding(dpad[d], NULL, 0);
    }
}

extern int xbox_KbmInputDown(int code);

unsigned video_settings_weapon_input(void)
{
    unsigned down = 0;
    int slot;
    for (slot = 0; slot < VIDEO_WEAPON_SLOTS; slot++)
        if (xbox_KbmInputDown(k_keys[s_binds[BIND_WEAPON_FIRST + slot]].code)) down |= 1u << slot;
    return down;
}

unsigned video_settings_ticks(void)
{
    return (unsigned)GetTickCount();
}

int video_settings_wheel_key(void)
{
    return xbox_KbmInputDown(k_keys[s_binds[BIND_WHEEL]].code);
}

/* A value's index from its text; -1 if it is none of them. */
static int value_index(int setting, const char *text)
{
    int v;
    if (setting == SET_HEAT_HAZE && text) {
        if (!_stricmp(text, "original")) return 1;
        if (!_stricmp(text, "smooth") || !_stricmp(text, "sharp")) return 2;
    }
    if (setting == SET_SHADOWS && text) {    /* to v0.7.54, Enhanced+ apart from Enhanced */
        if (!_stricmp(text, "xbox")) return 0;
        if (!_stricmp(text, "enhanced+")) return 1;
    }
    if (setting == SET_KEEP_DECALS && text) {   /* its first version's off and on: ten minutes */
        if (!_stricmp(text, "off")) return 0;
        if (!_stricmp(text, "on")) return 2;
    }
    if (setting == SET_LIGHTING && text) {   /* Beta v0.7.42's values */
        if (!_stricmp(text, "original")) return 0;
        if (!_stricmp(text, "per pixel")) return 1;
    }
    for (v = 0; setting == SET_RENDERER && text && v < COUNT(k_renderer_names); v++)
        if (!_stricmp(text, k_renderer_names[v])) return v;
    for (v = 0; text && v < k_settings[setting].count; v++)
        if (!_stricmp(text, k_settings[setting].values[v])) return v;
    return -1;
}

/* RECOMP_RENDER_SCALE's value as the resolution row's (a factor; 1 is 480p):
 * the nearest. */
static int resolution_from_scale(const char *text)
{
    int r, nearest = 1;
    double scale;
    if (!text || !*text || !_stricmp(text, "auto")) return 0;
    scale = atof(text);
    for (r = 2; r < COUNT(k_resolution_scales); r++)
        if (fabs(k_resolution_scales[r] - scale) < fabs(k_resolution_scales[nearest] - scale)) nearest = r;
    return nearest;
}

void video_settings_load(void)
{
    char text[32], *slash;
    const char *env;
    int s;

#ifdef _WIN32
    GetModuleFileNameA(NULL, s_ini_path, sizeof s_ini_path);
    slash = strrchr(s_ini_path, '\\');
    snprintf(slash ? slash + 1 : s_ini_path, sizeof s_ini_path - (slash ? (size_t)(slash + 1 - s_ini_path) : 0),
             "turok_settings.ini");
#else
    (void)slash;
    vs_settings_path(s_ini_path, sizeof s_ini_path);
#endif

    /* A Steam Deck (Steam sets SteamDeck=1 in a game's environment): settings
     * not yet saved start lighter there -- original shadows, the normal draw
     * distance and 4x anisotropy -- for its smaller GPU. Resolution stays
     * auto, the Deck's own 800 lines. */
    env = getenv("SteamDeck");
    int deck = env && atoi(env) != 0, deck_defaults = 0;
    for (s = 0; s < SETTING_COUNT; s++) {
        GetPrivateProfileStringA("video", k_settings[s].key, "", text, sizeof text, s_ini_path);
        if (deck && !*text && (s == SET_SHADOWS || s == SET_DRAW_DISTANCE || s == SET_ANISOTROPY)) {
            s_values[s] = s == SET_ANISOTROPY ? 2 : 0;
            deck_defaults++;
            continue;
        }
        /* 3D width was DLAA width ("dlaa_width") at first. */
        if (!*text && s == SET_SCENE_WIDTH)
            GetPrivateProfileStringA("video", "dlaa_width", "", text, sizeof text, s_ini_path);
        /* PPL was Character lighting ("character_lighting") in Beta v0.7.42. */
        if (!*text && s == SET_LIGHTING)
            GetPrivateProfileStringA("video", "character_lighting", "", text, sizeof text, s_ini_path);
        s_values[s] = value_index(s, text);
#ifndef _WIN32
        /* Older Linux builds accepted DLAA and rendered with ordinary TAA. */
        if (s == SET_TAA && !_stricmp(text, "dlaa")) s_values[s] = 1;
#endif
        /* Files from before the values were words. */
        if (s_values[s] < 0 && *text && s == SET_RESOLUTION) s_values[s] = resolution_from_scale(text);
        if (s_values[s] < 0 && *text && (s == SET_DISPLAY || s == SET_VSYNC)) s_values[s] = atoi(text) != 0;
        if (s_values[s] < 0) s_values[s] = k_settings[s].fallback;
#ifndef _WIN32
        /* Linux: 480p until one is chosen. "auto" (the monitor's lines)
         * is 3x on a 1504-line laptop panel, more than the integrated GPUs
         * this build mostly meets can hold at 60 (scale 2 left one ~96%
         * busy); the page raises it. */
        if (s == SET_RESOLUTION && !*text) s_values[s] = 1;
#endif
    }

    /* What the runtime reads at start-up, unless set by hand; set by hand, it
     * is also what the page shows. */
    env = getenv("RECOMP_RENDER_SCALE");
    if (env && *env) s_values[SET_RESOLUTION] = resolution_from_scale(env);
    else {
        if (s_values[SET_RESOLUTION]) snprintf(text, sizeof text, "%g", k_resolution_scales[s_values[SET_RESOLUTION]]);
        else strcpy(text, "auto");
        _putenv_s("RECOMP_RENDER_SCALE", text);
    }
    env = getenv("RECOMP_VSYNC");
    if (env && *env) s_values[SET_VSYNC] = atoi(env) > 0;
    else _putenv_s("RECOMP_VSYNC", s_values[SET_VSYNC] ? "1" : "0");
    env = getenv("RECOMP_RENDERER");
    if (!env || !*env) _putenv_s("RECOMP_RENDERER", k_renderer_names[s_values[SET_RENDERER]]);
    s_started_renderer = env && *env ? value_index(SET_RENDERER, env) : s_values[SET_RENDERER];
    if (s_started_renderer < 0) s_started_renderer = 0;   /* the toolkit starts Direct3D 11 */
#ifndef _WIN32
    env = getenv("RECOMP_TAA");
    if (env && *env) {
        s_values[SET_TAA] = atoi(env) > 0;
        _putenv_s("RECOMP_TAA", s_values[SET_TAA] ? "1" : "0");
    }
#endif

    fprintf(stderr, "[VIDEO] settings %s:", s_ini_path);
    for (s = 0; s < SETTING_COUNT; s++)
        fprintf(stderr, " %s %s", k_settings[s].key, k_settings[s].values[s_values[s]]);
    fprintf(stderr, "\n");
    if (deck_defaults) fprintf(stderr, "[VIDEO] Steam Deck: %d settings at the Deck's defaults\n", deck_defaults);

    unsigned default_slots = 0;
    for (s = 0; s < BIND_COUNT; s++) {
        GetPrivateProfileStringA("controls", k_binds[s].key, "", text, sizeof text, s_ini_path);
        s_binds[s] = *text ? key_named(text) : -1;
        if (s_binds[s] >= 0) continue;
        s_binds[s] = key_index(k_binds[s].code);
        if (s >= BIND_WEAPON_FIRST) default_slots |= 1u << (s - BIND_WEAPON_FIRST);
    }
    /* An older configuration may already use a number for a custom action.
     * Keep it available to that action when adding the new slot defaults. */
    for (s = BIND_WEAPON_FIRST; s < BIND_COUNT; s++) {
        if (!(default_slots & (1u << (s - BIND_WEAPON_FIRST)))) continue;
        for (int other = 0; other < BIND_COUNT; other++)
            if (other != s && s_binds[other] == s_binds[s]) {
                s_binds[s] = 0;
                break;
            }
    }
}

/* ── Archives ─────────────────────────────────────────────────── */

typedef struct Buffer {
    uint8_t *data;
    size_t size, capacity;
} Buffer;

static void buffer_put(Buffer *buffer, const void *data, size_t size)
{
    if (buffer->size + size > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity * 2 : 4096;
        while (capacity < buffer->size + size) capacity *= 2;
        buffer->data = (uint8_t *)realloc(buffer->data, capacity);
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size += size;
}

static void buffer_text(Buffer *buffer, const char *text)
{
    buffer_put(buffer, text, strlen(text));
}

static uint32_t crc32_of(const void *data, size_t size)
{
    static uint32_t table[256];
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    if (!table[1])
        for (i = 0; i < 256; i++) {
            uint32_t c = (uint32_t)i;
            int bit;
            for (bit = 0; bit < 8; bit++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    for (i = 0; i < size; i++) crc = table[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* A file's key in a .tre: the CRC-32 of its path as "d:\data\...", lower case. */
static uint32_t tree_key(const char *path)
{
    char normal[MAX_PATH];
    size_t n = 0;
    normal[n++] = 'd'; normal[n++] = ':';
    if (*path != '\\' && *path != '/') normal[n++] = '\\';
    for (; *path && n + 1 < sizeof normal; path++)
        normal[n++] = *path == '/' ? '\\' : (char)(*path >= 'A' && *path <= 'Z' ? *path + 32 : *path);
    return crc32_of(normal, n);
}

/* A .tre: u32 count, then count x {offset, size, key, crc32 of the data},
 * sorted by key, then the data. */
typedef struct TreeEntry {
    uint32_t offset, size, key, crc;
    int tree;
} TreeEntry;

typedef struct Trees {
    FILE *files[16];
    TreeEntry *entries;
    size_t count;
} Trees;

static int trees_open(Trees *trees, const char *game_dir)
{
    int tree;
    memset(trees, 0, sizeof *trees);
    for (tree = 0; tree < 16; tree++) {
        char path[MAX_PATH];
        uint32_t count, index;
        FILE *file;
        snprintf(path, sizeof path, "%s" HOST_SEP "supertree%d.tre", game_dir, tree);
        file = fopen(path, "rb");
        if (!file) break;
        trees->files[tree] = file;
        if (fread(&count, 4, 1, file) != 1 || count > 1000000) return 0;
        trees->entries = (TreeEntry *)realloc(trees->entries, (trees->count + count) * sizeof *trees->entries);
        for (index = 0; index < count; index++) {
            TreeEntry *entry = &trees->entries[trees->count + index];
            if (fread(entry, 16, 1, file) != 1) return 0;
            entry->tree = tree;
        }
        trees->count += count;
    }
    return trees->count != 0;
}

static void trees_close(Trees *trees)
{
    int tree;
    for (tree = 0; tree < 16; tree++)
        if (trees->files[tree]) fclose(trees->files[tree]);
    free(trees->entries);
}

/* The first supertree's copy of `path`, which is the one the game reads. */
static int trees_read(Trees *trees, const char *path, Buffer *out)
{
    uint32_t key = tree_key(path);
    size_t index;
    for (index = 0; index < trees->count; index++) {
        TreeEntry *entry = &trees->entries[index];
        FILE *file = trees->files[entry->tree];
        if (entry->key != key) continue;
        out->size = 0;
        buffer_put(out, "", 0);
        if (out->capacity < entry->size) {
            out->data = (uint8_t *)realloc(out->data, entry->size);
            out->capacity = entry->size;
        }
        if (_fseeki64(file, entry->offset, SEEK_SET) || fread(out->data, 1, entry->size, file) != entry->size)
            return 0;
        out->size = entry->size;
        return 1;
    }
    fprintf(stderr, "[VIDEO] %s is not in the game's archives\n", path);
    return 0;
}

typedef struct PatchFile {
    uint32_t key;
    Buffer data;
} PatchFile;

static int patch_file_order(const void *a, const void *b)
{
    uint32_t x = ((const PatchFile *)a)->key, y = ((const PatchFile *)b)->key;
    return x < y ? -1 : x > y;
}

static void tree_build(PatchFile *files, size_t count, Buffer *out)
{
    uint32_t offset = (uint32_t)(4 + 16 * count), n = (uint32_t)count;
    size_t index;
    qsort(files, count, sizeof *files, patch_file_order);
    buffer_put(out, &n, 4);
    for (index = 0; index < count; index++) {
        uint32_t record[4];
        record[0] = offset;
        record[1] = (uint32_t)files[index].data.size;
        record[2] = files[index].key;
        record[3] = crc32_of(files[index].data.data, files[index].data.size);
        buffer_put(out, record, sizeof record);
        offset += record[1];
    }
    for (index = 0; index < count; index++)
        buffer_put(out, files[index].data.data, files[index].data.size);
}

/* ── Screen files ─────────────────────────────────────────────────
 *
 * An .ati or .atr is a 4-byte header and a run of tagged elements:
 *   type     low 5 bits the kind (1 a list, 2 a string with children, others
 *            a plain value); 0x40 a 1-byte size, 0x80 a 2-byte size, both a
 *            4-byte size (an actor of over 64 KB); 0x20 a u16 child count
 *            follows the size
 *   level    nesting depth
 *   size     payload bytes, after the name
 *   name     length byte, then the name and a NUL
 *   payload  children; a length byte, text, NUL and children; or the value */

typedef struct Node Node;
struct Node {
    uint8_t kind, flags, level;
    char name[32];              /* the levels' longest is 24 letters */
    uint8_t *value;             /* a value's bytes, or a kind-2 node's text (no NUL) */
    uint32_t value_size;
    uint16_t stored_count;      /* a plain value's child count, kept as read */
    Node **children;
    uint32_t count, capacity;
};

static Node *node_new(void)
{
    return (Node *)calloc(1, sizeof(Node));
}

static void node_free(Node *node)
{
    uint32_t i;
    if (!node) return;
    for (i = 0; i < node->count; i++) node_free(node->children[i]);
    free(node->children);
    free(node->value);
    free(node);
}

static void node_insert(Node *parent, uint32_t at, Node *child)
{
    if (parent->count == parent->capacity) {
        parent->capacity = parent->capacity ? parent->capacity * 2 : 8;
        parent->children = (Node **)realloc(parent->children, parent->capacity * sizeof(Node *));
    }
    memmove(parent->children + at + 1, parent->children + at, (parent->count - at) * sizeof(Node *));
    parent->children[at] = child;
    parent->count++;
}

static void node_remove(Node *parent, uint32_t at)
{
    node_free(parent->children[at]);
    memmove(parent->children + at, parent->children + at + 1, (parent->count - at - 1) * sizeof(Node *));
    parent->count--;
}

static void node_set(Node *node, const void *value, uint32_t size)
{
    free(node->value);
    node->value = (uint8_t *)malloc(size ? size : 1);
    memcpy(node->value, value, size);
    node->value_size = size;
}

static Node *node_clone(const Node *node)
{
    Node *copy = node_new();
    uint32_t i;
    *copy = *node;
    copy->value = NULL;
    copy->children = NULL;
    copy->count = copy->capacity = 0;
    node_set(copy, node->value, node->value_size);
    for (i = 0; i < node->count; i++) node_insert(copy, copy->count, node_clone(node->children[i]));
    return copy;
}

static int parse_nodes(const uint8_t *data, size_t pos, size_t end, Node *parent)
{
    while (pos < end) {
        Node *node;
        uint8_t type, name_size;
        size_t size;
        if (end - pos < 4) return 0;
        type = data[pos];
        node = node_new();
        node->kind = type & 0x1F;
        node->flags = type & 0xE0;
        node->level = data[pos + 1];
        pos += 2;
        if ((type & 0xC0) == 0xC0) {
            size = (size_t)data[pos] | (size_t)data[pos + 1] << 8 | (size_t)data[pos + 2] << 16 |
                   (size_t)data[pos + 3] << 24;
            pos += 4;
        } else if (type & 0x80) { size = (size_t)data[pos] | (size_t)data[pos + 1] << 8; pos += 2; }
        else if (type & 0x40) size = data[pos++];
        else { node_free(node); return 0; }
        if (type & 0x20) { node->stored_count = (uint16_t)(data[pos] | data[pos + 1] << 8); pos += 2; }
        name_size = data[pos++];
        if (name_size >= sizeof node->name || pos + name_size + 1 + size > end) { node_free(node); return 0; }
        memcpy(node->name, data + pos, name_size);
        pos += name_size + 1;
        node_insert(parent, parent->count, node);
        if (node->kind == 1) {
            if (!parse_nodes(data, pos, pos + size, node)) return 0;
        } else if (node->kind == 2) {
            uint8_t text = data[pos];
            if ((size_t)text + 2 > size) return 0;
            node_set(node, data + pos + 1, text);
            if (!parse_nodes(data, pos + 2 + text, pos + size, node)) return 0;
        } else {
            node_set(node, data + pos, (uint32_t)size);
        }
        pos += size;
    }
    return pos == end;
}

static void encode_node(const Node *node, Buffer *out)
{
    Buffer payload = {0};
    uint8_t head[10], type;
    size_t n = 0, name_size = strlen(node->name);
    uint32_t i;
    if (node->kind == 2) {
        uint8_t text = (uint8_t)node->value_size;
        buffer_put(&payload, &text, 1);
        buffer_put(&payload, node->value, node->value_size);
        buffer_put(&payload, "", 1);
    }
    if (node->kind == 1 || node->kind == 2)
        for (i = 0; i < node->count; i++) encode_node(node->children[i], &payload);
    else
        buffer_put(&payload, node->value, node->value_size);
    type = (uint8_t)(node->kind | (node->flags & 0x20));
    if (payload.size < 256 && !(node->flags & 0x80)) type |= 0x40;
    else if (payload.size > 0xFFFF || (node->flags & 0xC0) == 0xC0) type |= 0xC0;
    else type |= 0x80;
    head[n++] = type;
    head[n++] = node->level;
    head[n++] = (uint8_t)payload.size;
    if (type & 0x80) head[n++] = (uint8_t)(payload.size >> 8);
    if ((type & 0xC0) == 0xC0) {
        head[n++] = (uint8_t)(payload.size >> 16);
        head[n++] = (uint8_t)(payload.size >> 24);
    }
    if (type & 0x20) {
        uint16_t count = node->kind == 1 || node->kind == 2 ? (uint16_t)node->count : node->stored_count;
        head[n++] = (uint8_t)count;
        head[n++] = (uint8_t)(count >> 8);
    }
    head[n++] = (uint8_t)name_size;
    buffer_put(out, head, n);
    buffer_put(out, node->name, name_size + 1);
    buffer_put(out, payload.data, payload.size);
    free(payload.data);
}

static Node *screen_load(const Buffer *file)
{
    Node *root = node_new();
    if (file->size < 4 || !parse_nodes(file->data, 4, file->size, root)) {
        node_free(root);
        return NULL;
    }
    node_set(root, file->data, 4);     /* the header */
    return root;
}

static void screen_save(const Node *root, Buffer *out)
{
    uint32_t i;
    out->size = 0;
    buffer_put(out, root->value, 4);
    for (i = 0; i < root->count; i++) encode_node(root->children[i], out);
}

static Node *child(const Node *node, const char *name)
{
    uint32_t i;
    for (i = 0; node && i < node->count; i++)
        if (!strcmp(node->children[i]->name, name)) return node->children[i];
    return NULL;
}

/* A text value matches `text` (they end in a NUL). */
static int is_text(const Node *node, const char *text)
{
    return node && node->value_size == strlen(text) + 1 && !memcmp(node->value, text, node->value_size);
}

static void set_text(Node *node, const char *text)
{
    if (node) node_set(node, text, (uint32_t)strlen(text) + (node->kind == 2 ? 0 : 1));
}

static void set_byte(Node *node, int value)
{
    uint8_t byte = (uint8_t)value;
    if (node) node_set(node, &byte, 1);
}

static int get_vector(const Node *node, float vector[3])
{
    if (!node || node->value_size != 12) return 0;
    memcpy(vector, node->value, 12);
    return 1;
}

static void set_vector(Node *node, const float vector[3])
{
    if (node) node_set(node, vector, 12);
}

static Node *actor_named(const Node *root, const char *name, uint32_t *at)
{
    uint32_t i;
    for (i = 0; i < root->count; i++)
        if (is_text(child(root->children[i], "NAME"), name)) {
            if (at) *at = i;
            return root->children[i];
        }
    return NULL;
}

static const char *target_of(const Node *event, char *name, size_t size)
{
    const Node *target = child(event, "TARGETNAME");
    if (!target || !target->value_size) return NULL;
    snprintf(name, size, "%.*s", (int)target->value_size - 1, (const char *)target->value);
    return name;
}

#define OPTIONS_TXM   "$\\Data\\Text\\Options.txm"
#define GAME_TXM      "$\\Data\\Text\\GameOptions.txm"
#define OPTIONS_HST   "$\\Data\\History\\Options.hst"
#define VIDEO_HST     "$\\Data\\History\\Video.hst"
#define CONTROLS_HST  "$\\Data\\History\\PCControls.hst"
#define SAVES_HST     "$\\Data\\History\\PCSaves.hst"
#define PAUSE_TXM     "$\\Data\\Text\\InGamePause.txm"
#define SCREENS       "data\\levels\\u_jcowlishaw\\screens\\"

/* Where the page goes: the front end's Options and the pause menu's, each
 * with its own Game Options page to build from (the pause menu's has the
 * darker panel and returns to the game). */
static const struct VideoMenu {
    const char *menu, *game_options, *page, *controls, *settings;
} k_menus[] = {
    {"options", "gameoptions", "VideoOptions", "PCControls", "PCSettings"},
    {"ingameoptionsmenu", "ingameoptions", "InGameVideoOptions", "InGamePCControls", "InGamePCSettings"},
};
#define MENU_COUNT (sizeof k_menus / sizeof *k_menus)

/* Options.txm keys from 5 on: the entry, the page's title, then each row's
 * label followed by its values (Video Options' rows, then PC Settings').
 * Keys past 187 do not show, and the controls page's key names come last, so
 * a row whose values another row already has shows those (values_of) and
 * takes only its label's key. */
#define TEXT_ENTRY 5
#define TEXT_TITLE 6

static int values_of(int setting)
{
    switch (setting) {
    case SET_MSAA: return SET_ANISOTROPY;          /* off, 2x, 4x, 8x: its first four */
    case SET_FLIGHT_MOUSE:
    case SET_FLIGHT_INVERT: return SET_VSYNC;
    case SET_FLIGHT_SPEED: return SET_MOUSE_SPEED;
    case SET_MENUS: return SET_CUTSCENES;          /* original, wide */
    case SET_SKIP_INTRO:                           /* off, on, in GameOptions.txm as these are */
    case SET_KEEP_WEAPONS:
    case SET_WEAPON_WHEEL:
    case SET_KEEP_BODIES:
    case SET_TEXTURES: return SET_LADDER_FREELOOK;
    default: return setting;
    }
}

/* These rows use GameOptions.txm from key 14 on, after the PC Settings
 * title. The values for each row immediately follow its label, but for the
 * off/on rows that show Ladder freelook's (values_of). A label's key is a
 * signed byte to the game: past 127 it shows nothing. */
#define GAME_TEXT_SHADOWS 14
#define GAME_TEXT_CONTROLLER_AIM (GAME_TEXT_SHADOWS + 1 + COUNT(k_shadow_modes))
#define GAME_TEXT_LADDER_FREELOOK 21
#define GAME_TEXT_KEEP_WEAPONS 24
#define GAME_TEXT_QUICK_KEYS 25   /* PC Controls' last two rows' labels */
#define GAME_TEXT_FOLIAGE_AA 27
#define GAME_TEXT_TAA 30
#define GAME_TEXT_LOOK_LIMIT 34   /* after Temporal AA's three values */
#define GAME_TEXT_CLUB_HOLD 37
#define GAME_TEXT_AUDIO_OUTPUT 40
#define GAME_TEXT_HEAT_HAZE 46   /* after Audio out's five values */
#define GAME_TEXT_SCENE_WIDTH 51  /* after Heat haze's four */
#define GAME_TEXT_WEAPONS 54     /* PC Controls' weapon rows' labels, 54 to 63 */
#define GAME_TEXT_CUTSCENES 64   /* after the weapon labels */
#define GAME_TEXT_LOD_RANGE 67   /* after Cutscenes' two values */
#define GAME_TEXT_LIGHTING 72    /* after LOD range's four */
#define GAME_TEXT_RESAMPLING 75  /* after PPL's two */
#define GAME_TEXT_FALL_DAMAGE 78 /* after Resampling's two */
#define GAME_TEXT_CROSSHAIR 82   /* after Fall damage's three (style) */
#define GAME_TEXT_CROSSHAIR_SIZE (GAME_TEXT_CROSSHAIR + 1 + COUNT(k_crosshairs))
#define GAME_TEXT_SKIP_INTRO (GAME_TEXT_CROSSHAIR_SIZE + 1 + COUNT(k_crosshair_sizes))
#define GAME_TEXT_MENUS (GAME_TEXT_SKIP_INTRO + 1)
#define GAME_TEXT_RENDERER (GAME_TEXT_MENUS + 1)
#define GAME_TEXT_EFFECT_ORDER (GAME_TEXT_RENDERER + 1 + COUNT(k_renderers))
#define GAME_TEXT_WEAPON_WHEEL (GAME_TEXT_EFFECT_ORDER + 1 + COUNT(k_effect_orders))
#define GAME_TEXT_SUBTITLES (GAME_TEXT_WEAPON_WHEEL + 1)
#define GAME_TEXT_DIALOGUE (GAME_TEXT_SUBTITLES + 1 + COUNT(k_subtitle_names))
#define GAME_TEXT_KEEP_BODIES (GAME_TEXT_DIALOGUE + 1 + COUNT(k_dialogues))
#define GAME_TEXT_KEEP_DECALS (GAME_TEXT_KEEP_BODIES + 1)
#define GAME_TEXT_OCCLUSION (GAME_TEXT_KEEP_DECALS + 1 + COUNT(k_decal_lives))
#define GAME_TEXT_TEXTURES (GAME_TEXT_OCCLUSION + 1 + COUNT(k_occlusions))
#define GAME_TEXT_RESTART (GAME_TEXT_TEXTURES + 1)   /* Video Options' note */
#define GAME_TEXT_BLANK (GAME_TEXT_RESTART + 1)                             /* (and the note when not shown) */
#define GAME_TEXT_WHEEL_KEY (GAME_TEXT_BLANK + 1)                           /* PC Controls' last row's label */
/* A row's label and its first value's key are signed bytes to the game: 127 at
 * most (a value past the first may be over it). */
#define GAME_TEXT_WATER (GAME_TEXT_WHEEL_KEY + 1)

static int in_game_text(int setting)
{
    return setting == SET_SHADOWS || setting == SET_CONTROLLER_AIM || setting == SET_LADDER_FREELOOK ||
           setting == SET_KEEP_WEAPONS || setting == SET_FOLIAGE_AA || setting == SET_TAA ||
           setting == SET_LOOK_LIMIT || setting == SET_CLUB_HOLD || setting == SET_AUDIO_OUTPUT ||
           setting == SET_HEAT_HAZE || setting == SET_SCENE_WIDTH || setting == SET_CUTSCENES ||
           setting == SET_LOD_RANGE || setting == SET_LIGHTING || setting == SET_RESAMPLING ||
           setting == SET_FALL_DAMAGE || setting == SET_CROSSHAIR || setting == SET_CROSSHAIR_SIZE ||
           setting == SET_SKIP_INTRO || setting == SET_MENUS || setting == SET_RENDERER ||
           setting == SET_EFFECT_ORDER || setting == SET_WEAPON_WHEEL || setting == SET_SUBTITLES ||
           setting == SET_DIALOGUE || setting == SET_KEEP_BODIES || setting == SET_KEEP_DECALS ||
           setting == SET_OCCLUSION || setting == SET_TEXTURES || setting == SET_WATER;
}

static int text_label(int setting)
{
    int key = TEXT_TITLE + 1, s;
    if (setting == SET_SHADOWS) return GAME_TEXT_SHADOWS;
    if (setting == SET_CONTROLLER_AIM) return GAME_TEXT_CONTROLLER_AIM;
    if (setting == SET_LADDER_FREELOOK) return GAME_TEXT_LADDER_FREELOOK;
    if (setting == SET_KEEP_WEAPONS) return GAME_TEXT_KEEP_WEAPONS;
    if (setting == SET_FOLIAGE_AA) return GAME_TEXT_FOLIAGE_AA;
    if (setting == SET_TAA) return GAME_TEXT_TAA;
    if (setting == SET_LOOK_LIMIT) return GAME_TEXT_LOOK_LIMIT;
    if (setting == SET_CLUB_HOLD) return GAME_TEXT_CLUB_HOLD;
    if (setting == SET_AUDIO_OUTPUT) return GAME_TEXT_AUDIO_OUTPUT;
    if (setting == SET_HEAT_HAZE) return GAME_TEXT_HEAT_HAZE;
    if (setting == SET_SCENE_WIDTH) return GAME_TEXT_SCENE_WIDTH;
    if (setting == SET_CUTSCENES) return GAME_TEXT_CUTSCENES;
    if (setting == SET_LOD_RANGE) return GAME_TEXT_LOD_RANGE;
    if (setting == SET_LIGHTING) return GAME_TEXT_LIGHTING;
    if (setting == SET_RESAMPLING) return GAME_TEXT_RESAMPLING;
    if (setting == SET_FALL_DAMAGE) return GAME_TEXT_FALL_DAMAGE;
    if (setting == SET_CROSSHAIR) return GAME_TEXT_CROSSHAIR;
    if (setting == SET_CROSSHAIR_SIZE) return GAME_TEXT_CROSSHAIR_SIZE;
    if (setting == SET_SKIP_INTRO) return GAME_TEXT_SKIP_INTRO;
    if (setting == SET_MENUS) return GAME_TEXT_MENUS;
    if (setting == SET_RENDERER) return GAME_TEXT_RENDERER;
    if (setting == SET_EFFECT_ORDER) return GAME_TEXT_EFFECT_ORDER;
    if (setting == SET_WEAPON_WHEEL) return GAME_TEXT_WEAPON_WHEEL;
    if (setting == SET_SUBTITLES) return GAME_TEXT_SUBTITLES;
    if (setting == SET_DIALOGUE) return GAME_TEXT_DIALOGUE;
    if (setting == SET_KEEP_BODIES) return GAME_TEXT_KEEP_BODIES;
    if (setting == SET_KEEP_DECALS) return GAME_TEXT_KEEP_DECALS;
    if (setting == SET_OCCLUSION) return GAME_TEXT_OCCLUSION;
    if (setting == SET_TEXTURES) return GAME_TEXT_TEXTURES;
    if (setting == SET_WATER) return GAME_TEXT_WATER;
    for (s = 0; s < setting; s++)
        if (!in_game_text(s)) key += 1 + (values_of(s) == s ? k_settings[s].count : 0);
    return key;
}

/* The key of `setting`'s first value. */
static int text_values(int setting)
{
    return text_label(values_of(setting)) + 1;
}

/* Then the controls page's: its entry, title and each row's label; PC
 * Settings' entry; and the key names every controls row's value shows (keys
 * are bytes: all end below 256). PC Settings' title is GameOptions.txm's
 * key 13, after the game's own "Game Options" (12), to keep these within
 * 187. */
#define TEXT_CONTROLS       text_label(SETTING_COUNT)
#define TEXT_CONTROLS_TITLE (TEXT_CONTROLS + 1)
#define TEXT_BIND_LABEL(b)  (TEXT_CONTROLS + 2 + (b))
#define TEXT_SETTINGS       (TEXT_CONTROLS + 2 + BIND_WEAPON_FIRST)
#define TEXT_KEYS           (TEXT_SETTINGS + 1)
#define GAME_TEXT_SETTINGS_TITLE 13

/* A copy of SOUND OPTIONS named `name`, showing text key `text` and opening
 * the page `page`, after the actor `after`; the screen's setup and fade
 * events name it as they do SOUND OPTIONS. */
static int add_menu_entry(Node *screen, const char *name, int text, const char *page, const char *after, int id)
{
    char level[MAX_PATH];
    uint32_t at, i, j;
    Node *sound = actor_named(screen, "soundvideo", NULL), *deity = actor_named(screen, "DeityNoFade", NULL);
    Node *entry, *link;
    if (!sound || !deity || !actor_named(screen, after, &at)) return 0;
    entry = node_clone(sound);
    set_byte(child(entry, "ID"), id);
    set_text(child(entry, "NAME"), name);
    set_byte(child(child(entry, "ACTOR_VARIABLES"), "W_TMN"), text);
    link = child(entry, "LINK");
    if (!link || !child(link, "EVENTS")) {
        node_free(entry);
        return 0;
    }
    snprintf(level, sizeof level, "%s selected", name);
    set_text(link, level);
    snprintf(level, sizeof level, "$/Data/Levels/U_JCowlishaw\\Screens\\%s\\%s.atr", page, page);
    for (i = 0; i < child(link, "EVENTS")->count; i++) {
        Node *event = child(link, "EVENTS")->children[i];
        if (event->value_size == 5 && !memcmp(event->value, "Level", 5)) set_text(child(event, "LN"), level);
    }
    node_insert(screen, at + 1, entry);

    for (i = 0; i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        for (j = 0; events && j < events->count; j++) {
            char target_name[64];
            const char *target = target_of(events->children[j], target_name, sizeof target_name);
            if (target && !strcmp(target, "soundvideo")) {
                Node *copy = node_clone(events->children[j]);
                set_text(child(copy, "TARGETNAME"), name);
                set_byte(child(copy, "TARGETID"), id);
                node_insert(events, ++j, copy);
            }
        }
    }
    return 1;
}

/* Options' entries top to bottom, evenly from the first: PC CONTROLS and PC
 * SETTINGS under CONTROL SETUP, VIDEO OPTIONS under SOUND OPTIONS (the gap
 * the console left there, where the PC release kept a control-setup entry),
 * closer than the console's five. SAVE OPTIONS comes last where it is kept
 * (remove_save_entry). */
static const char *const k_option_entries[] = {"options", "control", "pccontrols", "pcsettings", "soundvideo",
                                               "videooptions", "saveoptions"};
#define OPTION_STEP      3.4f
#define OPTION_STEP_SAVE 3.3f    /* with SAVE OPTIONS, a seventh */

/* Options are saved on the way out. The console kept them only when the
 * player chose SAVE OPTIONS, and anything changed and left unsaved (Invert
 * Look, say) came back as it was at the next start. SaveOptions' own save --
 * its controller's "save" link, a MemU. with A 0 and FNAM options, run after
 * its prompts -- is added to the Options menus' Back. Its 0.1 s delay
 * becomes the check's 0, or the menu's change of screen would unload it
 * first. */
static Node *s_save_options;
static int is_event(const Node *event, const char *type);
static int byte_of(const Node *node);
static int actor_id(const Node *actor);
static void retarget(Node *event, const char *name, int id);

static Node *link_named(const Node *actor, const char *name)
{
    size_t n = strlen(name);
    uint32_t i;
    for (i = 0; actor && i < actor->count; i++) {
        Node *link = actor->children[i];
        if (!strcmp(link->name, "LINK") && link->value_size == n && !memcmp(link->value, name, n)) return link;
    }
    return NULL;
}

static Node *event_of(const Node *link, const char *type)
{
    Node *events = child(link, "EVENTS");
    uint32_t i;
    for (i = 0; events && i < events->count; i++)
        if (is_event(events->children[i], type)) return events->children[i];
    return NULL;
}

static void load_save_options(Trees *trees)
{
    Buffer file = {0};
    Node *screen, *deity, *save, *check;
    uint32_t i;
    if (!trees_read(trees, SCREENS "saveoptions\\saveoptions.ati", &file)) return;
    screen = screen_load(&file);
    deity = actor_named(screen, "DeityNoFade", NULL);
    save = event_of(link_named(deity, "save"), "MemU.");
    check = event_of(link_named(deity, "check"), "MemU.");
    if (save && check && child(check, "ED")) {
        s_save_options = node_clone(save);
        for (i = 0; i < s_save_options->count; i++)
            if (!strcmp(s_save_options->children[i]->name, "ED")) {
                node_remove(s_save_options, i);
                node_insert(s_save_options, i, node_clone(child(check, "ED")));
                break;
            }
    }
    node_free(screen);
    free(file.data);
}

static int save_options_on_back(Node *screen)
{
    Node *deity = actor_named(screen, "DeityNoFade", NULL);
    Node *events = child(link_named(deity, "Back"), "EVENTS");
    Node *save;
    if (!s_save_options || !events) {
        fprintf(stderr, "[VIDEO] options menu: no save on Back\n");
        return 0;
    }
    save = node_clone(s_save_options);
    retarget(save, "DeityNoFade", actor_id(deity));
    node_insert(events, 0, save);
    return 1;
}

/* SAVE OPTIONS, redundant once Back saves: the entry, and the screen's setup
 * and fade events naming it. The pause menu's, which the console never shows,
 * goes the same way. */
static void remove_save_entry(Node *screen)
{
    Node *deity = actor_named(screen, "DeityNoFade", NULL);
    char name[64];
    uint32_t at, i, j;
    for (i = 0; deity && i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        for (j = events ? events->count : 0; j-- > 0;) {
            const char *target = target_of(events->children[j], name, sizeof name);
            if (target && !strcmp(target, "saveoptions")) node_remove(events, j);
        }
    }
    if (actor_named(screen, "saveoptions", &at)) node_remove(screen, at);
}

/* An Options screen, the same in every language: its rules for one language
 * (Options.hst item 6: a wider panel, rows and buttons moved, narrower text)
 * taken off it. Every line is fitted as it is drawn: "Text that fits its row". */
static void drop_language_layout(Node *node)
{
    uint32_t i;
    for (i = node->count; i-- > 0;) {
        Node *link = node->children[i];
        const Node *test = strcmp(link->name, "LINK") ? NULL : event_of(link, "lc_hist");
        char name[32];
        if (test && is_text(child(test, "H"), OPTIONS_HST) && byte_of(child(test, "N")) == 6 &&
                target_of(test, name, sizeof name) && !strcmp(name, "BButton"))
            node_remove(node, i);
        else drop_language_layout(link);
    }
}

static int add_video_entry(Node *screen, const char *page)
{
    const struct VideoMenu *menu = NULL;
    const Node *first = actor_named(screen, "options", NULL);
    float top[3], position[3];
    uint32_t i;
    int id = 0, e, entries = COUNT(k_option_entries);
    drop_language_layout(screen);
    for (i = 0; i < MENU_COUNT; i++)
        if (!strcmp(k_menus[i].page, page)) menu = &k_menus[i];
    for (i = 0; i < screen->count; i++) {
        const Node *number = child(screen->children[i], "ID");
        if (number && number->value_size == 1 && number->value[0] > id) id = number->value[0];
    }
    if (!menu || !first || !get_vector(child(first, "POS"), top) ||
            !add_menu_entry(screen, "videooptions", TEXT_ENTRY, menu->page, "soundvideo", id + 1) ||
            !add_menu_entry(screen, "pccontrols", TEXT_CONTROLS, menu->controls, "control", id + 2) ||
            !add_menu_entry(screen, "pcsettings", TEXT_SETTINGS, menu->settings, "pccontrols", id + 3))
        return 0;
    if (save_options_on_back(screen)) {
        remove_save_entry(screen);
        entries--;
    }
    for (e = 0; e < entries; e++) {
        Node *entry = actor_named(screen, k_option_entries[e], NULL);
        if (!entry || !get_vector(child(entry, "POS"), position)) return 0;
        position[1] = top[1] - e * (entries < COUNT(k_option_entries) ? OPTION_STEP : OPTION_STEP_SAVE);
        set_vector(child(entry, "POS"), position);
    }
    return 1;
}

/* Game Options' rows: the first is the pattern for every row of the page. */
static const char *const k_template_rows[] = {"aim", "hud", "crosshair", "violence", "language"};
static const char *const k_template_values[] = {"autoaimValueWidget", "hudValueWidget", "crosshairValueWidget",
                                                "violenceValueWidget", "languageValueWidget"};

/* The rows are wider, closer and their text smaller than Game Options': a
 * value such as fullscreen does not fit beside its label at the console's
 * size, and the pages have eleven and twelve rows where Game Options has
 * five. */
#define ROW_WIDTH  31.0f
#define TEXT_SCALE 0.75f     /* of their rectangles; the text itself: "Text that fits its row" */
#define GROUP_GAP  0.9f      /* more above the first row of a group */
#define PAGE_TITLE 15.7f     /* every page's title */
#define ROW_RAISE  3.5f      /* the first row, above Game Options' */

/* A page made from Game Options: its rows, each a label and a value showing
 * (and stepping, 0 to last) an item of the page's history file. */
typedef struct PageRow {
    char key[32];
    int label, value_text, last;
    const char *text;     /* its label's and values' text file, or NULL for Options.txm */
    const char *history;  /* another page's history item it shows, or NULL */
    int item;             /* (its item) */
    const char *values_text;  /* override the label's file for the values */
    int group;            /* the first row of a group: a gap above it */
} PageRow;
/* Video Options: rows this far apart, VIDEO_SHOWN of them at a time (the
 * page scrolls: menu_scroll). Its rows are the settings up to Button
 * icons and Audio out; the mouse's, from Mouse look on, are on PC Settings (still
 * Video.hst's items). */
#define VIDEO_STEP  2.1f
#define VIDEO_SHOWN 12
#ifdef _WIN32
#define VIDEO_ROWS  (SET_MOUSE_LOOK + 7)
#else
#define VIDEO_ROWS  (SET_MOUSE_LOOK + 6)   /* no Renderer: Vulkan alone */
#endif
/* Video Options' rows top to bottom, in groups: the screen, the picture, the
 * world and the interface (Video.hst's items are in the order they were
 * added). */
static const uint8_t k_video_order[] = {
    SET_RENDERER, SET_RESOLUTION, SET_ASPECT, SET_DISPLAY, SET_VSYNC, SET_FRAMES,
    SET_ANISOTROPY, SET_MSAA, SET_FOLIAGE_AA, SET_TAA, SET_SCENE_WIDTH,
    SET_DRAW_DISTANCE, SET_LOD_RANGE, SET_SHADOWS, SET_LIGHTING, SET_OCCLUSION, SET_WATER, SET_HEAT_HAZE,
    SET_EFFECT_ORDER, SET_KEEP_BODIES, SET_KEEP_DECALS, SET_TEXTURES,
    SET_CUTSCENES, SET_ICONS,
};
static int video_row_setting(int row)
{
#ifndef _WIN32
    row++;   /* Renderer's, left out */
#endif
    return k_video_order[row];
}

/* The first setting of a group, on Video Options and PC Settings. */
static int starts_group(int setting)
{
    return setting == SET_ANISOTROPY || setting == SET_DRAW_DISTANCE || setting == SET_CUTSCENES ||
           setting == SET_FLIGHT_MOUSE || setting == SET_CONTROLLER_AIM || setting == SET_CLUB_HOLD;
}
#define CONTROLS_STEP  2.05f
#define CONTROLS_SHOWN 12
#define PAGE_MAX_ROWS  28

typedef struct PageSpec {
    const char *history;
    int title, count;
    float step, text_scale;
    const char *font;     /* the rows' font, or NULL for the template's */
    const char *title_text; /* the title's text file, or NULL for Options.txm */
    PageRow rows[PAGE_MAX_ROWS];
} PageSpec;

/* How far row `s` is below the first. */
static float row_drop(const PageSpec *page, int s)
{
    float drop = 0;
    for (; s > 0; s--) drop += page->step + (page->rows[s].group ? GROUP_GAP : 0);
    return drop;
}

static const char *row_history(const PageSpec *page, int s)
{
    return page->rows[s].history ? page->rows[s].history : page->history;
}

static int row_item(const PageSpec *page, int s)
{
    return page->rows[s].history ? page->rows[s].item : s + 1;
}

static int is_template(const char *name)
{
    int t;
    for (t = 0; t < COUNT(k_template_rows); t++)
        if (!strcmp(name, k_template_rows[t]) || !strcmp(name, k_template_values[t])) return 1;
    return 0;
}

static int actor_id(const Node *actor)
{
    const Node *id = child(actor, "ID");
    return id && id->value_size == 1 ? id->value[0] : -1;
}

static void retarget(Node *event, const char *name, int id)
{
    set_text(child(event, "TARGETNAME"), name);
    set_byte(child(event, "TARGETID"), id);
}

/* A page's title at PAGE_TITLE, and the highlight bar moved with the first row. */
static void place_title(Node *screen, const char *title, float bar_by)
{
    Node *actor = actor_named(screen, title, NULL), *bar = actor_named(screen, "BigHighlightBar", NULL);
    float position[3];
    if (actor && get_vector(child(actor, "POS"), position)) {
        position[1] = PAGE_TITLE;
        set_vector(child(actor, "POS"), position);
    }
    if (bar_by && bar && get_vector(child(bar, "POS"), position)) {
        position[1] += bar_by;
        set_vector(child(bar, "POS"), position);
    }
}

static int make_page(Node *screen, const PageSpec *page)
{
    Node *row = actor_named(screen, k_template_rows[0], NULL), *value = actor_named(screen, k_template_values[0], NULL);
    Node *title = actor_named(screen, "title", NULL), *bbutton = actor_named(screen, "BButton", NULL);
    Node *deity = actor_named(screen, "DeityNoFade", NULL), *limit = NULL;
    float row_position[3], row_scale[3], value_position[3], value_scale[3];
    char name[64], row_names[PAGE_MAX_ROWS][32], value_names[PAGE_MAX_ROWS][48];
    int row_ids[PAGE_MAX_ROWS], value_ids[PAGE_MAX_ROWS], id = 0, s;
    uint32_t i, j, at = 0;

    if (page->count > PAGE_MAX_ROWS || !row || !value || !title || !bbutton || !deity ||
            !get_vector(child(row, "POS"), row_position) ||
            !get_vector(child(row, "SCALE"), row_scale) || !get_vector(child(value, "POS"), value_position) ||
            !get_vector(child(value, "SCALE"), value_scale) || !child(row, "ACTOR_VARIABLES") ||
            !child(value, "ACTOR_VARIABLES")) return 0;
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);
    place_title(screen, "title", 0);
    row = node_clone(row);
    value = node_clone(value);

    /* The template's rows make way for the page's, where they were. */
    for (i = screen->count; i-- > 0;) {
        Node *actor_name = child(screen->children[i], "NAME");
        if (actor_name && actor_name->value_size && is_template((const char *)actor_name->value)) {
            node_remove(screen, i);
            at = i;
        }
    }
    for (s = 0; s < page->count; s++) {
        Node *label = node_clone(row), *box = node_clone(value);
        Node *label_vars = child(label, "ACTOR_VARIABLES"), *box_vars = child(box, "ACTOR_VARIABLES");
        float position[3], scale[3];
        snprintf(row_names[s], sizeof row_names[s], "%s", page->rows[s].key);
        snprintf(value_names[s], sizeof value_names[s], "%sValueWidget", page->rows[s].key);
        row_ids[s] = ++id;
        value_ids[s] = ++id;
        set_byte(child(label, "ID"), row_ids[s]);
        set_text(child(label, "NAME"), row_names[s]);
        set_byte(child(box, "ID"), value_ids[s]);
        set_text(child(box, "NAME"), value_names[s]);

        memcpy(position, row_position, sizeof position);
        position[1] += ROW_RAISE - row_drop(page, s);
        set_vector(child(label, "POS"), position);
        memcpy(scale, row_scale, sizeof scale);
        scale[0] = ROW_WIDTH;
        scale[1] *= page->text_scale;
        set_vector(child(label, "SCALE"), scale);
        memcpy(position, value_position, sizeof position);
        position[0] += (ROW_WIDTH - row_scale[0]) / 2;
        position[1] += ROW_RAISE - row_drop(page, s);
        set_vector(child(box, "POS"), position);
        memcpy(scale, value_scale, sizeof scale);
        scale[1] *= page->text_scale;
        set_vector(child(box, "SCALE"), scale);

        set_text(child(label_vars, "W_TMF"), page->rows[s].text ? page->rows[s].text : OPTIONS_TXM);
        set_byte(child(label_vars, "W_TMN"), page->rows[s].label);
        set_text(child(box_vars, "W_TMF"), page->rows[s].values_text ? page->rows[s].values_text :
                 page->rows[s].text ? page->rows[s].text : OPTIONS_TXM);
        set_byte(child(box_vars, "W_TMN"), page->rows[s].value_text);
        set_text(child(box_vars, "W_THF"), row_history(page, s));
        set_byte(child(box_vars, "W_THI"), row_item(page, s));
        set_text(child(box_vars, "A_HIF"), row_history(page, s));
        set_byte(child(box_vars, "A_HII"), row_item(page, s));
        /* Another font: the value box names one (W_FON); the label takes a
         * copy, as Control Setup's labels name theirs. */
        if (page->font && child(box_vars, "W_FON")) {
            set_text(child(box_vars, "W_FON"), page->font);
            if (!child(label_vars, "W_FON")) node_insert(label_vars, 0, node_clone(child(box_vars, "W_FON")));
        }
        /* The row's own setup points its value box at it. */
        for (i = 0; i < label->count; i++) {
            Node *events = child(label->children[i], "EVENTS");
            for (j = 0; events && j < events->count; j++) retarget(events->children[j], value_names[s], value_ids[s]);
        }
        node_insert(screen, at++, label);
        node_insert(screen, at++, box);
    }
    node_free(row);
    node_free(value);

    set_text(child(child(title, "ACTOR_VARIABLES"), "W_TMF"), page->title_text ? page->title_text : OPTIONS_TXM);
    set_byte(child(child(title, "ACTOR_VARIABLES"), "W_TMN"), page->title);
    /* The back button's moves for languages with longer words. */
    for (i = bbutton->count; i-- > 0;)
        if (!strcmp(bbutton->children[i]->name, "LINK")) node_remove(bbutton, i);

    for (i = deity->count; i-- > 0;) {
        Node *link = deity->children[i], *cause = child(link, "CAUSE"), *events = child(link, "EVENTS");
        if (strcmp(link->name, "LINK")) continue;
        /* "aim > 1" and the like keep a row's value in range: the first is the
         * pattern for the page's. */
        if (cause && cause->value_size == 7 && !memcmp(cause->value, "History", 7) &&
                is_text(child(cause, "HSTF"), OPTIONS_HST)) {
            if (!limit) limit = node_clone(link);
            node_remove(deity, i);
            continue;
        }
        /* The language versions' links hide violence or language. */
        snprintf(name, sizeof name, "%.*s", (int)link->value_size, (const char *)link->value);
        if (strstr(name, "version") || strstr(name, "Violence")) { node_remove(deity, i); continue; }
        /* Setup and fade name each row ("Name."); setup also puts the focus on
         * the first ("Focus.", "Controller"). */
        for (j = events ? events->count : 0; j-- > 0;) {
            Node *event = events->children[j];
            const char *target = target_of(event, name, sizeof name);
            if (!target || !is_template(target)) continue;
            if (strcmp(target, k_template_rows[0])) { node_remove(events, j); continue; }
            if (event->value_size == 5 && !memcmp(event->value, "Name.", 5)) {
                for (s = page->count; s-- > 1;) {
                    Node *copy = node_clone(event);
                    retarget(copy, row_names[s], row_ids[s]);
                    node_insert(events, j + 1, copy);
                }
            }
            retarget(event, row_names[0], row_ids[0]);
        }
    }
    if (!limit) return 0;
    for (s = 0; s < page->count; s++) {
        Node *link = node_clone(limit), *cause = child(link, "CAUSE"), *events = child(link, "EVENTS");
        int last = page->rows[s].last;
        snprintf(name, sizeof name, "%s > %d", row_names[s], last);
        set_text(link, name);
        set_text(child(cause, "HSTF"), row_history(page, s));
        set_byte(child(cause, "ITM"), row_item(page, s));
        set_byte(child(cause, "VAL"), last);
        for (j = 0; events && j < events->count; j++)
            if (events->children[j]->value_size == 4 && !memcmp(events->children[j]->value, "Hist", 4)) {
                set_text(child(events->children[j], "HSTF"), row_history(page, s));
                set_byte(child(events->children[j], "ITM"), row_item(page, s));
                set_byte(child(events->children[j], "VAL"), last);
            }
        node_insert(deity, deity->count, link);
    }
    node_free(limit);
    return 1;
}

/* The page's .atr: the template's, naming the page's own actors (its mesh,
 * the stone panel, stays the template's). */
static int make_video_descriptor(Node *descriptor, const char *page)
{
    Node *actor = descriptor->count ? descriptor->children[0] : NULL;
    char text[MAX_PATH], upper[64];
    size_t i;
    if (!actor || !child(actor, "ACTORINSTANCES")) return 0;
    snprintf(text, sizeof text, "y:\\data\\levels\\u_jcowlishaw\\screens\\%s\\%s.atr", page, page);
    for (i = 0; text[i]; i++) text[i] = (char)tolower((unsigned char)text[i]);
    set_text(actor, text);
    for (i = 0; page[i] && i + 1 < sizeof upper; i++) upper[i] = (char)toupper((unsigned char)page[i]);
    upper[i] = 0;
    snprintf(text, sizeof text, "$\\DATA\\LEVELS\\U_JCOWLISHAW\\SCREENS\\%s\\%s.ati", upper, page);
    set_text(child(actor, "ACTORINSTANCES"), text);
    return 1;
}

static void add_text(Buffer *text, int key, const char *value)
{
    char line[96];
    snprintf(line, sizeof line, "*key = %d\r\n*value = \"%s\"\r\n", key, value);
    buffer_text(text, line);
}

/* The controls page's font has lower case: its strings in title case, as
 * Control Setup's ("Weapon Mode"), but for a lone "a". */
static void add_title_text(Buffer *text, int key, const char *value)
{
    char title[48];
    size_t i;
    snprintf(title, sizeof title, "%s", value);
    for (i = 0; title[i]; i++)
        if ((i == 0 || title[i - 1] == ' ') && !(title[i] == 'a' && title[i + 1] == ' '))
            title[i] = (char)toupper((unsigned char)title[i]);
    add_text(text, key, title);
}

/* Video.hst, each item starting at the saved setting. */
static void make_history(Buffer *out)
{
    char line[96];
    int s;
    buffer_text(out, ";------------------------------------------------------------------------------\r\n"
                     ";  Video options (recompilation)\r\n"
                     ";------------------------------------------------------------------------------\r\n\r\n"
                     "*Key   = 0\r\n*Value = \"All\"\r\n\r\n");
    for (s = 0; s < SETTING_COUNT; s++) {
        snprintf(line, sizeof line, "*Key   = %d\r\n*Value = \"%s <%d>\"\r\n\r\n", s + 1, k_settings[s].key, s_values[s]);
        buffer_text(out, line);
    }
}

#define PATCH_MARKER "data\\recomp\\videooptions.txt"

/* Whether patch0.tre is absent or one this file wrote: someone else's is left
 * alone. */
static int patch_is_ours(const char *path)
{
    FILE *file = fopen(path, "rb");
    uint32_t count, index, record[4], marker = tree_key(PATCH_MARKER);
    int ours = 0;
    if (!file) return 1;
    if (fread(&count, 4, 1, file) == 1 && count < 4096)
        for (index = 0; index < count && fread(record, 16, 1, file) == 1; index++)
            if (record[2] == marker) ours = 1;
    fclose(file);
    return ours;
}

/* One screen file from the archives, changed by `edit`, as patch file `out`. */
static int patch_screen(Trees *trees, const char *from, const char *to, PatchFile *out,
                        int (*edit)(Node *, const char *), const char *argument)
{
    Node *screen;
    out->key = tree_key(to);
    if (!trees_read(trees, from, &out->data)) return 0;
    screen = screen_load(&out->data);
    if (!screen || !edit(screen, argument)) {
        fprintf(stderr, "[VIDEO] %s is not as expected; Video Options left out\n", from);
        node_free(screen);
        return 0;
    }
    screen_save(screen, &out->data);
    node_free(screen);
    return 1;
}

/* The title's "press start" screen: any button. Its "Start Released" link
 * takes the button mask of the screen's own "reset timer" link, which any
 * button fires. */
static int any_button_starts(Node *screen, const char *unused)
{
    Node *widget = actor_named(screen, "PressStartWidget", NULL), *start = NULL, *any = NULL;
    uint32_t i;
    (void)unused;
    for (i = 0; widget && i < widget->count; i++) {
        Node *link = widget->children[i];
        if (strcmp(link->name, "LINK")) continue;
        if (link->value_size == 14 && !memcmp(link->value, "Start Released", 14)) start = child(link, "CAUSE");
        if (link->value_size == 11 && !memcmp(link->value, "reset timer", 11)) any = child(link, "CAUSE");
    }
    if (!start || !any || !child(start, "ANY") || !child(any, "ANY") || !child(start, "APS") || !child(any, "APS"))
        return 0;
    for (i = 0; i < start->count; i++)
        if (!strcmp(start->children[i]->name, "ANY") || !strcmp(start->children[i]->name, "APS")) {
            Node *pattern = child(any, start->children[i]->name);
            node_free(start->children[i]);
            start->children[i] = node_clone(pattern);
        }
    return 1;
}

/* Sound Options (the front end's and the pause menu's): Audio out and
 * Resampling as the third and fourth rows under sfx and music volume, where
 * the GameCube release put its sound mode, then Subtitles and
 * Dialogue, laid out as the other pages. Each is a copy of the page's hidden
 * aspect ratio row (the console's own, kept off the screen): its
 * label at the volume rows' place and size, a row further below music each,
 * and its value box, a text one, beside it -- both renamed, showing
 * GameOptions.txm's text and the setting's Video.hst item. The page's
 * controller keeps each value in range, as it does the others ("audio out >
 * 4"), and names the rows at setup and fade as it names sfx volume. */
static const struct { int setting; const char *row, *box, *range; } k_sound_rows[] = {
    {SET_AUDIO_OUTPUT, "SelectionMenuWidgetaudio", "audiooutputvalueWidget", "audio out"},
    {SET_RESAMPLING, "SelectionMenuWidgetresample", "resamplingvalueWidget", "resampling"},
    {SET_SUBTITLES, "SelectionMenuWidgetsubtitles", "subtitlesvalueWidget", "subtitles"},
    {SET_DIALOGUE, "SelectionMenuWidgetdialogue", "dialoguevalueWidget", "dialogue"},
};

/* The page from its title down, as the other pages: the rows in groups of two. */
#define SOUND_TOP   10.4f
#define SOUND_STEP  2.3f
static float sound_row_height(int row) { return SOUND_TOP - (float)row * SOUND_STEP - (float)(row / 2) * GROUP_GAP; }

/* A row's label and value as wide as make_page's, at this height. */
static void place_row(Node *label, Node *value, float height)
{
    float position[3], scale[3];
    if (!label || !get_vector(child(label, "POS"), position) || !get_vector(child(label, "SCALE"), scale)) return;
    position[0] = 0.1f;
    position[1] = height;
    scale[0] = ROW_WIDTH;
    set_vector(child(label, "POS"), position);
    set_vector(child(label, "SCALE"), scale);
    if (!value || !get_vector(child(value, "POS"), position) || !get_vector(child(value, "SCALE"), scale)) return;
    position[0] = 0.1f + (ROW_WIDTH - scale[0]) / 2;
    position[1] = height;
    set_vector(child(value, "POS"), position);
}

/* Control Setup and its Advanced Options, laid out as the others; the front
 * end's Control Setup, a diagram of the pad, keeps its places. */
static int control_screen(Node *screen, const char *unused)
{
    static const char *const advanced[][2] = {
        {"lookspring", "lookspringValueWidget"}, {"invert", "reverseupdownValueWidget"},
        {"hspeed", "HSpeedValueWidget"}, {"vspeed", "VSpeedValueWidget"}, {"vibration", "vibrationValueWidget"},
    };
    static const char *const setup[][2] = {{"fps", "normalstyleValueWidget"}, {"flight", "flightstyleValueWidget"}, {"advanced", NULL}};
    const int is_setup = actor_named(screen, "advanced", NULL) != NULL;
    const char *const (*rows)[2] = is_setup ? setup : advanced;
    float first[3];
    int r;
    (void)unused;
    drop_language_layout(screen);
    if (actor_named(screen, "TypeWidget", NULL) || !actor_named(screen, rows[0][0], NULL) ||
            !get_vector(child(actor_named(screen, rows[0][0], NULL), "POS"), first))
        return 1;
    place_title(screen, "control setup", SOUND_TOP - first[1]);
    for (r = 0; r < (is_setup ? COUNT(setup) : COUNT(advanced)); r++)
        place_row(actor_named(screen, rows[r][0], NULL), rows[r][1] ? actor_named(screen, rows[r][1], NULL) : NULL,
                  sound_row_height(r));
    return 1;
}

static int add_audio_rows(Node *screen, const char *unused)
{
    uint32_t at = 0, i, j;
    Node *row = actor_named(screen, "SelectionMenuWidgetaspect", NULL);
    Node *box = actor_named(screen, "aspectratiovalueWidget", NULL);
    Node *music = actor_named(screen, "SelectionMenuWidgetmusic", NULL);
    Node *music_box = actor_named(screen, "musicvolumevalueWidget", &at);
    Node *sfx = actor_named(screen, "SelectionMenuWidgetsfx", NULL);
    Node *deity = actor_named(screen, "DeityNoFade", NULL), *limit = NULL, *label, *value, *vars;
    float music_at[3], sfx_at[3], music_size[3], box_at[3], position[3];
    int id = 0, r, label_ids[COUNT(k_sound_rows)];
    char name[48];
    (void)unused;
    drop_language_layout(screen);
    if (!row || !box || !music || !music_box || !sfx || !deity || !get_vector(child(music, "POS"), music_at) ||
            !get_vector(child(sfx, "POS"), sfx_at) || !get_vector(child(music, "SCALE"), music_size) ||
            !get_vector(child(music_box, "POS"), box_at) || !child(box, "ACTOR_VARIABLES") ||
            !child(row, "ACTOR_VARIABLES")) {
        fprintf(stderr, "[VIDEO] sound options: not as expected; Audio out left off it\n");
        return 1;
    }
    for (i = 0; i < deity->count && !limit; i++) {
        Node *cause = child(deity->children[i], "CAUSE");
        if (!strcmp(deity->children[i]->name, "LINK") && cause && is_text(child(cause, "HSTF"), OPTIONS_HST) &&
                byte_of(child(cause, "ITM")) == 0x0A)
            limit = deity->children[i];
    }
    if (!limit) {
        fprintf(stderr, "[VIDEO] sound options: no range rule to copy; Audio out left off it\n");
        return 1;
    }
    limit = node_clone(limit);    /* the pattern for each row's range rule */
    place_title(screen, "soundoptions", SOUND_TOP - sfx_at[1]);
    place_row(sfx, actor_named(screen, "sfxvolumevalueWidget", NULL), sound_row_height(0));
    place_row(music, music_box, sound_row_height(1));
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);

    for (r = 0; r < COUNT(k_sound_rows); r++) {
        int setting = k_sound_rows[r].setting, item = setting + 1, last = k_settings[setting].count - 1;
        int label_id = ++id, value_id = ++id;
        Node *range;
        label_ids[r] = label_id;

        label = node_clone(row);
        set_byte(child(label, "ID"), label_id);
        set_text(child(label, "NAME"), k_sound_rows[r].row);
        memcpy(position, music_at, sizeof position);
        set_vector(child(label, "POS"), position);
        set_vector(child(label, "SCALE"), music_size);
        vars = child(label, "ACTOR_VARIABLES");
        set_text(child(vars, "W_TMF"), GAME_TXM);
        set_byte(child(vars, "W_TMN"), text_label(setting));
        for (i = 0; i < label->count; i++) {
            Node *events = child(label->children[i], "EVENTS");
            for (j = 0; events && j < events->count; j++) retarget(events->children[j], k_sound_rows[r].box, value_id);
        }

        value = node_clone(box);
        set_byte(child(value, "ID"), value_id);
        set_text(child(value, "NAME"), k_sound_rows[r].box);
        set_vector(child(value, "POS"), box_at);
        place_row(label, value, sound_row_height(r + 2));
        vars = child(value, "ACTOR_VARIABLES");
        set_text(child(vars, "W_TMF"), GAME_TXM);
        set_byte(child(vars, "W_TMN"), text_values(setting));
        set_text(child(vars, "W_THF"), VIDEO_HST);
        set_byte(child(vars, "W_THI"), item);
        set_text(child(vars, "A_HIF"), VIDEO_HST);
        set_byte(child(vars, "A_HII"), item);
        for (i = 0; i < vars->count; i++)      /* as the Video Options rows' boxes: no W_SUHI */
            if (!strcmp(vars->children[i]->name, "W_SUHI")) { node_remove(vars, i); break; }

        node_insert(screen, ++at, label);
        node_insert(screen, ++at, value);

        range = node_clone(limit);
        snprintf(name, sizeof name, "%s > %d", k_sound_rows[r].range, last);
        set_text(range, name);
        set_text(child(child(range, "CAUSE"), "HSTF"), VIDEO_HST);
        set_byte(child(child(range, "CAUSE"), "ITM"), item);
        set_byte(child(child(range, "CAUSE"), "VAL"), last);
        {
            Node *events = child(range, "EVENTS");
            for (j = 0; events && j < events->count; j++)
                if (is_event(events->children[j], "Hist")) {
                    set_text(child(events->children[j], "HSTF"), VIDEO_HST);
                    set_byte(child(events->children[j], "ITM"), item);
                    set_byte(child(events->children[j], "VAL"), last);
                }
        }
        node_insert(deity, deity->count, range);
    }
    node_free(limit);

    /* Named with sfx volume at setup ("init") and fade ("fade"), in order. */
    for (i = 0; i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        for (j = 0; events && j < events->count; j++) {
            Node *event = events->children[j];
            const char *target = target_of(event, name, sizeof name);
            if (is_event(event, "Name.") && target && !strcmp(target, "SelectionMenuWidgetsfx")) {
                for (r = 0; r < COUNT(k_sound_rows); r++) {
                    Node *copy = node_clone(event);
                    retarget(copy, k_sound_rows[r].row, label_ids[r]);
                    node_insert(events, ++j, copy);
                }
            }
        }
    }
    fprintf(stderr, "[VIDEO] sound options: Audio out, Resampling, Subtitles and Dialogue added\n");
    return 1;
}

/* The PC release's main menu ends in QUIT, which asks "are you sure?" and
 * leaves the game (XBOX:DASH, the console's return to the dashboard, ends the
 * process here). The pieces are the pause menu's own: its QUIT entry, the
 * question's title, yes and no, and its "confirm" and "no" links. The menu's
 * entries are widget group 10 and the question group 20; "Group." switches a
 * group on (A 1) or off (A 2), and "Focus." makes an entry the focus (A 0),
 * focusable (A 6) or not (A 7). */
static const Node *s_pause_screen;      /* ingamepause.ati, while the patch is made */

static const char *const k_main_entries[] = {"newgame", "load game", "multiplayer", "options", "cheats", "quit"};
#define MAIN_TOP   2.574f     /* NEW GAME, where the console has it */
#define MAIN_STEP  3.4f       /* closer than the console's 4: QUIT is where the PC has it */
#define MAIN_GROUP 10
#define ASK_GROUP  20

static int is_event(const Node *event, const char *type)
{
    size_t n = strlen(type);
    return event->value_size == n && !memcmp(event->value, type, n);
}

static int main_entry(const char *name)
{
    int e;
    for (e = 0; e < COUNT(k_main_entries); e++)
        if (!strcmp(name, k_main_entries[e])) return e;
    return -1;
}

static int byte_of(const Node *node)
{
    return node && node->value_size == 1 ? node->value[0] : -1;
}

/* The widget's group (A_GN), added from a pause-menu entry's if it has none. */
static void set_group(Node *actor, int group)
{
    Node *vars = child(actor, "ACTOR_VARIABLES"), *gn = child(vars, "A_GN");
    if (!vars) return;
    if (!gn) {
        const Node *pattern = child(child(actor_named(s_pause_screen, "resume", NULL), "ACTOR_VARIABLES"), "A_GN");
        if (!pattern) return;
        gn = node_clone(pattern);
        node_insert(vars, vars->count, gn);
    }
    set_byte(gn, group);
}

/* A copy of `event` aimed at `name`, inserted after it. */
static Node *event_copy_after(Node *events, uint32_t at, const char *name, int id)
{
    Node *copy = node_clone(events->children[at]);
    retarget(copy, name, id);
    node_insert(events, at + 1, copy);
    return copy;
}

/* For each event of `actor`'s links naming `from`, the same naming each of
 * `names`. */
static void name_too(Node *actor, const char *from, const char *const *names, const int *ids, int count)
{
    uint32_t i, j;
    char target[64];
    int n;
    for (i = 0; actor && i < actor->count; i++) {
        Node *events = child(actor->children[i], "EVENTS");
        for (j = 0; events && j < events->count; j++) {
            const char *name = target_of(events->children[j], target, sizeof target);
            if (!name || strcmp(name, from) || !is_event(events->children[j], "Name.")) continue;
            for (n = count; n-- > 0;) event_copy_after(events, j, names[n], ids[n]);
            j += (uint32_t)count;
        }
    }
}

/* A pause-menu link of the question, made the main menu's: the question's
 * widgets by their new ids, the pause menu's entries as the main menu's, and
 * what the main menu does not have (the B prompt, the controller message) left
 * out. */
static void adopt_events(Node *events, int deity_id, const int ask_ids[3], const int entry_ids[])
{
    static const char *const asked[] = {"title", "yes", "no"};
    char target[64];
    int seen_on = 0, seen_off = 0, e, a;
    uint32_t i = 0;
    while (i < events->count) {
        Node *event = events->children[i];
        const char *name = target_of(event, target, sizeof target);
        int ask = -1;
        if (!name) { i++; continue; }
        for (e = 0; e < 3; e++) if (!strcmp(name, asked[e])) ask = e;
        if (!strcmp(name, "DeityNoFade")) {
            retarget(event, "DeityNoFade", deity_id);
            /* The pause menu's "optavail" puts its OPTIONS back; the main
             * menu's "plug" puts MULTIPLAYER back if there are two pads. */
            if (is_event(event, "Name.") && is_text(child(event, "NAME"), "optavail")) set_text(child(event, "NAME"), "plug");
            if (is_event(event, "Name.") && is_text(child(event, "NAME"), "quit")) set_text(child(event, "NAME"), "quitgame");
        } else if (ask >= 0) {
            retarget(event, asked[ask], ask_ids[ask]);
        } else if (is_event(event, "Focus.") &&
                   (!strcmp(name, "resume") || !strcmp(name, "options") || !strcmp(name, "quit"))) {
            /* The entries: the focus back on QUIT, or every entry switched on
             * (but MULTIPLAYER, which "plug" decides) or off. */
            a = byte_of(child(event, "A"));
            if (a == 0) {
                retarget(event, "quit", entry_ids[COUNT(k_main_entries) - 1]);
            } else if ((a == 6 && !seen_on++) || (a == 7 && !seen_off++)) {
                retarget(event, k_main_entries[0], entry_ids[0]);
                for (e = COUNT(k_main_entries); e-- > 1;)
                    if (a == 7 || strcmp(k_main_entries[e], "multiplayer")) {
                        event_copy_after(events, i, k_main_entries[e], entry_ids[e]);
                        i++;
                    }
            } else {
                node_remove(events, i);
                continue;
            }
        } else {
            node_remove(events, i);
            continue;
        }
        i++;
    }
}

static int add_quit_entry(Node *screen, const char *unused)
{
    static const char *const asked[] = {"title", "yes", "no"};
    static const float asked_y[] = {4.406f, -5.387f, -1.305f};     /* the PC's */
    static const char *const pause_links[] = {"confirm", "no"};
    Node *cheats = actor_named(screen, "cheats", NULL), *deity = actor_named(screen, "DeityNoFade", NULL);
    Node *stone = actor_named(screen, "stoneWidget", NULL), *quit, *link, *events;
    const Node *pause_deity = actor_named(s_pause_screen, "DeityNoFade", NULL), *dash_pattern = NULL;
    const Node *group_pattern = NULL;
    int entry_ids[COUNT(k_main_entries)], ask_ids[3], id = 0, deity_id = actor_id(deity), e;
    const char *new_names[4] = {"quit", "title", "yes", "no"};
    int new_ids[4];
    uint32_t i, j, at;
    float position[3];
    (void)unused;

    if (!cheats || !deity || !stone || !pause_deity || deity_id < 0 || !child(cheats, "LINK")) return 0;
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);
    /* The pause menu's patterns: switching a group, and a plain event. */
    for (i = 0; i < pause_deity->count; i++) {
        const Node *pause_events = child(pause_deity->children[i], "EVENTS");
        for (j = 0; pause_events && j < pause_events->count; j++) {
            if (!group_pattern && is_event(pause_events->children[j], "Group.")) group_pattern = pause_events->children[j];
            if (!dash_pattern && is_event(pause_events->children[j], "Turn visible")) dash_pattern = pause_events->children[j];
        }
    }
    if (!group_pattern || !dash_pattern) return 0;

    /* QUIT: CHEATS, saying the pause menu's "Quit" and asking. */
    quit = node_clone(cheats);
    new_ids[0] = ++id;
    set_byte(child(quit, "ID"), id);
    set_text(child(quit, "NAME"), "quit");
    set_text(child(child(quit, "ACTOR_VARIABLES"), "W_TMF"), "$\\Data\\Text\\InGamePause.txm");
    set_byte(child(child(quit, "ACTOR_VARIABLES"), "W_TMN"), 3);
    link = child(quit, "LINK");
    events = child(link, "EVENTS");
    if (!events || !events->count || !is_event(events->children[0], "Name.")) { node_free(quit); return 0; }
    set_text(link, "quit selected");
    set_text(child(events->children[0], "NAME"), "confirm");
    while (events->count > 1) node_remove(events, 1);
    actor_named(screen, "cheats", &at);
    node_insert(screen, at + 1, quit);

    /* The entries, evenly down to QUIT, in group 10. */
    for (e = 0; e < COUNT(k_main_entries); e++) {
        Node *entry = actor_named(screen, k_main_entries[e], NULL);
        if (!entry || !get_vector(child(entry, "POS"), position)) return 0;
        position[1] = MAIN_TOP - e * MAIN_STEP;
        set_vector(child(entry, "POS"), position);
        set_group(entry, MAIN_GROUP);
        entry_ids[e] = actor_id(entry);
    }

    /* The question: the pause menu's title, yes and no, where the PC has them. */
    for (e = 0; e < 3; e++) {
        const Node *pattern = actor_named(s_pause_screen, asked[e], NULL);
        Node *widget;
        if (!pattern) return 0;
        widget = node_clone(pattern);
        ask_ids[e] = new_ids[e + 1] = ++id;
        set_byte(child(widget, "ID"), id);
        if (get_vector(child(widget, "POS"), position)) {
            position[1] = asked_y[e];
            set_vector(child(widget, "POS"), position);
        }
        for (i = 0; i < widget->count; i++)
            if (child(widget->children[i], "EVENTS"))
                adopt_events(child(widget->children[i], "EVENTS"), deity_id, ask_ids, entry_ids);
        actor_named(screen, "DeityNoFade", &at);
        node_insert(screen, at, widget);
    }

    /* Asking and not quitting: the pause menu's links. */
    for (e = 0; e < COUNT(pause_links); e++) {
        Node *copy = NULL;
        for (i = 0; i < pause_deity->count && !copy; i++) {
            const Node *pattern = pause_deity->children[i];
            if (!strcmp(pattern->name, "LINK") && pattern->value_size == strlen(pause_links[e]) &&
                    !memcmp(pattern->value, pause_links[e], pattern->value_size))
                copy = node_clone(pattern);
        }
        if (!copy || !child(copy, "EVENTS")) { node_free(copy); return 0; }
        adopt_events(child(copy, "EVENTS"), deity_id, ask_ids, entry_ids);
        node_insert(deity, deity->count, copy);
        /* Quitting: the dashboard. */
        if (e == 0) {
            Node *dash = node_clone(copy), *dash_events = child(dash, "EVENTS"), *event;
            set_text(dash, "quitgame");
            set_text(child(child(dash, "CAUSE"), "NAME"), "quitgame");
            while (dash_events->count) node_remove(dash_events, 0);
            event = node_clone(dash_pattern);
            set_text(event, "XBOX:DASH");
            retarget(event, "DeityNoFade", deity_id);
            node_insert(dash_events, 0, event);
            node_insert(deity, deity->count, dash);
        }
    }

    /* The question is off until asked. */
    for (i = 0; i < deity->count; i++) {
        Node *setup = deity->children[i], *cause = child(setup, "CAUSE"), *group;
        if (strcmp(setup->name, "LINK") || !cause || !is_event(cause, "Setup") || !child(setup, "EVENTS")) continue;
        group = node_clone(group_pattern);
        retarget(group, "DeityNoFade", deity_id);
        set_byte(child(group, "A"), 2);
        set_byte(child(group, "G"), ASK_GROUP);
        node_insert(child(setup, "EVENTS"), child(setup, "EVENTS")->count, group);
    }
    /* QUIT appears with CHEATS; it and the question fade with it. */
    name_too(stone, "cheats", new_names, new_ids, 1);
    name_too(deity, "cheats", new_names, new_ids, 4);
    return 1;
}

/* ControlSetup.hst: Invert Look (Reverse, keys 4, 14, 24 and 34 for each pad's
 * setup and 44 for the one being set) off as a new player finds it; the disc
 * has it on. It turns the mouse as it does the pad. */
static void look_not_inverted(Buffer *history)
{
    static const char from[] = "<1>\"";
    char *text = (char *)history->data, *at;
    size_t n = history->size;
    for (at = text; at && (size_t)(at - text) + 8 < n; ) {
        char *reverse = (char *)memchr(at, 'R', n - (size_t)(at - text));
        if (!reverse) break;
        if ((size_t)(reverse - text) + 12 < n && !memcmp(reverse, "Reverse", 7)) {
            char *mark = reverse + 7;
            while ((size_t)(mark - text) + 4 < n && *mark != '<' && *mark != '\n') mark++;
            if (!memcmp(mark, from, sizeof from - 1)) mark[1] = '0';
        }
        at = reverse + 1;
    }
}

static Node *s_multiplayer_screen;     /* multiplayer.ati, while the patch is made */

/* Video Options' note, on BACK's line to its left: "Restart the game ..."
 * while Renderer is not the renderer the game started on, else blank; and
 * Game Options' the same for Menus. A
 * copy of BACK's text (TextBack: Proportional.fnt, faded in and out with it),
 * given its text by two links on the deity, copies of Multiplayer's "frag =
 * 0" and "frag != 0": a History cause (COMP 0 equal, 1 not equal) and a
 * "Wdgt." event giving the widget another text (and its font's width,
 * W_FSX). */
#define NOTE_RIGHT 8.0f       /* BACK's B button starts at 8.33 */
#define NOTE_WIDTH 26.0f
static void add_restart_note(Node *screen, int setting, const char *row, int started)
{
    char link_names[2][48];
    static const char *const note_name[1] = {"restartnote"};
    Node *mp_deity = s_multiplayer_screen ? actor_named(s_multiplayer_screen, "DeityNoFade", NULL) : NULL;
    Node *patterns[2] = {link_named(mp_deity, "frag = 0"), link_named(mp_deity, "frag != 0")};
    Node *deity = actor_named(screen, "DeityNoFade", NULL), *back, *note, *vars, *range;
    char range_name[48];
    float position[3], scale[3];
    const float squeeze = 0.8f;
    uint32_t at = 0, i, j;
    int id = 0, k;
    back = actor_named(screen, "TextBack", &at);
    if (!back || !deity || !patterns[0] || !patterns[1] || !get_vector(child(back, "POS"), position) ||
            !get_vector(child(back, "SCALE"), scale) || !(vars = child(back, "ACTOR_VARIABLES")) ||
            !child(vars, "W_TMF") || !child(vars, "W_TMN")) {
        fprintf(stderr, "[VIDEO] %s: not as expected; no restart note\n", row);
        return;
    }
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);
    id++;

    note = node_clone(back);
    set_byte(child(note, "ID"), id);
    set_text(child(note, "NAME"), note_name[0]);
    for (i = note->count; i-- > 0;)
        if (!strcmp(note->children[i]->name, "LINK")) node_remove(note, i);
    position[0] = NOTE_RIGHT - NOTE_WIDTH / 2;
    scale[0] = NOTE_WIDTH;
    set_vector(child(note, "POS"), position);
    set_vector(child(note, "SCALE"), scale);
    vars = child(note, "ACTOR_VARIABLES");
    set_text(child(vars, "W_TMF"), GAME_TXM);
    set_byte(child(vars, "W_TMN"), GAME_TEXT_BLANK);
    node_insert(screen, at + 1, note);
    name_too(deity, "TextBack", note_name, &id, 1);   /* faded in and out with BACK */

    snprintf(link_names[0], sizeof link_names[0], "%s as started", row);
    snprintf(link_names[1], sizeof link_names[1], "%s changed", row);
    /* Before the row's "renderer > 2", which takes a step past vulkan back
     * (Hist) without these firing again: their texts first, then its. */
    snprintf(range_name, sizeof range_name, "%s > %d", row, k_settings[setting].count - 1);
    range = link_named(deity, range_name);
    for (at = 0; at < deity->count && deity->children[at] != range; at++) {}
    for (k = 0; k < 2; k++) {
        Node *link = node_clone(patterns[k]), *cause = child(link, "CAUSE"), *events = child(link, "EVENTS");
        set_text(link, link_names[k]);
        set_text(child(cause, "HSTF"), VIDEO_HST);
        set_byte(child(cause, "ITM"), setting + 1);
        set_byte(child(cause, "VAL"), started);
        for (j = events ? events->count : 0; j-- > 0;) {
            Node *event = events->children[j];
            if (!is_event(event, "Wdgt.")) { node_remove(events, j); continue; }
            retarget(event, note_name[0], id);
            set_text(child(event, "W_TMF"), GAME_TXM);
            set_byte(child(event, "W_TMN"), k ? GAME_TEXT_RESTART : GAME_TEXT_BLANK);
            if (child(event, "W_FSX") && child(event, "W_FSX")->value_size == 4)
                node_set(child(event, "W_FSX"), &squeeze, 4);   /* as the Italian menus fit their longer words */
            /* Back on the started renderer, the note blank again. */
            if (!k && range && child(range, "EVENTS") && started == k_settings[setting].count - 1)
                node_insert(child(range, "EVENTS"), child(range, "EVENTS")->count, node_clone(event));
        }
        node_insert(deity, at++, link);
    }
}

static int edit_video_screen(Node *screen, const char *unused)
{
    PageSpec page = {VIDEO_HST, TEXT_TITLE, VIDEO_ROWS, VIDEO_STEP, TEXT_SCALE, NULL};
    int s;
    (void)unused;
    for (s = 0; s < VIDEO_ROWS; s++) {
        int setting = video_row_setting(s);
        snprintf(page.rows[s].key, sizeof page.rows[s].key, "%s", k_settings[setting].key);
        page.rows[s].label = text_label(setting);
        page.rows[s].value_text = text_values(setting);
        page.rows[s].last = k_settings[setting].count - 1;
        page.rows[s].text = in_game_text(setting) ? GAME_TXM : NULL;
        page.rows[s].history = VIDEO_HST;
        page.rows[s].item = setting + 1;
        page.rows[s].group = starts_group(setting);
    }
    if (!make_page(screen, &page)) return 0;
#ifdef _WIN32   /* (Linux has no Renderer row) */
    add_restart_note(screen, SET_RENDERER, k_settings[SET_RENDERER].key, s_started_renderer);
#endif
    return 1;
}

/* Every row's value is a key name; the last one, "press a key", only while
 * the row waits for its key (a step past the last key reads as none). */
static int edit_controls_screen(Node *screen, const char *unused)
{
    PageSpec page = {CONTROLS_HST, TEXT_CONTROLS_TITLE, BIND_COUNT, CONTROLS_STEP, TEXT_SCALE,
                     "$/Data/Fonts/Proportional.fnt"};
    int b;
    (void)unused;
    for (b = 0; b < BIND_COUNT; b++) {
        snprintf(page.rows[b].key, sizeof page.rows[b].key, "%s", k_binds[b].key);
        if (b < BIND_WEAPON_FIRST) page.rows[b].label = TEXT_BIND_LABEL(b);
        else {
            page.rows[b].label = b == BIND_WHEEL ? GAME_TEXT_WHEEL_KEY :
                                 b > BIND_WHEEL ? GAME_TEXT_QUICK_KEYS + b - BIND_QUICK_SAVE :
                                 GAME_TEXT_WEAPONS + b - BIND_WEAPON_FIRST;
            page.rows[b].text = GAME_TXM;
            page.rows[b].values_text = OPTIONS_TXM;
        }
        page.rows[b].value_text = TEXT_KEYS;
        page.rows[b].last = KEY_COUNT - 1;
        page.rows[b].group = b == BIND_WEAPON_FIRST || b == BIND_QUICK_SAVE || !strcmp(k_binds[b].key, "fire");
    }
    return make_page(screen, &page);
}

/* PC Settings: the mouse's settings from Mouse look on, Video.hst's items
 * as Video Options' rows are, in its style, a little closer together: all
 * eleven fit without scrolling. */
#define SETTINGS_STEP 2.1f
static int edit_settings_screen(Node *screen, const char *unused)
{
    PageSpec page = {VIDEO_HST, GAME_TEXT_SETTINGS_TITLE, SETTINGS_ROWS_END - SET_MOUSE_LOOK, SETTINGS_STEP, TEXT_SCALE, NULL,
                     GAME_TXM};
    int r, s;
    (void)unused;
    for (r = 0, s = SET_MOUSE_LOOK; s < SETTINGS_ROWS_END; r++, s++) {
        snprintf(page.rows[r].key, sizeof page.rows[r].key, "%s", k_settings[s].key);
        page.rows[r].label = text_label(s);
        page.rows[r].value_text = text_values(s);
        page.rows[r].last = k_settings[s].count - 1;
        page.rows[r].text = in_game_text(s) ? GAME_TXM : NULL;
        page.rows[r].history = VIDEO_HST;
        page.rows[r].item = s + 1;
        page.rows[r].group = starts_group(s);
    }
    return make_page(screen, &page);
}

/* ── Save and Load (quick_save.c) ─────────────────────────────────
 *
 * Two pages of the pause menu, made from its Game Options as the others are:
 * the quick save and ten more, each a level's name and when it was made. The
 * game shows texts of a .txm by number; these rows' are made long enough in
 * InGamePause.txm and written over where the game has them in memory
 * (saves_frame). Their history items, PCSaves.hst's, stay 0. */
#define PAUSE_TEXT_SAVE   6
#define PAUSE_TEXT_LOAD   7
#define PAUSE_TEXT_LABELS 8
#define PAUSE_TEXT_VALUES (PAUSE_TEXT_LABELS + SAVE_ROWS)
#define SAVES_STEP 2.1f
static const char *const k_save_pages[] = {"InGameSaveList", "InGameLoadList"};
static const char *const k_text_languages[] = {"french", "german", "italian", "spanish"};
/* Save and Load, in English and each of k_text_languages. */
static const char *const k_save_words[][2] = {{"Save", "Load"}, {"Sauvegarder", "Charger"}, {"Speichern", "Laden"},
                                              {"Salva", "Carica"}, {"Guardar", "Cargar"}};

static int edit_saves_screen(Node *screen, const char *name)
{
    PageSpec page = {SAVES_HST, !strcmp(name, k_save_pages[0]) ? PAUSE_TEXT_SAVE : PAUSE_TEXT_LOAD, SAVE_ROWS, SAVES_STEP,
                     TEXT_SCALE, "$/Data/Fonts/Proportional.fnt", PAUSE_TXM};
    int r;
    for (r = 0; r < SAVE_ROWS; r++) {
        snprintf(page.rows[r].key, sizeof page.rows[r].key, "save%d", r);
        page.rows[r].label = PAUSE_TEXT_LABELS + r;
        page.rows[r].value_text = PAUSE_TEXT_VALUES + r;
        page.rows[r].text = PAUSE_TXM;
        page.rows[r].group = r == 1;
    }
    return make_page(screen, &page);
}

/* The pause menu: SAVE and LOAD between RESUME and OPTIONS, which are as
 * OPTIONS is in all else (not in multiplayer, away for the question). */
static int add_save_entries(Node *screen, const char *unused)
{
    static const char *const names[2] = {"savegame", "loadgame"};
    static const char *const order[] = {"resume", "savegame", "loadgame", "options", "quit"};
    Node *options = actor_named(screen, "options", NULL), *deity = actor_named(screen, "DeityNoFade", NULL);
    float top[3], position[3];
    char target[64], level[MAX_PATH];
    uint32_t at = 0, i, j;
    int ids[2], id = 0, e, n;
    (void)unused;
    if (!options || !deity || !actor_named(screen, "resume", NULL) ||
            !get_vector(child(actor_named(screen, "resume", NULL), "POS"), top)) return 0;
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);
    for (e = 0; e < 2; e++) {
        Node *entry = node_clone(options), *event = event_of(link_named(entry, "options selected"), "Level");
        if (!event || !child(event, "LN")) { node_free(entry); return 0; }
        ids[e] = id + 1 + e;
        set_byte(child(entry, "ID"), ids[e]);
        set_text(child(entry, "NAME"), names[e]);
        set_byte(child(child(entry, "ACTOR_VARIABLES"), "W_TMN"), PAUSE_TEXT_SAVE + e);
        retarget(event, names[e], ids[e]);
        snprintf(level, sizeof level, "$/Data/Levels/U_JCowlishaw\\Screens\\%s\\%s.atr", k_save_pages[e], k_save_pages[e]);
        set_text(child(event, "LN"), level);
        actor_named(screen, "options", &at);
        node_insert(screen, at + 1, entry);
    }
    for (i = 0; i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        for (j = 0; events && j < events->count; j++) {
            const char *name = target_of(events->children[j], target, sizeof target);
            if (!name || strcmp(name, "options")) continue;
            for (n = 2; n-- > 0;) event_copy_after(events, j, names[n], ids[n]);
            j += 2;
        }
    }
    for (e = 0; e < COUNT(order); e++) {
        Node *entry = actor_named(screen, order[e], NULL);
        if (!entry || !get_vector(child(entry, "POS"), position)) return 0;
        position[1] = top[1] - e * 3.2f;
        set_vector(child(entry, "POS"), position);
    }
    return 1;
}

static void add_save_texts(Buffer *text, int language)
{
    char filler[SAVE_LABEL + 1];
    int r;
    if (text->size && text->data[text->size - 1] != '\n') buffer_text(text, "\r\n");
    add_text(text, PAUSE_TEXT_SAVE, k_save_words[language][0]);
    add_text(text, PAUSE_TEXT_LOAD, k_save_words[language][1]);
    /* SAVE_LABEL or SAVE_VALUE characters each: a '.' at the end marks them. */
    for (r = 0; r < 2 * SAVE_ROWS; r++) {
        int room = r < SAVE_ROWS ? SAVE_LABEL : SAVE_VALUE;
        snprintf(filler, sizeof filler, "%02d%*s.", r, room - 3, " ");
        add_text(text, PAUSE_TEXT_LABELS + r, filler);
    }
}

static void make_saves_history(Buffer *out)
{
    char line[96];
    int r;
    buffer_text(out, ";  Save and Load (recompilation)\r\n\r\n*Key   = 0\r\n*Value = \"All\"\r\n\r\n");
    for (r = 0; r < SAVE_ROWS; r++) {
        snprintf(line, sizeof line, "*Key   = %d\r\n*Value = \"save%d <0>\"\r\n\r\n", r + 1, r);
        buffer_text(out, line);
    }
}

/* The levels' names: the chapter and the key in LoadingScreens.txm each
 * level's loading screen names (from the disc's own links between levels),
 * read in every language. */
static const struct { const char *level; uint8_t chapter, title; } k_levels[] = {
    {"pod01_01_ttjungle", 1, 2},
    {"pod01_02_ttjungle", 1, 4},
    {"pod01_03_ttjungle", 1, 6},
    {"pod02_01_pt1_flighttraining", 2, 16},
    {"pod02_01_pt2_flighttraining", 2, 18},
    {"pod02_02_flighttraining", 2, 20},
    {"pod02_03_flighttraining", 2, 22},
    {"pod02_04_flighttraining", 2, 24},
    {"pod02_05_flighttraining", 2, 26},
    {"ep-1-ascent", 3, 9},
    {"ep-2-bowl", 3, 11},
    {"ep-3-descent", 3, 13},
    {"stealthpart1", 4, 29},
    {"stealthpart2", 4, 31},
    {"stealthpart3", 4, 33},
    {"stealthpart4", 4, 35},
    {"stealthpart4escapecinema", 5, 140},
    {"rwp1", 5, 38},
    {"rwp1b", 5, 40},
    {"rwp2", 5, 42},
    {"rwp2b", 5, 44},
    {"rwp3", 5, 46},
    {"rwp4", 5, 48},
    {"rwp5", 5, 50},
    {"rwp6", 5, 52},
    {"rwp7", 5, 54},
    {"darkjungle_1", 6, 57},
    {"darkjungle_2", 6, 59},
    {"darkjungle_3", 6, 61},
    {"darkjungle_4", 6, 63},
    {"darkjungle_5", 6, 65},
    {"darkjungle_6", 6, 67},
    {"combatflight_1", 7, 70},
    {"combatflight_2", 7, 72},
    {"combatflight_3", 7, 74},
    {"sc-10-a", 8, 77},
    {"sc-10-b", 8, 79},
    {"sc-10-c", 8, 81},
    {"sc-10-d", 8, 83},
    {"sc-10-e", 8, 85},
    {"sc-10-f", 8, 87},
    {"sc-11-a", 9, 90},
    {"sc-11-b", 9, 92},
    {"sc-11-c", 9, 94},
    {"sc-11-d", 9, 96},
    {"sc-11-e", 9, 98},
    {"sc-12-a", 10, 101},
    {"sc-12-b", 10, 103},
    {"sc-12-c", 10, 105},
    {"sc-12-d", 10, 107},
    {"sc-12-e", 10, 109},
    {"escapeflight_1", 11, 112},
    {"escapeflight_2", 11, 114},
    {"escapeflight_3", 11, 116},
    {"escapeflight_4", 11, 118},
    {"escapeflight_5", 11, 120},
    {"jugg6-bridgeassault", 13, 126},
    {"bfairattackpt1", 14, 131},
    {"bfairattackpt2", 14, 133},
    {"bfbrachiosaurs", 14, 135},
    {"bfjuggernautpt1", 14, 129},
    {"bfjuggernautpt2", 12, 123},
    {"trexarea2", 15, 138},
};
#define LEVEL_TITLE 40
static char s_level_titles[1 + COUNT(k_text_languages)][COUNT(k_levels)][LEVEL_TITLE];

/* One Latin-1 letter of a .txm: a byte or an &entity;. */
static const char *text_letter(const char *from, const char *end, uint8_t *letter)
{
    static const struct { const char *name; uint8_t from_a[6]; } marks[] = {   /* A E I O U, then N or C */
        {"grave;", {0xC0, 0xC8, 0xCC, 0xD2, 0xD9, 0}}, {"acute;", {0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0}},
        {"circ;", {0xC2, 0xCA, 0xCE, 0xD4, 0xDB, 0}}, {"uml;", {0xC4, 0xCB, 0xCF, 0xD6, 0xDC, 0}},
        {"tilde;", {0xC3, 0, 0, 0xD5, 0, 0xD1}}, {"cedil;", {0, 0, 0, 0, 0, 0xC7}},
    };
    static const struct { const char *name; uint8_t letter; } others[] = {
        {"&iexcl;", 0xA1}, {"&iquest;", 0xBF}, {"&szlig;", 0xDF}, {"&amp;", '&'}, {"&quot;", '"'}};
    int m;
    *letter = (uint8_t)*from;
    if (*from != '&') return from + 1;
    for (m = 0; m < COUNT(others); m++) {
        size_t n = strlen(others[m].name);
        if ((size_t)(end - from) >= n && !memcmp(from, others[m].name, n)) { *letter = others[m].letter; return from + n; }
    }
    for (m = 0; m < COUNT(marks) && end - from > 2; m++) {
        static const char bases[] = "AEIOU";
        size_t n = strlen(marks[m].name);
        const char *base = strchr(bases, toupper((unsigned char)from[1]));
        uint8_t made = marks[m].from_a[base && *base ? base - bases : 5];
        if (!made || (size_t)(end - from) < n + 2 || memcmp(from + 2, marks[m].name, n)) continue;
        *letter = (uint8_t)(made + (islower((unsigned char)from[1]) ? 32 : 0));
        return from + 2 + n;
    }
    return from + 1;
}

/* A Latin-1 letter's number in the game's fonts (its own table of entities,
 * 0x1FF600 on). */
static uint8_t font_letter(uint8_t letter)
{
    static const uint8_t k_letters[][2] = {
        {0xC1, 0xA6}, {0xC0, 0xA7}, {0xC4, 0x8E}, {0xC9, 0x90}, {0xC8, 0xA9}, {0xCD, 0xAA}, {0xCC, 0xAB}, {0xD1, 0xA5},
        {0xD3, 0x9D}, {0xD2, 0x9E}, {0xD6, 0x99}, {0xDA, 0x9B}, {0xD9, 0x9C}, {0xDC, 0x9A}, {0xE1, 0xA0}, {0xE2, 0x83},
        {0xE0, 0x85}, {0xE4, 0x84}, {0xE7, 0x87}, {0xE9, 0x82}, {0xEA, 0x88}, {0xE8, 0x8A}, {0xED, 0xA1}, {0xEE, 0x8C},
        {0xA1, 0xAD}, {0xEC, 0x8D}, {0xBF, 0xA8}, {0xEF, 0x8B}, {0xF1, 0xA4}, {0xF3, 0xA2}, {0xF4, 0x93}, {0xF2, 0x95},
        {0xF6, 0x94}, {0xDF, 0xAF}, {0xFA, 0xA3}, {0xFB, 0x96}, {0xF9, 0x97}, {0xFC, 0x81}};
    int i;
    for (i = 0; letter > 0x7F && i < COUNT(k_letters); i++)
        if (k_letters[i][0] == letter) return k_letters[i][1];
    return letter > 0x7F ? '?' : letter;
}

static void read_level_titles(Trees *trees)
{
    char path[MAX_PATH], mark[32];
    int language, k;
    for (language = 0; language <= COUNT(k_text_languages); language++) {
        Buffer file = {0};
        snprintf(path, sizeof path, "data\\text\\%s%sloadingscreens.txm", language ? k_text_languages[language - 1] : "",
                 language ? "\\" : "");
        if (!trees_read(trees, path, &file)) { free(file.data); continue; }
        buffer_put(&file, "", 1);                       /* ends as a string */
        for (k = 0; k < COUNT(k_levels); k++) {
            char *out = s_level_titles[language][k];
            const char *at, *end;
            int n = 0, first = 1;
            snprintf(mark, sizeof mark, "*key = %d\r\n", k_levels[k].title);
            if (!(at = strstr((const char *)file.data, mark)) || !(at = strchr(at, '"')) || !(end = strchr(at + 1, '"')))
                continue;
            for (at++; at < end && n < LEVEL_TITLE - 1;) {
                uint8_t letter;
                int capital;
                if (at[0] == '\\' && at[1] == 'n') { at += 2; letter = ' '; }
                else at = text_letter(at, end, &letter);
                capital = (letter >= 'A' && letter <= 'Z') || (letter >= 0xC0 && letter <= 0xDE && letter != 0xD7);
                if (capital && !first) letter += 32;    /* INTO THE JUNGLE: Into The Jungle */
                first = letter == ' ' || letter == '-' || letter == '(';
                out[n++] = (char)font_letter(letter);
            }
            out[n] = 0;
        }
        free(file.data);
    }
}

/* PCControls.hst, each item starting at the saved key. */
static void make_controls_history(Buffer *out)
{
    char line[96];
    int b;
    buffer_text(out, ";------------------------------------------------------------------------------\r\n"
                     ";  PC controls (recompilation)\r\n"
                     ";------------------------------------------------------------------------------\r\n\r\n"
                     "*Key   = 0\r\n*Value = \"All\"\r\n\r\n");
    for (b = 0; b < BIND_COUNT; b++) {
        snprintf(line, sizeof line, "*Key   = %d\r\n*Value = \"%s <%d>\"\r\n\r\n", b + 1, k_binds[b].key, s_binds[b]);
        buffer_text(out, line);
    }
}

/* ── Language ─────────────────────────────────────────────────────
 *
 * The USA disc has the PAL release's French, German, Spanish and Italian
 * text (data\text\<language>\, American in data\text\ itself), and Game
 * Options has its Language row (Options.hst item 6), which the screen's
 * "version" links hide. The row is shown again here, and the game's own
 * language switch is made at each screen load (video_settings_language). */

/* An event aimed at the Language row, its label or its value. */
static int is_language_row(const Node *event)
{
    char name[32];
    return target_of(event, name, sizeof name) && (!strcmp(name, "language") || !strcmp(name, "languageValueWidget"));
}

/* Game Options (the front end's and the pause menu's): the "version" links,
 * German and not (Options.hst item 6 = 2 or not), keep their other events
 * (German still hides the violence row) but no longer take the Language row
 * off the screen and out of focus; each names it "init", as the screen does
 * the rows it shows. */
static int show_language_row(Node *screen, const char *unused)
{
    Node *deity = actor_named(screen, "DeityNoFade", NULL), *language = actor_named(screen, "language", NULL);
    Node *init = NULL;
    uint32_t i, j;
    int shown = 0;
    (void)unused;
    if (!deity || !language) return 0;
    for (i = 0; !init && i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        char name[32];
        if (strcmp(deity->children[i]->name, "LINK")) continue;
        for (j = 0; events && j < events->count; j++)
            if (is_event(events->children[j], "Name.") && is_text(child(events->children[j], "NAME"), "init") &&
                    target_of(events->children[j], name, sizeof name) && !strcmp(name, "violence")) {
                init = events->children[j];
                break;
            }
    }
    if (!init) return 0;
    for (i = 0; i < deity->count; i++) {
        Node *link = deity->children[i], *cause = child(link, "CAUSE"), *events = child(link, "EVENTS"), *test, *copy;
        if (strcmp(link->name, "LINK") || !events || !is_text(child(cause, "NAME"), "version") ||
                byte_of(child(cause, "CP")) != 0) continue;
        test = event_of(link, "lc_hist");
        if (!test || !is_text(child(test, "H"), OPTIONS_HST) || byte_of(child(test, "N")) != 6) continue;
        for (j = events->count; j-- > 0;)
            if ((is_event(events->children[j], "Focus.") || is_event(events->children[j], "Turn invisible")) &&
                    is_language_row(events->children[j]))
                node_remove(events, j);
        copy = node_clone(init);
        retarget(copy, "language", actor_id(language));
        node_insert(events, events->count, copy);
        shown++;
    }
    return shown == 2;
}

/* ── Game Options' added rows ─────────────────────────────────────
 *
 * Game Options (the front end's and the pause menu's) takes Crosshair style
 * and Crosshair size under the game's own Crosshair row (on/off) and Fall
 * damage, Skip intro and Menus at the end. Each copies the HUD row's label and value
 * box, showing GameOptions.txm's text and the setting's Video.hst item, with
 * a copy of the "hud > 1" link as its range rule, named with HUD where the
 * screen names it at setup and fade. The rows are in
 * groups, as the made pages'. */
static const struct { int setting; const char *row, *box; } k_game_rows[] = {
    {SET_CROSSHAIR, "crosshairstyle", "crosshairstyleValueWidget"},
    {SET_CROSSHAIR_SIZE, "crosshairsize", "crosshairsizeValueWidget"},
    {SET_FALL_DAMAGE, "falldamage", "falldamageValueWidget"},
    {SET_SKIP_INTRO, "skipintro", "skipintroValueWidget"},
    {SET_MENUS, "menus", "menusValueWidget"},
};
/* Top to bottom: each row's label and value box. */
static const char *const k_game_order[][2] = {
    {"aim", "autoaimValueWidget"}, {"hud", "hudValueWidget"}, {"crosshair", "crosshairValueWidget"},
    {"crosshairstyle", "crosshairstyleValueWidget"}, {"crosshairsize", "crosshairsizeValueWidget"},
    {"language", "languageValueWidget"}, {"skipintro", "skipintroValueWidget"}, {"menus", "menusValueWidget"},
    {"falldamage", "falldamageValueWidget"}, {"violence", "violenceValueWidget"},     /* (German hides Violence) */
};

static int link_is(const Node *link, const char *name)
{
    size_t n = strlen(name);
    return !strcmp(link->name, "LINK") && link->value_size == n && !memcmp(link->value, name, n);
}

#define GAME_STEP   2.25f
#define GAME_INDENT 1.5f
static int add_game_rows(Node *screen)
{
    uint32_t at = 0, i, j;
    Node *row = actor_named(screen, "hud", NULL), *box = actor_named(screen, "hudValueWidget", &at);
    Node *aim = actor_named(screen, "aim", NULL), *deity = actor_named(screen, "DeityNoFade", NULL), *limit = NULL;
    float top[3], row_scale[3], drop = 0;
    int id = 0, r, label_ids[COUNT(k_game_rows)];
    char name[48];
    if (!row || !box || !aim || !deity || !get_vector(child(aim, "POS"), top) ||
            !get_vector(child(row, "SCALE"), row_scale) || !child(row, "ACTOR_VARIABLES") ||
            !child(box, "ACTOR_VARIABLES")) {
        fprintf(stderr, "[VIDEO] game options: not as expected; extra rows left off it\n");
        return 1;
    }
    for (i = 0; i < deity->count && !limit; i++)
        if (link_is(deity->children[i], "hud > 1")) limit = deity->children[i];
    if (!limit) {
        fprintf(stderr, "[VIDEO] game options: no range rule to copy; extra rows left off it\n");
        return 1;
    }
    limit = node_clone(limit);
    for (i = 0; i < screen->count; i++)
        if (actor_id(screen->children[i]) > id) id = actor_id(screen->children[i]);

    for (r = 0; r < COUNT(k_game_rows); r++) {
        int setting = k_game_rows[r].setting, item = setting + 1, last = k_settings[setting].count - 1;
        int label_id = ++id, value_id = ++id;
        Node *label = node_clone(row), *value = node_clone(box), *vars, *range, *events;
        label_ids[r] = label_id;

        set_byte(child(label, "ID"), label_id);
        set_text(child(label, "NAME"), k_game_rows[r].row);
        vars = child(label, "ACTOR_VARIABLES");
        set_text(child(vars, "W_TMF"), GAME_TXM);
        set_byte(child(vars, "W_TMN"), text_label(setting));
        for (i = 0; i < label->count; i++) {
            events = child(label->children[i], "EVENTS");
            for (j = 0; events && j < events->count; j++)
                if (target_of(events->children[j], name, sizeof name) && !strcmp(name, "hudValueWidget"))
                    retarget(events->children[j], k_game_rows[r].box, value_id);
        }

        set_byte(child(value, "ID"), value_id);
        set_text(child(value, "NAME"), k_game_rows[r].box);
        vars = child(value, "ACTOR_VARIABLES");
        set_text(child(vars, "W_TMF"), GAME_TXM);
        set_byte(child(vars, "W_TMN"), text_values(setting));
        set_text(child(vars, "W_THF"), VIDEO_HST);
        set_byte(child(vars, "W_THI"), item);
        set_text(child(vars, "A_HIF"), VIDEO_HST);
        set_byte(child(vars, "A_HII"), item);
        for (i = 0; i < vars->count; i++)
            if (!strcmp(vars->children[i]->name, "W_SUHI")) { node_remove(vars, i); break; }

        node_insert(screen, ++at, label);
        node_insert(screen, ++at, value);

        range = node_clone(limit);
        snprintf(name, sizeof name, "%s > %d", k_game_rows[r].row, last);
        set_text(range, name);
        set_text(child(child(range, "CAUSE"), "HSTF"), VIDEO_HST);
        set_byte(child(child(range, "CAUSE"), "ITM"), item);
        set_byte(child(child(range, "CAUSE"), "VAL"), last);
        events = child(range, "EVENTS");
        for (j = 0; events && j < events->count; j++)
            if (is_event(events->children[j], "Hist")) {
                set_text(child(events->children[j], "HSTF"), VIDEO_HST);
                set_byte(child(events->children[j], "ITM"), item);
                set_byte(child(events->children[j], "VAL"), last);
            }
        node_insert(deity, deity->count, range);
    }
    node_free(limit);

    /* Named with HUD at setup ("init"), fade and the pause menu's back. */
    for (i = 0; i < deity->count; i++) {
        Node *events = child(deity->children[i], "EVENTS");
        for (j = 0; events && j < events->count; j++) {
            Node *event = events->children[j];
            if (is_event(event, "Name.") && target_of(event, name, sizeof name) && !strcmp(name, "hud"))
                for (r = 0; r < COUNT(k_game_rows); r++) event_copy_after(events, j++, k_game_rows[r].row, label_ids[r]);
        }
    }

    /* Every row restacked in groups, as make_page lays its rows out; Style and
     * Size a little further in, being Crosshair's. */
    for (r = 0; r < COUNT(k_game_order); r++) {
        Node *label = actor_named(screen, k_game_order[r][0], NULL), *value = actor_named(screen, k_game_order[r][1], NULL);
        float position[3], scale[3];
        if (!label || !value || !get_vector(child(label, "POS"), position) || !get_vector(child(label, "SCALE"), scale))
            continue;
        if (r) drop += GAME_STEP + (r == 5 || r == 8 ? GROUP_GAP : 0);
        position[0] = r == 3 || r == 4 ? GAME_INDENT / 2 : 0;
        position[1] = top[1] + ROW_RAISE - drop;
        set_vector(child(label, "POS"), position);
        scale[0] = ROW_WIDTH - (r == 3 || r == 4 ? GAME_INDENT : 0);
        scale[1] = row_scale[1] * TEXT_SCALE;
        set_vector(child(label, "SCALE"), scale);
        if (!get_vector(child(value, "POS"), position) || !get_vector(child(value, "SCALE"), scale)) continue;
        position[0] += (ROW_WIDTH - row_scale[0]) / 2;
        position[1] = top[1] + ROW_RAISE - drop;
        set_vector(child(value, "POS"), position);
        scale[1] *= TEXT_SCALE;
        set_vector(child(value, "SCALE"), scale);
    }
    place_title(screen, "title", 0);
    add_restart_note(screen, SET_MENUS, "menus", s_values[SET_MENUS]);
    fprintf(stderr, "[VIDEO] game options: Crosshair style, Crosshair size, Fall damage, Skip intro and Menus added\n");
    return 1;
}

/* Game Options: the Language row shown (show_language_row), then the rows above. */
static int game_options_screen(Node *screen, const char *unused)
{
    drop_language_layout(screen);
    return show_language_row(screen, unused) && add_game_rows(screen);
}

/* Use SplashSequence's own skip event, which takes care of loading the menu
 * background. BootUpSequence still loads options and handles save errors. */
static int skip_startup_splash(Node *screen, const char *unused)
{
    Node *deity = actor_named(screen, "DeityNoFade", NULL);
    Node *name = child(event_of(link_named(deity, "deity setup"), "Name."), "NAME");
    (void)unused;
    if (!is_text(name, "attract") || !link_named(deity, "skip")) return 0;
    set_text(name, "skip");
    return 1;
}

/* The menu background normally opens Press Start as an overlay. Open the
 * same save-space check that pressing Start would request instead. */
static int skip_press_start(Node *screen, const char *unused)
{
    Node *deity = actor_named(screen, "Deity", NULL);
    Node *level = child(event_of(link_named(deity, "setup"), "Level"), "LN");
    (void)unused;
    if (!is_text(level, "$/Data/Levels/U_JCowlishaw\\Screens\\FirstInteractiveScreen\\FirstInteractiveScreen.atr")) return 0;
    set_text(level, "$/Data/Levels/U_JCowlishaw\\Screens\\InitialSpaceCheck\\InitialSpaceCheck.atr");
    return 1;
}

/* ── The menus' stage ─────────────────────────────────────────────
 *
 * Behind the front end's menus is a 3D set, like a theatre's: a painted sky,
 * two cliffs, four pillars, two big trees, plants, sheets of mist and a floor,
 * built to end just past the edges of a 4:3 screen. With Menus wide it is
 * rebuilt for the screen's shape in patch0.tre, from the player's own files:
 * what frames the view at its sides moves out by as much as the view grows, in
 * one piece; what stands within it is spread out; only the sky, the mist and
 * the floor are widened. The animals walk on from outside the wider view.
 *
 * The set's camera is far off with a long lens (sub_00034F40 in
 * recomp_manual.c has the game take the model from here). */
#define STAGE "data\\levels\\u_jcowlishaw\\screens\\frontendbackground\\frontendbackground"
#define STAGE_MODEL_CRC 0x3634E56Du
static float s_stage_factor = 1.0f;     /* the width it is built for, over 4:3's */

int video_settings_stage(void)
{
    return s_stage_factor > 1.0f;
}

/* Half the width a 4:3 view has at this depth. */
static float stage_half(float z)
{
    return 0.0509f * (599.0f - z);
}

static float aspect_ratio(void);

/* How far something at a side moves out. */
static float stage_side(float x, float z, float factor)
{
    float out = (factor - 1) * stage_half(z);
    return x > 0 ? out : -out;
}

static float stage_x(float x, float z, float factor)
{
    return fabsf(x) < stage_half(z) ? x * factor : x + stage_side(x, z, factor);
}

static void stage_point(uint8_t *at, float x)
{
    memcpy(at, &x, 4);
}

/* The one model file this is for (every USA disc's): 1116 vertices of 36 bytes
 * -- leaves, trunks, floor, cliffs, sky -- then the pillars', 27 each of 72,
 * and the mist's 18 triangles, each with its three corners and its middle. */
static int widen_stage_model(Buffer *file, float factor)
{
    enum { VERTICES = 16351, VERTEX = 36, LEAVES = 0, FLOOR = 982, CLIFFS = 998, SKY = 1112, VERTICES_END = 1116,
           PILLARS = 56539, PILLAR_VERTEX = 72, PILLAR_POINTS = 27, MIST = 12095, MIST_TRIANGLE = 156 };
    int i, k;
    if (file->size != 88855 || crc32_of(file->data, file->size) != STAGE_MODEL_CRC) return 0;
    for (i = LEAVES; i < VERTICES_END; i++) {
        uint8_t *at = file->data + VERTICES + i * VERTEX;
        float x, z;
        memcpy(&x, at, 4);
        if (i < FLOOR) z = x < 0 ? 66.0f : 93.0f;       /* the two trees, each whole */
        else if (i < CLIFFS || i >= SKY) { stage_point(at, x * factor); continue; }
        else z = 0.0f;
        stage_point(at, x + stage_side(x, z, factor));
    }
    for (i = 0; i < 4; i++) {
        uint8_t *pillar = file->data + PILLARS + i * PILLAR_POINTS * PILLAR_VERTEX;
        float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f}, v[3], x, move;
        for (k = 0; k < PILLAR_POINTS; k++) {
            memcpy(v, pillar + k * PILLAR_VERTEX, 12);
            if (v[0] < low[0]) low[0] = v[0];
            if (v[0] > high[0]) high[0] = v[0];
            if (v[2] < low[1]) low[1] = v[2];
            if (v[2] > high[1]) high[1] = v[2];
        }
        x = (low[0] + high[0]) / 2;
        move = stage_x(x, (low[1] + high[1]) / 2, factor) - x;
        for (k = 0; k < PILLAR_POINTS; k++) {
            memcpy(v, pillar + k * PILLAR_VERTEX, 4);
            stage_point(pillar + k * PILLAR_VERTEX, v[0] + move);
        }
    }
    for (i = 0; i < 18; i++) {
        static const int corners[] = {4, 16, 28, 136};
        for (k = 0; k < COUNT(corners); k++) {
            uint8_t *at = file->data + MIST + i * MIST_TRIANGLE + corners[k];
            float x;
            memcpy(&x, at, 4);
            stage_point(at, x * factor);
        }
    }
    return 1;
}

static int actor_file_is(const Node *actor, const char *name)
{
    size_t n = strlen(name);
    return actor->value_size > n && !_strnicmp((const char *)actor->value + actor->value_size - n, name, n) &&
           actor->value[actor->value_size - n - 1] == '\\';
}

static void stage_move(Node *position, float factor)
{
    float at[3];
    if (!get_vector(position, at)) return;
    at[0] = stage_x(at[0], at[2], factor);
    set_vector(position, at);
}

/* Its plants, animals and their paths, and the room the butterflies and the
 * pteranodons fly in; not what is there only for its events, sound or light. */
static void widen_stage_actors(Node *screen, float factor)
{
    static const char *const left_alone[] = {"screenproxy.atr", "deity.atr", "box.atr", "point.atr", "ambient.atr"};
    uint32_t i, j;
    int k;
    for (i = 0; i < screen->count; i++) {
        Node *node = screen->children[i];
        if (!strcmp(node->name, "PATH")) {
            Node *nodes = child(node, "NODES");
            for (j = 0; nodes && j < nodes->count; j++) stage_move(child(nodes->children[j], "POS"), factor);
        }
        if (strcmp(node->name, "ACTOR")) continue;
        for (k = 0; k < COUNT(left_alone) && !actor_file_is(node, left_alone[k]); k++) {}
        if (k < COUNT(left_alone)) continue;
        stage_move(child(node, "POS"), factor);
        if (actor_file_is(node, "cylinder.atr")) {
            float scale[3];
            if (!get_vector(child(node, "SCALE"), scale)) continue;
            scale[0] *= factor;
            set_vector(child(node, "SCALE"), scale);
        }
    }
}

/* The menu background: Skip intro's change ("skip"), then the stage's. */
static int background_screen(Node *screen, const char *skip)
{
    if (skip && !skip_press_start(screen, NULL)) return 0;
    if (s_stage_factor > 1.0f) widen_stage_actors(screen, s_stage_factor);
    return 1;
}

/* The four movie screens (the opening, Tarkeen, Tyrannus and the ending)
 * play the chosen language's movie, data\Video\<Language>\<name>.xmv: the
 * PAL release's dubbed ones, of which the USA disc has only English. A
 * language's movie that is not in the game folder is the English one (a PAL
 * disc's, copied in, plays). */
static const char *const k_movie_screens[] = {"gamestart", "tarkeen", "tyrannus2", "ending"};
#define MOVIE_PREFIX "$/Data\\Video\\"

static int english_movies_in(Node *node, const char *game_dir)
{
    int changed = 0;
    uint32_t i;
    if (!strcmp(node->name, "VN") && node->value_size > sizeof MOVIE_PREFIX &&
            !_strnicmp((const char *)node->value, MOVIE_PREFIX, sizeof MOVIE_PREFIX - 1)) {
        char movie[MAX_PATH], path[MAX_PATH], *language, *name, *dot;
        snprintf(movie, sizeof movie, "%.*s", (int)node->value_size - 1, (const char *)node->value);
        language = movie + sizeof MOVIE_PREFIX - 1;
        name = strchr(language, '\\');
        if (name && _strnicmp(language, "English\\", 8)) {
            *name++ = 0;
            dot = strrchr(name, '.');
            int stem = (int)(dot ? dot - name : (ptrdiff_t)strlen(name));
#ifdef _WIN32
            snprintf(path, sizeof path, "%s\\data\\video\\%s\\%.*s.xmv", game_dir, language, stem, name);
            int found = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
            char relative[MAX_PATH];
            snprintf(relative, sizeof relative, "Data/Video/%s/%.*s.xmv", language, stem, name);
            int found = xbox_translate_path(relative, path, sizeof path) &&
                        GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#endif
            if (!found) {
                snprintf(path, sizeof path, MOVIE_PREFIX "English\\%s", name);
                set_text(node, path);
                changed++;
            }
        }
    }
    for (i = 0; i < node->count; i++) changed += english_movies_in(node->children[i], game_dir);
    return changed;
}

static int english_movies(Node *screen, const char *game_dir)
{
    english_movies_in(screen, game_dir);
    return 1;
}

/* The two screens that load the Options save at start-up (bootupsequence,
 * initialspacecheck) copy the Language item (Options.hst item 6) into a
 * counter at setup (a Hist event with FNC 3) and write it back on exit (FNC
 * 8), after the save is in: the console's language, not a saved one, was the
 * Xbox's. With the Language row on Game Options, that put a chosen language
 * back to English at every start (issue #50). The write-back goes, so the
 * saved language stands; a first start, with no save, is English as before. */
static int drop_language_restore(Node *node)
{
    int dropped = 0;
    uint32_t i;
    if (!strcmp(node->name, "EVENTS"))
        for (i = node->count; i-- > 0;) {
            Node *event = node->children[i];
            if (is_event(event, "Hist") && is_text(child(event, "HSTF"), OPTIONS_HST) &&
                    byte_of(child(event, "ITM")) == 6 && byte_of(child(event, "FNC")) == 8) {
                node_remove(node, i);
                dropped++;
            }
        }
    for (i = 0; i < node->count; i++) dropped += drop_language_restore(node->children[i]);
    return dropped;
}

static int keep_saved_language(Node *screen, const char *name)
{
    int dropped = drop_language_restore(screen);
    if (dropped != 1) fprintf(stderr, "[VIDEO] %s: %d language restores found, expected 1\n", name, dropped);
    return 1;
}

/* The GameCube release's layout fixes to the translated text: where a line's
 * words are the Xbox's, the gaps between them that became line breaks (or
 * spaces), so a line fits its box; and Spanish's opening and closing
 * exclamation marks. Each names the Xbox line by its CRC-32 and is made only
 * to that line. (Left out: the GameCube's own wording, such as its memory
 * card text, and its few rewordings.) Gap n is before word n, gap 0 a
 * leading one. */
enum { TEXT_EDIT_GAP, TEXT_EDIT_PREFIX, TEXT_EDIT_SUFFIX };
static const struct TextEdit {
    const char *file;
    int key;
    uint32_t crc;
    int kind, at;
    const char *text;
} k_text_edits[] = {
    {"german\\ingamepause.txm", 5, 0xCA9E5F89u, TEXT_EDIT_GAP, 1, " "},
    {"german\\ingamepause.txm", 5, 0xCA9E5F89u, TEXT_EDIT_GAP, 2, "\\n"},
    {"german\\ingamepause.txm", 5, 0xCA9E5F89u, TEXT_EDIT_GAP, 4, "\\n"},
    {"german\\ingamepause.txm", 5, 0xCA9E5F89u, TEXT_EDIT_GAP, 5, " "},
    {"german\\multiplayermap.txm", 31, 0xD1C1ED0Du, TEXT_EDIT_GAP, 7, "\\n"},
    {"german\\multiplayermap.txm", 31, 0xD1C1ED0Du, TEXT_EDIT_GAP, 8, " "},
    {"german\\multiplayermap.txm", 31, 0xD1C1ED0Du, TEXT_EDIT_GAP, 13, "\\n"},
    {"german\\multiplayermap.txm", 31, 0xD1C1ED0Du, TEXT_EDIT_GAP, 14, " "},
    {"german\\pod05-rescuewarplans.txm", 2, 0x83C1C924u, TEXT_EDIT_GAP, 8, "\\n"},
    {"german\\pod05-rescuewarplans.txm", 2, 0x83C1C924u, TEXT_EDIT_GAP, 10, "\\n"},
    {"italian\\failedpickup.txm", 5, 0x3E921F01u, TEXT_EDIT_GAP, 2, "\\n"},
    {"italian\\failedpickup.txm", 9, 0xCD1AE273u, TEXT_EDIT_GAP, 2, "\\n"},
    {"italian\\multiplayermap.txm", 29, 0xBE0CD94Fu, TEXT_EDIT_GAP, 4, "\\n"},
    {"italian\\pod04-stealthentrance.txm", 6, 0xABDFC696u, TEXT_EDIT_GAP, 4, "\\n"},
    {"italian\\pod04-stealthentrance.txm", 6, 0xABDFC696u, TEXT_EDIT_GAP, 7, " "},
    {"italian\\pod04-stealthentrance.txm", 6, 0xABDFC696u, TEXT_EDIT_GAP, 8, "\\n"},
    {"italian\\pod04-stealthentrance.txm", 7, 0xB88C9BFCu, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod02-flighttraining.txm", 14, 0xDFB851C2u, TEXT_EDIT_PREFIX, 0, "&iexcl;"},
    {"spanish\\pod02-flighttraining.txm", 15, 0xDF68EC69u, TEXT_EDIT_SUFFIX, 1, "!"},
    {"spanish\\pod04-stealthentrance.txm", 6, 0xEFD8C5F1u, TEXT_EDIT_GAP, 5, "\\n"},
    {"spanish\\pod04-stealthentrance.txm", 6, 0xEFD8C5F1u, TEXT_EDIT_GAP, 7, " "},
    {"spanish\\pod04-stealthentrance.txm", 6, 0xEFD8C5F1u, TEXT_EDIT_GAP, 10, "\\n"},
    {"spanish\\pod04-stealthentrance.txm", 7, 0x51DE32B6u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod10-scitydefendandescape.txm", 3, 0x203BE0DBu, TEXT_EDIT_GAP, 2, "\\n"},
    {"spanish\\pod10-scitydefendandescape.txm", 11, 0x4372B103u, TEXT_EDIT_GAP, 4, "\\n"},
    {"spanish\\pod10-scitydefendandescape.txm", 12, 0xADAC4B64u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod11-escapeflight.txm", 8, 0x2EF39601u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod13-battlefieldflight.txm", 7, 0x6A012EA6u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod13-battlefieldflight.txm", 17, 0x92CF0AE3u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod13-battlefieldflight.txm", 18, 0x6995A169u, TEXT_EDIT_GAP, 3, "\\n"},
    {"spanish\\pod13-battlefieldflight.txm", 19, 0x9AC4E5E7u, TEXT_EDIT_GAP, 2, "\\n"},
};
#define TEXT_EDIT_FILES 11   /* the distinct files above */

static int starts(const uint8_t *data, size_t size, size_t at, const char *text)
{
    size_t n = strlen(text);
    return at + n <= size && !memcmp(data + at, text, n);
}

/* Entry `key`'s value in a .txm ("*key = n", then "*value = "...""): the
 * offsets of its first byte and of its closing quote. */
static int txm_value(const Buffer *file, int key, size_t *begin, size_t *end)
{
    const uint8_t *data = file->data;
    size_t size = file->size, at = 0;
    while (at < size) {
        int found = 0, digits = 0;
        if (!starts(data, size, at, "*key")) { at++; continue; }
        for (at += 4; at < size && (data[at] == ' ' || data[at] == '\t' || data[at] == '='); at++) {}
        for (; at < size && data[at] >= '0' && data[at] <= '9'; at++, digits++) found = found * 10 + data[at] - '0';
        if (!digits) continue;
        while (at < size && !starts(data, size, at, "*value") && !starts(data, size, at, "*key")) at++;
        if (!starts(data, size, at, "*value")) continue;
        while (at < size && data[at] != '"' && data[at] != '\n') at++;
        if (at >= size || data[at] != '"') continue;
        *begin = ++at;
        for (; at < size; at++) {
            size_t after = at + 1;
            if (data[at] != '"') continue;
            while (after < size && (data[after] == ' ' || data[after] == '\t')) after++;
            if (after >= size || data[after] == '\r' || data[after] == '\n') break;
        }
        if (at >= size) return 0;
        *end = at;
        if (found == key) return 1;
    }
    return 0;
}

/* At `at` in a line: a gap's part (a space or a "\n"), its length; else 0. */
static size_t gap_at(const uint8_t *data, size_t end, size_t at)
{
    if (data[at] == ' ') return 1;
    return at + 1 < end && data[at] == '\\' && data[at + 1] == 'n' ? 2 : 0;
}

/* The edits[0..count) to one entry of `file`, all or none. */
static int edit_text_entry(Buffer *file, const struct TextEdit *edits, int count)
{
    Buffer line = {0}, out = {0};
    size_t begin, end, at;
    int gap = 0, word = 0, e;
    if (!txm_value(file, edits[0].key, &begin, &end) ||
            crc32_of(file->data + begin, end - begin) != edits[0].crc) {
        fprintf(stderr, "[VIDEO] %s line %d is not the one expected; left as it is\n", edits[0].file, edits[0].key);
        return 0;
    }
    for (at = begin;; gap++) {
        size_t from = at;
        const char *with = NULL;
        while (at < end && gap_at(file->data, end, at)) at += gap_at(file->data, end, at);
        for (e = 0; e < count; e++)
            if (edits[e].kind == TEXT_EDIT_GAP && edits[e].at == gap) with = edits[e].text;
        if (with) buffer_text(&line, with);
        else buffer_put(&line, file->data + from, at - from);
        if (at >= end) break;
        from = at;
        while (at < end && !gap_at(file->data, end, at)) at++;
        for (e = 0; e < count; e++)
            if (edits[e].kind == TEXT_EDIT_PREFIX && edits[e].at == word) buffer_text(&line, edits[e].text);
        buffer_put(&line, file->data + from, at - from);
        for (e = 0; e < count; e++)
            if (edits[e].kind == TEXT_EDIT_SUFFIX && edits[e].at == word) buffer_text(&line, edits[e].text);
        word++;
    }
    buffer_put(&out, file->data, begin);
    buffer_put(&out, line.data, line.size);
    buffer_put(&out, file->data + end, file->size - end);
    free(file->data);
    *file = out;
    free(line.data);
    return 1;
}

/* Each file of k_text_edits, edited, into out[0..]: how many. */
static int edit_texts(Trees *trees, PatchFile *out, int room)
{
    int first = 0, used = 0;
    while (first < COUNT(k_text_edits) && used < room) {
        char path[MAX_PATH];
        int last = first, edited = 0;
        while (last < COUNT(k_text_edits) && !strcmp(k_text_edits[last].file, k_text_edits[first].file)) last++;
        snprintf(path, sizeof path, "data\\text\\%s", k_text_edits[first].file);
        if (trees_read(trees, path, &out[used].data)) {
            int entry = first;
            while (entry < last) {
                int next = entry;
                while (next < last && k_text_edits[next].key == k_text_edits[entry].key) next++;
                edited += edit_text_entry(&out[used].data, &k_text_edits[entry], next - entry);
                entry = next;
            }
        }
        if (edited) out[used++].key = tree_key(path);
        else out[used].data.size = 0;
        first = last;
    }
    return used;
}

/* ── Lines the scenes cut short (issue #54) ───────────────────────
 *
 * A cutscene is a list of events, each with its second (ED). Two on the disc,
 * the Xbox's and the PC's alike, go on to the next line on the same sound
 * channel in the middle of one, which stops it: Chapter 5's sergeant starts
 * on what happens to soldiers who sound false alarms four seconds into his
 * eight, and the Wise Father, whose line has a stop of its own, never says
 * that the guards are about to change. Two more are cut in dubs longer than the
 * English: the stealth level's first alarm (German by 0.8 s, Spanish 0.3) and
 * a rider's before Dark Jungle's graveyard (German, 0.5). Here what follows
 * such a line waits for its end, in the slowest of the five languages, with
 * what is left of the scene: skipping it is a list apart. The other lines with
 * a stop in them (3600, 3627, 3639, 3745) are trimmed between two sentences,
 * and what comes next counts on it: they stay.
 * RECOMP_FULL_LINES=0 leaves the scenes as they are. */
static const struct SceneShift {
    const char *line;           /* the list is the one that plays this sound */
    const char *only;           /* this sound's event, or every one but sounds */
    float from, add;            /* those from this second on, by so many */
} k_scene_shifts[] = {
    {"S=4355", "S=4340", 9.0f, 4.75f},      /* 8.6 s, from 5 on */
    {"S=4355", "S=4346", 14.5f, 3.5f},      /* 4.1 s */
    {"S=4355", "S=4329", 22.5f, 2.0f},      /* 5.5 s; then Tal'Set's, */
    {"S=4355", NULL, 21.5f, 2.0f},          /* once the scene is over */
    {"S=4400", "S=4400", 7.0f, 5.0f},       /* 9.6 s, from 2.5 on: its stop, */
    {"S=4400", "S=4401", 7.5f, 5.0f},       /* and all after it */
    {"S=4400", "S=4402", 12.0f, 5.0f},
    {"S=4400", "S=4384", 19.75f, 5.0f},
    {"S=4400", NULL, 7.0f, 5.0f},
    {"S=3001", "S=3004", 4.0f, 1.1f},       /* 4.75 s; four loudspeakers */
    {"S=3424", "S=3425", 26.0f, 0.6f},      /* 4.45 s, from 22 on */
};
static const char *const k_scene_files[] = {
    "data\\levels\\pod-06-rescue-war-plans\\rwp1b\\rwp1b.ati",
    "data\\levels\\pod-06-rescue-war-plans\\rwp6\\rwp6.ati",
    "data\\levels\\pod-05-stealth-entrance\\stealthpart3\\stealthpart3.ati",
    "data\\levels\\pod-07-dark-jungle\\darkjungle_5\\darkjungle_5.ati",
};

/* How many events of `node`'s lists moved. */
static int shift_scene(Node *node)
{
    int moved = 0, k;
    uint32_t i, j;
    for (i = 0; i < node->count; i++) moved += shift_scene(node->children[i]);
    for (k = 0; k < COUNT(k_scene_shifts); k++) {
        const struct SceneShift *shift = &k_scene_shifts[k];
        for (i = 0; i < node->count && !is_text(child(node->children[i], "SOUNDFILE"), shift->line); i++) {}
        if (i == node->count) continue;
        for (j = 0; j < node->count; j++) {
            Node *event = node->children[j], *sound = child(event, "SOUNDFILE"), *at = child(event, "ED");
            float second;
            if (strcmp(event->name, "EVENT") || !at || at->value_size != 4) continue;
            if (shift->only ? !is_text(sound, shift->only) : sound != NULL) continue;
            memcpy(&second, at->value, 4);
            if (second < shift->from) continue;
            second += shift->add;
            memcpy(at->value, &second, 4);
            moved++;
        }
    }
    return moved;
}

static int full_lines(Node *level, const char *unused)
{
    (void)unused;
    return shift_scene(level) > 0;
}

static int write_patch(const char *game_dir)
{
    /* Per menu: its Options screen, the video page and its .atr, the
     * controls page and its .atr, the settings page and its .atr; then the
     * strings, the history files, history.txt and the marker. */
    enum { OPTIONS_TEXT = 7 * MENU_COUNT, VIDEO_HISTORY, HISTORY_LIST, MARKER, PRESS_START, MAIN_MENU,
           SOUND_OPTIONS, PAUSE_SOUND_OPTIONS, GAME_OPTIONS, PAUSE_GAME_OPTIONS, BOOT_SCREEN, SPACE_CHECK_SCREEN,
           CONTROL_HISTORY, PC_CONTROLS_HISTORY, GAME_TEXT, CONTROL_SCREENS,
           MOVIE_SCREENS = CONTROL_SCREENS + 4, LANGUAGE_TEXT = MOVIE_SCREENS + COUNT(k_movie_screens), EDITED_TEXT = LANGUAGE_TEXT + 2 * COUNT(k_text_languages),
           FILE_COUNT = EDITED_TEXT + TEXT_EDIT_FILES + COUNT(k_scene_files) + 3 +
                        6 + 1 + COUNT(k_text_languages) };     /* Save and Load */
    PatchFile files[FILE_COUNT];
    size_t options_text_size, game_text_size, used = EDITED_TEXT;
    Trees trees;
    Buffer tree = {0}, existing = {0}, pause = {0}, multiplayer = {0};
    Node *pause_screen = NULL;
    char path[MAX_PATH], from[MAX_PATH], to[MAX_PATH];
    int ok = 0, i, s;
    size_t m;
    FILE *file;

    memset(files, 0, sizeof files);
    snprintf(path, sizeof path, "%s" HOST_SEP "patch0.tre", game_dir);
    if (!patch_is_ours(path)) {
        fprintf(stderr, "[VIDEO] %s is not ours; Video Options left out\n", path);
        return 0;
    }
    /* RECOMP_VIDEO_OPTIONS=0: the menus as the disc has them. */
    if (getenv("RECOMP_VIDEO_OPTIONS") && !strcmp(getenv("RECOMP_VIDEO_OPTIONS"), "0")) {
        DeleteFileA(path);
        return 0;
    }
    if (!trees_open(&trees, game_dir)) {
        fprintf(stderr, "[VIDEO] could not read the game's archives in %s\n", game_dir);
        trees_close(&trees);
        return 0;
    }

    load_save_options(&trees);
    if (trees_read(&trees, SCREENS "multiplayer\\multiplayer.ati", &multiplayer))
        s_multiplayer_screen = screen_load(&multiplayer);
    for (m = 0; m < MENU_COUNT; m++) {
        const struct VideoMenu *menu = &k_menus[m];
        PatchFile *out = &files[7 * m];
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", menu->menu, menu->menu);
        if (!patch_screen(&trees, from, from, &out[0], add_video_entry, menu->page)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.ati", menu->page, menu->page);
        if (!patch_screen(&trees, from, to, &out[1], edit_video_screen, NULL)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.atr", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.atr", menu->page, menu->page);
        if (!patch_screen(&trees, from, to, &out[2], make_video_descriptor, menu->page)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.ati", menu->controls, menu->controls);
        if (!patch_screen(&trees, from, to, &out[3], edit_controls_screen, NULL)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.atr", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.atr", menu->controls, menu->controls);
        if (!patch_screen(&trees, from, to, &out[4], make_video_descriptor, menu->controls)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.ati", menu->settings, menu->settings);
        if (!patch_screen(&trees, from, to, &out[5], edit_settings_screen, NULL)) goto done;
        snprintf(from, sizeof from, SCREENS "%s\\%s.atr", menu->game_options, menu->game_options);
        snprintf(to, sizeof to, SCREENS "%s\\%s.atr", menu->settings, menu->settings);
        if (!patch_screen(&trees, from, to, &out[6], make_video_descriptor, menu->settings)) goto done;
    }
    snprintf(from, sizeof from, SCREENS "firstinteractivescreen\\firstinteractivescreen.ati");
    if (!patch_screen(&trees, from, from, &files[PRESS_START], any_button_starts, NULL)) goto done;
    if (!trees_read(&trees, SCREENS "ingamepause\\ingamepause.ati", &pause) || !(pause_screen = screen_load(&pause)))
        goto done;
    s_pause_screen = pause_screen;
    snprintf(from, sizeof from, SCREENS "mainmenu\\mainmenu.ati");
    if (!patch_screen(&trees, from, from, &files[MAIN_MENU], add_quit_entry, NULL)) goto done;
    snprintf(from, sizeof from, SCREENS "soundvideo\\soundvideo.ati");
    if (!patch_screen(&trees, from, from, &files[SOUND_OPTIONS], add_audio_rows, NULL)) goto done;
    snprintf(from, sizeof from, SCREENS "ingamesoundvideo\\ingamesoundvideo.ati");
    if (!patch_screen(&trees, from, from, &files[PAUSE_SOUND_OPTIONS], add_audio_rows, NULL)) goto done;
    snprintf(from, sizeof from, SCREENS "gameoptions\\gameoptions.ati");
    if (!patch_screen(&trees, from, from, &files[GAME_OPTIONS], game_options_screen, NULL)) goto done;
    snprintf(from, sizeof from, SCREENS "ingameoptions\\ingameoptions.ati");
    if (!patch_screen(&trees, from, from, &files[PAUSE_GAME_OPTIONS], game_options_screen, NULL)) goto done;
    for (i = 0; i < 4; i++) {
        static const char *const screens[] = {"controlsetup", "controladvanced", "ingamecontrolsetup", "ingamecontroladvanced"};
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", screens[i], screens[i]);
        if (!patch_screen(&trees, from, from, &files[CONTROL_SCREENS + i], control_screen, NULL)) goto done;
    }
    snprintf(from, sizeof from, SCREENS "bootupsequence\\bootupsequence.ati");
    if (!patch_screen(&trees, from, from, &files[BOOT_SCREEN], keep_saved_language, "bootupsequence")) goto done;
    snprintf(from, sizeof from, SCREENS "initialspacecheck\\initialspacecheck.ati");
    if (!patch_screen(&trees, from, from, &files[SPACE_CHECK_SCREEN], keep_saved_language, "initialspacecheck")) goto done;
    for (i = 0; i < COUNT(k_movie_screens); i++) {
        snprintf(from, sizeof from, SCREENS "%s\\%s.ati", k_movie_screens[i], k_movie_screens[i]);
        if (!patch_screen(&trees, from, from, &files[MOVIE_SCREENS + i], english_movies, game_dir)) goto done;
    }
    files[CONTROL_HISTORY].key = tree_key("data\\history\\controlsetup.hst");
    if (!trees_read(&trees, "data\\history\\controlsetup.hst", &files[CONTROL_HISTORY].data)) goto done;
    look_not_inverted(&files[CONTROL_HISTORY].data);

    files[OPTIONS_TEXT].key = tree_key("data\\text\\options.txm");
    files[VIDEO_HISTORY].key = tree_key("data\\history\\video.hst");
    files[PC_CONTROLS_HISTORY].key = tree_key("data\\history\\pccontrols.hst");
    files[HISTORY_LIST].key = tree_key("data\\history\\history.txt");
    files[MARKER].key = tree_key(PATCH_MARKER);
    if (!trees_read(&trees, "data\\text\\options.txm", &files[OPTIONS_TEXT].data)) goto done;
    options_text_size = files[OPTIONS_TEXT].data.size;
    add_text(&files[OPTIONS_TEXT].data, TEXT_ENTRY, "VIDEO OPTIONS");
    add_text(&files[OPTIONS_TEXT].data, TEXT_TITLE, "Video Options");
    for (s = 0; s < SETTING_COUNT; s++) {
        if (in_game_text(s)) continue;   /* GameOptions.txm's, below */
        add_text(&files[OPTIONS_TEXT].data, text_label(s), k_settings[s].label);
        for (i = 0; values_of(s) == s && i < k_settings[s].count; i++)
            add_text(&files[OPTIONS_TEXT].data, text_label(s) + 1 + i, k_settings[s].values[i]);
    }
    add_text(&files[OPTIONS_TEXT].data, TEXT_CONTROLS, "PC CONTROLS");
    add_text(&files[OPTIONS_TEXT].data, TEXT_CONTROLS_TITLE, "PC Controls");
    for (s = 0; s < BIND_WEAPON_FIRST; s++)
        add_title_text(&files[OPTIONS_TEXT].data, TEXT_BIND_LABEL(s), k_binds[s].label);
    add_text(&files[OPTIONS_TEXT].data, TEXT_SETTINGS, "PC SETTINGS");
    files[GAME_TEXT].key = tree_key("data\\text\\gameoptions.txm");
    if (!trees_read(&trees, "data\\text\\gameoptions.txm", &files[GAME_TEXT].data)) goto done;
    game_text_size = files[GAME_TEXT].data.size;
    add_text(&files[GAME_TEXT].data, GAME_TEXT_SETTINGS_TITLE, "PC Settings");
    /* In key order, not row order: the game reads a .txm's entries as they
     * come, and a row whose keys came after higher ones (Foliage AA's 26
     * ahead of Shadows' 14) left Shadows blank. */
    {
        int key, next, quick = 0, weapons = 0, notes = 0;
        for (key = 0;; key = next) {
            int found = -1;
            next = 1 << 30;
            for (s = 0; s < SETTING_COUNT; s++)
                if (in_game_text(s) && text_label(s) > key && text_label(s) < next) next = text_label(s), found = s;
            if (!quick && (found < 0 || next > GAME_TEXT_QUICK_KEYS)) {
                for (s = BIND_QUICK_SAVE; s <= BIND_QUICK_LOAD; s++)
                    add_title_text(&files[GAME_TEXT].data, GAME_TEXT_QUICK_KEYS + s - BIND_QUICK_SAVE, k_binds[s].label);
                quick = 1;
            }
            /* The weapon rows' labels in their place among them. */
            if (!weapons && (found < 0 || next > GAME_TEXT_WEAPONS)) {
                for (s = BIND_WEAPON_FIRST; s < BIND_WHEEL; s++)
                    add_title_text(&files[GAME_TEXT].data, GAME_TEXT_WEAPONS + s - BIND_WEAPON_FIRST, k_binds[s].label);
                weapons = 1;
            }
            /* And the notes' and the weapon wheel's, before Water's. */
            if (!notes && (found < 0 || next > GAME_TEXT_RESTART)) {
                add_text(&files[GAME_TEXT].data, GAME_TEXT_RESTART, "Restart the game to apply");
                add_text(&files[GAME_TEXT].data, GAME_TEXT_BLANK, " ");
                add_title_text(&files[GAME_TEXT].data, GAME_TEXT_WHEEL_KEY, k_binds[BIND_WHEEL].label);
                notes = 1;
            }
            if (found < 0) break;
            add_text(&files[GAME_TEXT].data, text_label(found), k_settings[found].label);
            for (i = 0; values_of(found) == found && i < k_settings[found].count; i++)
                add_text(&files[GAME_TEXT].data, text_label(found) + 1 + i, k_settings[found].values[i]);
        }
    }
    for (i = 0; i < KEY_COUNT; i++) add_title_text(&files[OPTIONS_TEXT].data, TEXT_KEYS + i, k_keys[i].name);
    /* Each language's Options.txm and GameOptions.txm (their keys are
     * American's): the same entries added, in English. */
    for (i = 0; i < COUNT(k_text_languages); i++)
        for (s = 0; s < 2; s++) {
            PatchFile *out = &files[LANGUAGE_TEXT + 2 * i + s], *from_text = &files[s ? GAME_TEXT : OPTIONS_TEXT];
            size_t base = s ? game_text_size : options_text_size;
            snprintf(path, sizeof path, "data\\text\\%s\\%s", k_text_languages[i], s ? "gameoptions.txm" : "options.txm");
            out->key = tree_key(path);
            if (!trees_read(&trees, path, &out->data)) goto done;
            if (out->data.size && out->data.data[out->data.size - 1] != '\n') buffer_text(&out->data, "\r\n");
            buffer_put(&out->data, from_text->data.data + base, from_text->data.size - base);
        }
    used += edit_texts(&trees, &files[EDITED_TEXT], TEXT_EDIT_FILES);
    /* The pause menu's Save and Load. German's InGamePause.txm may be among
     * the edited already. */
    read_level_titles(&trees);
    for (i = 0; i < 2; i++) {
        snprintf(from, sizeof from, SCREENS "ingameoptions\\ingameoptions.ati");
        snprintf(to, sizeof to, SCREENS "%s\\%s.ati", k_save_pages[i], k_save_pages[i]);
        if (!patch_screen(&trees, from, to, &files[used++], edit_saves_screen, k_save_pages[i])) goto done;
        snprintf(from, sizeof from, SCREENS "ingameoptions\\ingameoptions.atr");
        snprintf(to, sizeof to, SCREENS "%s\\%s.atr", k_save_pages[i], k_save_pages[i]);
        if (!patch_screen(&trees, from, to, &files[used++], make_video_descriptor, k_save_pages[i])) goto done;
    }
    snprintf(from, sizeof from, SCREENS "ingamepause\\ingamepause.ati");
    if (!patch_screen(&trees, from, from, &files[used++], add_save_entries, NULL)) goto done;
    files[used].key = tree_key("data\\history\\pcsaves.hst");
    make_saves_history(&files[used++].data);
    for (i = 0; i <= COUNT(k_text_languages); i++) {
        size_t have = EDITED_TEXT;
        snprintf(path, sizeof path, "data\\text\\%s%singamepause.txm", i ? k_text_languages[i - 1] : "", i ? "\\" : "");
        while (have < used && files[have].key != tree_key(path)) have++;
        if (have == used) {
            files[used].key = tree_key(path);
            if (!trees_read(&trees, path, &files[used++].data)) goto done;
        }
        add_save_texts(&files[have].data, i);
    }
    for (i = 0; i < COUNT(k_scene_files) && !(getenv("RECOMP_FULL_LINES") && *getenv("RECOMP_FULL_LINES") == '0'); i++)
        if (patch_screen(&trees, k_scene_files[i], k_scene_files[i], &files[used], full_lines, NULL)) used++;
    {
        const char *splash = SCREENS "splashsequence\\splashsequence.ati", *background = STAGE ".ati";
        PatchFile *model = &files[used];
        float factor = s_values[SET_MENUS] ? aspect_ratio() * 3 / 4 : 1.0f;
        int skip = 0;
        if (factor > 1.001f && trees_read(&trees, STAGE ".mtf", &model->data)) {
            if (widen_stage_model(&model->data, factor)) {
                model->key = VIDEO_STAGE_KEY;
                s_stage_factor = factor;
                used++;
            } else
                fprintf(stderr, "[VIDEO] menus: this disc's stage is another; it stays 4:3\n");
        }
        if (s_values[SET_SKIP_INTRO] && !(skip = patch_screen(&trees, splash, splash, &files[used], skip_startup_splash, NULL)))
            fprintf(stderr, "[VIDEO] Skip intro: startup screens could not be patched\n");
        if (skip || s_stage_factor > 1.0f) {
            if (patch_screen(&trees, background, background, &files[used + skip], background_screen, skip ? "skip" : NULL))
                used += (size_t)skip + 1;
            else {
                fprintf(stderr, "[VIDEO] the menus' background could not be patched\n");
                if (s_stage_factor > 1.0f) used--;
                s_stage_factor = 1.0f;
            }
        }
        if (s_stage_factor > 1.0f) fprintf(stderr, "[VIDEO] menus: stage built %.3f times as wide\n", s_stage_factor);
    }
    snprintf(path, sizeof path, "%s" HOST_SEP "patch0.tre", game_dir);

    if (!trees_read(&trees, "data\\history\\history.txt", &files[HISTORY_LIST].data)) goto done;
    while (files[HISTORY_LIST].data.size &&
           (files[HISTORY_LIST].data.data[files[HISTORY_LIST].data.size - 1] == '\r' ||
            files[HISTORY_LIST].data.data[files[HISTORY_LIST].data.size - 1] == '\n'))
        files[HISTORY_LIST].data.size--;
    buffer_text(&files[HISTORY_LIST].data, "\r\n" VIDEO_HST "\r\n" CONTROLS_HST "\r\n" SAVES_HST "\r\n");

    make_history(&files[VIDEO_HISTORY].data);
    make_controls_history(&files[PC_CONTROLS_HISTORY].data);
    buffer_text(&files[MARKER].data, "Video Options for the Turok: Evolution recompilation\r\n");

    tree_build(files, used, &tree);
    /* Rewritten only when it changed (a setting, or this code). */
    file = fopen(path, "rb");
    if (file) {
        existing.data = (uint8_t *)malloc(tree.size + 1);
        existing.size = fread(existing.data, 1, tree.size + 1, file);
        fclose(file);
    }
    if (existing.size == tree.size && !memcmp(existing.data, tree.data, tree.size)) ok = 1;
    else if ((file = fopen(path, "wb")) != NULL) {
        ok = fwrite(tree.data, 1, tree.size, file) == tree.size;
        ok = !fclose(file) && ok;
        fprintf(stderr, "[VIDEO] %s %s (%zu bytes)\n", ok ? "wrote" : "could not write", path, tree.size);
    }
done:
    s_pause_screen = NULL;
    node_free(pause_screen);
    free(pause.data);
    node_free(s_multiplayer_screen);
    s_multiplayer_screen = NULL;
    free(multiplayer.data);
    node_free(s_save_options);
    s_save_options = NULL;
    for (i = 0; i < FILE_COUNT; i++) free(files[i].data.data);
    free(tree.data);
    free(existing.data);
    trees_close(&trees);
    return ok;
}

/* ── The page, live ───────────────────────────────────────────── */

/* Guest memory, read and written from this thread while the game runs. A
 * pointer the game has not set up yet faults rather than reading garbage. */
static int guest_read(uint32_t va, uint32_t *value)
{
    if (va < 0x10000u) return 0;
#ifdef _WIN32
    __try {
        *value = *(volatile uint32_t *)((uintptr_t)va + g_xbox_mem_offset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
#else
    /* No SEH: only inside guest RAM, the one range always mapped. */
    if (!vs_guest_ram(va, 4)) return 0;
    *value = *(volatile uint32_t *)((uintptr_t)va + g_xbox_mem_offset);
#endif
    return 1;
}

static int guest_name_is(uint32_t va, const char *suffix)
{
    char name[64];
    size_t n = 0, s = strlen(suffix);
    if (va < 0x10000u) return 0;
#ifdef _WIN32
    __try {
        const char *text = (const char *)((uintptr_t)va + g_xbox_mem_offset);
        while (n + 1 < sizeof name && text[n]) { name[n] = text[n]; n++; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
#else
    {
        const char *text = (const char *)((uintptr_t)va + g_xbox_mem_offset);
        while (n + 1 < sizeof name && vs_guest_ram(va + (uint32_t)n, 1) && text[n]) { name[n] = text[n]; n++; }
    }
#endif
    name[n] = 0;
    return n >= s && !_stricmp(name + n - s, suffix);
}

/* A history file's item values (8 bytes an item, the value first, from key 1:
 * key 0, "All", is not one), found through the history manager
 * [[0x250A84] + 0x80]: a vector of groups, each with its items at +4..+8 and
 * its file name at +0x14 (sub_00060680). */
static uint32_t history_items(const char *file, uint32_t count)
{
    uint32_t game, manager, first, last, at;
    if (!guest_read(0x250A84u, &game) || !guest_read(game + 0x80u, &manager) ||
            !guest_read(manager, &first) || !guest_read(manager + 4u, &last) ||
            last < first || last - first > 1024u) return 0;
    for (at = first; at < last; at += 4) {
        uint32_t group, name, begin, end;
        if (!guest_read(at, &group) || !guest_read(group + 0x14u, &name) || !guest_name_is(name, file))
            continue;
        if (guest_read(group + 4u, &begin) && guest_read(group + 8u, &end) && end >= begin + count * 8u)
            return begin;
    }
    return 0;
}

/* FrontEnd.hst's "FE Flag" (key 6): 0 in play, otherwise a menu (1 the front
 * end, 2 the intro, 3 the pause menu). The keyboard's Escape is Back there
 * and Start in play (RECOMP_KBM_MENU_MAP) -- and on the pause menu's first
 * screen, where Start resumes and Back does nothing (mode 2: the arrows and
 * Enter work as in the other menus). */
static void follow_menus(void)
{
    extern void xbox_KbmSetMenuMode(int mode);
    uint32_t items = history_items("frontend.hst", 6), flag;
    if (!items || !guest_read(items + 5u * 8u, &flag)) return;
    s_in_menu = flag != 0;
    xbox_KbmSetMenuMode(!flag ? 0 : s_pause_menu ? 2 : 1);
}

/* Menus act on the press (issue #63). Every link of the game's menus waits for
 * its button to come up (a CoBu cause's C 1), so on the console a choice is
 * made as late as the player lets go. Here what goes down in a menu is handed
 * on as come up, and what comes up is not. The button may then still be down when the menu has
 * gone: until it is let go the game in play is not told of it, neither that
 * it is held (Resume's would be a jump) nor that it came up.
 *
 * A pad's record (0x250BC0, 0x54 bytes): in use at +0, buttons held at +0x18,
 * not held +0x1C, gone down +0x20, come up +0x24, made by the mapper
 * (sub_0002F580) each frame from the last one's held. */
#define PAD_RECORDS 8
#define PAD_RECORD(pad) (0x250BC0u + (uint32_t)(pad) * 0x54u)
#define PAD_BUTTONS 0xFFFFFFu
#define PAD_A       0x1000u
static uint32_t s_pads_held[PAD_RECORDS], s_pads_owed[PAD_RECORDS];
static int s_pads_loaded;       /* a quick save was just loaded (video_settings_state) */

static uint32_t *pad_word(int pad, uint32_t offset)
{
    return (uint32_t *)((uintptr_t)(PAD_RECORD(pad) + offset) + g_xbox_mem_offset);
}

/* Before the mapper: the buttons really held in the last frame. */
void video_settings_pads_before(void)
{
    int pad;
    /* What was held when the save was made (Start, out of the menus to make
     * it) does not come up in the game now, nor is what chose it pressed. */
    for (pad = 0; s_pads_loaded && pad < PAD_RECORDS; pad++) {
        s_pads_held[pad] = *pad_word(pad, 0x18);
        s_pads_owed[pad] = PAD_BUTTONS;
    }
    s_pads_loaded = 0;
    for (pad = 0; pad < PAD_RECORDS; pad++)
        if (s_pads_owed[pad]) *pad_word(pad, 0x18) = s_pads_held[pad];
}

void video_settings_pads_after(void)
{
    int pad, menu;
    follow_menus();         /* now, not at the watch's next look */
    menu = s_in_menu && !s_loading;
    for (pad = 0; pad < PAD_RECORDS; pad++) {
        uint32_t *held = pad_word(pad, 0x18), *up = pad_word(pad, 0x24), down = *pad_word(pad, 0x20);
        if (!*pad_word(pad, 0) || (!menu && !s_pads_owed[pad])) { s_pads_owed[pad] = 0; continue; }
        s_pads_held[pad] = *held;
        if (menu) {
            s_pads_owed[pad] |= down;
            *up = down;
        } else {
            *up &= ~s_pads_owed[pad];
            *held &= ~s_pads_owed[pad];
            *pad_word(pad, 0x1C) = *held ^ PAD_BUTTONS;
        }
        s_pads_owed[pad] &= s_pads_held[pad];
    }
}

/* The game's language for Options.hst's item 6 (english, french, german,
 * spanish, italian): its table's (0x2054D0) American, French, German,
 * Spanish, Italian; 0 before the history is read. */
static void item_write(uint32_t items, int item, int value);
int video_settings_language(void)
{
    static const int k_languages[] = {1, 3, 4, 6, 7};
    static int forced = -1;                 /* RECOMP_LANGUAGE, 1 to 5 in that order: for tests */
    uint32_t items = history_items("options.hst", 6), value;
    if (forced < 0) forced = getenv("RECOMP_LANGUAGE") ? atoi(getenv("RECOMP_LANGUAGE")) : 0;
    if (forced > 0 && forced <= (int)COUNT(k_languages)) {
        if (items) item_write(items, 6, forced - 1);     /* the screens' own language rules ask it */
        return k_languages[forced - 1];
    }
    if (!items || !guest_read(items + 5u * 8u, &value) || value >= (uint32_t)COUNT(k_languages)) return 0;
    return k_languages[value];
}

/* ── PC button icons ──────────────────────────────────────────────
 *
 * The PC release draws the menus' A (select) and B (back) prompts as the
 * keyboard's Enter and Escape. Its icons (data\Textures\OnScreenGraphics\
 * FrontEnd\Controls\OSG_bf_a.dds and OSG_bf_bbutton.dds, read from a PC
 * install named by pc_game_dir in turok_settings.ini's [paths], or
 * RECOMP_PC_GAME_DIR) replace the Xbox ones where the renderer meets them:
 * by the hash of the Xbox textures' bytes, DXT3 32x32 with two mips.
 * Built-in Enter/Esc keycaps are used when those optional PC assets are
 * unavailable, so the setting also works with an Xbox-only installation. */
static const struct {
    uint64_t hash;
    const char *file;
} k_pc_icons[] = {
    {0x89FA67573E0F3F67ull, "OSG_bf_a.dds"},
    {0x256B2E3DFDD6EA16ull, "OSG_bf_bbutton.dds"},
};

static uint32_t rgb565(uint16_t c)
{
    uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return (r * 255 / 31) << 16 | (g * 255 / 63) << 8 | (b * 255 / 31);
}

static uint32_t mix(uint32_t a, uint32_t b, int wa, int wb)
{
    uint32_t out = 0, shift;
    for (shift = 0; shift < 24; shift += 8)
        out |= ((((a >> shift) & 255) * wa + ((b >> shift) & 255) * wb) / (wa + wb)) << shift;
    return out;
}

/* A DDS's first image as B8G8R8A8 (DXT1, DXT3 or DXT5); NULL if not one. */
static uint32_t *dds_decode(const uint8_t *data, size_t size, uint32_t *width, uint32_t *height)
{
    uint32_t w, h, fourcc, block, bx, by, i;
    uint32_t *pixels;
    size_t pos = 128;
    if (size < 128 || memcmp(data, "DDS ", 4)) return NULL;
    memcpy(&h, data + 12, 4); memcpy(&w, data + 16, 4); memcpy(&fourcc, data + 84, 4);
    if (fourcc != 0x31545844 && fourcc != 0x33545844 && fourcc != 0x35545844) return NULL;
    block = fourcc == 0x31545844 ? 8 : 16;
    if (!w || !h || w > 1024 || h > 1024 || size < pos + (size_t)((w + 3) / 4) * ((h + 3) / 4) * block) return NULL;
    pixels = (uint32_t *)calloc((size_t)w * h, 4);
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4, pos += block) {
            const uint8_t *b = data + pos;
            uint32_t alpha[16], colors[4], indices;
            uint16_t c0, c1;
            for (i = 0; i < 16; i++) alpha[i] = 255;
            if (fourcc == 0x33545844) {
                for (i = 0; i < 16; i++) alpha[i] = ((b[i / 2] >> (4 * (i & 1))) & 15) * 17;
                b += 8;
            } else if (fourcc == 0x35545844) {
                uint32_t a[8], k;
                uint64_t bits = 0;
                a[0] = b[0]; a[1] = b[1];
                for (k = 2; k < 8; k++)
                    a[k] = a[0] > a[1] ? (a[0] * (8 - k) + a[1] * (k - 1)) / 7
                         : k < 6 ? (a[0] * (6 - k) + a[1] * (k - 1)) / 5 : (k == 6 ? 0 : 255);
                for (k = 0; k < 6; k++) bits |= (uint64_t)b[2 + k] << (8 * k);
                for (i = 0; i < 16; i++) alpha[i] = a[(bits >> (3 * i)) & 7];
                b += 8;
            }
            c0 = (uint16_t)(b[0] | b[1] << 8); c1 = (uint16_t)(b[2] | b[3] << 8);
            memcpy(&indices, b + 4, 4);
            colors[0] = rgb565(c0); colors[1] = rgb565(c1);
            if (c0 > c1 || block == 16) {
                colors[2] = mix(colors[0], colors[1], 2, 1);
                colors[3] = mix(colors[0], colors[1], 1, 2);
            } else {
                colors[2] = mix(colors[0], colors[1], 1, 1);
                colors[3] = 0;
            }
            for (i = 0; i < 16; i++) {
                uint32_t x = bx + i % 4, y = by + i / 4, k = (indices >> (2 * i)) & 3;
                uint32_t a = block == 8 && c0 <= c1 && k == 3 ? 0 : alpha[i];
                if (x < w && y < h) pixels[(size_t)y * w + x] = colors[k] | a << 24;
            }
        }
    *width = w; *height = h;
    return pixels;
}

/* The PC install named by pc_game_dir (or RECOMP_PC_GAME_DIR); 0 if none. */
static int pc_game_dir(char *directory, size_t size)
{
    const char *env = getenv("RECOMP_PC_GAME_DIR");
    if (env && *env) snprintf(directory, size, "%s", env);
    else GetPrivateProfileStringA("paths", "pc_game_dir", "", directory, (DWORD)size, s_ini_path);
    return *directory != 0;
}

/* A DDS of the PC install, `path` under its data\Textures, decoded. */
static uint32_t *pc_texture(const char *directory, const char *path, uint32_t *width, uint32_t *height)
{
    char full[MAX_PATH];
    uint32_t *pixels = NULL;
    uint8_t *data;
    long size;
    FILE *file;
    snprintf(full, sizeof full, "%s" HOST_SEP "data" HOST_SEP "Textures" HOST_SEP "%s", directory, path);
    if (!(file = fopen(full, "rb"))) return NULL;
    fseek(file, 0, SEEK_END); size = ftell(file); fseek(file, 0, SEEK_SET);
    data = (uint8_t *)malloc(size > 0 ? (size_t)size : 1);
    if (size > 0 && fread(data, 1, (size_t)size, file) == (size_t)size)
        pixels = dds_decode(data, (size_t)size, width, height);
    fclose(file);
    free(data);
    return pixels;
}

/* Original keycap art, independent of either version's game assets. */
static uint32_t *builtin_pc_icon(int back, uint32_t *width, uint32_t *height)
{
    static const unsigned char esc[3][7] = {
        {31,16,16,30,16,16,31}, {15,16,16,14,1,1,30}, {14,17,16,16,16,17,14}
    };
    uint32_t *pixels = (uint32_t *)calloc(64 * 64, 4);
    const uint32_t ink = 0xFFFFE6BCu;
    int x, y;
    if (!pixels) return NULL;
    *width = *height = 64;
    for (y = 4; y < 60; y++) for (x = 4; x < 60; x++) {
        int dx = x < 11 ? 11 - x : x > 52 ? x - 52 : 0;
        int dy = y < 11 ? 11 - y : y > 52 ? y - 52 : 0;
        int r = dx * dx + dy * dy;
        if (r > 49) continue;
        pixels[y * 64 + x] = x < 7 || x > 56 || y < 7 || y > 56 || r > 16
            ? 0xFFE6D3A8u : 0xE02A241Cu;
    }
    if (back) {
        int letter, row, col, sx, sy;
        for (letter = 0; letter < 3; letter++) for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++) if (esc[letter][row] & (16 >> col))
                for (sy = 0; sy < 3; sy++) for (sx = 0; sx < 3; sx++)
                    pixels[(22 + row * 3 + sy) * 64 + 6 + letter * 18 + col * 3 + sx] = ink;
    } else {
        int t, stroke;
        for (y = 17; y <= 33; y++) for (x = 18; x <= 46; x++)
            if (x >= 43 || y >= 30) pixels[y * 64 + x] = ink;
        for (t = 0; t <= 10; t++) for (stroke = -1; stroke <= 1; stroke++) {
            pixels[(31 - t + stroke) * 64 + 18 + t] = ink;
            pixels[(31 + t + stroke) * 64 + 18 + t] = ink;
        }
    }
    return pixels;
}

static int load_pc_icons(void)
{
    char directory[MAX_PATH], path[MAX_PATH];
    size_t i;
    int loaded = 0, builtin = 0;
    int from_pc = pc_game_dir(directory, sizeof directory);
    for (i = 0; i < sizeof k_pc_icons / sizeof *k_pc_icons; i++) {
        uint32_t width, height, *pixels = NULL;
        snprintf(path, sizeof path, "OnScreenGraphics\\FrontEnd\\Controls\\%s", k_pc_icons[i].file);
        if (from_pc) pixels = pc_texture(directory, path, &width, &height);
        if (!pixels) {
            pixels = builtin_pc_icon(i != 0, &width, &height);
            if (pixels) builtin++;
        }
        if (!pixels) continue;
        nv2a_gpu_replace_texture(k_pc_icons[i].hash, pixels, width, height);
        free(pixels);
        loaded++;
    }
    fprintf(stderr, "[VIDEO] PC button icons: %d of %d (%d built-in, %d from PC assets)\n", loaded,
            (int)(sizeof k_pc_icons / sizeof *k_pc_icons), builtin, loaded - builtin);
    return loaded;
}

/* ── The controllers' pictures ────────────────────────────────────
 *
 * Button icons past "pc" (issue #63): Control Setup's pad and buttons and the
 * menus' A and B drawn as today's pads have them (pad_pictures.c). "auto" goes
 * by what the player used last: a pad's own, or the keyboard's Enter and Esc
 * -- but on Control Setup, which is about the pad, the pad's all the same. */
extern int xbox_InputPadKind(void);         /* 0 none, 1 Xbox, 2 PlayStation, 3 Nintendo by place, 4 by letter */
extern int xbox_InputKeyboardInUse(void);
#define PICTURES_DISC     (-1)
#define PICTURES_KEYBOARD (-2)
static volatile int s_pad_page;             /* Control Setup is up */

/* A kind of pad_pictures.h, or one of the two above. */
static int wanted_pictures(void)
{
    int pad = xbox_InputPadKind();
    switch (s_values[SET_ICONS]) {
    case ICONS_DISC: return PICTURES_DISC;
    case ICONS_PC: return PICTURES_KEYBOARD;
    case ICONS_AUTO:
        if (xbox_InputKeyboardInUse() && !s_pad_page) return PICTURES_KEYBOARD;
        return pad == 2 ? PAD_PLAYSTATION : pad == 3 ? PAD_NINTENDO : pad == 4 ? PAD_NINTENDO_LABELS : PAD_XBOX;
    case ICONS_PLAYSTATION: return PAD_PLAYSTATION;
    case ICONS_NINTENDO: return pad == 4 ? PAD_NINTENDO_LABELS : PAD_NINTENDO;
    default: return PAD_XBOX;
    }
}

/* At start-up, then from video_watch: they follow a pad picked up. */
static void apply_icons(void)
{
    static int shown = PICTURES_DISC;
    int wanted = wanted_pictures(), i;
    nv2a_gpu_set_texture_replacements(wanted == PICTURES_KEYBOARD);
    if (wanted == shown) return;
    for (i = 0; i < PAD_PICTURES; i++) {
        uint32_t size = 0, levels = 0, *pixels = wanted >= 0 ? pad_picture(wanted, i, &size, &levels) : NULL;
        if (pixels || shown >= 0) nv2a_gpu_set_texture_override(k_pad_picture_hashes[i], pixels, size, size, levels);
        free(pixels);
    }
    shown = wanted;
}

static void item_write(uint32_t items, int item, int value)
{
#ifdef _WIN32
    __try {
        *(volatile int32_t *)((uintptr_t)(items + 8u * (uint32_t)(item - 1)) + g_xbox_mem_offset) = value;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    uint32_t va = items + 8u * (uint32_t)(item - 1);
    if (vs_guest_ram(va, 4)) *(volatile int32_t *)((uintptr_t)va + g_xbox_mem_offset) = value;
#endif
}

static DEVMODEA monitor_mode(void)
{
    DEVMODEA mode = {0};
    mode.dmSize = sizeof mode;
    if (!EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &mode)) mode.dmPelsWidth = mode.dmPelsHeight = 0;
    return mode;
}

/* Widescreen: the screen's width over 4:3's. The front end stays 4:3 (its
 * stage is a 3D set built to end just past the 4:3 edges) unless Menus is
 * set to wide, which has the stage built as wide as the screen at start-up
 * ("The menus' stage"); the menus themselves keep their shape. The view is
 * never wider than the stage that was built: after a change of the setting or
 * the shape, it has black at its sides until the next start. The in-engine
 * cutscenes stay 4:3, framed with their own bars, unless Cutscenes is set to
 * wide. */
static float aspect_ratio(void)
{
    static const float ratios[] = {4.0f / 3, 16.0f / 10, 16.0f / 9, 64.0f / 27, 0};
    float ratio = ratios[s_values[SET_ASPECT]];
    if (!ratio) {
        DEVMODEA mode = monitor_mode();
        ratio = mode.dmPelsHeight ? (float)mode.dmPelsWidth / (float)mode.dmPelsHeight : 4.0f / 3;
    }
    return ratio < 4.0f / 3 ? 4.0f / 3 : ratio;
}

static float s_wide_factor = 1.0f;

static void apply_aspect(void)
{
    int cutscene_4_3 = s_cinema && !s_values[SET_CUTSCENES];
    int menus_4_3 = s_front_end && !s_values[SET_MENUS];
    s_wide_factor = menus_4_3 || cutscene_4_3 || s_loading ? 1.0f : aspect_ratio() * 3 / 4;
    if (s_front_end && s_wide_factor > s_stage_factor) s_wide_factor = s_stage_factor;
    nv2a_gpu_set_wide_factor(s_wide_factor);
}

/* How much wider than 4:3 the view now is (1 in 4:3 menus and cutscenes): the
 * game's culling is widened by it
 * (recomp_manual.c). */
float video_settings_wide_factor(void)
{
    return s_wide_factor;
}

/* The frame limit is the emulated vertical blank's rate (each flip waits for
 * one), or no wait at all. Turok steps its game by a measured clock
 * (sub_00028B40), so it plays at the same speed at any rate. The front end
 * keeps the console's 59.94: its movies are paced by the blank. */
static void apply_frames(void)
{
    static const double rates[] = {30, 59.94, 120, 144, 240, 0, 0};
    int value = s_front_end ? 1 : s_values[SET_FRAMES];
    double rate = rates[value];
    if (value == COUNT(k_frames) - 2) {
        DEVMODEA mode = monitor_mode();
        rate = mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 59.94;
    }
    xbox_SetFlipUnlimited(value == COUNT(k_frames) - 1);
    xbox_Nv2aSetVblankRate(rate ? rate : 59.94);
}

/* ── Crosshair (issue #42) ───────────────────────────────────────── */

/* The aiming crosshair (osg_dl_maintarget, 32x32 DXT3, every weapon's) and
 * the rocket launcher's reticle (osg_bg_rocketret, 64x64), known to the
 * renderer by the hash of their bytes as the game loads them: a .tgax after
 * its 64-byte header, all mip levels. The health icon's stone cross
 * (osg_bh_cross) is not a crosshair and is left alone. */
#define CROSSHAIR_HASH 0x447D2701C6F881E5ull
#define ROCKET_RETICLE_HASH 0xA94D30216BDA9B4Cull
#define CROSSHAIR_CANVAS 128   /* drawn and resized crosshairs: 4x the game's 32 */
#define CROSSHAIR_CANVAS_MAX 1024   /* the player's own, finer ones */
static uint32_t s_crosshair_original[32 * 32], s_rocket_original[64 * 64];   /* BGRA, the top level */
static int s_crosshair_loaded, s_rocket_loaded;
/* The player's own pictures (issue #64): a file of theirs in textures\ for a
 * texture changed here, which the renderer would draw the game's changed copy
 * over. The copy is made of theirs instead. */
enum { OWN_CROSSHAIR, OWN_ROCKET, OWN_SCOPES, OWN_COUNT = OWN_SCOPES + 2 };
typedef struct Picture { uint32_t *pixels; int width, height; } Picture;   /* BGRA, one level */
static Picture s_own_pictures[OWN_COUNT];
static SRWLOCK s_picture_lock = SRWLOCK_INIT;   /* them, and the copies being made */
static int s_wheel_font;               /* the weapon wheel can be drawn (load_wheel_font) */
static uint32_t s_crosshair_colour = 0xFFE02020u;   /* the original's, once read */

static uint32_t bgra(int r, int g, int b, int a)
{
    return (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

/* DXT3's top level, `width` x `height`, to BGRA. */
static void dxt3_decode(const uint8_t *data, int width, int height, uint32_t *out)
{
    int bx, by, i;
    for (by = 0; by < height / 4; by++)
        for (bx = 0; bx < width / 4; bx++) {
            const uint8_t *block = data + (by * (width / 4) + bx) * 16;
            uint16_t c0 = (uint16_t)(block[8] | block[9] << 8), c1 = (uint16_t)(block[10] | block[11] << 8);
            uint32_t bits = (uint32_t)block[12] | (uint32_t)block[13] << 8 | (uint32_t)block[14] << 16 |
                            (uint32_t)block[15] << 24;
            int rgb[4][3];
            rgb[0][0] = (c0 >> 11 & 31) * 255 / 31; rgb[0][1] = (c0 >> 5 & 63) * 255 / 63; rgb[0][2] = (c0 & 31) * 255 / 31;
            rgb[1][0] = (c1 >> 11 & 31) * 255 / 31; rgb[1][1] = (c1 >> 5 & 63) * 255 / 63; rgb[1][2] = (c1 & 31) * 255 / 31;
            for (i = 0; i < 3; i++) {
                rgb[2][i] = (2 * rgb[0][i] + rgb[1][i]) / 3;
                rgb[3][i] = (rgb[0][i] + 2 * rgb[1][i]) / 3;
            }
            for (i = 0; i < 16; i++) {
                int alpha = (block[i / 2] >> (i % 2 * 4) & 15) * 17, index = bits >> (2 * i) & 3;
                out[(by * 4 + i / 4) * width + bx * 4 + i % 4] = bgra(rgb[index][0], rgb[index][1], rgb[index][2], alpha);
            }
        }
}

/* `side` x `side` DXT3 from the archives (a .tgax: a header, 64 bytes for these
 * sizes and 80 for a scope's 256, then the levels). */
static int load_crosshair_file(Trees *trees, const char *path, int side, uint32_t *out)
{
    const size_t header = side >= 256 ? 80 : 64;
    Buffer file = {0};
    int ok = trees_read(trees, path, &file) && file.size >= header + (size_t)side * side;
    if (ok) dxt3_decode(file.data + header, side, side, out);
    free(file.data);
    return ok;
}

static int wheel_file(void *trees, const char *path, uint8_t **data, size_t *size)
{
    Buffer file = {0};
    int ok = trees_read((Trees *)trees, path, &file);
    *data = file.data;
    *size = file.size;
    return ok;
}

/* The weapon wheel's letters, the menus' own font, and its pictures, the
 * weapons' own models: both from the archives. */
static void load_wheel_font(Trees *trees)
{
    uint32_t *atlas = (uint32_t *)calloc(WHEEL_ATLAS_WIDTH * WHEEL_ATLAS_HEIGHT, 4);
    uint32_t *letters = (uint32_t *)malloc(WHEEL_FONT_WIDTH * WHEEL_FONT_HEIGHT * 4);
    Buffer texture = {0}, font = {0};
    int y;
    if (atlas && letters &&
            trees_read(trees, "data\\textures\\onscreengraphics\\fonts\\turokfont_regular_nm.tgax", &texture) &&
            texture.size >= 32 + (size_t)WHEEL_FONT_WIDTH * WHEEL_FONT_HEIGHT &&
            trees_read(trees, "data\\fonts\\turokfont_regular.fnt", &font)) {
        dxt3_decode(texture.data + 32, WHEEL_FONT_WIDTH, WHEEL_FONT_HEIGHT, letters);
        for (y = 0; y < WHEEL_FONT_HEIGHT; y++)
            memcpy(atlas + y * WHEEL_ATLAS_WIDTH, letters + y * WHEEL_FONT_WIDTH, WHEEL_FONT_WIDTH * 4);
        s_wheel_font = weapon_wheel_font(atlas, font.data, font.size);
    }
    if (s_wheel_font) {
        Buffer plain = {0}, plain_font = {0};
        uint32_t drawn = weapon_wheel_pictures(atlas, wheel_file, trees);
        weapon_wheel_use_pictures(atlas, drawn);
        if (drawn != (2u << WHEEL_MAX) - 2)
            fprintf(stderr, "[VIDEO] weapon wheel: some weapons have no picture (%x drawn); shown by name\n", drawn);
        /* The subtitles' letters: those of the prompts under the menus. */
        if (trees_read(trees, "data\\textures\\onscreengraphics\\fonts\\proportional_nm.tgax", &plain) &&
                plain.size >= 32 + (size_t)WHEEL_PLAIN_WIDTH * WHEEL_PLAIN_HEIGHT &&
                trees_read(trees, "data\\fonts\\proportional.fnt", &plain_font)) {
            dxt3_decode(plain.data + 32, WHEEL_PLAIN_WIDTH, WHEEL_PLAIN_HEIGHT, letters);
            weapon_wheel_plain_font(atlas, letters, plain_font.data, plain_font.size);
        }
        free(plain.data);
        free(plain_font.data);
        nv2a_gpu_overlay_image(atlas, WHEEL_ATLAS_WIDTH, WHEEL_ATLAS_HEIGHT);
    } else fprintf(stderr, "[VIDEO] weapon wheel: the menu font is not as expected; no wheel\n");
    free(atlas);
    free(letters);
    free(texture.data);
    free(font.data);
}

static void load_crosshairs(const char *game_dir)
{
    Trees trees;
    int i, n = 0, r = 0, g = 0, b = 0;
    if (!trees_open(&trees, game_dir)) {
        trees_close(&trees);
        return;
    }
    s_crosshair_loaded = load_crosshair_file(&trees, "data\\textures\\onscreengraphics\\weapons\\basic\\osg_dl_maintarget.tgax",
                                             32, s_crosshair_original);
    s_rocket_loaded = load_crosshair_file(&trees, "data\\textures\\onscreengraphics\\mainscreen\\osg_bg_rocketret.tgax",
                                          64, s_rocket_original);
    load_wheel_font(&trees);
    trees_close(&trees);
    /* Drawn crosshairs take the original's colour: its solid pixels' mean. */
    for (i = 0; s_crosshair_loaded && i < 32 * 32; i++)
        if ((s_crosshair_original[i] >> 24) >= 128) {
            r += s_crosshair_original[i] >> 16 & 255; g += s_crosshair_original[i] >> 8 & 255;
            b += s_crosshair_original[i] & 255; n++;
        }
    if (n) s_crosshair_colour = bgra(r / n, g / n, b / n, 255);
}

/* `picture` at texture coordinate (u, v), bilinear on premultiplied colour;
 * outside it, clear. */
static uint32_t crosshair_sample(const Picture *picture, float u, float v)
{
    float x = u * picture->width - 0.5f, y = v * picture->height - 0.5f, sum[4] = {0}, alpha;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), dx, dy, c;
    for (dy = 0; dy < 2; dy++)
        for (dx = 0; dx < 2; dx++) {
            int sx = x0 + dx, sy = y0 + dy;
            float w = (dx ? x - x0 : 1 - (x - x0)) * (dy ? y - y0 : 1 - (y - y0)), a;
            uint32_t p;
            if (sx < 0 || sy < 0 || sx >= picture->width || sy >= picture->height) continue;
            p = picture->pixels[sy * picture->width + sx];
            a = (p >> 24) / 255.0f;
            for (c = 0; c < 3; c++) sum[c] += w * a * (p >> (16 - 8 * c) & 255);
            sum[3] += w * a;
        }
    alpha = sum[3];
    if (alpha <= 0.0f) return 0;
    return bgra((int)(sum[0] / alpha + 0.5f), (int)(sum[1] / alpha + 0.5f), (int)(sum[2] / alpha + 0.5f),
                (int)(alpha * 255 + 0.5f));
}

/* Whether (x, y), from -1 to 1 across the style's own square, is inside it;
 * lines keep one width at every `scale` (the square's share of the game's). */
static int crosshair_inside(int style, float x, float y, float scale)
{
    const float thick = 0.07f / scale, arm = 0.8f;
    float u, v, radius;
    switch (style) {
    case 1:   /* cross */
        return (fabsf(x) <= thick && fabsf(y) <= arm) || (fabsf(y) <= thick && fabsf(x) <= arm);
    case 2:   /* dot */
        return x * x + y * y <= 0.16f * 0.16f;
    case 3:   /* x */
        u = (x + y) * 0.70710678f; v = (x - y) * 0.70710678f;
        return (fabsf(u) <= thick && fabsf(v) <= arm) || (fabsf(v) <= thick && fabsf(u) <= arm);
    case 4:   /* circle */
        radius = sqrtf(x * x + y * y);
        return fabsf(radius - 0.55f) <= thick && radius <= 1.0f;
    }
    return 0;
}

/* `from` (width x height) at half its size into `to`, which may be the same;
 * premultiplied box filter. */
static void picture_half(const uint32_t *from, int width, int height, uint32_t *to)
{
    int across = width > 1 ? width / 2 : 1, down = height > 1 ? height / 2 : 1, x, y, dx, dy, c;
    for (y = 0; y < down; y++)
        for (x = 0; x < across; x++) {
            float sum[4] = {0};
            for (dy = 0; dy < 2; dy++)
                for (dx = 0; dx < 2; dx++) {
                    int px = 2 * x + dx, py = 2 * y + dy;
                    uint32_t p = from[(py < height ? py : height - 1) * width + (px < width ? px : width - 1)];
                    float a = (p >> 24) / 255.0f;
                    for (c = 0; c < 3; c++) sum[c] += a * (p >> (16 - 8 * c) & 255);
                    sum[3] += a;
                }
            to[y * across + x] = sum[3] <= 0.0f ? 0 :
                bgra((int)(sum[0] / sum[3] + 0.5f), (int)(sum[1] / sum[3] + 0.5f), (int)(sum[2] / sum[3] + 0.5f),
                     (int)(sum[3] / 4 * 255 + 0.5f));
        }
}

/* A picture halved until neither side is over `most`, for it to be drawn no
 * smaller than half its size: bilinear would skip some of it. */
static void picture_within(Picture *picture, int most)
{
    while (picture->width > most || picture->height > most) {
        picture_half(picture->pixels, picture->width, picture->height, picture->pixels);
        picture->width = picture->width > 1 ? picture->width / 2 : 1;
        picture->height = picture->height > 1 ? picture->height / 2 : 1;
    }
}

/* Each level after the one before, half its size, down to 1x1. `image` holds
 * the top level and room for the rest. Returns the level count. */
static uint32_t crosshair_mips(uint32_t *image, int side)
{
    uint32_t levels = 1;
    for (; side > 1; side /= 2, levels++) {
        picture_half(image, side, side, image + side * side);
        image += side * side;
    }
    return levels;
}

/* The side of the square a crosshair at `scale` is drawn in: the player's
 * own picture keeps its detail in it. */
static int crosshair_canvas(const Picture *picture, float scale)
{
    float wanted = (picture->width > picture->height ? picture->width : picture->height) / scale;
    int side = CROSSHAIR_CANVAS;
    while (side < wanted && side < CROSSHAIR_CANVAS_MAX) side *= 2;
    return side;
}

/* The crosshair image for `style` (k_crosshairs, 0 to 4) at `scale` of the
 * game's square, into `out` (side x side, and its mip levels: 4/3 of that);
 * 0 when there is nothing to draw it from. */
static uint32_t crosshair_image(int style, float scale, const Picture *original, int side, uint32_t *out)
{
    const int samples = 4;
    int x, y, sx, sy;
    if (!style && !original) return 0;
    for (y = 0; y < side; y++)
        for (x = 0; x < side; x++) {
            float u = (x + 0.5f) / side, v = (y + 0.5f) / side;
            int covered = 0;
            if (!style) {
                out[y * side + x] = crosshair_sample(original, 0.5f + (u - 0.5f) / scale, 0.5f + (v - 0.5f) / scale);
                continue;
            }
            for (sy = 0; sy < samples; sy++)
                for (sx = 0; sx < samples; sx++) {
                    float px = ((x + (sx + 0.5f) / samples) / side * 2 - 1) / scale;
                    float py = ((y + (sy + 0.5f) / samples) / side * 2 - 1) / scale;
                    covered += crosshair_inside(style, px, py, scale);
                }
            out[y * side + x] = covered ? (s_crosshair_colour & 0x00FFFFFFu) |
                                          (uint32_t)(covered * 255 / (samples * samples)) << 24 : 0;
        }
    return crosshair_mips(out, side);
}

/* One of them as `style` at `scale`, of the player's picture or the game's;
 * style 0 at scale 1 is theirs or the game's unchanged, without our help. */
static void override_crosshair(uint64_t hash, int style, float scale, int own, uint32_t *original, int original_side)
{
    Picture game = {original, original_side, original_side};
    const Picture *picture = s_own_pictures[own].pixels ? &s_own_pictures[own] : original ? &game : NULL;
    int side = !style && picture ? crosshair_canvas(picture, scale) : CROSSHAIR_CANVAS;
    uint32_t *image = !style && scale >= 1.0f ? NULL : (uint32_t *)malloc(((size_t)side * side * 4 / 3 + 1) * sizeof *image);
    uint32_t levels = image ? crosshair_image(style, scale, picture, side, image) : 0;
    if (levels) nv2a_gpu_set_texture_override(hash, image, side, side, levels);
    else nv2a_gpu_set_texture_override(hash, NULL, 0, 0, 0);
    free(image);
}

/* From the menu or the ini, any thread (the renderer takes it at a flip). */
static void apply_crosshair(void)
{
    float scale;
    AcquireSRWLockExclusive(&s_picture_lock);
    scale = (s_values[SET_CROSSHAIR_SIZE] + 1) / (float)COUNT(k_crosshair_sizes);
    override_crosshair(CROSSHAIR_HASH, s_values[SET_CROSSHAIR], scale, OWN_CROSSHAIR,
                       s_crosshair_loaded ? s_crosshair_original : NULL, 32);
    /* The rocket reticle keeps its look and takes the size. */
    override_crosshair(ROCKET_RETICLE_HASH, 0, scale, OWN_ROCKET, s_rocket_loaded ? s_rocket_original : NULL, 64);
    ReleaseSRWLockExclusive(&s_picture_lock);
}

/* ── Scopes in widescreen ── RECOMP_WIDE_SCOPE=0 for the stretched ones.
 * The sniper pistol's scope and the tek bow's are pictures drawn over the
 * whole screen, made for 4:3: a round view in black. A 2D draw that reaches
 * both sides of a wide screen is left spanning it (fades, the damage flash),
 * which pulled the round view into an oval. Each is drawn from a wide copy
 * instead: the game's picture at its 4:3 shape in the middle, black beside
 * it. The copy depends on the chosen aspect alone, so it is made once. */
#define SCOPE_SIDE 256   /* DXT3 */
#define SCOPE_HIGH 512   /* the copy's height, half its width; the player's own finer ones: */
#define SCOPE_HIGH_MAX 2048
static const struct { uint64_t hash; const char *path; } k_scopes[] = {
    {0x517D9416F4268B99ull, "data\\textures\\onscreengraphics\\weapons\\sniper\\osg_dl_sniperview.tgax"},
    {0xC660B80E4148D4F0ull, "data\\textures\\onscreengraphics\\weapons\\sniper\\osg_sb_tekbowview.tgax"},
};
static uint32_t *s_scopes[COUNT(k_scopes)];   /* BGRA, the top level */

static void load_scopes(const char *game_dir)
{
    Trees trees;
    int i;
    if (trees_open(&trees, game_dir))
        for (i = 0; i < COUNT(k_scopes); i++) {
            uint32_t *image = (uint32_t *)malloc(SCOPE_SIDE * SCOPE_SIDE * sizeof *image);
            if (!image || !load_crosshair_file(&trees, k_scopes[i].path, SCOPE_SIDE, image)) {
                free(image);
                continue;
            }
            s_scopes[i] = image;
        }
    trees_close(&trees);
}

static void apply_scopes(void)
{
    const char *value = getenv("RECOMP_WIDE_SCOPE");
    float wide = aspect_ratio() * 3 / 4;
    int i, x, y;
    AcquireSRWLockExclusive(&s_picture_lock);
    for (i = 0; i < COUNT(k_scopes); i++) {
        Picture game = {s_scopes[i], SCOPE_SIDE, SCOPE_SIDE};
        const Picture *picture = s_own_pictures[OWN_SCOPES + i].pixels ? &s_own_pictures[OWN_SCOPES + i] : &game;
        uint32_t *image = NULL;
        int high = SCOPE_HIGH, across;
        float half_x, half_y;   /* the outer half texels, as the clamp drew them */
        while (high < picture->height && high < SCOPE_HIGH_MAX) high *= 2;
        across = high * 2;
        if (picture->pixels && wide > 1.001f && !(value && *value == '0'))
            image = (uint32_t *)malloc((size_t)across * high * sizeof *image);
        if (!image) {
            nv2a_gpu_set_texture_override(k_scopes[i].hash, NULL, 0, 0, 0);
            continue;
        }
        half_x = 0.5f / picture->width; half_y = 0.5f / picture->height;
        for (y = 0; y < high; y++)
            for (x = 0; x < across; x++) {
                float u = 0.5f + ((x + 0.5f) / across - 0.5f) * wide, v = (y + 0.5f) / high;
                image[y * across + x] = u < 0 || u > 1 ? 0xFF000000u :
                    crosshair_sample(picture, fminf(fmaxf(u, half_x), 1 - half_x), fminf(fmaxf(v, half_y), 1 - half_y));
            }
        nv2a_gpu_set_texture_override(k_scopes[i].hash, image, across, high, 1);
        free(image);
    }
    ReleaseSRWLockExclusive(&s_picture_lock);
}

/* The player's file for one of them found, or none (texture_pack_watch). */
static const uint64_t k_own_hashes[OWN_COUNT] = {CROSSHAIR_HASH, ROCKET_RETICLE_HASH, 0x517D9416F4268B99ull, 0xC660B80E4148D4F0ull};
static void own_picture(uint64_t hash, uint32_t *pixels, uint32_t width, uint32_t height)
{
    Picture picture = {pixels, (int)width, (int)height};
    int i, before = 0;
    for (i = 0; i < OWN_COUNT && k_own_hashes[i] != hash; i++) ;
    if (i == OWN_COUNT) { free(pixels); return; }
    if (pixels) picture_within(&picture, i < OWN_SCOPES ? CROSSHAIR_CANVAS_MAX / 2 : SCOPE_HIGH_MAX);
    AcquireSRWLockExclusive(&s_picture_lock);
    before = s_own_pictures[i].pixels != NULL;
    free(s_own_pictures[i].pixels);
    s_own_pictures[i] = picture;
    ReleaseSRWLockExclusive(&s_picture_lock);
    if (!pixels && !before) return;
    if (i < OWN_SCOPES) apply_crosshair(); else apply_scopes();
}

static char s_game_dir[MAX_PATH];

static void apply_setting(int setting)
{
    switch (setting) {
    case SET_RESOLUTION: nv2a_gpu_set_render_scale(k_resolution_scales[s_values[SET_RESOLUTION]]); break;
    case SET_ASPECT: apply_aspect(); apply_scopes(); xbox_FramebufferSetWindowAspect(aspect_ratio()); break;
    case SET_CUTSCENES:
    case SET_MENUS: apply_aspect(); break;
    case SET_DISPLAY: xbox_FramebufferSetFullscreen(s_values[SET_DISPLAY]); break;
    case SET_VSYNC: xbox_SetPresentInterval(s_values[SET_VSYNC]); break;
    case SET_FRAMES: apply_frames(); break;
    case SET_ANISOTROPY: nv2a_gpu_set_anisotropy(1 << s_values[SET_ANISOTROPY]); break;
    case SET_MSAA: {  /* DLSS works single-sampled: MSAA is off while it is chosen (or RECOMP_TAA=2 asks for it) */
        const char *taa = getenv("RECOMP_TAA");
        int dlaa = s_values[SET_TAA] == 2 || (taa && atoi(taa) == 2);
        nv2a_gpu_set_msaa(1 << (dlaa ? 0 : s_values[SET_MSAA]));
        break;
    }
    case SET_FOLIAGE_AA: nv2a_gpu_set_alpha_coverage(s_values[SET_FOLIAGE_AA]); break;
    case SET_TAA: nv2a_gpu_set_taa(s_values[SET_TAA]); apply_setting(SET_MSAA); break;
    case SET_SCENE_WIDTH: nv2a_gpu_set_scene_width(s_values[SET_SCENE_WIDTH]); break;
    case SET_HEAT_HAZE: nv2a_gpu_set_heat_haze(k_haze_modes[s_values[SET_HEAT_HAZE]]); break;
    case SET_SHADOWS:   /* the rest is read as the game runs (recomp_manual.c) */
        nv2a_gpu_set_shadow_scale(s_values[SET_SHADOWS] ? 4 : 1);
        nv2a_gpu_set_shadow_mode(s_values[SET_SHADOWS]);
        break;
    case SET_LIGHTING: nv2a_gpu_set_pixel_lighting(s_values[SET_LIGHTING]);
        break;
    case SET_OCCLUSION: nv2a_gpu_set_ambient_occlusion(s_values[SET_OCCLUSION]); break;
    case SET_WATER: nv2a_gpu_set_water(s_values[SET_WATER]); break;
    case SET_ICONS: apply_icons(); break;
    case SET_TEXTURES: {               /* off and on again: the folder looked through afresh */
        char folder[MAX_PATH];
        texture_pack_use(s_game_dir, video_settings_folder(folder, sizeof folder), s_values[SET_TEXTURES]);
        break;
    }
    case SET_MOUSE_LOOK: xbox_KbmSetRawMouse(s_values[SET_MOUSE_LOOK]); s_mouse_raw = s_values[SET_MOUSE_LOOK]; break;
    case SET_DRAW_DISTANCE:           /* read each frame */
    case SET_LOD_RANGE:
    case SET_MOUSE_SPEED:
    case SET_FLIGHT_MOUSE:
    case SET_FLIGHT_SPEED:
    case SET_FLIGHT_INVERT:
    case SET_CONTROLLER_AIM:
    case SET_LADDER_FREELOOK:
    case SET_LOOK_LIMIT:             /* read each frame */
    case SET_CLUB_HOLD:
    case SET_CROSSHAIR:
    case SET_CROSSHAIR_SIZE: apply_crosshair(); break;
    case SET_FALL_DAMAGE:            /* read at each landing */
    case SET_KEEP_WEAPONS:           /* read at each level's start */
    case SET_WEAPON_WHEEL:           /* read each frame */
    case SET_SKIP_INTRO:             /* read when building the startup screens */
    case SET_RENDERER:               /* read at start-up */
    case SET_EFFECT_ORDER:           /* read each frame */
    case SET_KEEP_BODIES:
    case SET_KEEP_DECALS:
    case SET_SUBTITLES:
    case SET_DIALOGUE:               /* read each frame */
    case SET_AUDIO_OUTPUT: break;
    case SET_RESAMPLING: mcpx_apu_set_resample_quality(s_values[SET_RESAMPLING]); break;
    }
}

/* Raw mouse look: native, not through the stick. The look stick passes a
 * 0.3 deadzone, a response curve (sub_00142280: x0.25 under half
 * deflection, x0.3 under 0.9, squared above, so a jump from 0.27 to 0.81)
 * and an easing towards larger values before the game turns by it
 * (sub_00144430 yaw, sub_00144560 pitch: value x turn speed x frame time x
 * a zoom factor). Through all that a mouse felt sluggish when slow and
 * accelerated when fast. Instead each frame's counts are held here, after
 * the input mapper (sub_0002F580), and the two turn functions add them to
 * their stick value (recomp_manual.c): the view turns by the counts, at any
 * frame rate, slower when zoomed as the game makes it, within its pitch
 * limits, and by the game's Invert Look. Mouse speed steps by 1.4x. */

static void menu_pointer(void);
static void controls_frame(void);
static void menu_scroll(void);
static void saves_frame(void);
static uint32_t s_line_frame;          /* "Text that fits its row" */

static float s_mouse_turn[2];          /* yaw, pitch: stick units x seconds, not yet used */
static float s_mouse_steer[2];         /* flight: right, up, the same units */
static float s_wheel_mouse[2];         /* the weapon wheel's pointer: right, up, at most 1 from rest */
static DWORD s_wheel_until;            /* the wheel has the mouse until then */
static int s_wheel_open;

/* Each frame the wheel is open: where the mouse has its pointer (right, up).
 * Called with 0 when it closes. */
#define WHEEL_MOUSE_REACH 160.0f       /* mouse counts from the middle to the edge */
void video_settings_wheel_mouse(int open, float *x, float *y)
{
    if (!open || !s_wheel_open) s_wheel_mouse[0] = s_wheel_mouse[1] = 0;
    s_wheel_open = open;
    s_wheel_until = GetTickCount() + 300;
    *x = s_wheel_mouse[0];
    *y = s_wheel_mouse[1];
}

void video_settings_mouse_look(void)
{
    static DWORD last_frame;
    double gain;
    int dx = 0, dy = 0, step, speed, flying, stale;
    DWORD now = GetTickCount();
    /* After a pause in play (a level or save loading, a cutscene's hold) the
     * mouse's movement since is not a turn: nothing took it while the game
     * was away, and the first frame back turned the view by all of it -- a
     * loaded game began looking at the floor or a wall. */
    stale = now - last_frame > 250;
    last_frame = now;
    controls_frame();
    s_line_frame++;
    menu_scroll();
    saves_frame();
    menu_pointer();
    /* Raw look works through the on-foot turn functions (Mouse look raw), and
     * on the pteranodon through its flight (Flight mouse on: video_settings_
     * take_mouse_steer). When neither has run for a moment while playing --
     * a vehicle, a turret: control the game steers some other way -- the
     * mouse drives the right stick instead, as Mouse look "stick" does, until
     * one runs again. */
    flying = s_values[SET_FLIGHT_MOUSE] && !s_in_menu && GetTickCount() - s_flight_seen < 300;
    {
        int on_foot = s_values[SET_MOUSE_LOOK] == 1 && (s_in_menu || GetTickCount() - s_turn_seen < 300);
        int raw = on_foot || flying;
        if (raw != s_mouse_raw) {
            if (raw) stale = 1;              /* what moved while the stick had the mouse */
            s_mouse_raw = raw;
            xbox_KbmSetRawMouse(raw);
        }
        if (!on_foot) s_mouse_turn[0] = s_mouse_turn[1] = 0;
        if (!flying) s_mouse_steer[0] = s_mouse_steer[1] = 0;
        if (!raw) return;
    }
    xbox_FramebufferMouseDelta(&dx, &dy);
    if (stale) {
        s_mouse_turn[0] = s_mouse_turn[1] = 0;
        s_mouse_steer[0] = s_mouse_steer[1] = 0;
        return;
    }
    if (s_in_menu) {
        s_mouse_turn[0] = s_mouse_turn[1] = 0;
        return;
    }
    /* The weapon wheel open: the mouse moves its pointer, not the view. */
    if (s_wheel_open && (int32_t)(GetTickCount() - s_wheel_until) < 0) {
        float length;
        s_wheel_mouse[0] += (float)dx / WHEEL_MOUSE_REACH;
        s_wheel_mouse[1] -= (float)dy / WHEEL_MOUSE_REACH;
        length = sqrtf(s_wheel_mouse[0] * s_wheel_mouse[0] + s_wheel_mouse[1] * s_wheel_mouse[1]);
        if (length > 1.0f) { s_wheel_mouse[0] /= length; s_wheel_mouse[1] /= length; }
        s_mouse_turn[0] = s_mouse_turn[1] = 0;
        s_mouse_steer[0] = s_mouse_steer[1] = 0;
        return;
    }
    /* Each step of Mouse speed (Flight speed flying) 1.4 times the last. */
    speed = s_values[flying ? SET_FLIGHT_SPEED : SET_MOUSE_SPEED];
    for (gain = flying ? 0.002 : 0.0002, step = 4; step < speed; step++) gain *= 1.4;
    for (step = 4; step > speed; step--) gain /= 1.4;
    if (flying) {
        /* Flying: right and up (the mouse up the screen climbs; down with
         * Flight invert), in stick deflection: at Flight speed 5, 500 counts
         * push it all the way. */
        s_mouse_steer[0] += (float)(dx * gain);
        s_mouse_steer[1] += (float)(s_values[SET_FLIGHT_INVERT] ? dy * gain : -dy * gain);
        return;
    }
    /* Down the screen as the pad's down (Invert Look flips both); pitch
     * doubled, as the game turns pitch at half its yaw speed, so a count
     * turns the view as far up as across. */
    s_mouse_turn[0] += (float)(dx * gain);
    s_mouse_turn[1] += (float)(dy * gain * 2);
}

/* The pteranodon's flight asks each frame (recomp_manual.c, sub_001424B0):
 * axis 0 right, 1 up, in stick deflection (0 with Flight mouse off). */
float video_settings_take_mouse_steer(int axis)
{
    float steer = s_mouse_steer[axis & 1];
    s_flight_seen = GetTickCount();
    s_mouse_steer[axis & 1] = 0;
    return steer;
}

int video_settings_modern_aim(void)
{
    return s_values[SET_CONTROLLER_AIM] != 0;
}

/* Ladder freelook: the look stick turns the view on ladders and it stays
 * (recomp_manual.c, sub_001435C0). */
int video_settings_ladder_freelook(void)
{
    return s_values[SET_LADDER_FREELOOK] != 0;
}

/* Look limit: the view's pitch limit in degrees, either way -- the game's 70
 * (its [0x221420]) or, extended, 85: short of straight up or down, where
 * the view would turn over. */
float video_settings_look_limit(void)
{
    return s_values[SET_LOOK_LIMIT] ? 85.0f : 70.0f;
}

/* LOD range: 1, 2 or 4 times the game's level-of-detail distances, or
 * "max": the detailed models at any distance. */
float video_settings_lod_factor(void)
{
    static const float factors[] = {1.0f, 2.0f, 4.0f, 1.0e6f};
    return factors[s_values[SET_LOD_RANGE]];
}

/* Effect order: 1 fixed, 0 the original. */
int video_settings_effect_order(void)
{
    return s_values[SET_EFFECT_ORDER];
}

/* Audio output: XA2_OUTPUT_AUTO, _STEREO, _SURROUND, _7_1 or _MONO. */
int video_settings_audio_output(void)
{
    return s_values[SET_AUDIO_OUTPUT];
}

/* Club hold: 1 when a hold goes straight to the charged strike. */
int video_settings_club_charge(void)
{
    return s_values[SET_CLUB_HOLD] != 0;
}

float video_settings_take_mouse_turn(int axis)
{
    s_turn_seen = GetTickCount();
    float turn = s_mouse_turn[axis & 1];
    s_mouse_turn[axis & 1] = 0;
    return turn;
}

/* Draw distance: how much further than the game's own distances (A_NDD
 * where an actor starts to fade, A_MDD where it is gone: grass and plants
 * have 15 to 25) actors with one are drawn. */
/* Keep decals: blood splats, bullet holes, scorch marks and gibs last a
 * minute, or ten, instead of the game's 3 to 20 seconds
 * (recomp_manual.c, sub_000B0110). Not in the flying levels (the
 * pod-02/09/13/17 "flight" chapters): there what is shot down falls out of
 * sight, and its gibs, kept, only crowd the particles the fighting needs.
 *
 * Keep bodies: the dead stay where they fell (bodies.c). The game still
 * removes the enemy itself on time, as much of it waits for that -- the
 * stealth level's alarms, generators that open doors once their spawns are
 * gone. (An earlier option held the enemy, which softlocked it.) Not in the
 * flying levels either. */
static int s_flying_level;
/* Indoors (the base interiors of pod 06, Sleg City's pods 10-12): a room
 * under a roof is all in shadow, so the shadow map's edge beside the player
 * shows there (recomp_manual.c, sub_0001FD20), and the shadow reaches 32
 * units around the player, not 12. Pod 05, the infiltration, is outdoors
 * but has walkways above the ground, so where the level's surfaces are not
 * known shadow spill below them fades there too (nv2a_gpu_set_shadow_indoor:
 * the balcony fade) while the reach stays outdoor. */
static int s_indoor_level;
static int s_shadow_indoor;
static char s_level_name[64];           /* pod01_01_ttjungle; saved with a quick save */

const char *video_settings_level_name(void)
{
    return s_level_name;
}

void video_settings_level(const char *path)
{
    char lower[160], *name, *dot;
    size_t n;
    for (n = 0; n + 1 < sizeof lower && path[n]; n++)
        lower[n] = (char)(path[n] >= 'A' && path[n] <= 'Z' ? path[n] + 32 : path[n]);
    lower[n] = 0;
    name = strrchr(lower, '\\');
    snprintf(s_level_name, sizeof s_level_name, "%s", name ? name + 1 : lower);
    if ((dot = strrchr(s_level_name, '.')) != NULL) *dot = 0;
    s_flying_level = strstr(lower, "-flight") != NULL;
    s_indoor_level = strstr(lower, "\\pod-06-") || strstr(lower, "-s-city-");
    s_shadow_indoor = s_indoor_level || strstr(lower, "\\pod-05-") != NULL;
    nv2a_gpu_set_shadow_indoor(s_shadow_indoor);
    if (s_indoor_level) fprintf(stderr, "[VIDEO] indoor level: shadows reach further around the player\n");
}

int video_settings_indoor_level(void)
{
    return s_indoor_level;
}

/* Enhanced uses the expanded shadow map and caster range (recomp_manual.c,
 * the toolkit) and ends shadows at the level's surfaces (shadow_level.c): a 2048 map instead of the game's 512, drawn
 * four times finer again on the GPU, exact depth, four times the reach, a
 * wider area around the player, models out of view casting, high ambient
 * birds not. Original: the game's own shadows, none of them. */
int video_settings_enhanced_shadows(void)
{
    return s_values[SET_SHADOWS] != 0;
}


int video_settings_keep_decals(void)
{
    return s_flying_level ? 0 : s_values[SET_KEEP_DECALS];
}

int video_settings_keep_bodies(void)
{
    static int forced = -2;     /* RECOMP_KEEP_BODIES=0 or 1 */
    if (forced == -2) forced = getenv("RECOMP_KEEP_BODIES") ? atoi(getenv("RECOMP_KEEP_BODIES")) : -1;
    return (forced >= 0 ? forced : s_values[SET_KEEP_BODIES]) && !s_flying_level;
}

/* Keep weapons: the weapons you own stay yours from level to level
 * (recomp_manual.c, sub_00160BC0). Not in the flying levels. */
int video_settings_keep_weapons(void)
{
    return s_values[SET_KEEP_WEAPONS] != 0 && !s_flying_level;
}

/* The weapon wheel (recomp_manual.c). Offered: turned on, its letters read,
 * and the game in play on foot -- no menu, cutscene, loading or flying level.
 * (s_pause_menu is no sign of a menu: it stays set in play after one.) */
int video_settings_weapon_wheel(void)
{
    return s_values[SET_WEAPON_WHEEL] && s_wheel_font && !s_in_menu && !s_front_end && !s_cinema &&
           !s_loading && !s_flying_level;
}

/* Subtitles: 0 none, 1 the story's lines, 2 the soldiers' calls too. They are
 * in the weapon wheel's letters. */
int video_settings_subtitles(void)
{
    return s_wheel_font ? s_values[SET_SUBTITLES] : 0;
}

/* Dialogue: 0 the console's. */
int video_settings_centre_dialogue(void) { return s_values[SET_DIALOGUE]; }

/* The game itself is on the screen, a cutscene included: no menu, no loading. */
int video_settings_playing(void)
{
    return !s_in_menu && !s_front_end && !s_loading;
}

int video_settings_in_cutscene(void)
{
    return s_cinema;
}

int video_settings_loading_level(void)
{
    return s_loading;
}

/* Fall damage: 0 the game's, 1 half, 2 none. */
int video_settings_fall_damage(void)
{
    return s_values[SET_FALL_DAMAGE];
}

float video_settings_draw_distance(void)
{
    return (float)(1 << s_values[SET_DRAW_DISTANCE]);
}

/* RECOMP_PREPARE_LEVEL=0: nothing of a level made ahead of its first frame. */
int prepare_levels(void)
{
    static int on = -1;
    if (on < 0) {
        const char *value = getenv("RECOMP_PREPARE_LEVEL");
        on = !(value && *value == '0');
    }
    return on;
}

/* Called after apply_aspect: DLAA comes back on with the frame's new shape. */
static void apply_dlaa_scene(void)
{
    /* The front end and loading transitions use TAA when DLAA is selected.
     * Creating/evaluating DLAA on the animated title scene can hang the GPU. */
    nv2a_gpu_allow_dlaa(!s_front_end && !s_loading && !s_cinema);
}

void video_settings_screen(int front_end, int pause_menu)
{
    s_pause_menu = pause_menu;
    if (front_end == s_front_end) return;      /* the pause menu's: a cutscene paused goes on after it */
    s_front_end = front_end;
    s_cinema = 0;      /* a level left mid-cutscene */
    apply_aspect();
    apply_dlaa_scene();
    apply_frames();
}

void video_settings_cinema(int on)
{
    if (on == s_cinema) return;
    s_cinema = on;
    fprintf(stderr, "[VIDEO] cutscene %s\n", !on ? "ends" : s_values[SET_CUTSCENES] ? "begins: wide" : "begins: 4:3");
    apply_aspect();
    apply_dlaa_scene();
}

void video_settings_loading(int on)
{
    if (on) s_cinema = 0;      /* a level left mid-cutscene for another */
    if (on == s_loading) return;
    s_loading = on;
    fprintf(stderr, "[VIDEO] level %s\n", on ? "loading: 4:3" : "begins");
    apply_aspect();
    apply_dlaa_scene();
    /* The level's own shape: what its first frame needs, made meanwhile. */
    nv2a_gpu_prepare_scene(on && prepare_levels() ? aspect_ratio() * 3 / 4 : 0.0f);
}

/* ── Menu pointer ─────────────────────────────────────────────────
 *
 * The PC release's menus take the mouse: an arrow over the window, the entry
 * under it focused, a click choosing it. Here, in any menu (FE Flag not 0):
 *
 *   - the toolkit lets the mouse go and shows the PC's cursor.dds
 *     (xbox_FramebufferSetMenuPointer, xbox_FramebufferSetCursorImage) once
 *     the mouse moves; when the keys or a pad move the focus it hides again;
 *   - moving over an entry focuses it as the menu's up and down do: the
 *     controller handed from the old entry to the new, then the screen's own
 *     SetFocus (set_focus);
 *   - a left click chooses it (A), or presses a visible Select/Back prompt;
 *     on an option row (a SelectionMenuWidget,
 *     changed with left and right) it steps the value on (right), a right
 *     click back (left). A right click elsewhere is Back (B, or Start on the
 *     pause menu's first screen, as Escape is), and the wheel steps an option
 *     row's value under the pointer or else moves up and down.
 *
 * The screen is the loader's this (sub_00054A60). Its actors are a tree from
 * +0x9C (next_actor); the focus is at +0x198. An entry is a widget (its
 * class, the type its vtable's first function returns -- mov eax, type; ret
 * -- is 0x242778 or derives from it: a type's first word is its parent) that
 * can take the focus (+0x244 bit 0, which the menu's up and down also ask),
 * and its rectangle on the 640x480 screen is at +0x2C4 (x, y, width,
 * height). Option rows are told by the screen's .ati: a SelectionMenuWidget
 * with no A button link. */
extern __declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp;
extern void sub_000544D0(void);
extern void xbox_FramebufferSetMenuPointer(int on);
extern int xbox_FramebufferPointer(int *x, int *y, int *width, int *height);
extern void xbox_FramebufferSetCursorImage(const uint32_t *bgra, int width, int height, int hot_x, int hot_y);
extern float nv2a_gpu_presented_aspect(void);
extern int xbox_FramebufferMouseClicks(int which);
extern void xbox_FramebufferHidePointer(void);
extern void xbox_KbmPulse(const char *target, int ms);
extern int xbox_KbmMenuWheel(void);

#define WIDGET_TYPE 0x242778u
#define PRESS_MS    70        /* a pad button held this long, then as long up */

static volatile uint32_t s_menu_screen;     /* the screen's object; 0 in a level */
static volatile uint32_t s_menu_screens;    /* screens entered: the object is reused */
static enum { SCROLL_NONE, SCROLL_VIDEO, SCROLL_CONTROLS } s_scroll_page;
typedef struct MenuPrompt { uint32_t icon, label; } MenuPrompt;
static MenuPrompt s_prompt_hover;
static enum { TIDY_NONE, TIDY_ENTRIES, TIDY_ROWS, TIDY_BUTTONS } s_tidy;   /* an Options page: "Text that fits its row" */
/* Its option rows: each shows and steps a history item (its value widget's
 * A_HIF/A_HII), kept to 0..max by a "> max" link (COMP 4); max 0 if none. */
typedef struct OptionRow {
    char name[32], file[40];
    int item, max;
} OptionRow;
static OptionRow s_option_rows[64];
static int s_option_row_count;

/* A file of the game's data, patch0.tre's copy first. */
static int archive_read(const char *path, Buffer *out)
{
    static Trees trees;
    static int opened;
    char patch[MAX_PATH];
    uint32_t count, index, record[4], key = tree_key(path);
    FILE *file;
    snprintf(patch, sizeof patch, "%s" HOST_SEP "patch0.tre", s_game_dir);
    if ((file = fopen(patch, "rb")) != NULL) {
        if (fread(&count, 4, 1, file) == 1 && count < 4096)
            for (index = 0; index < count && fread(record, 16, 1, file) == 1; index++) {
                if (record[2] != key) continue;
                out->size = 0;
                buffer_put(out, "", 0);
                if (out->capacity < record[1]) {
                    out->data = (uint8_t *)realloc(out->data, record[1]);
                    out->capacity = record[1];
                }
                if (!fseek(file, (long)record[0], SEEK_SET) && fread(out->data, 1, record[1], file) == record[1]) {
                    out->size = record[1];
                    fclose(file);
                    return 1;
                }
                break;
            }
        fclose(file);
    }
    if (!opened) opened = trees_open(&trees, s_game_dir) ? 1 : -1;
    return opened > 0 && trees_read(&trees, path, out);
}

static int has_a_button_link(const Node *actor)
{
    uint32_t i;
    for (i = 0; i < actor->count; i++) {
        const Node *cause = child(actor->children[i], "CAUSE"), *any = child(cause, "ANY");
        if (!strcmp(actor->children[i]->name, "LINK") && cause && is_event(cause, "CoBu") &&
                any && any->value_size && (any->value[0] & 0x40))
            return 1;
    }
    return 0;
}

/* Which history item a row steps and how far: its links name its value
 * widget (the setup's Finger), whose A_HIF/A_HII are the item; a "> max"
 * link on the screen keeps it in range. */
static void option_row_value(const Node *screen, const Node *row, OptionRow *out)
{
    char target[64];
    const Node *value = NULL, *vars, *file;
    uint32_t i, j;
    out->file[0] = 0;
    out->item = out->max = 0;
    for (i = 0; i < row->count && !value; i++) {
        const Node *events = child(row->children[i], "EVENTS");
        for (j = 0; events && j < events->count && !value; j++)
            if (target_of(events->children[j], target, sizeof target)) value = actor_named(screen, target, NULL);
    }
    vars = value ? child(value, "ACTOR_VARIABLES") : NULL;
    file = child(vars, "A_HIF");
    if (!file || file->value_size < 2 || byte_of(child(vars, "A_HII")) <= 0) return;
    out->item = byte_of(child(vars, "A_HII"));
    {
        const char *text = (const char *)file->value, *slash = strrchr(text, '\\');
        snprintf(out->file, sizeof out->file, "%s", slash ? slash + 1 : text);
    }
    for (i = 0; i < screen->count; i++) {
        const Node *actor = screen->children[i];
        for (j = 0; j < actor->count; j++) {
            const Node *cause = child(actor->children[j], "CAUSE");
            if (strcmp(actor->children[j]->name, "LINK") || !cause || !is_event(cause, "History") ||
                    byte_of(child(cause, "COMP")) != 4 || byte_of(child(cause, "ITM")) != out->item ||
                    !child(cause, "HSTF") || child(cause, "HSTF")->value_size != file->value_size ||
                    _strnicmp((const char *)child(cause, "HSTF")->value, (const char *)file->value, file->value_size))
                continue;
            out->max = byte_of(child(cause, "VAL"));
        }
    }
}

/* The screen's option rows, from its .ati (`name` is its .atr). */
static void find_option_rows(const char *name)
{
    static const char kind[] = "selectionmenuwidget.atr";
    char path[MAX_PATH], *dot;
    Buffer file = {0};
    Node *screen;
    uint32_t i;
    s_option_row_count = 0;
    if (!_strnicmp(name, "d:\\", 3)) name += 3;
    snprintf(path, sizeof path, "%s", name);
    if (!(dot = strrchr(path, '.')) || _stricmp(dot, ".atr")) return;
    dot[3] = 'i';
    if (!archive_read(path, &file) || !(screen = screen_load(&file))) {
        free(file.data);
        return;
    }
    for (i = 0; i < screen->count && s_option_row_count < COUNT(s_option_rows); i++) {
        const Node *actor = screen->children[i], *actor_name = child(actor, "NAME");
        size_t n = actor->value_size, k = sizeof kind - 1;
        if (!actor_name || !actor_name->value_size || n < k || _strnicmp((const char *)actor->value + n - k, kind, k) ||
                has_a_button_link(actor))
            continue;
        snprintf(s_option_rows[s_option_row_count].name, sizeof s_option_rows[0].name, "%.*s",
                 (int)actor_name->value_size - 1, (const char *)actor_name->value);
        option_row_value(screen, actor, &s_option_rows[s_option_row_count++]);
    }
    node_free(screen);
    free(file.data);
}

static int s_saves_page;            /* SAVE_PAGE_...: the pause menu's Save or Load is up */
static int s_saves_held;            /* A was down when it came up, or has chosen already */
static int s_leave;                 /* the way back to play: 1 the page to close, 2 the pause menu */
static DWORD s_leave_next;
static int s_new_game;              /* the last screen was New Game */

/* A menu waits for the player: its screen has a focus (a movie's has none). */
int video_settings_menu_open(void)
{
    uint32_t screen = s_menu_screen, focus = 0;
    if (!s_in_menu || s_loading || !screen) return 0;
    guest_read(screen + 0x198u, &focus);
    return focus != 0;
}

void video_settings_menu_screen(uint32_t screen, const char *name)
{
    char lower[160], *page, *extension;
    size_t n;
    for (n = 0; n + 1 < sizeof lower && name[n]; n++) lower[n] = (char)tolower((unsigned char)name[n]);
    lower[n] = 0;
    s_scroll_page = SCROLL_NONE;
    s_tidy = TIDY_NONE;
    s_prompt_hover = (MenuPrompt){0};
    s_pad_page = strstr(lower, "\\controlsetup.") != NULL;
    s_saves_page = strstr(lower, "\\ingamesavelist.") ? SAVE_PAGE_SAVE : strstr(lower, "\\ingameloadlist.") ? SAVE_PAGE_LOAD : SAVE_PAGE_NONE;
    s_saves_held = 1;
    quick_save_page(s_saves_page);
    /* New Game, then the game's start with no other menu between. */
    if (strstr(lower, "\\gamestart.") && s_new_game) quick_save_new_game();
    s_new_game = strstr(lower, "\\newgame.") != NULL;
    if (!strstr(lower, "\\screens\\")) {
        s_menu_screen = 0;
        return;
    }
    find_option_rows(name);
    page = strrchr(lower, '\\') + 1;
    extension = strrchr(page, '.');
    if (extension) *extension = 0;
    if (!strcmp(page, "options") || !strcmp(page, "ingameoptionsmenu")) s_tidy = TIDY_ENTRIES;
    else if (!strcmp(page, "controlsetup")) s_tidy = TIDY_BUTTONS;
    else if (strstr(page, "gameoptions") || !strcmp(page, "ingameoptions") || strstr(page, "soundvideo") ||
             strstr(page, "videooptions") || strstr(page, "pccontrols") || strstr(page, "pcsettings") || strstr(page, "controladvanced") || strstr(page, "controlsetup") || s_saves_page) s_tidy = TIDY_ROWS;
    for (n = 0; n < MENU_COUNT; n++) {
        if (!_stricmp(page, k_menus[n].page)) s_scroll_page = SCROLL_VIDEO;
        if (!_stricmp(page, k_menus[n].controls)) s_scroll_page = SCROLL_CONTROLS;
    }
    s_menu_screen = screen;
    s_menu_screens++;
    fprintf(stderr, "[MENU] screen %08X, %d option rows\n", screen, s_option_row_count);
}

static int guest_float(uint32_t va, float *value)
{
    uint32_t bits;
    if (!guest_read(va, &bits)) return 0;
    memcpy(value, &bits, 4);
    return 1;
}

static int is_widget(uint32_t actor)
{
    static uint32_t known[32], verdict[32];
    uint32_t vtable, function, word, type, depth;
    int slot;
    if (!guest_read(actor, &vtable)) return 0;
    for (slot = 0; slot < 32 && known[slot]; slot++)
        if (known[slot] == vtable) return (int)verdict[slot];
    /* The class: its first virtual is mov eax, type (B8 imm32); ret (C3). */
    if (!guest_read(vtable, &function) || !guest_read(function, &word) || (word & 0xFF) != 0xB8 ||
            !guest_read(function + 4, &type) || ((type >> 8) & 0xFF) != 0xC3) return 0;
    guest_read(function + 1, &type);
    for (depth = 0; depth < 16 && type && type != WIDGET_TYPE; depth++)
        if (!guest_read(type, &type)) type = 0;
    if (slot < 32) { known[slot] = vtable; verdict[slot] = type == WIDGET_TYPE; }
    return type == WIDGET_TYPE;
}

/* The icons and captions are separate non-focusable widgets. Keep them off
 * the navigation list and use their actual positions, including translations. */
static void collect_prompt(uint32_t actor, MenuPrompt prompts[2])
{
    uint32_t name_ptr, visible, color;
    char name[24];
    if (!guest_read(actor + 0x1E, &visible) || !(visible & 255u) ||
            !guest_read(actor + 0x2E4, &color) || !(color >> 24) ||
            !guest_read(actor + 0x5C, &name_ptr) || !name_ptr) return;
#ifdef _WIN32
    __try {
        snprintf(name, sizeof name, "%s", (const char *)((uintptr_t)name_ptr + g_xbox_mem_offset));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
#else
    if (!vs_guest_string(name, sizeof name, name_ptr)) return;
#endif
    if (!_stricmp(name, "AButton")) prompts[0].icon = actor;
    else if (!_stricmp(name, "BButton")) prompts[1].icon = actor;
    else if (!_stricmp(name, "TextSelect")) prompts[0].label = actor;
    else if (!_stricmp(name, "TextBack") || !_stricmp(name, "TextCancel")) prompts[1].label = actor;
}

static int widget_box(uint32_t actor, float box[4])
{
    return actor && guest_float(actor + 0x2C4, &box[0]) && guest_float(actor + 0x2C8, &box[1]) &&
           guest_float(actor + 0x2CC, &box[2]) && guest_float(actor + 0x2D0, &box[3]) &&
           box[2] > 0 && box[3] > 0 && box[2] < 2000 && box[3] < 2000;
}

static int prompt_contains(MenuPrompt prompt, float x, float y)
{
    float icon[4], label[4];
    if (!widget_box(prompt.icon, icon)) return 0;
    float left = icon[0], top = icon[1], right = left + icon[2], bottom = top + icon[3];
    if (widget_box(prompt.label, label)) {
        left = fminf(left, label[0]);
        top = fminf(top, label[1]);
        right = fmaxf(right, label[0] + label[2]);
        bottom = fmaxf(bottom, label[1] + label[3]);
    }
    return x >= left - 5 && x <= right + 5 && y >= top - 5 && y <= bottom + 5;
}

/* ── Text that fits its row (the Options pages) ─────────────────────
 *
 * The game draws a widget's text at its font's size times the widget's scales
 * (+0x2D8 across, +0x2DC down) in its rectangle, about the middle, from the
 * left or to the right (+0x250: 1, 2, 3; down from the top or up from the
 * bottom, +0x254: 1, 3), however long it is: the .ati's SCALE is only the
 * rectangle. So the rows ran together, and in the longer languages an entry
 * left the panel, a label met its value and "back" lay on its button. On
 * these pages the text is smaller, and each line is measured as it is drawn,
 * with the game's own widths: one with less room than it needs is drawn
 * narrower, and past NARROWEST smaller altogether. What stands beside it is
 * known from the frame before. */
#define LINE_GAP    16.0f    /* pixels of 640 between a label and its value */
#define NARROWEST   0.82f    /* a line this much narrower gets lower too */
#define CAPITALS    20.0f    /* the letters' height at the font's own size */
#define PANEL_LEFT  166.0f
#define PANEL_RIGHT 476.0f
typedef struct MenuLine {
    uint32_t actor, frame;
    float x, y, width, height;     /* its rectangle */
    float text, size;              /* the text's width at the font's size, and the size it is to have */
    int align;
    char name[32];
} MenuLine;
static MenuLine s_lines[96];
static int s_line_count;
static uint32_t s_line_screens;
extern void sub_0004C3E0(void);        /* a widget's text */
static uint32_t guest_call(void (*function)(void), uint32_t self, int count, const uint32_t *arguments);

static int widget_name(uint32_t actor, char *name, size_t size)
{
    uint32_t text;
    if (!guest_read(actor + 0x5C, &text) || text < 0x10000u) return 0;
#ifdef _WIN32
    __try {
        snprintf(name, size, "%s", (const char *)((uintptr_t)text + g_xbox_mem_offset));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return 1;
#else
    return vs_guest_string(name, size, text);
#endif
}

/* The width of `widget`'s text in its font's own pixels, as sub_0002C970
 * adds it up: 8 bytes a character at the font's +0x14, its width first; the
 * highest character at +0xC. */
static float widget_text_width(uint32_t widget, char *text, size_t size)
{
    uint32_t engine, fonts, list, font, index, glyphs, highest, string = guest_call(sub_0004C3E0, widget, 0, NULL), i;
    float width = 0, wide;
    if (string < 0x10000u || !guest_read(0x00250A84u, &engine) || !guest_read(engine + 0x74u, &fonts) ||
            !guest_read(fonts, &list) || !guest_read(widget + 0x2E0u, &index) || index > 32u) return 0;
    if (!guest_read(list + 4u * index, &font) || !font) guest_read(list + 4u, &font);
    if (!font || !guest_read(font + 0x14u, &glyphs) || !guest_read(font + 0xCu, &highest)) return 0;
    for (i = 0; i + 1 < size; i++) {
        uint32_t word, letter;
        if (!guest_read((string + i) & ~3u, &word)) break;
        letter = word >> (8u * ((string + i) & 3u)) & 0xFFu;
        if (!letter) break;
        text[i] = (char)letter;
        if (guest_float(glyphs + 8u * (letter <= highest ? letter : '?'), &wide)) width += wide;
    }
    text[i] = 0;
    return width;
}

static const MenuLine *line_named(const char *name)
{
    int i;
    for (i = 0; i < s_line_count; i++)
        if (s_line_frame - s_lines[i].frame <= 2u && !_stricmp(s_lines[i].name, name)) return &s_lines[i];
    return NULL;
}

/* The other half of a row: a label's value or a value's label. */
static const MenuLine *line_beside(const MenuLine *line)
{
    int i;
    for (i = 0; i < s_line_count; i++) {
        const MenuLine *other = &s_lines[i];
        if (s_line_frame - other->frame <= 2u && other->align == 5 - line->align && (line->align == 2 || line->align == 3) &&
                fabsf(other->y - line->y) < 6.0f && (line->align == 2 ? line : other)->width > 200.0f)
            return other;
    }
    return NULL;
}

/* The size a line is to have, of its font's own. */
static float line_size(const char *name, int font, int beside)
{
    if (!_stricmp(name, "title") || !_stricmp(name, "control setup")) return 0.90f;
    if (!_stricmp(name, "soundoptions")) return 0.75f;         /* all capitals */
    if (!_strnicmp(name, "crosshairs", 10)) return 0.66f;      /* Style and Size, under Crosshair */
    if (s_tidy == TIDY_BUTTONS) return font == 4 ? 0.80f : 0.90f;
    if (font != 4) return 0.84f;
    return beside ? 0.74f : 0.80f;
}

/* How much smaller again it must be to fit where it is. */
static float line_fit(const MenuLine *line, const MenuLine *beside)
{
    float left = s_tidy == TIDY_BUTTONS ? 10.0f : PANEL_LEFT, right = 640.0f - left, need = line->text * line->size, room, middle;
    if (need <= 0) return 1;
    if (beside) {
        const MenuLine *label = line->align == 2 ? line : beside, *value = line->align == 2 ? beside : line;
        room = value->x + value->width - label->x - LINE_GAP;
        need += beside->text * beside->size;
    } else if (line->align == 1) {
        if (s_tidy == TIDY_BUTTONS && !_stricmp(line->name, "control setup")) right = 306;     /* the four pads beside it */
        if (!_stricmp(line->name, "TypeWidget")) { left = 270; right = 376; }      /* between the pad's handles */
        if (!_stricmp(line->name, "WhiteWidget") || !_stricmp(line->name, "BlackWidget")) { left = 268; right = 412; }
        middle = line->x + line->width / 2;
        room = 2 * fminf(middle - left, right - middle);
    } else if (s_tidy == TIDY_BUTTONS && line->width > 130 && line->width < 150) room = line->width;    /* a button's, on its rule */
    else room = line->align == 3 ? line->x + line->width - left : right - line->x;
    return room < need && room > 0 ? room / need : 1;
}

/* "back"'s button, just left of the word however long it is. */
static float back_button_x(const MenuLine *back, float width)
{
    return back->x + back->width - back->text * back->size * line_fit(back, NULL) - 5.0f - width;
}

static void put_float(uint32_t va, float value)
{
    memcpy((void *)((uintptr_t)va + g_xbox_mem_offset), &value, 4);
}

/* Before a widget is drawn: its scales and place for the call, and what
 * was there in `saved`; the letters of a row small ones, as the English rows'
 * (which the font shows as capitals of one size), and theirs in `letters`. */
static const uint16_t k_line_fields[] = {0x2C4, 0x2C8, 0x2D0, 0x2D8, 0x2DC};
static uint32_t line_begin(uint32_t widget, uint32_t saved[5], char *letters, size_t size)
{
    MenuLine line = {0}, *slot = NULL;
    const MenuLine *beside, *back;
    char text[96];
    uint32_t align, down, font, string = 0;
    float scale[2], squeeze, size_x, size_y, fit;
    int i;
    letters[0] = 0;
    for (i = 0; i < COUNT(k_line_fields); i++) if (!guest_read(widget + k_line_fields[i], &saved[i])) return 0;
    if (!widget_name(widget, line.name, sizeof line.name) || !guest_float(widget + 0x2C4, &line.x) ||
            !guest_float(widget + 0x2C8, &line.y) || !guest_float(widget + 0x2CC, &line.width) ||
            !guest_float(widget + 0x2D0, &line.height) || !guest_float(widget + 0x2D8, &scale[0]) ||
            !guest_float(widget + 0x2DC, &scale[1]) || !guest_float(widget + 0x298, &squeeze) ||
            !guest_read(widget + 0x250, &align) || !guest_read(widget + 0x254, &down) || !guest_read(widget + 0x2E0, &font))
        return 0;
    if (s_line_screens != s_menu_screens) { s_line_screens = s_menu_screens; s_line_count = 0; }

    if (!_stricmp(line.name, "BigHighlightBar") && s_tidy == TIDY_ROWS) {       /* one row high */
        put_float(widget + 0x2C8, line.y + line.height * 0.16f);
        put_float(widget + 0x2D0, line.height * 0.68f);
        return 1;
    }
    if (!_stricmp(line.name, "BButton") && (back = line_named("TextBack")) != NULL &&
            fabsf(line.y + line.height / 2 - back->y - back->height / 2) < 15.0f) {
        put_float(widget + 0x2C4, back_button_x(back, line.width));
        return 1;
    }
    line.text = widget_text_width(widget, text, sizeof text) * squeeze * scale[0];
    if (!text[0] || text[0] == ' ' || strchr(text, '\n') || line.text <= 0) return 1;
    line.actor = widget;
    line.frame = s_line_frame;
    line.align = (int)align;
    beside = line_beside(&line);
    line.size = line_size(line.name, (int)font, beside != NULL);
    for (i = 0; i < s_line_count && !slot; i++) if (s_lines[i].actor == widget) slot = &s_lines[i];
    if (!slot && s_line_count < COUNT(s_lines)) slot = &s_lines[s_line_count++];
    if (slot) *slot = line;

    fit = line_fit(&line, beside);
    if (!_stricmp(line.name, "restartnote") && (back = line_named("TextBack")) != NULL) {   /* up to back's button */
        const float right = back_button_x(back, 20) - 8;
        line.x = right - line.width;
        put_float(widget + 0x2C4, line.x);
        fit = fminf(1, (right - PANEL_LEFT) / (line.text * line.size));
    }
    size_x = line.size * fit;
    size_y = line.size * (fit < NARROWEST ? fit / NARROWEST : 1);
    put_float(widget + 0x2D8, scale[0] * size_x);
    put_float(widget + 0x2DC, scale[1] * size_y);
    /* About the same middle: the text stands on the rectangle's bottom or hangs from its top. */
    if (down == 1 || down == 3) put_float(widget + 0x2C8, line.y + (1 - size_y) * CAPITALS / 2 * (down == 3 ? -1 : 1));
    if (beside && font == 4) {
        string = guest_call(sub_0004C3E0, widget, 0, NULL);
        snprintf(letters, size, "%s", text);
        for (i = 0; letters[i]; i++) {
            const uint8_t c = (uint8_t)letters[i];
            if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))
                *(volatile uint8_t *)((uintptr_t)(string + (uint32_t)i) + g_xbox_mem_offset) = (uint8_t)(c + 32);
        }
    }
    return string ? string : 1;
}

static void line_end(uint32_t widget, uint32_t string, const uint32_t saved[5], const char *letters)
{
    int i;
    if (!string) return;
    for (i = 0; i < COUNT(k_line_fields); i++)
        memcpy((void *)((uintptr_t)(widget + k_line_fields[i]) + g_xbox_mem_offset), &saved[i], 4);
    if (letters[0]) memcpy((void *)((uintptr_t)string + g_xbox_mem_offset), letters, strlen(letters));
}

/* Draw the prompt in the game's focus color without assigning it focus.
 * The original widget draw uses this ARGB tint for its text or bitmap. */
extern void sub_0004E1A0(void);

static void draw_menu_widget(uint32_t widget)
{
    if (widget && (widget == s_prompt_hover.icon || widget == s_prompt_hover.label)) {
        volatile uint32_t *tint = (volatile uint32_t *)((uintptr_t)(widget + 0x2E4u) + g_xbox_mem_offset);
        uint32_t saved = *tint;
        *tint = (saved & 0xFF000000u) | 0x0061D2E7u;
        sub_0004E1A0();
        *tint = saved;
    } else sub_0004E1A0();
}

void video_settings_draw_menu_widget(void)
{
    const uint32_t widget = g_ecx;
    uint32_t saved[5], string;
    char letters[96];
    if (!widget || !s_tidy || !s_in_menu) { draw_menu_widget(widget); return; }
    string = line_begin(widget, saved, letters, sizeof letters);
    g_ecx = widget;
    draw_menu_widget(widget);
    line_end(widget, string, saved, letters);
}

static const OptionRow *option_row(uint32_t actor)
{
    char name[32];
    uint32_t text;
    int i;
    if (!actor || !guest_read(actor + 0x5C, &text)) return NULL;
#ifdef _WIN32
    __try {
        snprintf(name, sizeof name, "%s", (const char *)((uintptr_t)text + g_xbox_mem_offset));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return NULL;
    }
#else
    if (!vs_guest_string(name, sizeof name, text)) return NULL;
#endif
    for (i = 0; i < s_option_row_count; i++)
        if (!strcmp(name, s_option_rows[i].name)) return &s_option_rows[i];
    return NULL;
}

static int is_option_row(uint32_t actor)
{
    return option_row(actor) != NULL;
}

/* A click on one of our own option rows (Video.hst's: Video Options, PC
 * Settings, Sound Options' Audio out) at the end of its values goes round to
 * the other end (the game's own left and right stop there); 0 if it is not at
 * an end, or a row of the game's own or Renderer (whose restart note is such
 * a rule). Those keep the console's stop: the
 * value written here, past the game's own setter, fires none of the rules
 * that watch it -- multiplayer's game type went from deathmatch round to
 * Flight without "game = (13) flight" swapping the map name boxes or noting
 * "was flight", and the map then showed Flight's names (blank past its two
 * maps) in deathmatch. */
static int wrap_option(uint32_t actor, int forward)
{
    const OptionRow *row = option_row(actor);
    uint32_t items, value;
    if (!row || _stricmp(row->file, "Video.hst") || row->max <= 0 || row->item == SET_RENDERER + 1 ||
            !(items = history_items(row->file, (uint32_t)row->item)) ||
            !guest_read(items + 8u * (uint32_t)(row->item - 1), &value))
        return 0;
    if (forward && (int)value >= row->max) item_write(items, row->item, 0);
    else if (!forward && (int)value <= 0) item_write(items, row->item, row->max);
    else return 0;
    return 1;
}

/* The screen's actors are a tree, walked depth first (sub_0009C1C0): the
 * first child at +0x6C (while +0x74 says there are children), the next
 * sibling at +0x14, the parent at +0x64 (or +0x68). */
static uint32_t next_actor(uint32_t actor)
{
    uint32_t next = 0, up = 0;
    if (guest_read(actor + 0x74, &next) && next && guest_read(actor + 0x6C, &next) && next) return next;
    if (guest_read(actor + 0x14, &next) && next) return next;
    if (!guest_read(actor + 0x64, &up) || !up) guest_read(actor + 0x68, &up);
    while (up) {
        if (guest_read(up + 0x14, &next) && next) return next;
        actor = up;
        if (!guest_read(actor + 0x64, &up) || !up) if (!guest_read(actor + 0x68, &up)) up = 0;
    }
    return 0;
}

/* The entry of `screen` at (x, y) on the 640x480 screen, or 0. An entry's
 * box (+0x2C4) is narrower than its text and sits a little below it (the
 * main menu's are 100x20, 7 pixels low), so a click on the top of a word or
 * its ends missed: off every box, the nearest within 14 pixels up or down
 * and 90 across is the one, the closest row first, measured to where the
 * text is (the box raised by a third of its height). */
static uint32_t entry_at(uint32_t screen, float x, float y, const char **prompt_button)
{
    uint32_t actor, owner, flags, nearest = 0;
    MenuPrompt prompts[2] = {0};
    int n;
    float box[4], best = 1e9f;
    if (!guest_read(screen + 0x9C, &actor)) return 0;
    for (n = 0; actor && n < 2048; n++, actor = next_actor(actor)) {
        float dx, dy;
        if (!is_widget(actor) || !guest_read(actor + 0x48, &owner) || owner != screen ||
                !guest_read(actor + 0x244, &flags)) continue;
        if (!(flags & 1)) {
            collect_prompt(actor, prompts);
            continue;
        }
        if (!widget_box(actor, box)) continue;
        dx = x < box[0] ? box[0] - x : x >= box[0] + box[2] ? x - (box[0] + box[2]) : 0;
        if (!dx && y >= box[1] && y < box[1] + box[3]) return actor;
        box[1] -= box[3] / 3;
        dy = y < box[1] ? box[1] - y : y >= box[1] + box[3] ? y - (box[1] + box[3]) : 0;
        if (dx <= 90 && dy <= 14 && dy * 8 + dx < best) {
            best = dy * 8 + dx;
            nearest = actor;
        }
    }
    for (n = 0; n < 2; n++) {
        if (!prompt_contains(prompts[n], x, y)) continue;
        s_prompt_hover = prompts[n];
        *prompt_button = n ? (s_pause_menu ? "START" : "B") : "A";
        return 0;
    }
    return nearest;
}

/* A this-call into the game, on its thread between its own calls; its eax. */
static uint32_t guest_call(void (*function)(void), uint32_t self, int count, const uint32_t *arguments)
{
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, esp = g_esp, result;
    int i;
    for (i = count; i-- > 0;) {
        g_esp -= 4;
        *(volatile uint32_t *)((uintptr_t)g_esp + g_xbox_mem_offset) = arguments[i];
    }
    g_esp -= 4;
    *(volatile uint32_t *)((uintptr_t)g_esp + g_xbox_mem_offset) = 0;      /* return address */
    g_ecx = self;
    function();
    result = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_esp = esp;
    return result;
}

/* Focus `actor` as the menu's up and down do (sub_000A86A0): the controller
 * goes with the focus -- a button press is the widget's that holds it -- so
 * the entry holding it gives it up (sub_0003A1F0) and the new one takes the
 * same (pad n: sub_00046D60(n); any pad: sub_00045390 or sub_00045450, as
 * the old one had it), then the screen's SetFocus tells both widgets. */
extern void sub_00038C50(void), sub_0003AA60(void), sub_0003AA80(void), sub_0003A1F0(void);
extern void sub_00046D60(void), sub_00045390(void), sub_00045450(void);

static int screen_widget(uint32_t screen, uint32_t actor)
{
    uint32_t owner;
    return actor && guest_read(actor + 0x48, &owner) && owner == screen && is_widget(actor);
}

/* How `widget` holds the controller: pad n + 1, -1 or -2 for any pad (as
 * above), 0 if it does not. */
static int controller_held(uint32_t widget)
{
    uint32_t control = 0, pad;
    if (guest_read(widget + 0x210, &control) && control && guest_call(sub_00038C50, widget, 0, NULL))
        return guest_read(control + 4, &pad) ? (int)pad + 1 : 0;
    if (guest_call(sub_0003AA60, widget, 0, NULL)) return -1;
    if (guest_call(sub_0003AA80, widget, 0, NULL)) return -2;
    return 0;
}

/* Hand the controller to `actor` from whichever of the screen's entries has
 * it: usually the focused one (`hint`), but not always -- back from another
 * page, the focus can show one entry while the first (NEW GAME) still holds
 * the controller, and a click on the shown one opened New Game. */
static void give_controller(uint32_t screen, uint32_t hint, uint32_t actor)
{
    uint32_t holder = 0, entry, flags, arguments[1];
    int handed = 0, n;
    if (screen_widget(screen, hint) && (handed = controller_held(hint))) holder = hint;
    if (!holder && guest_read(screen + 0x9C, &entry))
        for (n = 0; entry && n < 2048; n++, entry = next_actor(entry))
            if (screen_widget(screen, entry) && guest_read(entry + 0x244, &flags) && (flags & 1) &&
                    (handed = controller_held(entry))) {
                holder = entry;
                break;
            }
    if (!holder || holder == actor) return;
    guest_call(sub_0003A1F0, holder, 0, NULL);
    if (handed > 0) {
        arguments[0] = (uint32_t)handed;
        guest_call(sub_00046D60, actor, 1, arguments);
    } else if (handed == -1) {
        guest_call(sub_00045390, actor, 0, NULL);
    } else {
        guest_call(sub_00045450, actor, 0, NULL);
    }
}

static void set_focus(uint32_t screen, uint32_t old, uint32_t actor)
{
    uint32_t arguments[2];
    give_controller(screen, old, actor);
    arguments[0] = actor;
    arguments[1] = 1;
    guest_call(sub_000544D0, screen, 2, arguments);
}

/* The pointer on the 640x480 menu: the frame is letterboxed in the window at
 * its own shape, and a menu is drawn 4:3 in the middle of it. */
static int pointer_on_menu(float *x, float *y)
{
    int px, py, width, height;
    float aspect = nv2a_gpu_presented_aspect(), shown_w, shown_h, menu_w, menu_h;
    if (!xbox_FramebufferPointer(&px, &py, &width, &height)) return 0;
    if (aspect <= 0) aspect = 4.0f / 3;
    shown_h = (float)height;
    shown_w = shown_h * aspect;
    if (shown_w > width) { shown_w = (float)width; shown_h = shown_w / aspect; }
    menu_h = shown_h;
    menu_w = menu_h * 4 / 3;
    if (menu_w > shown_w) { menu_w = shown_w; menu_h = menu_w * 3 / 4; }
    *x = (px - (width - menu_w) / 2) * 640 / menu_w;
    *y = (py - (height - menu_h) / 2) * 480 / menu_h;
    return *x >= 0 && *x < 640 && *y >= 0 && *y < 480;
}

/* Presses made for the pointer, one at a time: held, then let go as long. */
static const char *s_press_target;
static int s_press_count;
static DWORD s_press_next;

static void press(const char *target, int count)
{
    if (s_press_count && strcmp(s_press_target, target)) return;     /* one kind at a time */
    s_press_target = target;
    s_press_count += count;
}

static void press_step(void)
{
    DWORD now = GetTickCount();
    if (!s_press_count || (int32_t)(now - s_press_next) < 0) return;
    xbox_KbmPulse(s_press_target, PRESS_MS);
    s_press_next = now + 2 * PRESS_MS;
    s_press_count--;
}

/* ── PC controls, live ─────────────────────────────────────────────
 *
 * Each frame (on the game's thread, which owns the history values): the
 * page's rows as the player steps them, and a row waiting for its key. Enter
 * or a click on a row starts the wait: the row shows "press a key", the
 * keyboard and mouse stop reaching the game (xbox_KbmSetCapture), and once
 * everything is let go the next key, mouse button or wheel notch is the
 * row's. A key another action had swaps with this row's old one. Six
 * seconds without one, or leaving the page, keeps the old key. */
extern int xbox_FramebufferKeyDown(int vk);
extern int xbox_FramebufferMouseButton(int which);
extern void xbox_KbmSetCapture(int on);

static int s_capture;               /* 0, 1 waiting for all up, 2 for a key, 3 for the new key to go up */
static int s_capture_bind, s_capture_old;
static uint32_t s_capture_screens;
static DWORD s_capture_until;

/* Which action a page row binds; -1 if it is not one of them. */
static int binding_row(uint32_t actor)
{
    const OptionRow *row = option_row(actor);
    if (!row || _stricmp(row->file, "PCControls.hst") || row->item < 1 || row->item > BIND_COUNT) return -1;
    return row->item - 1;
}

static void controls_show(int bind, int key)
{
    uint32_t items = history_items("pccontrols.hst", BIND_COUNT);
    if (items) item_write(items, bind + 1, key);
}

static void controls_set(int bind, int key)
{
    int old = s_binds[bind], other;
    if (key < 0 || key >= KEY_PRESS) key = 0;
    controls_show(bind, key);
    /* The row is there with the wheel off, its key then doing nothing: one
     * chosen for it turns it on (issue #62). A key swapped to it does not. */
    if (bind == BIND_WHEEL && key) s_wheel_asked = 1;
    if (key == old) return;
    for (other = 0; key && other < BIND_COUNT; other++)
        if (other != bind && s_binds[other] == key) {
            s_binds[other] = old;
            controls_show(other, old);
        }
    s_binds[bind] = key;
    apply_bindings();
    controls_save();
    fprintf(stderr, "[CONTROLS] %s: %s\n", k_binds[bind].key, k_keys[key].name);
}

static void capture_start(int bind)
{
    s_capture = 1;
    s_capture_bind = bind;
    s_capture_old = s_binds[bind];
    s_capture_screens = s_menu_screens;
    s_capture_until = GetTickCount() + 6000;
    xbox_KbmSetCapture(1);
    controls_show(bind, KEY_PRESS);
}

static int any_input_down(void)
{
    int k;
    for (k = 0; k < 5; k++)
        if (xbox_FramebufferMouseButton(k)) return 1;
    for (k = 1; k < 256; k++)
        if (xbox_FramebufferKeyDown(k)) return 1;
    return 0;
}

static void drain_mouse(void)
{
    int which;
    for (which = 0; which < 5; which++) xbox_FramebufferMouseClicks(which);
    xbox_KbmMenuWheel();
}

/* The key, button or notch just pressed, as a k_keys index; -1 if none. */
static int pressed_key(void)
{
    static const int buttons[5] = {KEY_MOUSE_L, KEY_MOUSE_R, KEY_MOUSE_M, KEY_MOUSE_4, KEY_MOUSE_5};
    int which, wheel = xbox_KbmMenuWheel(), k;
    for (which = 0; which < 5; which++)
        if (xbox_FramebufferMouseClicks(which)) return key_index(buttons[which]);
    if (wheel) return key_index(wheel > 0 ? KEY_WHEEL_UP : KEY_WHEEL_DOWN);
    for (k = 1; k < KEY_PRESS; k++)
        if (k_keys[k].code > 0 && k_keys[k].code < 256 && xbox_FramebufferKeyDown(k_keys[k].code)) return k;
    return -1;
}

static void capture_step(void)
{
    int key, expired = (int32_t)(GetTickCount() - s_capture_until) >= 0;
    if (s_capture < 3 && (expired || s_capture_screens != s_menu_screens || !s_in_menu)) {
        controls_show(s_capture_bind, s_capture_old);
        s_capture = 3;
    }
    switch (s_capture) {
    case 1:
        if (any_input_down()) break;
        drain_mouse();
        s_capture = 2;
        break;
    case 2:
        if ((key = pressed_key()) < 0) break;
        controls_set(s_capture_bind, key);
        s_capture = 3;
        break;
    case 3:
        /* The new key goes up before the game hears the keyboard again: an
         * Escape bound to pause is not also the menu's Back. */
        if (any_input_down()) break;
        drain_mouse();
        xbox_KbmSetCapture(0);
        s_capture = 0;
        break;
    }
}

/* -1 while a row waits for its key: that press is not for the game. */
int video_settings_quick_keys(void)
{
    extern int xbox_KbmKeyDown(int code);
    if (s_capture) return -1;
    return (xbox_KbmKeyDown(k_keys[s_binds[BIND_QUICK_SAVE]].code) ? 1 : 0) |
           (xbox_KbmKeyDown(k_keys[s_binds[BIND_QUICK_LOAD]].code) ? 2 : 0);
}

/* The rows as the player steps them (left and right, the wheel). */
static uint32_t s_controls_seen;        /* the history these rows were put into */
static void controls_watch(void)
{
    static DWORD next;
    uint32_t items, value;
    int b;
    if ((int32_t)(GetTickCount() - next) < 0) return;
    next = GetTickCount() + 100;
    if (!(items = history_items("pccontrols.hst", BIND_COUNT))) return;
    if (items != s_controls_seen) {
        /* The history starts at the patch's keys; a change since is put back. */
        for (b = 0; b < BIND_COUNT; b++) item_write(items, b + 1, s_binds[b]);
        s_controls_seen = items;
        return;
    }
    for (b = 0; b < BIND_COUNT && guest_read(items + 8u * (uint32_t)b, &value); b++)
        if ((int)value != s_binds[b]) controls_set(b, clamp((int)value, 0, KEY_COUNT - 1));
}

static void controls_frame(void)
{
    if (s_capture) capture_step();
    else controls_watch();
}

/* ── Scrolling Video Options and PC Controls ─────────────────────────
 *
 * More rows than the panel holds at a roomy spacing: the page is laid out
 * at its usual spacing and shows a window of rows from s_scroll_first. Each label
 * and its value widget (found by name: the setting's key, and the key with
 * "ValueWidget") moved by their position's height (actor +0x3C, from which
 * the game places the text and the entry's box each frame); the rows out of
 * the window go far off the screen, where the pointer does not reach them --
 * those before it far above, those after far below, since up and down move
 * the focus to the nearest entry that way (wrapping to the far end). The window
 * follows the focus as the keys or a pad move it, and the mouse wheel
 * scrolls it (menu_scroll_by). */
#define SCROLL_OFF 1000.0f
static struct { uint32_t actor; int row; float y; } s_scroll[2 * PAGE_MAX_ROWS];
static int s_scroll_count, s_scroll_first;
static uint32_t s_scroll_screens, s_scroll_focus;

static void scroll_collect(uint32_t screen, int count, int controls)
{
    uint32_t actor, text;
    int n, k, rows = 0;
    char name[48];
    s_scroll_count = 0;
    if (!guest_read(screen + 0x9C, &actor)) return;
    for (n = 0; actor && n < 2048 && s_scroll_count < COUNT(s_scroll); n++, actor = next_actor(actor)) {
        if (!guest_read(actor + 0x5C, &text) || text < 0x10000u) continue;
#ifdef _WIN32
        __try {
            snprintf(name, sizeof name, "%s", (const char *)((uintptr_t)text + g_xbox_mem_offset));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            continue;
        }
#else
        if (!vs_guest_string(name, sizeof name, text)) continue;
#endif
        for (k = 0; k < count; k++) {
            const char *key = controls ? k_binds[k].key : k_settings[video_row_setting(k)].key;
            size_t length = strlen(key);
            if (_strnicmp(name, key, length) ||
                    (name[length] && _stricmp(name + length, "ValueWidget")))
                continue;
            if (guest_float(actor + 0x3C, &s_scroll[s_scroll_count].y)) {
                s_scroll[s_scroll_count].actor = actor;
                s_scroll[s_scroll_count].row = k;
                s_scroll_count++;
                rows += !name[length];
            }
            break;
        }
    }
    if (rows < count) s_scroll_count = 0;        /* the page is not built yet */
}

static void scroll_place(int shown)
{
    float top = 0, first = 0;
    int i;
    for (i = 0; i < s_scroll_count; i++) {
        if (!s_scroll[i].row) top = s_scroll[i].y;
        if (s_scroll[i].row == s_scroll_first) first = s_scroll[i].y;
    }
    for (i = 0; i < s_scroll_count; i++) {
        int row = s_scroll[i].row;
        float y = s_scroll[i].y + (row < s_scroll_first ? SCROLL_OFF : row >= s_scroll_first + shown ? -SCROLL_OFF : top - first);
        uint32_t bits;
        memcpy(&bits, &y, 4);
        *(volatile uint32_t *)((uintptr_t)(s_scroll[i].actor + 0x3Cu) + g_xbox_mem_offset) = bits;
    }
}

static void menu_scroll(void)
{
    uint32_t screen = s_menu_screen, focus = 0;
    int i, row = -1, first = s_scroll_first;
    int controls = s_scroll_page == SCROLL_CONTROLS;
    int count = controls ? BIND_COUNT : VIDEO_ROWS;
    int shown = controls ? CONTROLS_SHOWN : VIDEO_SHOWN;
    if (!s_in_menu || !screen || !s_scroll_page) {
        s_scroll_screens = 0;
        s_scroll_count = 0;
        return;
    }
    if (s_scroll_screens != s_menu_screens) {
        scroll_collect(screen, count, controls);
        if (!s_scroll_count) return;               /* look again next frame */
        s_scroll_screens = s_menu_screens;
        s_scroll_first = first = 0;
        s_scroll_focus = 0;
    }
    if (!s_scroll_count) return;
    guest_read(screen + 0x198, &focus);
    if (focus != s_scroll_focus) {                 /* the window follows a new focus */
        s_scroll_focus = focus;
        for (i = 0; i < s_scroll_count && row < 0; i++)
            if (s_scroll[i].actor == focus) row = s_scroll[i].row;
        if (row >= 0 && row < first) first = row;
        if (row >= first + shown) first = row - shown + 1;
    }
    s_scroll_first = clamp(first, 0, count - shown);
    scroll_place(shown);
}

/* The wheel on the page: `notches` up (positive) or down. 0 if the page
 * does not scroll. */
static int menu_scroll_by(int notches)
{
    int controls = s_scroll_page == SCROLL_CONTROLS;
    int shown = controls ? CONTROLS_SHOWN : VIDEO_SHOWN;
    int count = controls ? BIND_COUNT : VIDEO_ROWS;
    if (!s_scroll_page || !s_scroll_count || s_scroll_screens != s_menu_screens) return 0;
    s_scroll_first = clamp(s_scroll_first - notches, 0, count - shown);
    scroll_place(shown);
    return 1;
}

static int save_row(uint32_t actor)
{
    char name[32], *end;
    long row;
    if (!s_saves_page || !actor || !widget_name(actor, name, sizeof name) || _strnicmp(name, "save", 4) || !name[4]) return -1;
    row = strtol(name + 4, &end, 10);
    return !*end && row >= 0 && row < SAVE_ROWS ? (int)row : -1;
}

/* `text` over a row's filler (add_save_texts): `room` characters, the last a
 * '.', or it is not one. */
static void save_row_text(uint32_t widget, const char *text, int room)
{
    uint32_t string = guest_call(sub_0004C3E0, widget, 0, NULL), last, end;
    if (string < 0x10000u || !guest_read((string + room - 1) & ~3u, &last) || !guest_read((string + room) & ~3u, &end) ||
            (last >> (8 * ((string + room - 1) & 3u)) & 0xFF) != '.' || (end >> (8 * ((string + room) & 3u)) & 0xFF)) return;
    strncpy((char *)((uintptr_t)string + g_xbox_mem_offset), text, (size_t)room - 2);
}

static void save_choose(int row)
{
    if (!quick_save_choose(row)) return;
    s_leave = 1;
    s_leave_next = GetTickCount();
}

/* The Save and Load pages' rows, a row chosen with A or Enter, and the way
 * back to play once a save is to be made: the page closed (B), then the pause
 * menu (Start), each pressed again if it is still there a second later. */
static void saves_frame(void)
{
    uint32_t actor, focus = 0;
    int pad, n, row, down = 0, focused;
    if (s_leave) {
        if (!s_in_menu) s_leave = 0;
        else if ((int32_t)(GetTickCount() - s_leave_next) >= 0 && video_settings_menu_open()) {
            if (s_leave == 1 && !s_saves_page) s_leave = s_pause_menu ? 2 : 0;
            if (s_leave) press(s_leave == 1 ? "B" : "START", 1);
            s_leave_next = GetTickCount() + 1000;
        }
        if (s_leave == 1 && s_pause_menu && video_settings_menu_open()) { s_leave = 2; s_leave_next = GetTickCount() + 150; }
        return;
    }
    if (!s_saves_page || !s_in_menu || !s_menu_screen) return;
    guest_read(s_menu_screen + 0x198u, &focus);
    focused = save_row(focus);
    if (!guest_read(s_menu_screen + 0x9Cu, &actor)) return;
    for (n = 0; actor && n < 2048; n++, actor = next_actor(actor)) {
        char name[32], label[SAVE_LABEL], value[SAVE_VALUE];
        if (!is_widget(actor) || !widget_name(actor, name, sizeof name) || _strnicmp(name, "save", 4)) continue;
        row = atoi(name + 4);
        if (row < 0 || row >= SAVE_ROWS) continue;
        quick_save_row(row, focused, label, value);
        if (strstr(name, "ValueWidget")) save_row_text(actor, value, SAVE_VALUE);
        else save_row_text(actor, label, SAVE_LABEL);
    }
    for (pad = 0; pad < PAD_RECORDS; pad++)
        if (*pad_word(pad, 0) && *pad_word(pad, 0x18) & PAD_A) down = 1;
    if (down && !s_saves_held && focused >= 0) save_choose(focused);
    s_saves_held = down;
}

static void menu_pointer(void)
{
    static int pointer_on, enter_was;
    static float last_x = -1, last_y = -1;
    static uint32_t last_focus, last_screen;
    static DWORD pointer_busy_until;    /* the pointer's own presses still landing */
    uint32_t screen = s_menu_screen, focus = 0, hovered = 0;
    int on = s_in_menu && screen, pressed, wheel, over, moved;
    DWORD now = GetTickCount();
    float x = 0, y = 0;
    const char *prompt_button = NULL;
    s_prompt_hover = (MenuPrompt){0};
    if (on != pointer_on) {
        xbox_FramebufferSetMenuPointer(on);
        pointer_on = on;
        s_press_count = 0;
    }
    if (!on) {
        xbox_FramebufferMouseClicks(0);     /* play's clicks are not a menu's */
        xbox_FramebufferMouseClicks(1);
        return;
    }
    if (s_capture) return;                  /* the mouse is the waiting row's */
    press_step();
    pressed = (xbox_FramebufferMouseClicks(0) ? 1 : 0) | (xbox_FramebufferMouseClicks(1) ? 2 : 0);
    wheel = xbox_KbmMenuWheel();
    over = pointer_on_menu(&x, &y);
    if (over) hovered = entry_at(screen, x, y, &prompt_button);
    guest_read(screen + 0x198, &focus);
    moved = over && (x != last_x || y != last_y);
    /* RECOMP_MENU_TRACE: what the pointer saw, when it moved or clicked. */
    {
        static int trace = -1;
        if (trace < 0) trace = getenv("RECOMP_MENU_TRACE") != NULL;
        if (trace && (moved || pressed || wheel))
            fprintf(stderr, "[MENU] pointer %.0f,%.0f over %d hovered %08X focus %08X pressed %d wheel %d\n",
                    x, y, over, hovered, focus, pressed, wheel);
        if (trace && (pressed & 1) && prompt_button) fprintf(stderr, "[MENU] clicked %s prompt\n", prompt_button);
        if (trace && pressed && !hovered && !prompt_button) {     /* where the entries are */
            uint32_t actor, flags;
            float box[4];
            int n;
            guest_read(screen + 0x9C, &actor);
            for (n = 0; actor && n < 2048; n++, actor = next_actor(actor))
                if (screen_widget(screen, actor) && guest_read(actor + 0x244, &flags) &&
                        guest_float(actor + 0x2C4, &box[0]) && guest_float(actor + 0x2C8, &box[1]) &&
                        guest_float(actor + 0x2CC, &box[2]) && guest_float(actor + 0x2D0, &box[3]))
                    fprintf(stderr, "[MENU]   entry %08X flags %X box %.0f,%.0f %.0fx%.0f\n",
                            actor, flags, box[0], box[1], box[2], box[3]);
        }
    }

    /* The keys or a pad moved the focus: the arrow goes until the mouse moves. */
    if (s_menu_screens == last_screen && last_focus && focus != last_focus && !moved && !pressed &&
            !s_press_count && (int32_t)(now - pointer_busy_until) >= 0)
        xbox_FramebufferHidePointer();

    /* Moving onto an entry focuses it; a still pointer leaves the keys be. */
    if (hovered && hovered != focus && (pressed || moved)) {
        set_focus(screen, focus, hovered);
        focus = hovered;
    } else if (hovered && (pressed & 1)) {
        give_controller(screen, focus, hovered);   /* the click is the entry under it */
    }
    if (over) { last_x = x; last_y = y; }
    last_focus = focus;
    last_screen = s_menu_screens;
    if (pressed || wheel) pointer_busy_until = now + 500;
    if ((pressed & 1) && prompt_button) {
        press(prompt_button, 1);
        return;
    }
    /* A controls row: Enter or a click waits for its key, a right click
     * unbinds it. */
    {
        int enter = xbox_FramebufferKeyDown(VK_RETURN), bind = -1;
        if (enter && !enter_was && focus) bind = binding_row(focus);
        enter_was = enter;
        if (bind < 0 && (pressed & 1) && hovered) bind = binding_row(hovered);
        if (bind >= 0) {
            capture_start(bind);
            return;
        }
        if ((pressed & 2) && hovered && (bind = binding_row(hovered)) >= 0) {
            controls_set(bind, 0);
            pressed = 0;
        }
    }
    if (s_saves_page) {             /* a save row is chosen, not stepped */
        if ((pressed & 1) && save_row(hovered) >= 0) save_choose(save_row(hovered));
        else if (pressed & 2) press("B", 1);
        if (wheel) press(wheel > 0 ? "UP" : "DOWN", wheel > 0 ? wheel : -wheel);
        return;
    }
    if (pressed & 1) {
        if (hovered && !wrap_option(hovered, 1)) press(is_option_row(hovered) ? "RIGHT" : "A", 1);
    } else if (pressed & 2) {
        if (hovered && is_option_row(hovered)) { if (!wrap_option(hovered, 0)) press("LEFT", 1); }
        else press(s_pause_menu ? "START" : "B", 1);
    }
    if (wheel && menu_scroll_by(wheel)) {
        /* scrolled */
    } else if (wheel) {
        int row = hovered ? is_option_row(hovered) : focus && is_option_row(focus);
        press(row ? (wheel > 0 ? "RIGHT" : "LEFT") : (wheel > 0 ? "UP" : "DOWN"), wheel > 0 ? wheel : -wheel);
    }
}

/* The PC release's arrow, its tip the hot spot: from the PC install when one
 * is named, else the copy the build took from it (resource PC_CURSOR,
 * CMakeLists.txt with RECOMP_PC_EXE), so players without the PC release have
 * it too. */
static void load_pc_cursor(void)
{
    char directory[MAX_PATH];
    uint32_t width, height, *pixels = NULL;
    const char *source = "the PC install";
    if (pc_game_dir(directory, sizeof directory)) pixels = pc_texture(directory, "cursor.dds", &width, &height);
    if (!pixels) {
        HRSRC found = FindResourceA(NULL, "PC_CURSOR", (LPCSTR)RT_RCDATA);
        HGLOBAL loaded = found ? LoadResource(NULL, found) : NULL;
        const uint8_t *data = loaded ? (const uint8_t *)LockResource(loaded) : NULL;
        if (data) pixels = dds_decode(data, SizeofResource(NULL, found), &width, &height);
        source = "the build";
    }
    fprintf(stderr, "[VIDEO] menu arrow: %s\n", pixels ? source : "Windows'");
    if (!pixels) return;
    xbox_FramebufferSetCursorImage(pixels, (int)width, (int)height, (int)(34 * width / 256), (int)(6 * height / 256));
    free(pixels);
}

static SRWLOCK s_watch_lock = SRWLOCK_INIT;     /* a look at the game's memory (video_settings_hold) */
static uint32_t s_video_seen;                   /* the history the settings were put into */

static DWORD WINAPI video_watch(LPVOID unused)
{
    int window_fullscreen = 0;
    (void)unused;
    for (;; ReleaseSRWLockExclusive(&s_watch_lock)) {
        uint32_t items, value;
        int s, changed = 0, now_fullscreen;
        Sleep(100);
        AcquireSRWLockExclusive(&s_watch_lock);

        /* Alt+Enter: the page follows the window. */
        now_fullscreen = xbox_FramebufferFullscreen();
        if (now_fullscreen != window_fullscreen) {
            window_fullscreen = now_fullscreen;
            if (now_fullscreen != s_values[SET_DISPLAY]) {
                s_values[SET_DISPLAY] = now_fullscreen;
                changed = 1;
                if (s_video_seen) item_write(s_video_seen, SET_DISPLAY + 1, now_fullscreen);
            }
        }

        items = history_items("video.hst", SETTING_COUNT);
        follow_menus();
        if (s_values[SET_ICONS] == ICONS_AUTO) apply_icons();
        if (items != s_video_seen && items) {
            fprintf(stderr, "[VIDEO] options page values at 0x%08X\n", items);
            /* The history starts at the saved settings; one changed since
             * (Alt+Enter) is put back on the page. */
            for (s = 0; s < SETTING_COUNT; s++) item_write(items, s + 1, s_values[s]);
        }
        s_video_seen = items;
        if (s_wheel_asked) {
            s_wheel_asked = 0;
            if (!s_values[SET_WEAPON_WHEEL]) {
                s_values[SET_WEAPON_WHEEL] = 1;
                changed = 1;
                if (items) item_write(items, SET_WEAPON_WHEEL + 1, 1);
            }
        }
        for (s = 0; items && s < SETTING_COUNT && guest_read(items + 8u * (uint32_t)s, &value); s++) {
            int v = clamp((int)value, 0, k_settings[s].count - 1);
            if ((int)value != v) item_write(items, s + 1, v);
            if (v == s_values[s]) continue;
            s_values[s] = v;
            apply_setting(s);
            changed = 1;
        }
        if (changed) {
            fprintf(stderr, "[VIDEO]");
            for (s = 0; s < SETTING_COUNT; s++)
                fprintf(stderr, " %s %s", k_settings[s].key, k_settings[s].values[s_values[s]]);
            fprintf(stderr, "\n");
            settings_save();
        }
    }
    return 0;
}

/* The settings stay the player's of now: a load's pages are given them as a
 * new history's are. */
void video_settings_hold(int on)
{
    if (on) { AcquireSRWLockExclusive(&s_watch_lock); return; }
    s_video_seen = s_controls_seen = 0;
    follow_menus();
    ReleaseSRWLockExclusive(&s_watch_lock);
}

/* "5. Reactor Core", in the game's language. */
void video_settings_level_title(const char *level, char *title, size_t size)
{
    static const int languages[] = {1, 3, 4, 7, 6};     /* video_settings_language's, as the titles are */
    int language = video_settings_language(), l, k;
    for (l = COUNT(languages) - 1; l > 0 && languages[l] != language; l--) {}
    for (k = 0; k < COUNT(k_levels); k++)
        if (!_stricmp(level, k_levels[k].level) && s_level_titles[l][k][0]) {
            snprintf(title, size, "%d. %s", k_levels[k].chapter, s_level_titles[l][k]);
            return;
        }
    snprintf(title, size, "%s", *level ? level : "Saved game");
}

/* Which of the game's four files is played, 1 to 4, or 0 when nothing is
 * saved ("continue without saving"): MemoryUnit.hst's "CurrentSaveSlot" (key
 * 10) and "Continue Without Save" (key 1). */
int video_settings_game_file(void)
{
    uint32_t items = history_items("memoryunit.hst", 10), unsaved, slot;
    if (!items || !guest_read(items, &unsaved) || unsaved || !guest_read(items + 9u * 8u, &slot) || slot > 3u) return 0;
    return (int)slot + 1;
}

/* The title and its menus: no file is chosen yet. */
int video_settings_at_title(void)
{
    return s_front_end;
}

void video_settings_state(XboxState *state)
{
    struct { int front_end, pause_menu, cinema, loading, in_menu, flying, indoor, shadow_indoor; } now = {
        s_front_end, s_pause_menu, s_cinema, s_loading, s_in_menu, s_flying_level, s_indoor_level, s_shadow_indoor};
    if (!xbox_StateBlock(state, "screen", 1)) {
        xbox_StateRefuse(state, "it was made by another version");
        return;
    }
    xbox_StateValue(state, &now, sizeof now);
    xbox_StateVariable(state, "level_name", s_level_name, sizeof s_level_name);
    if (state->pass != XBOX_STATE_LOAD) return;
    s_front_end = now.front_end;
    s_pause_menu = now.pause_menu;
    s_cinema = now.cinema;
    s_loading = now.loading;
    s_in_menu = now.in_menu;
    s_flying_level = now.flying;
    s_indoor_level = now.indoor;
    s_shadow_indoor = now.shadow_indoor;
    s_menu_screen = 0;                  /* saves are of play: no menu is up */
    s_saves_page = SAVE_PAGE_NONE;
    s_leave = 0;
    s_pads_loaded = 1;
    s_option_row_count = 0;
    s_scroll_page = SCROLL_NONE;
    s_tidy = TIDY_NONE;
    s_prompt_hover = (MenuPrompt){0};
    s_menu_screens++;
    nv2a_gpu_set_shadow_indoor(s_shadow_indoor);
    apply_aspect();
    apply_dlaa_scene();
    apply_frames();
}

/* turok_settings.ini's folder, where the player's own files are looked for. */
char *video_settings_folder(char *folder, size_t size)
{
    char *slash;
    snprintf(folder, size, "%s", s_ini_path);
    if ((slash = strrchr(folder, *HOST_SEP)) != NULL) *slash = 0;
    else snprintf(folder, size, ".");
    return folder;
}

void video_settings_start(const char *game_dir)
{
    /* Turok's rigid programs project through c[96], its skinned ones through
     * c[187] (their bone palette is at c[96] + a0). */
    static const int projections[] = {187, 96};
    HANDLE thread;
    apply_dlaa_scene();
    snprintf(s_game_dir, sizeof s_game_dir, "%s", game_dir);
    write_patch(game_dir);
    nv2a_gpu_set_projection_registers(projections, 2);
    nv2a_gpu_set_fog_register(181);
    shader_seed_start();
    apply_aspect();
    xbox_FramebufferSetWindowAspect(aspect_ratio());
    apply_frames();
    load_pc_icons();
    load_pc_cursor();
    load_crosshairs(game_dir);
    load_scopes(game_dir);
    apply_scopes();
    apply_crosshair();
    texture_pack_watch(k_own_hashes, OWN_COUNT, own_picture);
    apply_setting(SET_ANISOTROPY);
    apply_setting(SET_MSAA);
    apply_setting(SET_FOLIAGE_AA);
    if (!getenv("RECOMP_TAA")) apply_setting(SET_TAA);   /* RECOMP_TAA set by hand wins at start */
    if (!getenv("RECOMP_SCENE_HALF_WIDTH") && !getenv("RECOMP_DLAA_HALF_WIDTH"))
        apply_setting(SET_SCENE_WIDTH);   /* likewise */
    apply_setting(SET_SHADOWS);   /* its map scale and exact depth (else only when changed) */
    apply_setting(SET_HEAT_HAZE); /* apply the saved haze mode before the first frame */
    apply_setting(SET_LIGHTING);
    apply_setting(SET_OCCLUSION);
    apply_setting(SET_WATER);
    apply_setting(SET_RESAMPLING);
    apply_setting(SET_ICONS);
    if (s_values[SET_TEXTURES]) apply_setting(SET_TEXTURES);
    apply_setting(SET_MOUSE_LOOK);
    apply_bindings();
    if (s_values[SET_DISPLAY]) xbox_FramebufferSetFullscreen(1);
    thread = CreateThread(NULL, 0, video_watch, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
}
