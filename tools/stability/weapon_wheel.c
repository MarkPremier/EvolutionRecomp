/* The weapon wheel's picking and picture (src/weapon_wheel.c). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "weapon_wheel_under_test.inc"

static uint32_t atlas[WHEEL_ATLAS_WIDTH * WHEEL_ATLAS_HEIGHT];
static float vertices[(WHEEL_VERTICES + 6) * WHEEL_FLOATS];
static uint8_t fnt[FNT_CORNERS + FNT_GLYPHS * 16];

static void make_font(void)
{
    int c;
    for (c = 0; c < FNT_GLYPHS; c++) {
        float size[2] = {20, 32}, corner[4] = {0.1f, 0.1f, 0.13f, 0.2f};
        memcpy(fnt + FNT_SIZES + c * 8, size, sizeof size);
        memcpy(fnt + FNT_CORNERS + c * 16, corner, sizeof corner);
    }
}

static void picking(void)
{
    int count, i, chosen;
    for (count = 1; count <= WHEEL_MAX; count++)
        for (i = 0; i < count; i++) {
            float a = 2 * PI * (float)i / (float)count;
            assert(weapon_wheel_pick(count, -1, sinf(a), cosf(a)) == i);
            /* The stick let go: the choice stays. */
            assert(weapon_wheel_pick(count, i, 0.1f, -0.2f) == i);
        }
    assert(weapon_wheel_pick(0, 3, 1, 0) == -1);
    assert(weapon_wheel_pick(4, -1, 0.3f, 0.3f) == -1);      /* at rest, nothing yet */
    assert(weapon_wheel_pick(4, 9, 0, 0) == -1);              /* a place that is gone */
    assert(weapon_wheel_pick(4, -1, 1, 0) == 1 && weapon_wheel_pick(4, -1, -1, 0) == 3);   /* clockwise */
    /* Just over the edge between places keeps the one it had; from either side. */
    for (i = -2; i <= 2; i++) {
        float a = PI / 4 + 0.05f * (float)i;
        chosen = weapon_wheel_pick(4, 0, sinf(a), cosf(a));
        assert(chosen == 0);
        assert(weapon_wheel_pick(4, 1, sinf(a), cosf(a)) == 1);
    }
    assert(weapon_wheel_pick(4, 0, 1, 0.1f) == 1);
    assert(weapon_wheel_pick(4, 3, 0.05f, 1) == 0);
    puts("PASS weapon wheel: picks by direction, keeps the choice at rest and at an edge");
}

static void picture(uint32_t pictures)
{
    WheelWeapon weapons[WHEEL_MAX];
    int count, chosen, i, k, n, most = 0, left, top;
    /* Of any shape: a pixel in one corner of each, one in a place that varies. */
    for (i = 0; i < WHEEL_MAX; i++) {
        weapon_wheel_picture_place(i + 1, 0, &left, &top);
        atlas[top * WHEEL_ATLAS_WIDTH + left] = 0xFF000000u;
        atlas[(top + i * 191 / 13) * WHEEL_ATLAS_WIDTH + left + (i * 5 % 14) * 255 / 13] = 0xFF000000u;
    }
    weapon_wheel_use_pictures(atlas, pictures);
    for (i = 0; i < WHEEL_MAX; i++) {
        weapons[i].id = i + 1;
        weapons[i].usable = i % 3 != 1;
        strcpy(weapons[i].ammo, i ? "100 / 200 / 100" : "");
    }
    s_font = 0;
    memset(fnt, 0, sizeof fnt);
    assert(!weapon_wheel_build(weapons, 5, 0, 0, 1, 1, vertices));   /* no font yet */
    assert(!weapon_wheel_font(atlas, fnt, sizeof fnt));           /* no widths: not the file expected */
    make_font();
    assert(!weapon_wheel_font(atlas, fnt, sizeof fnt - 1));
    assert(weapon_wheel_font(atlas, fnt, sizeof fnt));
    assert(atlas[(WHEEL_FONT_HEIGHT - 1) * WHEEL_ATLAS_WIDTH + WHEEL_FONT_WIDTH - 1] == 0xFFFFFFFFu && !atlas[0]);
    assert(!weapon_wheel_build(weapons, 0, 0, 0, 1, 1, vertices));
    for (count = 1; count <= WHEEL_MAX; count++)
        for (chosen = -1; chosen < count; chosen++) {
            n = weapon_wheel_build(weapons, count, chosen, count - 1, 0.5f, 1, vertices);
            assert(n > 0 && n % 3 == 0 && n <= WHEEL_VERTICES - 6);
            if (n > most) most = n;
            for (i = 0; i < n; i++) {
                const float *v = vertices + i * WHEEL_FLOATS;
                for (k = 0; k < WHEEL_FLOATS; k++) assert(isfinite(v[k]));
                /* On a 4:3 screen, whole. A picture's clear corners may leave the ring a little. */
                assert(sqrtf(v[0] * v[0] + v[1] * v[1]) < (pictures ? 0.48f : 0.445f));
                for (k = 2; k < WHEEL_FLOATS; k++) assert(v[k] >= 0 && v[k] <= 1);
                assert(v[7] <= 0.5f);                                            /* half faded in */
            }
        }
    /* Every picture has its own place, off the font's. */
    for (i = 0; i < 2 * WHEEL_MAX; i++) {
        weapon_wheel_picture_place(i % WHEEL_MAX + 1, i >= WHEEL_MAX, &left, &top);
        assert(left >= 0 && top >= WHEEL_FONT_HEIGHT && left + WHEEL_PICTURE_WIDTH <= WHEEL_ATLAS_WIDTH &&
               top + WHEEL_PICTURE_HEIGHT <= WHEEL_ATLAS_HEIGHT);
        assert(left / WHEEL_PICTURE_WIDTH + (top - WHEEL_FONT_HEIGHT) / WHEEL_PICTURE_HEIGHT * 4 == i);
    }
    printf("PASS weapon wheel: 1 to %d weapons drawn inside the picture by %s (at most %d vertices)\n", WHEEL_MAX,
           pictures ? "picture" : "name", most);
}

int main(void)
{
    picking();
    picture(0);
    picture((2u << WHEEL_MAX) - 2);
    return 0;
}
