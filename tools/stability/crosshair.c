/* Crosshair option (issue #42): the real image code, with the archives and
 * the renderer mocked. Writes crosshair_preview.bmp (every style at each
 * size, on grey) for a look. */
#include <windows.h>
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define COUNT(a) ((int)(sizeof a / sizeof *a))
enum { SET_CROSSHAIR, SET_CROSSHAIR_SIZE, SETTING_COUNT };
static int s_values[SETTING_COUNT];
#include "weapon_wheel.h"
#include "crosshair_values_under_test.inc"

typedef struct Buffer { uint8_t *data; size_t size, capacity; } Buffer;
typedef struct Trees { int open; } Trees;
static int archives_present = 1;
static int trees_open(Trees *trees, const char *game_dir) { (void)game_dir; trees->open = 1; return archives_present; }
static void trees_close(Trees *trees) { trees->open = 0; }
/* A DXT3 .tgax: 64-byte header, then a top level whose every block is solid
 * colour 0xF800 (red) at alpha 15 inside the middle half and 0 outside. */
static int trees_read(Trees *trees, const char *path, Buffer *out)
{
    int side = strstr(path, "maintarget") ? 32 : 64, blocks = side / 4, bx, by;
    assert(trees->open);
    out->size = 64 + (size_t)side * side;
    out->data = (uint8_t *)calloc(1, out->size);
    for (by = 0; by < blocks; by++)
        for (bx = 0; bx < blocks; bx++) {
            uint8_t *block = out->data + 64 + (by * blocks + bx) * 16;
            int inside = bx >= blocks / 4 && bx < blocks * 3 / 4 && by >= blocks / 4 && by < blocks * 3 / 4;
            memset(block, inside ? 0xFF : 0, 8);
            block[8] = 0x00; block[9] = 0xF8;   /* c0 = pure red */
        }
    return 1;
}

static float aspect = 16.0f / 9;
static float aspect_ratio(void) { return aspect; }
static struct { uint64_t hash; uint32_t width, height, levels, pixels[2048 * 1024 * 4 / 3 + 1]; int set; } overrides[4];
void nv2a_gpu_set_texture_override(uint64_t hash, const uint32_t *bgra, uint32_t width, uint32_t height, uint32_t levels)
{
    int at = hash == 0x447D2701C6F881E5ull ? 0 : hash == 0xA94D30216BDA9B4Cull ? 1 : hash == 0x517D9416F4268B99ull ? 2 : 3;
    size_t count = 0;
    uint32_t level;
    assert(at < 3 || hash == 0xC660B80E4148D4F0ull);
    for (level = 0; bgra && level < levels; level++)
        count += (size_t)(width >> level ? width >> level : 1) * (height >> level ? height >> level : 1);
    overrides[at].hash = hash; overrides[at].set = bgra != NULL;
    overrides[at].width = width; overrides[at].height = height; overrides[at].levels = levels;
    if (bgra) memcpy(overrides[at].pixels, bgra, count * 4);
}
/* The wheel's letters, read beside the crosshairs. */
int weapon_wheel_font(uint32_t *atlas, const uint8_t *fnt, size_t size) { (void)atlas; (void)fnt; (void)size; return 0; }
int weapon_wheel_plain_font(uint32_t *atlas, const uint32_t *letters, const uint8_t *fnt, size_t size) { (void)atlas; (void)letters; (void)fnt; (void)size; return 0; }
uint32_t weapon_wheel_pictures(uint32_t *atlas, WheelRead read, void *context) { (void)atlas; (void)read; (void)context; return 0; }
void weapon_wheel_use_pictures(const uint32_t *atlas, uint32_t ids) { (void)atlas; (void)ids; }
void nv2a_gpu_overlay_image(const uint32_t *bgra, uint32_t width, uint32_t height) { (void)bgra; (void)width; (void)height; }
#include "crosshair_under_test.inc"

static uint32_t at(int which, int x, int y) { return overrides[which].pixels[y * overrides[which].width + x]; }
static unsigned alpha_at(int which, int x, int y) { return at(which, x, y) >> 24; }

/* A player's picture: `colour` in the middle half, clear outside, for own_picture to free. */
static uint32_t *own_image(int width, int height, uint32_t colour)
{
    uint32_t *pixels = (uint32_t *)calloc((size_t)width * height, 4);
    int x, y;
    for (y = height / 4; y < height * 3 / 4; y++)
        for (x = width / 4; x < width * 3 / 4; x++) pixels[y * width + x] = colour;
    return pixels;
}

static uint32_t sheet[5 * 136 * 4 * 136];
static void preview(int style, int size)
{
    int x, y, ox = style * 136 + 4, oy = size * 136 + 4;
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            uint32_t p = overrides[0].set ? at(0, x, y) : 0;
            unsigned a = p >> 24, c, out = 0;
            for (c = 0; c < 3; c++) out |= ((p >> (8 * c) & 255) * a + 90 * (255 - a)) / 255 << (8 * c);
            sheet[(oy + y) * (5 * 136) + ox + x] = out;
        }
}

int main(void)
{
    int style, size, level, side;
    load_crosshairs("game");
    assert(s_crosshair_loaded && s_rocket_loaded);
    /* The decode: red inside the middle half, clear outside; the mean colour taken. */
    assert(s_crosshair_original[16 * 32 + 16] == 0xFFFF0000u && s_crosshair_original[0] >> 24 == 0);
    assert(s_crosshair_colour == 0xFFFF0000u);

    /* Original at full size: the game's own images. */
    s_values[SET_CROSSHAIR] = 0; s_values[SET_CROSSHAIR_SIZE] = COUNT(k_crosshair_sizes) - 1;
    overrides[0].set = overrides[1].set = 1;
    apply_crosshair();
    assert(!overrides[0].set && !overrides[1].set);


    /* Original at half size: the solid middle half now covers the middle quarter. */
    s_values[SET_CROSSHAIR] = 0; s_values[SET_CROSSHAIR_SIZE] = 1;
    apply_crosshair();
    assert(overrides[0].set && overrides[0].width == 128 && overrides[0].levels == 8);
    assert(alpha_at(0, 64, 64) == 255 && alpha_at(0, 40, 64) == 0 && alpha_at(0, 64, 88) == 0);
    assert(overrides[1].set && alpha_at(1, 64, 64) == 255 && alpha_at(1, 40, 40) == 0);   /* reticle sized too */

    /* Drawn styles at full size, in the original's colour. */
    s_values[SET_CROSSHAIR_SIZE] = COUNT(k_crosshair_sizes) - 1;
    s_values[SET_CROSSHAIR] = 1;   /* cross */
    apply_crosshair();
    assert(at(0, 64, 64) == 0xFFFF0000u && alpha_at(0, 64, 20) == 255 && alpha_at(0, 20, 20) == 0);
    assert(!overrides[1].set);   /* the reticle as it is */
    s_values[SET_CROSSHAIR] = 2;   /* dot */
    apply_crosshair();
    assert(alpha_at(0, 64, 64) == 255 && alpha_at(0, 64, 40) == 0);
    s_values[SET_CROSSHAIR] = 3;   /* x */
    apply_crosshair();
    assert(alpha_at(0, 64, 64) == 255 && alpha_at(0, 30, 30) == 255 && alpha_at(0, 64, 30) == 0);
    s_values[SET_CROSSHAIR] = 4;   /* circle */
    apply_crosshair();
    assert(alpha_at(0, 64, 64) == 0 && alpha_at(0, 64, 64 - 35) == 255 && alpha_at(0, 64, 4) == 0);

    /* A quarter-size cross stays inside the middle quarter. */
    s_values[SET_CROSSHAIR] = 1; s_values[SET_CROSSHAIR_SIZE] = 0;
    apply_crosshair();
    assert(alpha_at(0, 64, 64) == 255 && alpha_at(0, 64, 40) == 0 && alpha_at(0, 64, 56) == 255);

    /* The player's own picture (issue #64): at a smaller size it is theirs that
     * is made small, in a square that keeps its detail; at full size the
     * renderer draws their file; a drawn style is still that; gone, the game's. */
    s_values[SET_CROSSHAIR] = 0; s_values[SET_CROSSHAIR_SIZE] = 1;
    own_picture(CROSSHAIR_HASH, own_image(256, 256, 0xFF00FF00u), 256, 256);
    assert(overrides[0].set && overrides[0].width == 512 && overrides[0].levels == 10);
    assert(at(0, 256, 256) == 0xFF00FF00u && alpha_at(0, 180, 256) == 0 && alpha_at(0, 200, 256) == 255);
    assert(at(1, 64, 64) == 0xFFFF0000u);                          /* the reticle has no file */
    own_picture(ROCKET_RETICLE_HASH, own_image(2048, 1024, 0xFF0000FFu), 2048, 1024);   /* halved to 512x256 */
    assert(overrides[1].width == 1024 && at(1, 512, 512) == 0xFF0000FFu && alpha_at(1, 300, 512) == 0);
    s_values[SET_CROSSHAIR_SIZE] = COUNT(k_crosshair_sizes) - 1;
    apply_crosshair();
    assert(!overrides[0].set && !overrides[1].set);
    s_values[SET_CROSSHAIR] = 2;
    apply_crosshair();
    assert(overrides[0].width == 128 && at(0, 64, 64) == 0xFFFF0000u);
    s_values[SET_CROSSHAIR] = 0; s_values[SET_CROSSHAIR_SIZE] = 1;
    own_picture(CROSSHAIR_HASH, NULL, 0, 0); own_picture(ROCKET_RETICLE_HASH, NULL, 0, 0);
    assert(overrides[0].width == 128 && at(0, 64, 64) == 0xFFFF0000u && at(1, 64, 64) == 0xFFFF0000u);

    /* A scope on a wide screen: theirs, in the middle three quarters, black
     * beside it; on a 4:3 one the renderer draws the file itself. */
    own_picture(0x517D9416F4268B99ull, own_image(1024, 1024, 0xFF00FF00u), 1024, 1024);
    assert(overrides[2].set && overrides[2].width == 2048 && overrides[2].height == 1024);
    assert(at(2, 1024, 512) == 0xFF00FF00u && at(2, 100, 512) == 0xFF000000u && alpha_at(2, 400, 512) == 0);
    assert(at(2, 1024 - 380, 512) == 0xFF00FF00u && alpha_at(2, 1024 - 390, 512) == 0);   /* a circle stays one */
    aspect = 4.0f / 3; apply_scopes();
    assert(!overrides[2].set);
    aspect = 16.0f / 9; own_picture(0x517D9416F4268B99ull, NULL, 0, 0);
    assert(!overrides[2].set);                                     /* no game's here to widen */
    s_values[SET_CROSSHAIR] = 1; s_values[SET_CROSSHAIR_SIZE] = 0;
    apply_crosshair();

    /* Mip levels: halves down to 1x1, alpha averaged, never wrongly clear. */
    {
        const uint32_t *level_pixels = overrides[0].pixels;
        for (level = 0, side = 128; side >= 1; level++, side /= 2) level_pixels += side * side;
        assert(level == 8);
        assert(level_pixels[-1] >> 24 > 0);
    }

    /* No archives: original stays the game's; drawn styles still work. */
    archives_present = 0; s_crosshair_loaded = s_rocket_loaded = 0;
    load_crosshairs("missing");
    s_values[SET_CROSSHAIR] = 0; s_values[SET_CROSSHAIR_SIZE] = 1;
    apply_crosshair();
    assert(!overrides[0].set && !overrides[1].set);
    s_values[SET_CROSSHAIR] = 2;
    apply_crosshair();
    assert(overrides[0].set && alpha_at(0, 64, 64) == 255);
    archives_present = 1; load_crosshairs("game");

    /* Preview sheet: rows are sizes, columns styles. */
    for (size = 0; size < COUNT(k_crosshair_sizes); size++)
        for (style = 0; style < COUNT(k_crosshairs); style++) {
            s_values[SET_CROSSHAIR] = style; s_values[SET_CROSSHAIR_SIZE] = size;
            apply_crosshair();
            if (!overrides[0].set) {   /* the game's own: shown as the decoded original */
                Picture game = {s_crosshair_original, 32, 32};
                crosshair_image(0, 1.0f, &game, 128, overrides[0].pixels);
                overrides[0].width = 128; overrides[0].set = 1;
            }
            if (overrides[0].width != 128) overrides[0].set = 0;
            preview(style, size);
        }
    {
        BITMAPFILEHEADER file = {0}; BITMAPINFOHEADER info = {0};
        FILE *out = fopen("crosshair_preview.bmp", "wb");
        assert(out);
        file.bfType = 0x4D42; file.bfOffBits = sizeof file + sizeof info; file.bfSize = file.bfOffBits + sizeof sheet;
        info.biSize = sizeof info; info.biWidth = 5 * 136; info.biHeight = -4 * 136; info.biPlanes = 1; info.biBitCount = 32;
        fwrite(&file, sizeof file, 1, out); fwrite(&info, sizeof info, 1, out); fwrite(sheet, sizeof sheet, 1, out);
        fclose(out);
    }
    puts("PASS: crosshair styles, sizes and the game's own images reach the renderer, with mip levels, in the original's colour");
    return 0;
}
