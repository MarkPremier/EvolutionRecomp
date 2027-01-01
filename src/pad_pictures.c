/* Pictures of today's controllers, drawn here from plain shapes: no maker's
 * art or logo, and nothing to ship beside the program.
 *
 * A picture is a square, 0 to 1 across and down. Each shape is a distance (in
 * the picture's units, negative inside) painted over what is there, its edge
 * softened over a pixel. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "pad_pictures.h"

const uint64_t k_pad_picture_hashes[PAD_PICTURES] = {
    0x0C15F9200FA31C67ull, 0x2398CE35D5513E3Eull, 0xC93F60FFF719369Dull, 0xAE1E522FF2851B3Bull,
    0x36CDF7F0B47AE2B2ull, 0x52E77FCD67C8A3FDull, 0xDD146F865FB68B45ull, 0xD1443AD02D0BF8E8ull,
    0x83CB91959AE771FAull, 0xDEE833C1332DADE6ull, 0x89FA67573E0F3F67ull, 0x256B2E3DFDD6EA16ull,
    0xD37B47968F79C21Full, 0xB14DD1762B7F7432ull, 0x5FDB7E0E0F07EC99ull, 0x75D5F8054E4E46DAull,
    0x36D4876EBDEF165Full, 0xCC8453D2306E5817ull,
};

typedef struct Canvas {
    float *pixels;          /* red, green, blue (times alpha), alpha */
    int size;
} Canvas;

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* `color` (0xRRGGBB) where the distance is negative, darker towards the
 * bottom by `shade`. */
static void paint(Canvas *c, int x, int y, float distance, uint32_t color, float alpha, float shade)
{
    float cover = clamp01(0.5f - distance * c->size) * alpha, light, *p = c->pixels + 4 * (y * c->size + x);
    int i;
    if (cover <= 0) return;
    light = 1 - shade * (y + 0.5f) / c->size;
    for (i = 0; i < 3; i++) p[i] = p[i] * (1 - cover) + ((color >> (16 - 8 * i)) & 255) / 255.0f * light * cover;
    p[3] = p[3] * (1 - cover) + cover;
}

#define EACH_PIXEL(c, px, py) \
    for (int y = 0; y < (c)->size; y++) for (int x = 0; x < (c)->size; x++) \
        for (float px = (x + 0.5f) / (c)->size, py = (y + 0.5f) / (c)->size, once = 1; once > 0; once = 0)

static float to_disc(float x, float y, float cx, float cy, float r) { return hypotf(x - cx, y - cy) - r; }

static float to_line(float x, float y, float x0, float y0, float x1, float y1)
{
    float dx = x1 - x0, dy = y1 - y0, length = dx * dx + dy * dy;
    float t = length > 0 ? clamp01(((x - x0) * dx + (y - y0) * dy) / length) : 0;
    return hypotf(x - x0 - t * dx, y - y0 - t * dy);
}

/* A box with corners rounded by `r`, turned by `angle`. */
static float to_box(float x, float y, float cx, float cy, float hw, float hh, float r, float angle)
{
    float c = cosf(angle), s = sinf(angle), u = x - cx, v = y - cy;
    float qx = fabsf(u * c + v * s) - hw + r, qy = fabsf(v * c - u * s) - hh + r;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return hypotf(ox, oy) + (in < 0 ? in : 0) - r;
}

static float to_triangle(float x, float y, const float *p)
{
    float best = 1e9f, side = 0;
    int i, inside = 1;
    for (i = 0; i < 3; i++) {
        const float *a = p + 2 * i, *b = p + 2 * ((i + 1) % 3);
        float d = to_line(x, y, a[0], a[1], b[0], b[1]), turn = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
        if (d < best) best = d;
        if (i && turn * side < 0) inside = 0;
        side = turn;
    }
    return inside ? -best : best;
}

/* Two shapes as one, the corner between them filled over `k`. */
static float merge(float a, float b, float k)
{
    float h = clamp01(0.5f + 0.5f * (b - a) / k);
    return b * (1 - h) + a * h - k * h * (1 - h);
}

static void disc(Canvas *c, float cx, float cy, float r, uint32_t color, float shade)
{
    EACH_PIXEL(c, px, py) paint(c, x, y, to_disc(px, py, cx, cy, r), color, 1, shade);
}

static void ring(Canvas *c, float cx, float cy, float r, float width, uint32_t color)
{
    EACH_PIXEL(c, px, py) paint(c, x, y, fabsf(to_disc(px, py, cx, cy, r)) - width / 2, color, 1, 0);
}

static void box(Canvas *c, float cx, float cy, float hw, float hh, float r, float angle, uint32_t color, float shade)
{
    EACH_PIXEL(c, px, py) paint(c, x, y, to_box(px, py, cx, cy, hw, hh, r, angle), color, 1, shade);
}

/* ---- letters: strokes between points on a grid of 5 by 7, "xy" each ---- */

static const char *glyph(char letter)
{
    switch (letter) {
    case 'A': return "062046 1434";
    case 'B': return "06003041423303 3344453606";
    case 'L': return "000646";
    case 'R': return "06003041423303 2346";
    case 'T': return "0040 2026";
    case 'X': return "0046 4006";
    case 'Y': return "002340 2326";
    case 'Z': return "00400646";
    case '1': return "112026 1636";
    case '2': return "0110304142" "0646";
    default: return "";
    }
}

/* `text` with its middle at cx, cy and letters `height` tall. */
static void letters(Canvas *c, const char *text, float cx, float cy, float height, float width, uint32_t color)
{
    float unit = height / 6, step = unit * 5.6f, left = cx - ((strlen(text) - 1) * step + unit * 4) / 2, top = cy - height / 2;
    EACH_PIXEL(c, px, py) {
        float best = 1e9f;
        const char *t, *p;
        for (t = text; *t; t++)
            for (p = glyph(*t); p[0] && p[1]; ) {
                if (*p == ' ') { p++; continue; }
                if (p[2] && p[2] != ' ') {
                    float x0 = left + (t - text) * step;
                    float d = to_line(px, py, x0 + (p[0] - '0') * unit, top + (p[1] - '0') * unit,
                                      x0 + (p[2] - '0') * unit, top + (p[3] - '0') * unit);
                    if (d < best) best = d;
                }
                p += 2;
            }
        paint(c, x, y, best - width / 2, color, 1, 0);
    }
}

/* ---- the face buttons ---- */

enum { BOTTOM, RIGHT_SIDE, LEFT_SIDE, TOP };        /* as the game's A, B, X and Y are placed */

/* A PlayStation button's shape, drawn as an outline. */
static void shape(Canvas *c, int place, float cx, float cy, float r, float width)
{
    static const uint32_t k_colors[] = {0x8FB4F0, 0xF07C84, 0xE59BD0, 0x5FD0B4};
    const float up[6] = {cx, cy - r, cx + r * 0.94f, cy + r * 0.68f, cx - r * 0.94f, cy + r * 0.68f};
    float s = r * 0.76f;
    EACH_PIXEL(c, px, py) {
        float d, e;
        if (place == RIGHT_SIDE) d = fabsf(to_disc(px, py, cx, cy, r * 0.92f));
        else if (place == TOP) d = fabsf(to_triangle(px, py, up));
        else if (place == LEFT_SIDE) d = fabsf(to_box(px, py, cx, cy, s, s, 0.001f, 0));
        else {
            d = to_line(px, py, cx - s, cy - s, cx + s, cy + s);
            e = to_line(px, py, cx + s, cy - s, cx - s, cy + s);
            if (e < d) d = e;
        }
        paint(c, x, y, d - width / 2, k_colors[place], 1, 0);
    }
}

/* The letter on the button at `place`. */
static const char *face_letter(int kind, int place)
{
    static const char *const k_xbox[] = {"A", "B", "X", "Y"}, *const k_nintendo[] = {"B", "A", "Y", "X"};
    return (kind == PAD_NINTENDO ? k_nintendo : k_xbox)[place];
}

static void face_icon(Canvas *c, int kind, int place)
{
    static const uint32_t k_colors[] = {0x5DBB46, 0xE0403A, 0x2F7FE0, 0xF2B52C};
    disc(c, 0.5f, 0.5f, 0.47f, 0xE8E8EC, 0.25f);
    if (kind == PAD_PLAYSTATION) {
        disc(c, 0.5f, 0.5f, 0.435f, 0x26282E, 0.3f);
        shape(c, place, 0.5f, place == TOP ? 0.53f : 0.5f, 0.235f, 0.07f);
    } else if (kind == PAD_XBOX) {
        disc(c, 0.5f, 0.5f, 0.435f, k_colors[place], 0.35f);
        letters(c, face_letter(kind, place), 0.5f, 0.5f, 0.46f, 0.1f, 0xFFFFFF);
    } else {
        disc(c, 0.5f, 0.5f, 0.435f, 0x3A3B40, 0.35f);
        letters(c, face_letter(kind, place), 0.5f, 0.5f, 0.46f, 0.1f, 0xFFFFFF);
    }
}

/* ---- shoulder buttons, sticks and the direction pad ---- */

/* The disc's L and R fill the left three quarters of their pictures, their
 * line's text starting beside them: these keep to it too. */
static void trigger_icon(Canvas *c, int kind, int right)
{
    static const char *const k_names[][2] = {{"LT", "RT"}, {"L2", "R2"}, {"ZL", "ZR"}, {"ZL", "ZR"}};
    EACH_PIXEL(c, px, py) {
        /* Round at the top as a trigger is, flat at the bottom. */
        float d = py < 0.5f ? to_box(px, py, 0.375f, 0.5f, 0.365f, 0.47f, 0.3f, 0)
                            : to_box(px, py, 0.375f, 0.5f, 0.365f, 0.47f, 0.07f, 0);
        paint(c, x, y, d, 0xE8E8EC, 1, 0.25f);
        paint(c, x, y, d + 0.04f, 0x2B2D33, 1, 0.3f);
    }
    letters(c, k_names[kind][right], 0.375f, 0.55f, 0.29f, 0.07f, 0xFFFFFF);
}

static void bumper_icon(Canvas *c, int kind, int right)
{
    static const char *const k_names[][2] = {{"LB", "RB"}, {"L1", "R1"}, {"L", "R"}, {"L", "R"}};
    box(c, 0.5f, 0.5f, 0.49f, 0.31f, 0.18f, 0, 0xE8E8EC, 0.25f);
    box(c, 0.5f, 0.5f, 0.45f, 0.27f, 0.145f, 0, 0x2B2D33, 0.3f);
    letters(c, k_names[kind][right], 0.5f, 0.5f, 0.33f, 0.08f, 0xFFFFFF);
}

/* An arrow head, its tip at tx, ty, pointing along dx, dy. */
static void arrow(Canvas *c, float tx, float ty, float dx, float dy, float size, uint32_t color)
{
    float bx = tx - dx * size, by = ty - dy * size, w = size * 0.8f;
    const float p[6] = {tx, ty, bx - dy * w, by + dx * w, bx + dy * w, by - dx * w};
    EACH_PIXEL(c, px, py) paint(c, x, y, to_triangle(px, py, p) - 0.012f, color, 1, 0);
}

enum { SIDEWAYS, UP_AND_DOWN, PRESSED };
#define ARROWS 0xFFD36A

static void stick_icon(Canvas *c, int right, int way)
{
    float cy = way == PRESSED ? 0.6f : 0.5f, r = way == PRESSED ? 0.36f : 0.29f;
    disc(c, 0.5f, cy, r, 0xE8E8EC, 0.25f);
    disc(c, 0.5f, cy, r - 0.03f, 0x1E1F24, 0);
    disc(c, 0.5f, cy, r - 0.075f, 0x45474F, 0.45f);
    letters(c, right ? "R" : "L", 0.5f, cy, 0.24f, 0.06f, 0xFFFFFF);
    if (way == PRESSED) arrow(c, 0.5f, 0.24f, 0, 1, 0.2f, ARROWS);
    if (way == SIDEWAYS) { arrow(c, 0.02f, 0.5f, -1, 0, 0.14f, ARROWS); arrow(c, 0.98f, 0.5f, 1, 0, 0.14f, ARROWS); }
    if (way == UP_AND_DOWN) { arrow(c, 0.5f, 0.02f, 0, -1, 0.14f, ARROWS); arrow(c, 0.5f, 0.98f, 0, 1, 0.14f, ARROWS); }
}

static void cross(Canvas *c, float cx, float cy, float reach, float half, float r, uint32_t color, float shade)
{
    EACH_PIXEL(c, px, py) {
        float a = to_box(px, py, cx, cy, reach, half, r, 0), b = to_box(px, py, cx, cy, half, reach, r, 0);
        paint(c, x, y, a < b ? a : b, color, 1, shade);
    }
}

static void dpad_icon(Canvas *c, int way)
{
    cross(c, 0.5f, 0.5f, 0.47f, 0.18f, 0.06f, 0xE8E8EC, 0.25f);
    cross(c, 0.5f, 0.5f, 0.435f, 0.145f, 0.04f, 0x2B2D33, 0.3f);
    if (way == SIDEWAYS) { arrow(c, 0.11f, 0.5f, -1, 0, 0.17f, ARROWS); arrow(c, 0.89f, 0.5f, 1, 0, 0.17f, ARROWS); }
    else { arrow(c, 0.5f, 0.11f, 0, -1, 0.17f, ARROWS); arrow(c, 0.5f, 0.89f, 0, 1, 0.17f, ARROWS); }
}

/* ---- the whole pad, where the disc's stands in its picture ---- */

static float to_body(int kind, float x, float y)
{
    float side = x < 0.5f ? x : 1 - x, core, grip;
    if (kind == PAD_PLAYSTATION) {
        core = to_box(x, y, 0.5f, 0.485f, 0.37f, 0.175f, 0.13f, 0);
        grip = to_line(side, y, 0.225f, 0.5f, 0.165f, 0.79f) - 0.105f;
        return merge(core, grip, 0.12f);
    }
    core = to_box(x, y, 0.5f, 0.49f, 0.35f, 0.2f, 0.16f, 0);
    if (kind == PAD_XBOX) grip = to_line(side, y, 0.26f, 0.5f, 0.18f, 0.775f) - 0.12f;
    else grip = to_line(side, y, 0.25f, 0.5f, 0.19f, 0.765f) - 0.125f;
    return merge(core, grip, 0.14f);
}

static void stick(Canvas *c, float cx, float cy, float r)
{
    disc(c, cx, cy, r, 0x0E0F12, 0);
    ring(c, cx, cy, r * 0.93f, r * 0.12f, 0x5A5D66);
    disc(c, cx, cy, r * 0.72f, 0x3A3C43, 0.4f);
    disc(c, cx, cy, r * 0.5f, 0x24262B, 0);
}

static void whole_pad(Canvas *c, int kind)
{
    static const uint32_t k_xbox[] = {0x5DBB46, 0xE0403A, 0x2F7FE0, 0xF2B52C};
    static const float k_at[][2] = {{0, 1}, {1, 0}, {-1, 0}, {0, -1}};
    const int sony = kind == PAD_PLAYSTATION;
    const uint32_t shell = sony ? 0xF1F2F5 : kind == PAD_XBOX ? 0x3B3E46 : 0x4A4B50, rim = sony ? 0x8D93A0 : 0xA9ADB8;
    const float fx = 0.745f, fy = sony ? 0.415f : 0.42f, spread = 0.062f, button = 0.033f;
    int i, side;
    for (side = -1; side <= 1; side += 2) {             /* triggers, then bumpers, behind the shell */
        box(c, 0.5f + side * 0.265f, 0.3f, 0.08f, 0.05f, 0.035f, side * 0.12f, 0x191A1E, 0);
        box(c, 0.5f + side * 0.255f, 0.327f, 0.125f, 0.035f, 0.028f, side * 0.14f, sony ? 0xB9BEC9 : 0x62656F, 0);
    }
    EACH_PIXEL(c, px, py) {
        float d = to_body(kind, px, py);
        paint(c, x, y, d, rim, 1, 0.3f);
        paint(c, x, y, d + 0.009f, shell, 1, sony ? 0.18f : 0.45f);
        if (sony) {                                     /* the dark middle, under the sticks */
            float mid = merge(to_box(px, py, 0.5f, 0.58f, 0.2f, 0.075f, 0.06f, 0),
                              to_box(px, py, 0.5f, 0.68f, 0.13f, 0.1f, 0.05f, 0), 0.05f);
            paint(c, x, y, mid > d + 0.012f ? mid : d + 0.012f, 0x1C1D22, 1, 0.2f);
        }
    }
    if (sony) {
        box(c, 0.5f, 0.41f, 0.135f, 0.085f, 0.025f, 0, 0xAEB3BF, 0);
        box(c, 0.5f, 0.41f, 0.128f, 0.078f, 0.02f, 0, 0xE4E6EB, 0.15f);
        box(c, 0.335f, 0.36f, 0.009f, 0.022f, 0.008f, 0, 0x7C818D, 0);
        box(c, 0.665f, 0.36f, 0.009f, 0.022f, 0.008f, 0, 0x7C818D, 0);
        cross(c, 0.255f, fy, 0.075f, 0.026f, 0.01f, 0x8D93A0, 0);
        cross(c, 0.255f, fy, 0.069f, 0.02f, 0.008f, 0xDDE0E6, 0);
        stick(c, 0.38f, 0.585f, 0.07f);
        stick(c, 0.62f, 0.585f, 0.07f);
        disc(c, 0.5f, 0.6f, 0.018f, 0x8D93A0, 0);
    } else {
        stick(c, 0.255f, 0.42f, 0.072f);
        stick(c, 0.625f, 0.58f, 0.072f);
        if (kind == PAD_XBOX) disc(c, 0.375f, 0.58f, 0.078f, 0x24262B, 0);
        cross(c, 0.375f, 0.58f, 0.068f, 0.023f, 0.008f, 0x8A8D97, 0);
        cross(c, 0.375f, 0.58f, 0.062f, 0.017f, 0.006f, 0x1A1B1F, 0);
        if (kind == PAD_XBOX) {
            disc(c, 0.5f, 0.375f, 0.034f, 0xE6E8EE, 0.2f);         /* the middle button, plain */
            disc(c, 0.5f, 0.375f, 0.024f, 0x3B3E46, 0);
            disc(c, 0.445f, 0.45f, 0.015f, 0x14151A, 0);
            disc(c, 0.555f, 0.45f, 0.015f, 0x14151A, 0);
        } else {
            box(c, 0.4f, 0.37f, 0.02f, 0.005f, 0.002f, 0, 0xE6E8EE, 0);     /* minus, plus */
            cross(c, 0.6f, 0.37f, 0.02f, 0.005f, 0.002f, 0xE6E8EE, 0);
            box(c, 0.44f, 0.45f, 0.015f, 0.015f, 0.004f, 0, 0x14151A, 0);
            disc(c, 0.56f, 0.45f, 0.017f, 0x14151A, 0);
        }
    }
    for (i = 0; i < 4; i++) {
        float bx = fx + k_at[i][0] * spread, by = fy + k_at[i][1] * spread;
        if (sony) {
            disc(c, bx, by, button, 0x8D93A0, 0);
            disc(c, bx, by, button - 0.005f, 0x26282E, 0);
            shape(c, i, bx, i == TOP ? by + 0.002f : by, 0.017f, 0.006f);
        } else if (kind == PAD_XBOX) {
            disc(c, bx, by, button, 0x0E0F12, 0);
            disc(c, bx, by, button - 0.005f, k_xbox[i], 0.15f);
            letters(c, face_letter(kind, i), bx, by, 0.03f, 0.0075f, 0xFFFFFF);
        } else {
            disc(c, bx, by, button, 0x0E0F12, 0);
            letters(c, face_letter(PAD_NINTENDO, i), bx, by, 0.03f, 0.0065f, 0xE6E8EE);
        }
    }
}

uint32_t *pad_picture(int kind, int picture, uint32_t *size, uint32_t *levels)
{
    Canvas c;
    uint32_t *out, *to;
    size_t total = 0;
    uint32_t level, side, i;
    c.size = picture == PAD_PICTURE_PAD ? 512 : 128;
    c.pixels = (float *)calloc((size_t)c.size * c.size * 4, sizeof(float));
    for (*levels = 0, side = (uint32_t)c.size; side; side >>= 1, ++*levels) total += (size_t)side * side;
    out = to = (uint32_t *)malloc(total * 4);
    if (!c.pixels || !out) { free(c.pixels); free(out); return NULL; }
    *size = (uint32_t)c.size;
    switch (picture) {
    case PAD_PICTURE_DPAD_LR: dpad_icon(&c, SIDEWAYS); break;
    case PAD_PICTURE_DPAD_UD: dpad_icon(&c, UP_AND_DOWN); break;
    case PAD_PICTURE_LSTICK_LR: stick_icon(&c, 0, SIDEWAYS); break;
    case PAD_PICTURE_LSTICK_UD: stick_icon(&c, 0, UP_AND_DOWN); break;
    case PAD_PICTURE_LSTICK_PRESS: stick_icon(&c, 0, PRESSED); break;
    case PAD_PICTURE_RSTICK_LR: stick_icon(&c, 1, SIDEWAYS); break;
    case PAD_PICTURE_RSTICK_UD: stick_icon(&c, 1, UP_AND_DOWN); break;
    case PAD_PICTURE_RSTICK_PRESS: stick_icon(&c, 1, PRESSED); break;
    case PAD_PICTURE_LTRIGGER: trigger_icon(&c, kind, 0); break;
    case PAD_PICTURE_RTRIGGER: trigger_icon(&c, kind, 1); break;
    case PAD_PICTURE_BLACK: bumper_icon(&c, kind, 0); break;       /* the left bumper is Black, the right White */
    case PAD_PICTURE_WHITE: bumper_icon(&c, kind, 1); break;
    case PAD_PICTURE_A: face_icon(&c, kind, BOTTOM); break;
    case PAD_PICTURE_B: face_icon(&c, kind, RIGHT_SIDE); break;
    case PAD_PICTURE_X: face_icon(&c, kind, LEFT_SIDE); break;
    case PAD_PICTURE_Y: face_icon(&c, kind, TOP); break;
    default: whole_pad(&c, kind); break;
    }
    for (level = 0, side = (uint32_t)c.size; level < *levels; level++, side >>= 1) {
        for (i = 0; i < side * side; i++, to++) {
            const float *p = c.pixels + 4 * i;
            float a = p[3] > 0 ? p[3] : 1;
            *to = (uint32_t)(clamp01(p[3]) * 255 + 0.5f) << 24 | (uint32_t)(clamp01(p[0] / a) * 255 + 0.5f) << 16 |
                  (uint32_t)(clamp01(p[1] / a) * 255 + 0.5f) << 8 | (uint32_t)(clamp01(p[2] / a) * 255 + 0.5f);
        }
        for (i = 0; side > 1 && i < (side / 2) * (side / 2); i++) {       /* halved in place */
            const float *p = c.pixels + 4 * ((i / (side / 2)) * 2 * side + (i % (side / 2)) * 2);
            float sum[4];
            int k;
            for (k = 0; k < 4; k++) sum[k] = (p[k] + p[4 + k] + p[4 * side + k] + p[4 * side + 4 + k]) / 4;
            memcpy(c.pixels + 4 * i, sum, sizeof sum);
        }
    }
    free(c.pixels);
    return out;
}
