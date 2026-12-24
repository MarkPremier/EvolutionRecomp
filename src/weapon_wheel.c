/* The weapon wheel's picture (weapon_wheel.h). */
#include "weapon_wheel.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265f

/* In the picture's heights: a disc in the middle with the chosen weapon's name,
 * the weapons round it, and a thin line round them. */
#define DISC       0.168f
#define RING_IN    0.184f
#define RING_OUT   0.420f
#define LIFT       0.014f               /* the chosen one, out of the ring */
#define OUTER      0.442f
#define GAP        0.009f               /* between two weapons */
#define LINE       0.0016f              /* a thin line */
#define FEATHER    0.0012f              /* an edge's soft rim: about a pixel at 1080 lines */
#define NAME_SIZE  0.034f               /* a line of a weapon's name */
#define AMMO_SIZE  0.028f
#define TITLE_SIZE 0.046f               /* the chosen one's, in the middle */
#define COUNT_SIZE 0.036f

typedef struct Colour { float r, g, b, a; } Colour;

/* A piece's colours at its inside and its outside. */
static const Colour k_slice[2]  = {{0.13f, 0.13f, 0.14f, 0.62f}, {0.06f, 0.06f, 0.07f, 0.80f}};
static const Colour k_empty[2]  = {{0.13f, 0.13f, 0.14f, 0.36f}, {0.06f, 0.06f, 0.07f, 0.52f}};
static const Colour k_chosen[2] = {{0.42f, 0.24f, 0.02f, 0.62f}, {0.93f, 0.56f, 0.05f, 0.94f}};
static const Colour k_middle    = {0.03f, 0.03f, 0.04f, 0.84f};
static const Colour k_line      = {0.85f, 0.85f, 0.85f, 0.30f};
static const Colour k_accent    = {1.00f, 0.80f, 0.28f, 1.00f};
static const Colour k_hand      = {1.00f, 1.00f, 1.00f, 0.92f};
static const Colour k_text      = {1.00f, 1.00f, 1.00f, 1.00f};
static const Colour k_text_off  = {1.00f, 0.32f, 0.22f, 0.85f};

/* By weapon ID. The names players know (the manual's and issue #45's), not
 * the ones the program has for them at 0x229AC8 ("TECH WEAPON PULSE"). */
static const char *const k_names[WHEEL_MAX + 1] = {
    "", "War Club", "Bow", "Tek Bow", "Grenades", "Pistol", "Shotgun", "Flechette Gun", "Rocket Launcher",
    "Plasma Cannon", "Flamethrower", "Spider Mine", "Gravity Disruptor", "Dark Matter Cube", "Crossbow",
};

/* ── The font ─────────────────────────────────────────────────── */

/* turokfont_regular.fnt: sections with a 24-byte header each; the second, at
 * 100, the 176 characters' widths and heights in pixels and the third, after
 * it, their corners in the texture (left, top, right, bottom, 0 to 1).
 * Codes are ASCII up to 127, then the accented letters (k_accented). */
#define FNT_SIZES   100
#define FNT_GLYPHS  176
#define FNT_CORNERS (FNT_SIZES + FNT_GLYPHS * 8)
#define FNT_LINE    32.0f               /* a character's height in pixels */
#define PLAIN_LINE  18.0f               /* and in the plain font */

typedef struct Glyph { float width, height, left, top, right, bottom, drop; } Glyph;
static Glyph s_glyphs[FNT_GLYPHS], s_plain[FNT_GLYPHS];
static int s_font, s_plain_font;
static uint32_t s_pictures;             /* by ID: shown by its picture */
/* The part of its place that is drawn on, and its outline: the furthest pixels
 * in OUTLINE directions, from that part's middle (right, down). */
#define OUTLINE 16
static struct { int left, top, right, bottom; float outline[OUTLINE][2]; } s_drawn[WHEEL_MAX + 1];

/* A .fnt's characters, their corners in the atlas: the texture is there at
 * (0, top), `width` x `height`. 0 if they are not as expected. */
static int read_glyphs(Glyph *glyphs, const uint8_t *fnt, size_t size, float top, float width, float height)
{
    int c;
    if (size < FNT_CORNERS + FNT_GLYPHS * 16) return 0;
    for (c = 32; c < FNT_GLYPHS; c++) {
        float wide[2], corner[4];
        memcpy(wide, fnt + FNT_SIZES + c * 8, sizeof wide);
        memcpy(corner, fnt + FNT_CORNERS + c * 16, sizeof corner);
        if (!(wide[0] > 0.0f && wide[0] <= 64.0f && corner[0] >= 0.0f && corner[1] >= 0.0f &&
              corner[2] <= 1.0f && corner[3] <= 1.0f && corner[2] >= corner[0] && corner[3] >= corner[1])) return 0;
        glyphs[c].width = wide[0];
        glyphs[c].height = wide[1];
        glyphs[c].drop = 0;
        glyphs[c].left = corner[0] * width / WHEEL_ATLAS_WIDTH;
        glyphs[c].top = (top + corner[1] * height) / WHEEL_ATLAS_HEIGHT;
        glyphs[c].right = corner[2] * width / WHEEL_ATLAS_WIDTH;
        glyphs[c].bottom = (top + corner[3] * height) / WHEEL_ATLAS_HEIGHT;
    }
    return 1;
}

int weapon_wheel_font(uint32_t *atlas, const uint8_t *fnt, size_t size)
{
    int x, y;
    s_font = 0;
    if (!read_glyphs(s_glyphs, fnt, size, 0, WHEEL_FONT_WIDTH, WHEEL_FONT_HEIGHT)) return 0;
    /* The texture's last corner is clear of characters. */
    for (y = WHEEL_FONT_HEIGHT - 8; y < WHEEL_FONT_HEIGHT; y++)
        for (x = WHEEL_FONT_WIDTH - 8; x < WHEEL_FONT_WIDTH; x++) atlas[y * WHEEL_ATLAS_WIDTH + x] = 0xFFFFFFFFu;
    s_font = 1;
    return 1;
}

static float step_between(float from, float to, float x)
{
    x = (x - from) / (to - from);
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}

/* The font's codes for U+00A0 to U+00FF, 0 for what it lacks: a letter then
 * goes without its accent (k_bare). Its own table is a changed CP437. The last
 * few signs of ASCII, which no text has, are where join_letters puts letters
 * the font lacks. */
#define E_CIRCUMFLEX '#'
#define C_CEDILLA    '@'
#define E_DIAERESIS  '~'
static const uint8_t k_accented[96] = {
    [0xA1 - 0xA0] = 173, [0xBF - 0xA0] = 168,
    [0xC0 - 0xA0] = 167, [0xC1 - 0xA0] = 166, [0xC4 - 0xA0] = 142, [0xC7 - 0xA0] = C_CEDILLA, [0xC8 - 0xA0] = 169,
    [0xC9 - 0xA0] = 144, [0xCA - 0xA0] = E_CIRCUMFLEX, [0xCC - 0xA0] = 171, [0xCD - 0xA0] = 170, [0xD1 - 0xA0] = 165,
    [0xD2 - 0xA0] = 158, [0xD3 - 0xA0] = 157, [0xD6 - 0xA0] = 153, [0xD9 - 0xA0] = 156, [0xDA - 0xA0] = 155,
    [0xDC - 0xA0] = 154, [0xDF - 0xA0] = 175,
    [0xE0 - 0xA0] = 133, [0xE1 - 0xA0] = 160, [0xE2 - 0xA0] = 131, [0xE4 - 0xA0] = 132, [0xE7 - 0xA0] = 135,
    [0xE8 - 0xA0] = 138, [0xE9 - 0xA0] = 130, [0xEA - 0xA0] = 136, [0xEB - 0xA0] = E_DIAERESIS, [0xEC - 0xA0] = 141,
    [0xED - 0xA0] = 161, [0xEE - 0xA0] = 140, [0xEF - 0xA0] = 139, [0xF1 - 0xA0] = 164, [0xF2 - 0xA0] = 149,
    [0xF3 - 0xA0] = 162, [0xF4 - 0xA0] = 147, [0xF6 - 0xA0] = 148, [0xF9 - 0xA0] = 151, [0xFA - 0xA0] = 163,
    [0xFB - 0xA0] = 150, [0xFC - 0xA0] = 129,
};
static const char k_bare[] = " !           -                 ?"
                             "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";

/* The code of the letter at `*at` in `text`, and `*at` past it. */
static int next_letter(const char *text, size_t length, size_t *at)
{
    int c = (unsigned char)text[(*at)++], n;
    if (c < 128) return c < 32 ? ' ' : c;
    if (c < 0xC2 || *at >= length) return ' ';
    n = (c & 31) << 6 | ((unsigned char)text[*at] & 63);
    while (*at < length && ((unsigned char)text[*at] & 0xC0) == 0x80) ++*at;
    if (c > 0xC3 || n < 0xA0) return ' ';
    return k_accented[n - 0xA0] ? k_accented[n - 0xA0] : k_bare[n - 0xA0];
}

typedef struct Cell { int left, top, wide, high; } Cell;

/* A character's pixels in the plain font's texture. */
static Cell cell_of(const uint8_t *fnt, int code)
{
    float corner[4];
    Cell cell;
    memcpy(corner, fnt + FNT_CORNERS + code * 16, sizeof corner);
    cell.left = (int)(corner[0] * WHEEL_PLAIN_WIDTH + 0.5f);
    cell.top = (int)(corner[1] * WHEEL_PLAIN_HEIGHT + 0.5f);
    cell.wide = (int)(corner[2] * WHEEL_PLAIN_WIDTH + 0.5f) - cell.left + 1;
    cell.high = (int)(corner[3] * WHEEL_PLAIN_HEIGHT + 0.5f) - cell.top + 1;
    if (cell.left + cell.wide > WHEEL_PLAIN_WIDTH) cell.wide = WHEEL_PLAIN_WIDTH - cell.left;
    if (cell.top + cell.high > WHEEL_PLAIN_HEIGHT) cell.high = WHEEL_PLAIN_HEIGHT - cell.top;
    return cell;
}

/* The outlines of the letters after and under a character reach into its last
 * column and row: those pixels, apart from the rest of it, go. */
static void clear_specks(uint32_t *letters, const uint8_t *fnt)
{
    int c, x, y;
    for (c = 33; c < FNT_GLYPHS; c++) {
        const Cell cell = cell_of(fnt, c);
        uint32_t *at = letters + cell.top * WHEEL_PLAIN_WIDTH + cell.left;
        if (cell.wide < 3 || cell.high < 3) continue;
        for (x = 0, y = cell.high - 1; x < cell.wide; x++)
            if (!(at[(y - 1) * WHEEL_PLAIN_WIDTH + x] >> 24)) at[y * WHEEL_PLAIN_WIDTH + x] = 0;
        for (y = 0, x = cell.wide - 1; y < cell.high; y++)
            if (!(at[y * WHEEL_PLAIN_WIDTH + x - 1] >> 24)) at[y * WHEEL_PLAIN_WIDTH + x] = 0;
    }
}

/* The letters French has and the font lacks, from parts of those it has: `base`
 * with rows `first` to `last` of `donor`, its columns moved right by `shift`,
 * in the place of a sign no text has (150 is u with a circumflex, but
 * drawn with another accent). */
static void join_letters(uint32_t *letters, const uint8_t *fnt)
{
    static const struct { uint8_t to, base, donor, first, last; int8_t shift; } joins[] = {
        {150, 'u', 136, 0, 3, 0}, {E_DIAERESIS, 'e', 132, 0, 3, 0}, {E_CIRCUMFLEX, 144, 136, 0, 3, 0},
        {C_CEDILLA, 'C', 135, 14, 17, 2},
    };
    int i, x, y;
    for (i = 0; i < (int)(sizeof joins / sizeof *joins); i++) {
        const Cell to = cell_of(fnt, joins[i].to), base = cell_of(fnt, joins[i].base), donor = cell_of(fnt, joins[i].donor);
        for (y = 0; y < to.high; y++)
            for (x = 0; x < to.wide; x++) {
                const int added = y >= joins[i].first && y <= joins[i].last, column = added ? x - joins[i].shift : x;
                const Cell *from = added ? &donor : &base;
                letters[(to.top + y) * WHEEL_PLAIN_WIDTH + to.left + x] =
                    column >= 0 && column < from->wide && y < from->high
                        ? letters[(from->top + y) * WHEEL_PLAIN_WIDTH + from->left + column] : 0;
            }
    }
}

int weapon_wheel_plain_font(uint32_t *atlas, uint32_t *letters, const uint8_t *fnt, size_t size)
{
    const int wide = WHEEL_PLAIN_WIDTH * WHEEL_PLAIN_SCALE, high = WHEEL_PLAIN_HEIGHT * WHEEL_PLAIN_SCALE;
    int x, y, i, k;
    s_plain_font = read_glyphs(s_plain, fnt, size, WHEEL_PLAIN_TOP, (float)wide, (float)high);
    if (!s_plain_font) return 0;
    clear_specks(letters, fnt);
    join_letters(letters, fnt);
    for (i = 32; i < FNT_GLYPHS; i++) {
        /* The corners name a letter's last column and row, not the ones past
         * them; and sentences are set closer than the prompts. */
        s_plain[i].right += (float)WHEEL_PLAIN_SCALE / WHEEL_ATLAS_WIDTH;
        s_plain[i].bottom += (float)WHEEL_PLAIN_SCALE / WHEEL_ATLAS_HEIGHT;
        s_plain[i].width = i == ' ' ? 6.5f : s_plain[i].width - 1.75f;
        /* The texture's last row of letters is cut two lines short, at the top. */
        if (s_plain[i].height < PLAIN_LINE) s_plain[i].drop = PLAIN_LINE - s_plain[i].height;
    }
    for (y = 0; y < high; y++)
        for (x = 0; x < wide; x++) {
            /* Bicubic (Catmull-Rom) cover and brightness, then their edges
             * drawn in: a white letter in its black outline. */
            const float at[2] = {(x + 0.5f) / WHEEL_PLAIN_SCALE - 0.5f, (y + 0.5f) / WHEEL_PLAIN_SCALE - 0.5f};
            float weight[2][4], cover = 0, light = 0;
            int first[2];
            for (k = 0; k < 2; k++) {
                float t = at[k] - floorf(at[k]);
                first[k] = (int)floorf(at[k]) - 1;
                weight[k][0] = ((2 - t) * t - 1) * t / 2;
                weight[k][1] = ((3 * t - 5) * t * t + 2) / 2;
                weight[k][2] = ((4 - 3 * t) * t + 1) * t / 2;
                weight[k][3] = (t - 1) * t * t / 2;
            }
            for (i = 0; i < 16; i++) {
                int sx = first[0] + i % 4, sy = first[1] + i / 4, brightest = 0;
                uint32_t p;
                if (sx < 0 || sy < 0 || sx >= WHEEL_PLAIN_WIDTH || sy >= WHEEL_PLAIN_HEIGHT) continue;
                p = letters[sy * WHEEL_PLAIN_WIDTH + sx];
                for (k = 0; k < 24; k += 8) if ((int)(p >> k & 255) > brightest) brightest = (int)(p >> k & 255);
                cover += weight[0][i % 4] * weight[1][i / 4] * (float)(p >> 24) / 255;
                light += weight[0][i % 4] * weight[1][i / 4] * (float)(p >> 24) / 255 * (float)brightest / 255;
            }
            cover = step_between(0.25f, 0.75f, cover);
            light = step_between(0.25f, 0.60f, light);
            atlas[(WHEEL_PLAIN_TOP + y) * WHEEL_ATLAS_WIDTH + x] =
                (uint32_t)(cover * 255 + 0.5f) << 24 | (uint32_t)(light * 255 + 0.5f) * 0x010101u;
        }
    return 1;
}

void weapon_wheel_use_pictures(const uint32_t *atlas, uint32_t ids)
{
    int id, x, y, k, left, top;
    s_pictures = 0;
    for (id = 1; id <= WHEEL_MAX; id++) {
        int l = WHEEL_PICTURE_WIDTH, t = WHEEL_PICTURE_HEIGHT, r = 0, b = 0;
        float furthest[OUTLINE];
        for (k = 0; k < OUTLINE; k++) furthest[k] = -1e9f;
        if (!(ids >> id & 1)) continue;
        weapon_wheel_picture_place(id, 0, &left, &top);
        for (y = 0; y < WHEEL_PICTURE_HEIGHT; y++)
            for (x = 0; x < WHEEL_PICTURE_WIDTH; x++)
                if (atlas[(top + y) * WHEEL_ATLAS_WIDTH + left + x] >> 24) {
                    if (x < l) l = x;
                    if (x >= r) r = x + 1;
                    if (y < t) t = y;
                    if (y >= b) b = y + 1;
                    for (k = 0; k < OUTLINE; k++) {
                        float a = 2 * PI * (float)k / OUTLINE, far = cosf(a) * (float)x + sinf(a) * (float)y;
                        if (far <= furthest[k]) continue;
                        furthest[k] = far;
                        s_drawn[id].outline[k][0] = (float)x;
                        s_drawn[id].outline[k][1] = (float)y;
                    }
                }
        if (r <= l || b <= t) continue;
        for (k = 0; k < OUTLINE; k++) {
            s_drawn[id].outline[k][0] -= (float)(l + r) / 2;
            s_drawn[id].outline[k][1] -= (float)(t + b) / 2;
        }
        s_drawn[id].left = l; s_drawn[id].top = t; s_drawn[id].right = r; s_drawn[id].bottom = b;
        s_pictures |= 1u << id;
    }
}

void weapon_wheel_picture_place(int id, int pale, int *left, int *top)
{
    int place = id - 1 + (pale ? WHEEL_MAX : 0);
    *left = place % 4 * WHEEL_PICTURE_WIDTH;
    *top = WHEEL_FONT_HEIGHT + place / 4 * WHEEL_PICTURE_HEIGHT;
}

/* ── Triangles ────────────────────────────────────────────────── */

typedef struct Drawing {
    float *out;
    int count;
    float shown, scale;
} Drawing;

static Colour between(Colour a, Colour b, float t)
{
    const Colour c = {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
    return c;
}

static void vertex(Drawing *d, float x, float y, float u, float v, Colour c, float alpha)
{
    float *o = d->out + d->count++ * WHEEL_FLOATS;
    o[0] = x * d->scale; o[1] = y * d->scale; o[2] = u; o[3] = v;
    o[4] = c.r; o[5] = c.g; o[6] = c.b; o[7] = c.a * alpha * d->shown;
}

/* Four corners (x, y, alpha), in order round the quad, the first two of one
 * plain colour and the others of another. */
static void quad(Drawing *d, const float p[4][3], Colour near, Colour far)
{
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    const float u = (WHEEL_FONT_WIDTH - 4.0f) / WHEEL_ATLAS_WIDTH, v = (WHEEL_FONT_HEIGHT - 4.0f) / WHEEL_ATLAS_HEIGHT;
    int i;
    if (d->count + 6 > WHEEL_VERTICES) return;
    for (i = 0; i < 6; i++) vertex(d, p[order[i]][0], p[order[i]][1], u, v, order[i] < 2 ? near : far, p[order[i]][2]);
}

/* A piece of a ring from angle `from` to `to` (clockwise from the top),
 * `inset` in from both ends, its edges softened; of one colour inside and
 * another outside. A whole ring has no ends. */
static void band(Drawing *d, float in, float out, float from, float to, float inset, Colour inside, Colour outside)
{
    const float radius[4] = {in - FEATHER, in, out, out + FEATHER}, ring_alpha[4] = {0, 1, 1, 0};
    const int whole = to - from > 2 * PI - 1e-4f && inset == 0;
    int steps = (int)((to - from) / 0.05f) + 1, r, s;
    for (r = 0; r < 3; r++)
        for (s = whole ? 0 : -1; s < steps + !whole; s++) {
            float p[4][3];
            int k;
            for (k = 0; k < 4; k++) {
                int ring = r + (k >= 2), side = s + (k == 1 || k == 2);
                float R = radius[ring], a, end = 1.0f;
                float first = from + inset / (R > inset ? R : inset), last = to - inset / (R > inset ? R : inset);
                if (last < first) first = last = (from + to) / 2;
                if (side < 0) a = first - FEATHER / R, end = 0.0f;
                else if (side > steps) a = last + FEATHER / R, end = 0.0f;
                else a = first + (last - first) * side / steps;
                p[k][0] = sinf(a) * R; p[k][1] = -cosf(a) * R; p[k][2] = ring_alpha[ring] * end;
            }
            quad(d, (const float (*)[3])p, r < 2 ? inside : outside, r < 1 ? inside : outside);
        }
}

/* A round plate, its edge softened. */
static void disc(Drawing *d, float radius, Colour c)
{
    int s, k;
    for (s = 0; s < 96; s++) {
        float a = 2 * PI * (float)s / 96, b = 2 * PI * (float)(s + 1) / 96;
        for (k = 0; k < 2; k++) {
            const float in = k ? radius : 0, out = k ? radius + FEATHER : radius;
            const float p[4][3] = {{sinf(a) * in, -cosf(a) * in, 1}, {sinf(b) * in, -cosf(b) * in, 1},
                                   {sinf(b) * out, -cosf(b) * out, k ? 0.0f : 1.0f}, {sinf(a) * out, -cosf(a) * out, k ? 0.0f : 1.0f}};
            quad(d, p, c, c);
        }
    }
}

/* A level line centred on (0, y), gone at its ends. */
static void rule(Drawing *d, float y, float half, Colour c)
{
    int side;
    for (side = -1; side <= 1; side += 2) {
        const float x = half * (float)side;
        const float p[4][3] = {{0, y - LINE / 2, 1}, {0, y + LINE / 2, 1}, {x, y + LINE / 2, 0}, {x, y - LINE / 2, 0}};
        quad(d, p, c, c);
    }
}

static float line_width(const Glyph *glyphs, float line, const char *text, size_t length, float size)
{
    float width = 0;
    size_t i;
    for (i = 0; i < length;) width += glyphs[next_letter(text, length, &i)].width;
    return width * size / line;
}

static float text_width(const char *text, size_t length, float size)
{
    return line_width(s_glyphs, FNT_LINE, text, length, size);
}

/* `text` centred on (x, y), its lines `size` high. */
static void draw_line(Drawing *d, const Glyph *glyphs, float line, float scale, const char *text, size_t length,
                      float x, float y, float size, Colour c)
{
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    size_t i;
    x -= line_width(glyphs, line, text, length, size) / 2;
    y -= size / 2;
    for (i = 0; i < length;) {
        const int letter = next_letter(text, length, &i);
        const Glyph *g = &glyphs[letter];
        float wide = (g->right - g->left) * WHEEL_ATLAS_WIDTH / scale * size / line;
        float high = (g->bottom - g->top) * WHEEL_ATLAS_HEIGHT / scale * size / line;
        const float top = y + g->drop * size / line;
        const float p[4][4] = {{x, top, g->left, g->top}, {x + wide, top, g->right, g->top},
                               {x + wide, top + high, g->right, g->bottom}, {x, top + high, g->left, g->bottom}};
        int k;
        if (d->count + 6 > WHEEL_VERTICES) return;
        for (k = 0; letter != ' ' && k < 6; k++)
            vertex(d, p[order[k]][0], p[order[k]][1], p[order[k]][2], p[order[k]][3], c, 1.0f);
        x += g->width * size / line;
    }
}

static void draw_text(Drawing *d, const char *text, size_t length, float x, float y, float size, Colour c)
{
    draw_line(d, s_glyphs, FNT_LINE, 1, text, length, x, y, size, c);
}

float weapon_wheel_text_width(const char *text, size_t length, float size)
{
    if (s_plain_font) return line_width(s_plain, PLAIN_LINE, text, length, size);
    return s_font ? text_width(text, length, size) : 0.0f;
}

int weapon_wheel_text(const char *text, size_t length, float x, float y, float size, const float colour[4], float *out)
{
    Drawing d = {out, 0, 1, 1};
    const Colour c = {colour[0], colour[1], colour[2], colour[3]};
    if (s_plain_font) draw_line(&d, s_plain, PLAIN_LINE, WHEEL_PLAIN_SCALE, text, length, x, y, size, c);
    else if (s_font) draw_text(&d, text, length, x, y, size, c);
    return d.count;
}

int weapon_wheel_plate(float left, float top, float right, float bottom, const float colour[4], float *out)
{
    Drawing d = {out, 0, 1, 1};
    const Colour c = {colour[0], colour[1], colour[2], colour[3]};
    const float p[4][3] = {{left, top, 1}, {right, top, 1}, {right, bottom, 1}, {left, bottom, 1}};
    if (s_font) quad(&d, p, c, c);
    return d.count;
}

/* A weapon's picture centred on (x, y). */
static void draw_picture(Drawing *d, const WheelWeapon *weapon, int pale, float x, float y, float wide, float high)
{
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    const Colour c = {1, 1, 1, weapon->usable ? 1.0f : 0.30f};
    const float edge = 0.5f;            /* not the pixels past it */
    int left, top, i, id = weapon->id;
    float p[4][4];
    if (d->count + 6 > WHEEL_VERTICES) return;
    weapon_wheel_picture_place(weapon->id, pale, &left, &top);
    for (i = 0; i < 4; i++) {
        int right = i == 1 || i == 2, bottom = i >= 2;
        p[i][0] = x + (right ? wide : -wide) / 2;
        p[i][1] = y + (bottom ? high : -high) / 2;
        p[i][2] = (left + (right ? s_drawn[id].right - edge : s_drawn[id].left + edge)) / WHEEL_ATLAS_WIDTH;
        p[i][3] = (top + (bottom ? s_drawn[id].bottom - edge : s_drawn[id].top + edge)) / WHEEL_ATLAS_HEIGHT;
    }
    for (i = 0; i < 6; i++) vertex(d, p[order[i]][0], p[order[i]][1], p[order[i]][2], p[order[i]][3], c, 1.0f);
}

/* A weapon's name on one line, or two at the space that evens them, with its
 * ammunition under it, all centred on (x, y) and shrunk to `room` across.
 * `ruled` puts a line above the name and one between it and the ammunition. */
static void draw_weapon(Drawing *d, const WheelWeapon *weapon, float x, float y, float room, float name_size,
                        float ammo_size, int ruled, Colour name_colour, Colour ammo_colour)
{
    const char *name = weapon->id > 0 && weapon->id <= WHEEL_MAX ? k_names[weapon->id] : "", *space, *cut = NULL;
    size_t length = strlen(name), ammo = strlen(weapon->ammo);
    const float apart = ruled ? 0.016f : 0;    /* the name and what is above and under it */
    float widest = text_width(name, length, name_size), height, scale = 1.0f, shrink;
    for (space = strchr(name, ' '); space; space = strchr(space + 1, ' ')) {
        float a = text_width(name, (size_t)(space - name), name_size);
        float b = text_width(space + 1, strlen(space + 1), name_size);
        if (a < b) a = b;
        if (a < widest) widest = a, cut = space;
    }
    if (widest > room) scale = room / widest;
    shrink = text_width(weapon->ammo, ammo, ammo_size);
    if (shrink > room) ammo_size *= room / shrink;
    name_size *= scale;
    height = name_size * (cut ? 2 : 1) + (ammo ? ammo_size + apart : 0);
    y += name_size / 2 - height / 2;
    if (ruled) rule(d, y - name_size / 2 - apart / 2, room / 2, k_line);
    if (cut) {
        draw_text(d, name, (size_t)(cut - name), x, y, name_size, name_colour);
        y += name_size;
        name = cut + 1;
        length = strlen(name);
    }
    draw_text(d, name, length, x, y, name_size, name_colour);
    y += name_size / 2;
    if (ruled) rule(d, y + apart / 2, room / 2, k_line);
    if (ammo) draw_text(d, weapon->ammo, ammo, x, y + apart + ammo_size / 2, ammo_size, ammo_colour);
}

/* ── The wheel ────────────────────────────────────────────────── */

/* Whether a point is well on the piece of the ring at angle `at` (`half` to
 * each side). */
static int point_on_piece(float x, float y, float at, float half, int count)
{
    const float margin = 0.008f;
    float radius = sqrtf(x * x + y * y), off = atan2f(x, -y) - at;
    off -= 2 * PI * floorf(off / (2 * PI) + 0.5f);
    return radius > RING_IN + margin && radius < RING_OUT - margin &&
           (count < 2 || (half - fabsf(off)) * radius > GAP / 2 + 0.002f);
}

/* The same for a box round (x, y), `wide` and `high` to each side. */
static int on_piece(float x, float y, float wide, float high, float at, float half, int count)
{
    int k;
    for (k = 0; k < 4; k++)
        if (!point_on_piece(x + (k & 1 ? wide : -wide), y + (k & 2 ? high : -high), at, half, count)) return 0;
    return 1;
}

/* And for a weapon's picture, `scale` a pixel: its outline, not its corners. */
static int picture_on_piece(int id, float x, float y, float scale, float at, float half, int count)
{
    int k;
    for (k = 0; k < OUTLINE; k++)
        if (!point_on_piece(x + s_drawn[id].outline[k][0] * scale, y + s_drawn[id].outline[k][1] * scale, at, half,
                            count)) return 0;
    return 1;
}

/* How wide text about three lines high can be in the middle of a piece. */
static float text_room(float at, float half, int count)
{
    const float middle = (RING_IN + RING_OUT) / 2;
    float wide = 0.115f;
    while (wide > 0.04f && !on_piece(sinf(at) * middle, -cosf(at) * middle, wide, 0.044f, at, half, count)) wide -= 0.0025f;
    return 2 * wide;
}

/* A weapon's picture with its ammunition under it, as large as the piece has
 * room for; moved out with the piece by `lift`. */
static void draw_pictured(Drawing *d, const WheelWeapon *weapon, int pale, float at, float half, int count, float lift,
                          Colour c)
{
    const float across = (float)(s_drawn[weapon->id].right - s_drawn[weapon->id].left);
    const float down = (float)(s_drawn[weapon->id].bottom - s_drawn[weapon->id].top);
    /* Sizes are of the longer side: a narrow picture is not a tall one. */
    const float w = across > down ? 1.0f : across / down, h = across > down ? down / across : 1.0f;
    size_t ammo = strlen(weapon->ammo);
    float line = ammo ? AMMO_SIZE : 0, text = text_width(weapon->ammo, ammo, AMMO_SIZE) / 2, size = AMMO_SIZE;
    const float middle = (RING_IN + RING_OUT) / 2, small = 0.06f;
    float best = small, best_at = middle, side, words = text < 0.055f ? text : 0.055f, x, y;
    int step;
    /* In the middle, or as far from it as makes the picture larger. */
    for (step = 0; step < 17; step++) {
        float radius = middle + 0.005f * (float)(step & 1 ? (step + 1) / 2 : -step / 2);
        x = sinf(at) * radius; y = -cosf(at) * radius;
        for (side = 0.19f; side > best * 1.03f; side -= 0.004f)
            if (picture_on_piece(weapon->id, x, y - line / 2, side * w / across, at, half, count) &&
                    (!ammo || on_piece(x, y + side * h / 2, words, line / 2, at, half, count))) {
                best = side; best_at = radius;
                break;
            }
    }
    x = sinf(at) * (best_at + lift); y = -cosf(at) * (best_at + lift);
    draw_picture(d, weapon, pale, x, y - line / 2, best * w, best * h);
    if (!ammo) return;
    if (text > words) size *= words / text;
    draw_text(d, weapon->ammo, ammo, x, y + best * h / 2, size, c);
}

int weapon_wheel_pick(int count, int previous, float x, float y)
{
    float angle, place;
    int chosen;
    if (count <= 0) return -1;
    if (previous >= count) previous = -1;
    if (x * x + y * y < 0.5f * 0.5f) return previous;
    angle = atan2f(x, y);                                  /* clockwise from the top */
    place = angle / (2 * PI) * (float)count;
    if (previous >= 0) {
        float away = place - (float)previous;
        away -= (float)count * floorf(away / (float)count + 0.5f);
        if (fabsf(away) < 0.58f) return previous;          /* over the edge by a little */
    }
    chosen = (int)floorf(place + 0.5f) % count;
    return chosen < 0 ? chosen + count : chosen;
}

int weapon_wheel_build(const WheelWeapon *weapons, int count, int chosen, int in_hand, float shown, float lifted,
                       float *out)
{
    const float away = shown < 0 ? 1 : shown > 1 ? 0 : 1 - shown;
    Drawing d = {out, 0, 1 - away, 1 - 0.07f * away * away};      /* it comes up as it fades in */
    const float middle = (RING_IN + RING_OUT) / 2;
    const Colour faint = {k_line.r, k_line.g, k_line.b, k_line.a * 0.6f};
    float step, half;
    int i, k, named = chosen >= 0 && chosen < count ? chosen : in_hand;
    if (!s_font || count <= 0 || count > WHEEL_MAX) return 0;
    lifted = lifted < 0 ? 0 : lifted > 1 ? 1 : lifted;
    lifted = lifted * (2 - lifted);
    step = 2 * PI / (float)count;
    half = step / 2;
    disc(&d, DISC, k_middle);
    band(&d, DISC - LINE, DISC, 0, 2 * PI, 0, k_line, k_line);
    band(&d, OUTER - LINE, OUTER, 0, 2 * PI, 0, faint, faint);
    for (i = 0; i < count; i++) {
        const WheelWeapon *weapon = &weapons[i];
        const int on = i == chosen;
        const float at = step * (float)i, from = at - half, to = at + half, lift = on ? LIFT * lifted : 0;
        const Colour *plain = weapon->usable ? k_slice : k_empty;
        const Colour text = weapon->usable ? k_text : k_text_off;
        Colour c[2];
        for (k = 0; k < 2; k++) c[k] = on && weapon->usable ? between(plain[k], k_chosen[k], 0.4f + 0.6f * lifted) : plain[k];
        band(&d, RING_IN + lift, RING_OUT + lift, from, to, GAP / 2, c[0], c[1]);
        if (on) {
            const Colour edge = weapon->usable ? k_accent : k_text_off;
            band(&d, RING_OUT + lift - 0.005f, RING_OUT + lift, from, to, GAP / 2, edge, edge);
            band(&d, DISC - 0.004f, DISC + 0.002f, from, to, GAP / 2, edge, edge);    /* what the stick points to */
        }
        if (i == in_hand) band(&d, RING_IN + lift, RING_IN + lift + 0.005f, from, to, GAP / 2, k_hand, k_hand);
        if (weapon->id > 0 && weapon->id <= WHEEL_MAX && s_pictures >> weapon->id & 1)
            draw_pictured(&d, weapon, !on || !weapon->usable, at, half, count, lift, text);
        else draw_weapon(&d, weapon, sinf(at) * (middle + lift), -cosf(at) * (middle + lift), text_room(at, half, count),
                         NAME_SIZE, AMMO_SIZE, 0, text, text);
    }
    if (named >= 0 && named < count)
        draw_weapon(&d, &weapons[named], 0, 0, 0.27f, TITLE_SIZE, COUNT_SIZE, 1, k_text,
                    weapons[named].usable ? k_text : k_text_off);
    return d.count;
}
