#ifndef WEAPON_WHEEL_H
#define WEAPON_WHEEL_H

#include <stddef.h>
#include <stdint.h>

/* The weapon wheel's picture (issue #45): what is chosen for a stick
 * direction, and the triangles that show it. No guest memory, no renderer:
 * recomp_manual.c says which weapons and when, the toolkit's overlay
 * (nv2a_gpu_overlay) draws. */

#define WHEEL_MAX 14
#define WHEEL_FLOATS 8                  /* a vertex: x, y, u, v, red, green, blue, alpha */
#define WHEEL_VERTICES 24576            /* more than a full wheel takes */
#define WHEEL_FONT_WIDTH 512            /* the font's texture, the atlas' top left */
#define WHEEL_FONT_HEIGHT 256
#define WHEEL_PICTURE_WIDTH 256
#define WHEEL_PICTURE_HEIGHT 192
#define WHEEL_ATLAS_WIDTH (4 * WHEEL_PICTURE_WIDTH)
#define WHEEL_PLAIN_TOP (WHEEL_FONT_HEIGHT + 7 * WHEEL_PICTURE_HEIGHT)      /* under 14 pictures, and 14 pale */
#define WHEEL_PLAIN_WIDTH 256           /* the plain font's texture, drawn on the atlas WHEEL_PLAIN_SCALE times */
#define WHEEL_PLAIN_HEIGHT 128
#define WHEEL_PLAIN_SCALE 4
#define WHEEL_ATLAS_HEIGHT (WHEEL_PLAIN_TOP + WHEEL_PLAIN_HEIGHT * WHEEL_PLAIN_SCALE)

typedef struct WheelWeapon {
    int id;                             /* the game's weapon ID, 1 to 14 */
    int usable;                         /* it can be switched to: owned, with ammunition */
    char ammo[24];                      /* its counts as shown; empty: takes none */
} WheelWeapon;

/* The game's menu font: `atlas` (WHEEL_ATLAS_WIDTH x _HEIGHT, BGRA) with the
 * font's texture in its top left (a corner is made white here, for the plain
 * shapes) and the .fnt file. 0 if the file is not as expected. */
int weapon_wheel_font(uint32_t *atlas, const uint8_t *fnt, size_t size);

/* The font of the game's prompts, with ordinary small letters: its texture
 * (WHEEL_PLAIN_WIDTH x _HEIGHT, BGRA) is made larger with clean edges, its
 * gold white, into `atlas`; and its .fnt file. A few accented letters it lacks
 * are put together in `letters`. For weapon_wheel_text, which uses the menus'
 * font without it. 0 if the file is not as expected. */
int weapon_wheel_plain_font(uint32_t *atlas, uint32_t *letters, const uint8_t *fnt, size_t size);

/* A file of the game's archives into memory the caller frees; 0 if there is none. */
typedef int (*WheelRead)(void *context, const char *path, uint8_t **data, size_t *size);

/* Draws the weapons' models into `atlas` (weapon_pictures.c). Which came out:
 * a bit for each ID. */
uint32_t weapon_wheel_pictures(uint32_t *atlas, WheelRead read, void *context);

/* Which weapons the wheel shows by their picture in `atlas`; the others are
 * shown by name. */
void weapon_wheel_use_pictures(const uint32_t *atlas, uint32_t ids);

/* Where in the atlas a weapon's picture is: in colour, for the chosen one, or
 * pale, for the others. */
void weapon_wheel_picture_place(int id, int pale, int *left, int *top);

/* The place a stick at (x right, y up; -1 to 1) points to among `count`, the
 * first at the top and the others clockwise. A stick near rest keeps
 * `previous` (-1: none yet), and so does one barely over its edge. */
int weapon_wheel_pick(int count, int previous, float x, float y);

/* The wheel's vertices, at most WHEEL_VERTICES, into `out`; how many. `chosen`
 * and `in_hand` are places in `weapons` or -1; `shown` fades it in, 0 to 1,
 * and `lifted` moves the chosen one out of the ring. The frame behind it is
 * the overlay's to blur. Positions are from the picture's middle, right and
 * down, in its heights. */
int weapon_wheel_build(const WheelWeapon *weapons, int count, int chosen, int in_hand, float shown, float lifted,
                       float *out);

/* Lines of text for others (subtitles.c), UTF-8. A line's width at `size`, its
 * height; its vertices, centred on (x, y), six a letter at most; and a plain
 * rectangle's six. How many vertices went to `out`. */
float weapon_wheel_text_width(const char *text, size_t length, float size);
int weapon_wheel_text(const char *text, size_t length, float x, float y, float size, const float colour[4], float *out);
int weapon_wheel_plate(float left, float top, float right, float bottom, const float colour[4], float *out);

#endif
