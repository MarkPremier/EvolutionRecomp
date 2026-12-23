/* The weapon wheel's pictures (weapon_wheel.h): each weapon's own model from
 * the player's game files, drawn once at start-up. Nothing of the game's art
 * is in this program. Every offset is checked: a file that is not as expected
 * leaves its weapon with its name. */
#include "weapon_wheel.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FINE 3                          /* drawn this much larger, then averaged */
#define WIDE (WHEEL_PICTURE_WIDTH * FINE)
#define HIGH (WHEEL_PICTURE_HEIGHT * FINE)
#define MAX_TRIANGLES 4096
#define MAX_VERTICES  4096
#define MAX_IMAGES    4

/* The models lying in the levels to be picked up, and how each is turned to
 * be seen from its side: degrees about the height, then towards the viewer,
 * then in the picture. The Spider Mine and the Dark Matter Cube have none, so
 * theirs are the ones that are thrown. */
#define PICKUPS "data\\actors\\pickups\\weapons\\"
#define OBJECTS "data\\actors\\weapons\\object\\"
static const struct { const char *path; float yaw, pitch, roll; } k_models[WHEEL_MAX + 1] = {
    {NULL, 0, 0, 0},
    {PICKUPS "clubpickup\\wea_rp_clbnpc_lay.mtf", -90, 0, 30},
    {PICKUPS "bowpickup\\bowpickup.mtf", -90, 0, -50},
    {PICKUPS "tekbowpickup\\tekbowpickup.mtf", -90, 0, -50},
    {PICKUPS "spikedminepickup\\pik_ts_spikemine.mtf", 25, 20, -20},
    {PICKUPS "sniperpistolpickup\\pik_rp_sniperpistol.mtf", -90, 0, 50},
    {PICKUPS "shotgunpickup\\pik_ts_shotgun.mtf", 90, 0, 20},
    {PICKUPS "minigunpickup\\pik_ts_minigun.mtf", 90, 0, 20},
    {PICKUPS "rocketlauncherpickup\\pik_ts_rocketlauncher.mtf", 90, 0, 20},
    {PICKUPS "techweaponpickup\\pik_ts_techweapon.mtf", 90, 0, 20},
    {PICKUPS "flamethrowerpickup\\flamethrowerpickup.mtf", 180, 0, 20},
    {OBJECTS "guideddeviceobject\\wea_rp_gdvce_out_model.atf", 40, 35, 0},
    {PICKUPS "gravitydisruptorpickup\\pik_bw_gravgun.mtf", 90, 0, 20},
    {OBJECTS "darkmatterobject\\wea_rp_cube_particle.mtf", 35, 30, 0},
    {PICKUPS "crossbowpickup\\pik_ts_crossbow.mtf", -90, 0, 20},
};

/* ── The files ────────────────────────────────────────────────── */

typedef struct File { uint8_t *data; size_t size; } File;
typedef struct Image { int width, height; uint8_t *rgb; } Image;
typedef struct Point { float p[3], n[3], u, v; } Point;
typedef struct Triangle { uint16_t corner[3]; uint16_t image; } Triangle;
typedef struct Model {
    Point points[MAX_VERTICES];
    Triangle triangles[MAX_TRIANGLES];
    Image images[MAX_IMAGES];
    uint32_t material_image[MAX_IMAGES];
    int point_count, triangle_count, image_count, material_count;
} Model;

static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t u16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static float f32(const uint8_t *p) { uint32_t bits = u32(p); float f; memcpy(&f, &bits, 4); return f; }

/* A model file: a count, then that many 24-byte sections -- tag (backwards),
 * parent, next, first child, offset, size -- then their data. */
typedef struct Section { const uint8_t *data; uint32_t size; int parent; char tag[4]; } Section;

static int section(const File *file, int i, Section *s)
{
    const uint8_t *entry = file->data + 4 + (size_t)i * 24;
    uint32_t offset = u32(entry + 16);
    int k;
    for (k = 0; k < 4; k++) s->tag[k] = (char)entry[3 - k];
    s->parent = (int)u32(entry + 4);
    s->size = u32(entry + 20);
    s->data = NULL;
    if (offset == 0xFFFFFFFFu || s->size == 0xFFFFFFFFu || !s->size) { s->size = 0; return 1; }
    if (offset > file->size || s->size > file->size - offset) return 0;
    s->data = file->data + offset;
    return 1;
}

/* The next section after `after` with this tag and parent (-1: any parent). */
static int find(const File *file, int after, const char *tag, int parent, Section *s)
{
    int count = (int)u32(file->data), i;
    for (i = after + 1; i < count; i++)
        if (section(file, i, s) && !memcmp(s->tag, tag, 4) && (parent < 0 || s->parent == parent)) return i;
    return -1;
}

/* A .bmpx's top level: DXT1 (0x30 in the header), or DXT3. */
static int load_image(WheelRead read, void *context, const Section *name, Image *image)
{
    char path[128];
    File file = {0};
    size_t n = name->size, data, block, i;
    int bx, by, ok = 0;
    while (n && !name->data[n - 1]) n--;
    if (n < 4 || n - 3 + 2 > sizeof path) return 0;
    for (i = 3; i < n; i++)                                /* without "Y:\" */
        path[i - 3] = (char)(name->data[i] >= 'A' && name->data[i] <= 'Z' ? name->data[i] + 32 : name->data[i]);
    path[n - 3] = 'x';
    path[n - 2] = 0;
    if (!read(context, path, &file.data, &file.size) || file.size < 40) goto done;
    image->width = (int)u16(file.data + 16);
    image->height = (int)u16(file.data + 18);
    data = 32 + (size_t)(file.data[31] ? u32(file.data + 32) : 0);
    block = file.data[29] == 0x30 ? 8 : 16;
    if (image->width < 4 || image->height < 4 || image->width > 1024 || image->height > 1024 ||
            (image->width & 3) || (image->height & 3) || data > file.size ||
            (size_t)image->width / 4 * ((size_t)image->height / 4) * block > file.size - data) goto done;
    image->rgb = (uint8_t *)malloc((size_t)image->width * image->height * 3);
    if (!image->rgb) goto done;
    for (by = 0; by < image->height / 4; by++)
        for (bx = 0; bx < image->width / 4; bx++) {
            const uint8_t *b = file.data + data + ((size_t)by * (image->width / 4) + bx + 1) * block - 8;
            uint32_t c[2] = {u16(b), u16(b + 2)}, bits = u32(b + 4);
            int rgb[4][3], k;
            for (k = 0; k < 2; k++) {
                rgb[k][0] = (int)(c[k] >> 11 & 31) * 255 / 31;
                rgb[k][1] = (int)(c[k] >> 5 & 63) * 255 / 63;
                rgb[k][2] = (int)(c[k] & 31) * 255 / 31;
            }
            for (k = 0; k < 3; k++) {
                int four = block == 16 || c[0] > c[1];
                rgb[2][k] = four ? (2 * rgb[0][k] + rgb[1][k]) / 3 : (rgb[0][k] + rgb[1][k]) / 2;
                rgb[3][k] = four ? (rgb[0][k] + 2 * rgb[1][k]) / 3 : 0;
            }
            for (k = 0; k < 16; k++) {
                uint8_t *out = image->rgb + ((size_t)(by * 4 + k / 4) * image->width + bx * 4 + k % 4) * 3;
                const int *from = rgb[bits >> (2 * k) & 3];
                out[0] = (uint8_t)from[0]; out[1] = (uint8_t)from[1]; out[2] = (uint8_t)from[2];
            }
        }
    ok = 1;
done:
    free(file.data);
    return ok;
}

/* The console's draw commands: a method header with its count, then values.
 * BEGIN_END 0x17FC (5 triangles, 6 a strip, 0 the end), two 16-bit indices a
 * value at 0x1800 and one at 0x1808. */
static int triangles(Model *m, const uint8_t *data, size_t size, uint32_t material)
{
    static uint16_t index[MAX_TRIANGLES * 3];
    uint32_t kind = 0;
    size_t at = 0;
    int count = 0, i, k;
    if (material >= (uint32_t)m->material_count) return 0;
    while (at + 4 <= size) {
        uint32_t header = u32(data + at), values = header >> 18 & 0x7FF, method = header & 0x1FFC, v;
        at += 4;
        if (method != 0x17FC && method != 0x1800 && method != 0x1808) break;     /* the padding after them */
        if (values * 4 > size - at) return 0;
        for (v = 0; v < values; v++, at += 4) {
            uint32_t value = u32(data + at);
            if (method == 0x17FC) {
                int step = kind == 6 ? 1 : 3;
                if (kind == 5 || kind == 6)
                    for (i = 0; i + 2 < count; i += step) {
                        Triangle *t = &m->triangles[m->triangle_count];
                        if (index[i] == index[i + 1] || index[i] == index[i + 2] || index[i + 1] == index[i + 2]) continue;
                        if (m->triangle_count == MAX_TRIANGLES) return 0;
                        for (k = 0; k < 3; k++) {
                            if (index[i + k] >= m->point_count) return 0;
                            t->corner[k] = index[i + k];
                        }
                        t->image = (uint16_t)m->material_image[material];
                        m->triangle_count++;
                    }
                kind = value;
                count = 0;
            } else {
                if (count + 2 > (int)(sizeof index / sizeof *index)) return 0;
                index[count++] = (uint16_t)value;
                if (method == 0x1800) index[count++] = (uint16_t)(value >> 16);
            }
        }
    }
    return 1;
}

static float packed_normal(uint32_t value, int bits)       /* signed, `bits` wide */
{
    int v = (int)(value & ((1u << bits) - 1));
    if (v >> (bits - 1)) v -= 1 << bits;
    return (float)v / (float)((1 << (bits - 1)) - 1);
}

static int load_model(WheelRead read, void *context, const char *path, Model *m)
{
    File file = {0};
    Section s;
    int mesh, materials, at, i, ok = 0;
    uint32_t count, stride;
    memset(m, 0, sizeof *m);
    if (!read(context, path, &file.data, &file.size) || file.size < 28) goto done;
    count = u32(file.data);
    if (!count || count > (file.size - 4) / 24) goto done;
    mesh = find(&file, -1, "MESH", -1, &s);
    materials = mesh < 0 ? -1 : find(&file, mesh, "MTRL", mesh, &s);
    if (materials < 0) goto done;
    for (at = materials; m->image_count < MAX_IMAGES && (at = find(&file, at, "TXTR", materials, &s)) >= 0; m->image_count++)
        if (!load_image(read, context, &s, &m->images[m->image_count])) { m->image_count++; goto done; }
    for (at = materials; m->material_count < MAX_IMAGES && (at = find(&file, at, "RNST", materials, &s)) >= 0; m->material_count++) {
        if (s.size < 8 || u32(s.data + 4) >= (uint32_t)m->image_count) goto done;      /* its first texture */
        m->material_image[m->material_count] = u32(s.data + 4);
    }
    if ((at = find(&file, mesh, "VBFS", mesh, &s)) >= 0) {
        /* A plain model: position, normal, colour, texture place. */
        int node, geometry = -1;
        if (find(&file, at, "VBUF", at, &s) < 0 || s.size < 12) goto done;
        stride = u32(s.data + 4);
        count = u32(s.data + 8);
        if (stride != 36 || !count || count > MAX_VERTICES || count > (s.size - 12) / stride) goto done;
        for (i = 0; i < (int)count; i++) {
            const uint8_t *v = s.data + 12 + (size_t)i * stride;
            Point *p = &m->points[i];
            int k;
            for (k = 0; k < 3; k++) { p->p[k] = f32(v + 4 * k); p->n[k] = f32(v + 12 + 4 * k); }
            p->u = f32(v + 28);
            p->v = f32(v + 32);
        }
        m->point_count = (int)count;
        node = find(&file, mesh, "NODE", mesh, &s);
        if (node < 0) goto done;
        while ((geometry = find(&file, geometry, "GEOM", node, &s)) >= 0) {
            uint32_t material;
            if (find(&file, geometry, "INFO", geometry, &s) < 0 || s.size < 4) goto done;
            material = u32(s.data);
            if (find(&file, geometry, "PBUF", geometry, &s) < 0 || s.size < 4 ||
                    !triangles(m, s.data + 4, s.size - 4, material)) goto done;
        }
    } else {
        /* A jointed one, as it stands: 27 bytes a vertex -- position in 16
         * bits, normal packed 11:11:10, texture place, joints. */
        if (find(&file, mesh, "VRTS", mesh, &s) < 0 || s.size < 24 + 27) goto done;
        count = u32(s.data + 20) / 27;
        if (!count || count > MAX_VERTICES || count > (s.size - 24) / 27) goto done;
        for (i = 0; i < (int)count; i++) {
            const uint8_t *v = s.data + 24 + (size_t)i * 27;
            Point *p = &m->points[i];
            uint32_t n = u32(v + 6);
            int k;
            for (k = 0; k < 3; k++) p->p[k] = (float)(int16_t)u16(v + 2 * k);
            p->n[0] = packed_normal(n, 11); p->n[1] = packed_normal(n >> 11, 11); p->n[2] = packed_normal(n >> 22, 10);
            p->u = f32(v + 10);
            p->v = f32(v + 14);
        }
        m->point_count = (int)count;
        if (find(&file, mesh, "DLST", mesh, &s) < 0 || s.size < 24 || u32(s.data + 8) > s.size - 24 ||
                !triangles(m, s.data + 24, u32(s.data + 8), 0)) goto done;
    }
    for (i = 0; i < m->point_count; i++) {
        const Point *p = &m->points[i];
        if (!(fabsf(p->p[0]) < 1e5f && fabsf(p->p[1]) < 1e5f && fabsf(p->p[2]) < 1e5f && fabsf(p->n[0]) < 10 &&
              fabsf(p->n[1]) < 10 && fabsf(p->n[2]) < 10 && fabsf(p->u) < 1e3f && fabsf(p->v) < 1e3f)) goto done;
    }
    ok = m->triangle_count > 0;
done:
    free(file.data);
    return ok;
}

/* ── The drawing ──────────────────────────────────────────────── */

typedef struct Dot { float depth, rgb[3]; } Dot;           /* depth 0: nothing here */

static void sample(const Image *image, float u, float v, float *rgb)
{
    float x = (u - floorf(u)) * image->width - 0.5f, y = (v - floorf(v)) * image->height - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), k;
    float fx = x - x0, fy = y - y0;
    int x1 = (x0 + 1) % image->width, y1 = (y0 + 1) % image->height;
    const uint8_t *a, *b;
    x0 = (x0 + image->width) % image->width;
    y0 = (y0 + image->height) % image->height;
    a = image->rgb + (size_t)y0 * image->width * 3;
    b = image->rgb + (size_t)y1 * image->width * 3;
    for (k = 0; k < 3; k++)
        rgb[k] = (a[x0 * 3 + k] * (1 - fx) + a[x1 * 3 + k] * fx) * (1 - fy) + (b[x0 * 3 + k] * (1 - fx) + b[x1 * 3 + k] * fx) * fy;
}

static int draw_model(Model *m, float yaw, float pitch, float roll, Dot *dots)
{
    const float degree = 3.14159265f / 180, light[3] = {-0.40f, 0.70f, 0.60f};
    float cy = cosf(yaw * degree), sy = sinf(yaw * degree), cp = cosf(pitch * degree), sp = sinf(pitch * degree);
    float cr = cosf(roll * degree), sr = sinf(roll * degree), low[3] = {1e9f, 1e9f, 1e9f}, high[3] = {-1e9f, -1e9f, -1e9f};
    float scale, deep;
    int i, k, x, y;
    for (i = 0; i < m->point_count; i++) {
        float *turn[2] = {m->points[i].p, m->points[i].n};
        for (k = 0; k < 2; k++) {
            float *t = turn[k], a = cy * t[0] + sy * t[2], c = -sy * t[0] + cy * t[2], b = cp * t[1] - sp * c;
            t[2] = sp * t[1] + cp * c;
            t[0] = cr * a - sr * b;
            t[1] = sr * a + cr * b;
        }
        for (k = 0; k < 3; k++) {
            if (m->points[i].p[k] < low[k]) low[k] = m->points[i].p[k];
            if (m->points[i].p[k] > high[k]) high[k] = m->points[i].p[k];
        }
    }
    deep = high[2] - low[2];
    if (!(high[0] > low[0] && high[1] > low[1])) return 0;
    scale = (WIDE - 6.0f * FINE) / (high[0] - low[0]);
    if (scale > (HIGH - 6.0f * FINE) / (high[1] - low[1])) scale = (HIGH - 6.0f * FINE) / (high[1] - low[1]);
    for (i = 0; i < m->point_count; i++) {
        float *p = m->points[i].p;
        p[0] = WIDE / 2.0f + (p[0] - (low[0] + high[0]) / 2) * scale;
        p[1] = HIGH / 2.0f - (p[1] - (low[1] + high[1]) / 2) * scale;
        p[2] = 1 + (p[2] - low[2]) / (deep > 0 ? deep : 1);                      /* 1 to 2, the nearest largest */
    }
    memset(dots, 0, sizeof *dots * WIDE * HIGH);
    for (i = 0; i < m->triangle_count; i++) {
        const Triangle *t = &m->triangles[i];
        const Point *a = &m->points[t->corner[0]], *b = &m->points[t->corner[1]], *c = &m->points[t->corner[2]];
        float area = (b->p[0] - a->p[0]) * (c->p[1] - a->p[1]) - (c->p[0] - a->p[0]) * (b->p[1] - a->p[1]);
        float left = fminf(a->p[0], fminf(b->p[0], c->p[0])), right = fmaxf(a->p[0], fmaxf(b->p[0], c->p[0]));
        float top = fminf(a->p[1], fminf(b->p[1], c->p[1])), bottom = fmaxf(a->p[1], fmaxf(b->p[1], c->p[1]));
        if (fabsf(area) < 1e-4f) continue;
        for (y = (int)top; y <= (int)bottom && y < HIGH; y++)
            for (x = (int)left; x <= (int)right && x < WIDE; x++) {
                Dot *dot = &dots[y * WIDE + x];
                float px = x + 0.5f - a->p[0], py = y + 0.5f - a->p[1], n[3], length, shine;
                float wb = (px * (c->p[1] - a->p[1]) - (c->p[0] - a->p[0]) * py) / area;
                float wc = ((b->p[0] - a->p[0]) * py - px * (b->p[1] - a->p[1])) / area, wa = 1 - wb - wc, depth;
                if (wa < 0 || wb < 0 || wc < 0) continue;
                depth = wa * a->p[2] + wb * b->p[2] + wc * c->p[2];
                if (depth <= dot->depth) continue;
                dot->depth = depth;
                for (k = 0; k < 3; k++) n[k] = wa * a->n[k] + wb * b->n[k] + wc * c->n[k];
                length = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                shine = length > 1e-6f ? (n[0] * light[0] + n[1] * light[1] + n[2] * light[2]) / length : 0;
                sample(&m->images[t->image], wa * a->u + wb * b->u + wc * c->u, wa * a->v + wb * b->v + wc * c->v, dot->rgb);
                for (k = 0; k < 3; k++) dot->rgb[k] = 14 + dot->rgb[k] * (0.85f + 1.0f * (shine > 0 ? shine : 0));
            }
    }
    return 1;
}

/* The dots averaged into the picture's place in the atlas, with a thin light
 * rim (the guns are dark and so is the wheel), and again pale and without
 * colour. */
static void place(uint32_t *atlas, int id, const Dot *dots)
{
    static float cover[WHEEL_PICTURE_HEIGHT][WHEEL_PICTURE_WIDTH];
    int x, y, i, k, left, top, grey_left, grey_top;
    weapon_wheel_picture_place(id, 0, &left, &top);
    weapon_wheel_picture_place(id, 1, &grey_left, &grey_top);
    for (y = 0; y < WHEEL_PICTURE_HEIGHT; y++)
        for (x = 0; x < WHEEL_PICTURE_WIDTH; x++) {
            int on = 0;
            for (i = 0; i < FINE * FINE; i++) on += dots[(y * FINE + i / FINE) * WIDE + x * FINE + i % FINE].depth > 0;
            cover[y][x] = (float)on / (FINE * FINE);
        }
    for (y = 0; y < WHEEL_PICTURE_HEIGHT; y++)
        for (x = 0; x < WHEEL_PICTURE_WIDTH; x++) {
            float rgb[3] = {0, 0, 0}, on = cover[y][x], rim = 0, alpha, grey;
            uint32_t a, c[3], g;
            for (i = 0; i < FINE * FINE; i++) {
                const Dot *dot = &dots[(y * FINE + i / FINE) * WIDE + x * FINE + i % FINE];
                if (dot->depth > 0) for (k = 0; k < 3; k++) rgb[k] += fminf(dot->rgb[k], 255) / (FINE * FINE);
            }
            for (i = 0; i < 25; i++) {
                int dx = i % 5 - 2, dy = i / 5 - 2, xx = x + dx, yy = y + dy;
                float near = dx * dx + dy * dy <= 2 ? 1.0f : dx * dx + dy * dy <= 5 ? 0.45f : 0.0f;
                if (xx >= 0 && yy >= 0 && xx < WHEEL_PICTURE_WIDTH && yy < WHEEL_PICTURE_HEIGHT)
                    rim = fmaxf(rim, near * cover[yy][xx]);
            }
            rim *= 0.55f * (1 - on);
            alpha = on + rim;
            for (k = 0; k < 3; k++) rgb[k] = alpha > 0 ? (rgb[k] + rim * 175) / alpha : 175;
            grey = 0.30f * rgb[0] + 0.59f * rgb[1] + 0.11f * rgb[2];
            a = (uint32_t)(alpha * 255 + 0.5f);
            for (k = 0; k < 3; k++) c[k] = (uint32_t)(rgb[k] + 0.5f);
            g = (uint32_t)(38 + 217 * powf(grey / 255, 0.62f) + 0.5f);
            atlas[(top + y) * WHEEL_ATLAS_WIDTH + left + x] = a << 24 | c[0] << 16 | c[1] << 8 | c[2];
            atlas[(grey_top + y) * WHEEL_ATLAS_WIDTH + grey_left + x] = a << 24 | g << 16 | g << 8 | g;
        }
}

uint32_t weapon_wheel_pictures(uint32_t *atlas, WheelRead read, void *context)
{
    Model *model = (Model *)malloc(sizeof *model);
    Dot *dots = (Dot *)malloc(sizeof *dots * WIDE * HIGH);
    uint32_t drawn = 0;
    int id, i;
    for (id = 1; model && dots && id <= WHEEL_MAX; id++) {
        if (load_model(read, context, k_models[id].path, model) &&
                draw_model(model, k_models[id].yaw, k_models[id].pitch, k_models[id].roll, dots)) {
            place(atlas, id, dots);
            drawn |= 1u << id;
        }
        for (i = 0; i < model->image_count; i++) free(model->images[i].rgb);
    }
    free(model);
    free(dots);
    return drawn;
}
