#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/video_settings.h"
static int s_front_end = 1, s_pause_menu, s_cinema, s_loading, dlaa_allowed = -1;
static int shadow_indoor;
static void nv2a_gpu_set_shadow_indoor(int indoor) { shadow_indoor = indoor; }
/* DLAA is told after the frame's shape each time: before it, the frame between had it at the old one. */
static int shaped, told_early;
static float prepared = -1.0f;
static void nv2a_gpu_allow_dlaa(int allowed) { dlaa_allowed = allowed; if (!shaped) told_early = 1; shaped = 0; }
static void apply_aspect(void) { shaped = 1; }
static void nv2a_gpu_prepare_scene(float wide) { prepared = wide; }
static int prepare_levels(void) { return 1; }
static float aspect_ratio(void) { return 16.0f / 9; }
static void apply_frames(void) {}
#include "video_settings_under_test.inc"

int main(void)
{
    assert(k_settings[SET_HEAT_HAZE].count == 4);
    assert(k_settings[SET_HEAT_HAZE].fallback == 2);
    assert(value_index(SET_HEAT_HAZE, "off") == 0 && k_haze_modes[0] == 3);
    assert(value_index(SET_HEAT_HAZE, "Xbox") == 1 && k_haze_modes[1] == 0);
    assert(value_index(SET_HEAT_HAZE, "Enhanced") == 2 && k_haze_modes[2] == 2);
    assert(value_index(SET_HEAT_HAZE, "GameCube") == 3 && k_haze_modes[3] == 4);
    assert(in_game_text(SET_HEAT_HAZE));
    assert(k_settings[SET_SCENE_WIDTH].count == 2 && k_settings[SET_SCENE_WIDTH].fallback == 0);
    assert(value_index(SET_SCENE_WIDTH, "double") == 0 && value_index(SET_SCENE_WIDTH, "Screen") == 1);
    assert(in_game_text(SET_SCENE_WIDTH));
    assert(k_settings[SET_LOD_RANGE].count == 4 && k_settings[SET_LOD_RANGE].fallback == 0);
    assert(in_game_text(SET_LOD_RANGE));
    /* PPL: per vertex by default, as the console; Beta v0.7.42's values read. */
    assert(k_settings[SET_LIGHTING].count == 2 && k_settings[SET_LIGHTING].fallback == 0);
    assert(value_index(SET_LIGHTING, "off") == 0 && value_index(SET_LIGHTING, "On") == 1);
    assert(value_index(SET_LIGHTING, "original") == 0 && value_index(SET_LIGHTING, "Per Pixel") == 1);
    assert(strlen(k_settings[SET_LIGHTING].label) <= 15);
    assert(value_index(SET_LIGHTING, "all") < 0);
    assert(in_game_text(SET_LIGHTING) && text_label(SET_LIGHTING) == GAME_TEXT_LIGHTING);
    /* Resampling: xemu's by default, on Sound Options. */
    assert(k_settings[SET_RENDERER].count == COUNT(k_renderer_names) && k_settings[SET_RENDERER].fallback == 1);
    assert(value_index(SET_RENDERER, "dx11") == 0 && value_index(SET_RENDERER, "D3D12") == 1 && value_index(SET_RENDERER, "Vulkan") == 2);
    assert(value_index(SET_RENDERER, "opengl") < 0 && text_label(SET_RENDERER) + k_settings[SET_RENDERER].count < 256);
    /* Effect order: fixed by default, under Heat haze, its text after Renderer's. */
    assert(k_settings[SET_EFFECT_ORDER].count == 2 && k_settings[SET_EFFECT_ORDER].fallback == 1);
    assert(value_index(SET_EFFECT_ORDER, "original") == 0 && value_index(SET_EFFECT_ORDER, "Fixed") == 1);
    assert(strlen(k_settings[SET_EFFECT_ORDER].label) <= 15 && in_game_text(SET_EFFECT_ORDER));
    assert(text_label(SET_EFFECT_ORDER) == text_label(SET_RENDERER) + 1 + k_settings[SET_RENDERER].count);
    /* Subtitles (issue #39): off by default, on Sound Options. */
    assert(k_settings[SET_SUBTITLES].count == 3 && k_settings[SET_SUBTITLES].fallback == 0);
    assert(value_index(SET_SUBTITLES, "off") == 0 && value_index(SET_SUBTITLES, "Story") == 1 &&
           value_index(SET_SUBTITLES, "all") == 2);
    assert(SET_SUBTITLES >= SETTINGS_ROWS_END && strlen(k_settings[SET_SUBTITLES].label) <= 15);
    assert(in_game_text(SET_SUBTITLES) &&
           text_label(SET_SUBTITLES) == text_label(SET_WEAPON_WHEEL) + 1);
    /* Menus (issue #38): as wide as the screen by default. */
    assert(k_settings[SET_MENUS].count == 2 && k_settings[SET_MENUS].fallback == 1);
    assert(value_index(SET_MENUS, "original") == 0 && value_index(SET_MENUS, "Wide") == 1);
    assert(text_values(SET_MENUS) == text_values(SET_CUTSCENES));
    /* Dialogue (issue #39): the console's by default, Sound Options' last. */
    assert(k_settings[SET_DIALOGUE].count == 2 && k_settings[SET_DIALOGUE].fallback == 0 && SET_DIALOGUE >= SETTINGS_ROWS_END);
    assert(strlen(k_settings[SET_DIALOGUE].label) <= 15 && in_game_text(SET_DIALOGUE));
    assert(text_label(SET_DIALOGUE) == text_label(SET_SUBTITLES) + 1 + k_settings[SET_SUBTITLES].count);
    assert(value_index(SET_DIALOGUE, "original") == 0 && value_index(SET_DIALOGUE, "Centre") == 1);
    /* Keep bodies: off, as the console's. Keep decals: a minute. */
    assert(k_settings[SET_KEEP_BODIES].count == 2 && k_settings[SET_KEEP_BODIES].fallback == 0);
    assert(k_settings[SET_KEEP_DECALS].count == 3 && k_settings[SET_KEEP_DECALS].fallback == 1);
    assert(value_index(SET_KEEP_DECALS, "original") == 0 && value_index(SET_KEEP_DECALS, "10 Min") == 2);
    assert(strlen(k_settings[SET_KEEP_BODIES].label) <= 15 && in_game_text(SET_KEEP_BODIES) &&
           strlen(k_settings[SET_KEEP_DECALS].label) <= 15 && in_game_text(SET_KEEP_DECALS));
    assert(text_label(SET_KEEP_BODIES) == text_label(SET_DIALOGUE) + 1 + k_settings[SET_DIALOGUE].count &&
           text_label(SET_KEEP_DECALS) == text_label(SET_KEEP_BODIES) + 1);
    /* Ambient occlusion (issue #60): not the console's, so off. */
    assert(k_settings[SET_OCCLUSION].count == 4 && k_settings[SET_OCCLUSION].fallback == 0 && in_game_text(SET_OCCLUSION));
    assert(value_index(SET_OCCLUSION, "off") == 0 && value_index(SET_OCCLUSION, "Subtle") == 1 &&
           value_index(SET_OCCLUSION, "strong") == 3);
    assert(text_label(SET_OCCLUSION) == text_label(SET_KEEP_DECALS) + 1 + k_settings[SET_KEEP_DECALS].count);
    /* Custom textures (issue #61): on, and nothing changes until there are some. */
    assert(k_settings[SET_TEXTURES].count == 2 && k_settings[SET_TEXTURES].fallback == 1 && in_game_text(SET_TEXTURES));
    assert(text_label(SET_TEXTURES) == text_label(SET_OCCLUSION) + 1 + k_settings[SET_OCCLUSION].count);
    assert(GAME_TEXT_RESTART == text_label(SET_TEXTURES) + 1 &&
           GAME_TEXT_WHEEL_KEY == GAME_TEXT_BLANK + 1 && GAME_TEXT_WHEEL_KEY < 128);   /* a signed byte to the game */
    /* Water (issue #59): the console's; its first value's key the last a signed byte can hold. */
    assert(k_settings[SET_WATER].count == 3 && k_settings[SET_WATER].fallback == 0 && in_game_text(SET_WATER));
    assert(value_index(SET_WATER, "original") == 0 && value_index(SET_WATER, "Enhanced") == 1 &&
           value_index(SET_WATER, "realistic") == 2);
    assert(text_label(SET_WATER) == GAME_TEXT_WHEEL_KEY + 1 && text_values(SET_WATER) < 128);
    /* Video Options' rows: Renderer first, then every setting before Mouse look once, Effect order after Heat haze,
     * in four groups. */
    {
        int row, seen[SETTING_COUNT] = {0};
        for (row = 0; row < VIDEO_ROWS; row++) seen[video_row_setting(row)]++;
        for (row = 0; row < SETTING_COUNT; row++)
            assert(seen[row] == (row < SET_MOUSE_LOOK || row == SET_RENDERER || row == SET_EFFECT_ORDER ||
                                 row == SET_KEEP_BODIES || row == SET_KEEP_DECALS || row == SET_OCCLUSION ||
                                 row == SET_TEXTURES || row == SET_WATER));
        for (row = 0; video_row_setting(row) != SET_HEAT_HAZE; row++) {}
        assert(video_row_setting(0) == SET_RENDERER && video_row_setting(row + 1) == SET_EFFECT_ORDER);
        for (row = 0, seen[0] = 0; row < VIDEO_ROWS; row++) seen[0] += starts_group(video_row_setting(row));
        assert(seen[0] == 3 && !starts_group(video_row_setting(0)));
    }
    assert(k_settings[SET_RESAMPLING].count == 2 && k_settings[SET_RESAMPLING].fallback == 0);
    assert(value_index(SET_RESAMPLING, "standard") == 0 && value_index(SET_RESAMPLING, "High") == 1);
    assert(SET_RESAMPLING >= SETTINGS_ROWS_END && strlen(k_settings[SET_RESAMPLING].label) <= 15);
    assert(in_game_text(SET_RESAMPLING) && text_label(SET_RESAMPLING) == GAME_TEXT_RESAMPLING);
    /* Fall damage (issue #40): the game's by default, on Game Options (after
     * PC Settings' rows), its text keys after Resampling's. */
    assert(k_settings[SET_FALL_DAMAGE].count == 3 && k_settings[SET_FALL_DAMAGE].fallback == 0);
    assert(value_index(SET_FALL_DAMAGE, "original") == 0 && value_index(SET_FALL_DAMAGE, "Half") == 1 &&
           value_index(SET_FALL_DAMAGE, "off") == 2);
    assert(SET_FALL_DAMAGE == SETTINGS_ROWS_END && strlen(k_settings[SET_FALL_DAMAGE].label) <= 15);
    assert(in_game_text(SET_FALL_DAMAGE) && text_label(SET_FALL_DAMAGE) == GAME_TEXT_RESAMPLING + 3);
    /* Crosshair style and size (issue #42): the game's at full size by default,
     * on Game Options with Fall damage, their text keys after Fall damage's.
     * No "off": the game's own Crosshair row is that. */
    assert(k_settings[SET_CROSSHAIR].count == 5 && k_settings[SET_CROSSHAIR].fallback == 0);
    assert(value_index(SET_CROSSHAIR, "original") == 0 && value_index(SET_CROSSHAIR, "Dot") == 2 &&
           value_index(SET_CROSSHAIR, "circle") == 4 && value_index(SET_CROSSHAIR, "off") < 0);
    assert(k_settings[SET_CROSSHAIR_SIZE].count == 4 && k_settings[SET_CROSSHAIR_SIZE].fallback == 3);
    assert(value_index(SET_CROSSHAIR_SIZE, "full") == 3 && value_index(SET_CROSSHAIR_SIZE, "Tiny") == 0);
    assert(SET_CROSSHAIR == SETTINGS_ROWS_END + 1 && SET_CROSSHAIR_SIZE == SETTINGS_ROWS_END + 2);
    assert(strlen(k_settings[SET_CROSSHAIR].label) <= 15 && strlen(k_settings[SET_CROSSHAIR_SIZE].label) <= 15);
    assert(text_label(SET_CROSSHAIR) == text_values(SET_FALL_DAMAGE) + 3);
    assert(text_label(SET_CROSSHAIR_SIZE) == text_values(SET_CROSSHAIR) + 5);
    /* DLAA back on the menu (through Direct3D 12, issue #43). */
    assert(k_settings[SET_TAA].count == 3 && value_index(SET_TAA, "on") == 1 && value_index(SET_TAA, "DLAA") == 2);
    assert(value_index(SET_HEAT_HAZE, "original") == 1);
    assert(value_index(SET_HEAT_HAZE, "smooth") == 2);
    assert(value_index(SET_HEAT_HAZE, "sharp") == 2);
    assert(value_index(SET_HEAT_HAZE, "invalid") == -1);
    puts("PASS: Off/Xbox/Enhanced/GameCube modes retain the correct rendering paths and migrate saved legacy names");
    assert(k_settings[SET_SHADOWS].count == 2 && k_settings[SET_SHADOWS].fallback == 1);
    assert(value_index(SET_SHADOWS, "Original") == 0 && value_index(SET_SHADOWS, "xbox") == 0);   /* as saved to v0.7.54 */
    assert(value_index(SET_SHADOWS, "Enhanced") == 1);
    assert(value_index(SET_SHADOWS, "enhanced+") == 1);
    assert(value_index(SET_KEEP_DECALS, "off") == 0 && value_index(SET_KEEP_DECALS, "on") == 2);
    for (int setting = 0; setting < SETTING_COUNT; setting++) {
        if (!in_game_text(setting)) continue;
        /* Off/on rows show another's values, which must be the same words in the same file. */
        if (values_of(setting) != setting) {
            assert(in_game_text(values_of(setting)) && values_of(values_of(setting)) == values_of(setting) &&
                   k_settings[setting].values == k_settings[values_of(setting)].values);
            continue;
        }
        /* Clear of the weapon rows' labels, and every key it names below 128. */
        assert(text_values(setting) + k_settings[setting].count <= GAME_TEXT_WEAPONS ||
               text_label(setting) >= GAME_TEXT_WEAPONS + VIDEO_WEAPON_SLOTS);
        assert(text_values(setting) < 128);
        for (int other = 0; other < SETTING_COUNT; other++) {
            if (other == setting || !in_game_text(other)) continue;
            int key = text_label(other);
            assert(key < text_label(setting) || key >= text_values(setting) + k_settings[setting].count);
        }
    }
    assert(GAME_TEXT_WEAPONS + VIDEO_WEAPON_SLOTS <= 128);
    /* Cutscenes: 4:3 by default, as the console; "wide" opts in. */
    assert(in_game_text(SET_CUTSCENES) && text_label(SET_CUTSCENES) == GAME_TEXT_CUTSCENES);
    assert(k_settings[SET_CUTSCENES].count == 2 && k_settings[SET_CUTSCENES].fallback == 0);
    assert(value_index(SET_CUTSCENES, "original") == 0 && value_index(SET_CUTSCENES, "wide") == 1);
    video_settings_level("D:\\Data\\Levels\\Pod-12-S-City-Defend-Escape\\sc-12-a.atr");
    assert(shadow_indoor);
    video_settings_level("D:\\Data\\Levels\\Pod-05-Stealth-Entrance\\StealthPart1\\StealthPart1.atr");
    assert(shadow_indoor && !video_settings_indoor_level());   /* the fade, with outdoor reach */
    video_settings_level("D:\\Data\\Levels\\Pod-01-Through-The-Jungle\\pod01_03_ttjungle.atr");
    assert(!shadow_indoor);
    puts("PASS: Shadows is original or enhanced, older saved values carry over, and indoor state follows level changes");
    assert(k_settings[SET_CONTROLLER_AIM].fallback == 0);
    assert(k_settings[SET_CONTROLLER_AIM].count == 2);
    assert(value_index(SET_CONTROLLER_AIM, "original") == 0);
    assert(value_index(SET_CONTROLLER_AIM, "Modern") == 1);
    assert(value_index(SET_CONTROLLER_AIM, "invalid") == -1);
    assert(in_game_text(SET_CONTROLLER_AIM));
    assert(text_label(SET_CONTROLLER_AIM) > text_values(SET_SHADOWS) + 1);
    assert(text_values(SET_CONTROLLER_AIM) + 1 < 188);
    puts("PASS: controller aiming defaults to Original, supports Modern, and has distinct visible menu text");
    apply_dlaa_scene();
    assert(!dlaa_allowed);
    told_early = 0;
    video_settings_loading(1);
    assert(prepared > 1.33f && prepared < 1.34f);
    video_settings_screen(0, 0);
    assert(!dlaa_allowed);
    video_settings_loading(0);
    assert(dlaa_allowed && prepared == 0.0f);
    video_settings_cinema(1);
    assert(!dlaa_allowed);
    video_settings_cinema(0);
    assert(dlaa_allowed);
    video_settings_screen(1, 0);
    assert(!dlaa_allowed);
    assert(!told_early);
    puts("PASS: DLAA is suspended in the front end, loading screens and cutscenes and resumes in gameplay");
    puts("PASS: DLAA comes back with the picture's new shape, and a level's own shape is prepared while it loads");
    return 0;
}
