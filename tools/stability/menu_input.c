/* Menus acting on the press and the controllers' pictures (issue #63). */
#include <windows.h>
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/video_settings.h"
#include "../../src/pad_pictures.c"
static uint8_t memory[0x260000];
static intptr_t g_xbox_mem_offset;
static int menu_now;
static void follow_menus(void);
static int pad_kind, keyboard, replaced = -1, overrides, cleared;
int xbox_InputPadKind(void) { return pad_kind; }
int xbox_InputKeyboardInUse(void) { return keyboard; }
int xbox_KbmInputDown(int code) { (void)code; return 0; }
void nv2a_gpu_set_texture_replacements(int on) { replaced = on; }
void nv2a_gpu_set_texture_override(uint64_t hash, const uint32_t *bgra, uint32_t width, uint32_t height, uint32_t levels)
{
    (void)hash;
    if (!bgra) { cleared++; return; }
    assert(width == height && width >> (levels - 1) == 1);
    overrides++;
}
#include "menu_input_under_test.inc"

static void follow_menus(void) { s_in_menu = menu_now; }

static uint32_t held, not_held, down, up;
/* A frame of the game's: its mapper (sub_0002F580) between the two hooks. */
static void frame(uint32_t buttons)
{
    uint32_t before;
    video_settings_pads_before();
    before = *pad_word(0, 0x18);
    *pad_word(0, 0) = 1;
    *pad_word(0, 0x18) = buttons;
    *pad_word(0, 0x1C) = buttons ^ 0xFFFFFF;
    *pad_word(0, 0x20) = buttons & ~before;
    *pad_word(0, 0x24) = ~buttons & before;
    video_settings_pads_after();
    held = *pad_word(0, 0x18); not_held = *pad_word(0, 0x1C); down = *pad_word(0, 0x20); up = *pad_word(0, 0x24);
}

int main(void)
{
    enum { A = 0x1000, START = 0x200 };
    int kind, picture;
    g_xbox_mem_offset = (intptr_t)memory;

    /* In play, the game's own: a button comes up as it is let go. */
    assert(k_settings[SET_ICONS].fallback == ICONS_DISC);
    menu_now = 0;
    frame(A); assert(held == A && down == A && !up);
    frame(0); assert(!held && !down && up == A);

    /* In a menu: once, as it goes down, and not again as it comes up. */
    menu_now = 1;
    frame(A); assert(held == A && up == A);
    frame(A); assert(held == A && !up && !down);
    frame(0); assert(!held && !up);
    frame(START); assert(up == START);
    frame(START | A); assert(up == A);          /* one pressed while another is held */

    /* The menu gone with both still down: play is told of neither until each is let go. */
    menu_now = 0;
    frame(START | A); assert(!held && not_held == 0xFFFFFF && !down && !up);
    frame(START | A | 1); assert(held == 1 && down == 1 && !up);
    frame(START); assert(!held && up == 1);
    frame(START | A); assert(held == A && down == A);        /* pressed afresh: the game's */
    frame(A); assert(held == A && !up);
    frame(0); assert(!held && up == A);
    frame(START); assert(held == START && down == START);
    frame(0); assert(up == START && !s_pads_owed[0]);

    /* A loading screen is no menu; a pad pulled out owes nothing. */
    menu_now = 1; s_loading = 1;
    frame(A); assert(!up && down == A);
    frame(0); assert(up == A);
    s_loading = 0;
    frame(A); assert(s_pads_owed[0] == A);
    *pad_word(0, 0) = 0; video_settings_pads_after(); assert(!s_pads_owed[0]);
    puts("PASS: menus act once on a press, and a button that closed one is not play's until let go");

    /* Which pictures: by the setting, or on auto by what is in use. */
    s_values[SET_ICONS] = ICONS_DISC; assert(wanted_pictures() == PICTURES_DISC);
    apply_icons(); assert(!replaced && !overrides && !cleared);
    s_values[SET_ICONS] = ICONS_PC; apply_icons(); assert(replaced == 1 && !overrides && !cleared);
    s_values[SET_ICONS] = ICONS_AUTO; keyboard = 1; assert(wanted_pictures() == PICTURES_KEYBOARD);
    s_pad_page = 1; assert(wanted_pictures() == PAD_XBOX);
    s_pad_page = 0; keyboard = 0;
    pad_kind = 1; assert(wanted_pictures() == PAD_XBOX);
    pad_kind = 2; assert(wanted_pictures() == PAD_PLAYSTATION);
    pad_kind = 3; assert(wanted_pictures() == PAD_NINTENDO);
    pad_kind = 4; assert(wanted_pictures() == PAD_NINTENDO_LABELS);
    pad_kind = 2; apply_icons(); assert(!replaced && overrides == PAD_PICTURES);
    apply_icons(); assert(overrides == PAD_PICTURES);          /* made only when they change */
    keyboard = 1; apply_icons(); assert(replaced == 1 && cleared == PAD_PICTURES);
    s_values[SET_ICONS] = ICONS_NINTENDO; assert(wanted_pictures() == PAD_NINTENDO);
    s_values[SET_ICONS] = ICONS_MODERN; assert(wanted_pictures() == PAD_XBOX);
    s_values[SET_ICONS] = ICONS_PLAYSTATION; assert(wanted_pictures() == PAD_PLAYSTATION);

    /* Every picture: something in it, its corners clear, its last level one pixel. */
    for (kind = 0; kind < PAD_KINDS; kind++)
        for (picture = 0; picture < PAD_PICTURES; picture++) {
            uint32_t size, levels, i, solid = 0, *pixels = pad_picture(kind, picture, &size, &levels);
            assert(pixels && size >> (levels - 1) == 1);
            for (i = 0; i < size * size; i++) solid += pixels[i] >> 24 == 255;
            assert(solid > size * size / 10 && !(pixels[0] >> 24) && !(pixels[size * size - 1] >> 24));
            free(pixels);
        }
    assert(!strcmp(face_letter(PAD_NINTENDO, BOTTOM), "B") && !strcmp(face_letter(PAD_NINTENDO_LABELS, BOTTOM), "A"));
    puts("PASS: button icons follow the setting, the pad and the keyboard, and every picture is drawn");
    return 0;
}
