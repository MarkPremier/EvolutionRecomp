/* The weapon wheel's pictures (src/weapon_pictures.c): a small model of each
 * kind is drawn, and damaged files are refused without reading outside them
 * (each is in a block of its exact size, so a debug heap or a sanitizer sees). */
#include <assert.h>
#include <stdio.h>
#include "weapon_pictures_under_test.inc"

static uint32_t atlas[WHEEL_ATLAS_WIDTH * WHEEL_ATLAS_HEIGHT];
static uint8_t plain[2048], jointed[2048], image[104];
static size_t plain_size, jointed_size;
static int serve;                       /* 0 nothing, 1 as they are, 2 damaged */
static unsigned seed = 1;

static unsigned next(void) { seed = seed * 1103515245u + 12345u; return seed >> 16 & 0x7FFF; }

void weapon_wheel_picture_place(int id, int grey, int *left, int *top)
{
    int place = id - 1 + (grey ? WHEEL_MAX : 0);
    *left = place % 4 * WHEEL_PICTURE_WIDTH;
    *top = WHEEL_FONT_HEIGHT + place / 4 * WHEEL_PICTURE_HEIGHT;
}

static void put(uint8_t *at, uint32_t value) { int k; for (k = 0; k < 4; k++) at[k] = (uint8_t)(value >> (8 * k)); }
static void put_float(uint8_t *at, float value) { uint32_t bits; memcpy(&bits, &value, 4); put(at, bits); }

typedef struct Part { const char *tag; int parent; const uint8_t *data; uint32_t size; } Part;

static size_t make(uint8_t *file, const Part *parts, int count)
{
    size_t at = 4 + (size_t)count * 24;
    int i, k;
    put(file, (uint32_t)count);
    for (i = 0; i < count; i++) {
        uint8_t *entry = file + 4 + i * 24;
        for (k = 0; k < 4; k++) entry[k] = (uint8_t)parts[i].tag[3 - k];
        put(entry + 4, (uint32_t)parts[i].parent);
        put(entry + 8, 0xFFFFFFFFu);
        put(entry + 12, 0xFFFFFFFFu);
        put(entry + 16, parts[i].size ? (uint32_t)at : 0xFFFFFFFFu);
        put(entry + 20, parts[i].size);
        memcpy(file + at, parts[i].data ? parts[i].data : (const uint8_t *)"", parts[i].size);
        at += parts[i].size;
    }
    return at;
}

static void make_files(void)
{
    static const uint8_t name[] = "Y:\\Data\\Textures\\TEST.bmp";
    static uint8_t set[24], info[12], buffer[12 + 4 * 36], draw[4 + 32], bent[24 + 4 * 27], list[24 + 28];
    static const float corner[4][2] = {{0, 0}, {4, 0}, {0, 3}, {4, 3}};
    const Part plain_parts[] = {
        {"FILE", -1, NULL, 0}, {"MESH", 0, NULL, 0}, {"MTRL", 1, NULL, 0}, {"TXTR", 2, name, sizeof name - 1},
        {"RNST", 2, set, sizeof set}, {"NODE", 1, NULL, 0}, {"GEOM", 5, NULL, 0}, {"INFO", 6, info, sizeof info},
        {"PBUF", 6, draw, sizeof draw}, {"VBFS", 1, NULL, 0}, {"VBUF", 9, buffer, sizeof buffer}};
    const Part jointed_parts[] = {
        {"FILE", -1, NULL, 0}, {"MESH", 0, NULL, 0}, {"MTRL", 1, NULL, 0}, {"TXTR", 2, name, sizeof name - 1},
        {"RNST", 2, set, sizeof set}, {"VRTS", 1, bent, sizeof bent}, {"DLST", 1, list, sizeof list}};
    int i;
    put(set, 1);
    put(buffer + 4, 36);
    put(buffer + 8, 4);
    put(bent + 20, 4 * 27);
    for (i = 0; i < 4; i++) {
        uint8_t *v = buffer + 12 + i * 36, *b = bent + 24 + i * 27;
        /* Flat to the viewer whichever way round the height it is turned. */
        put_float(v, corner[i][0]); put_float(v + 4, corner[i][1]); put_float(v + 8, corner[i][0]);
        put_float(v + 20, 1);
        put_float(v + 28, corner[i][0] / 4); put_float(v + 32, corner[i][1] / 3);
        b[0] = (uint8_t)(corner[i][0] * 10); b[2] = (uint8_t)(corner[i][1] * 10);
        put(b + 6, 511u << 22);
        put_float(b + 10, corner[i][0] / 4); put_float(b + 14, corner[i][1] / 3);
    }
    put(draw, 28);                                         /* a strip of four, then the end */
    put(draw + 4, 1u << 18 | 0x17FC); put(draw + 8, 6);
    put(draw + 12, 2u << 18 | 0x40001800); put(draw + 16, 1u << 16); put(draw + 20, 3u << 16 | 2);
    put(draw + 24, 1u << 18 | 0x17FC); put(draw + 28, 0);
    put(list + 8, 28);
    memcpy(list + 24, draw + 4, 28);
    plain_size = make(plain, plain_parts, (int)(sizeof plain_parts / sizeof *plain_parts));
    jointed_size = make(jointed, jointed_parts, (int)(sizeof jointed_parts / sizeof *jointed_parts));
    /* 8 x 8, DXT1, all red. */
    put(image + 16, 8u << 16 | 8); put(image + 28, 0x000130FFu);
    for (i = 0; i < 4; i++) put(image + 32 + i * 8, 0xF800);
}

static int read_file(void *context, const char *path, uint8_t **data, size_t *size)
{
    const char *dot = strrchr(path, '.');
    const uint8_t *from = !dot ? image : !strcmp(dot, ".mtf") ? plain : !strcmp(dot, ".atf") ? jointed : image;
    int damage, k;
    assert(context == &serve);
    *size = from == plain ? plain_size : from == jointed ? jointed_size : 64;
    if (from == image) assert(!strcmp(path, "data\\textures\\test.bmpx") || serve == 2);
    if (!serve) return 0;
    damage = serve == 2 ? (int)(next() % 4) : 0;
    if (damage == 1) *size = next() % (*size + 1);
    *data = (uint8_t *)malloc(*size ? *size : 1);
    memcpy(*data, from, *size);
    for (k = 0; damage > 1 && *size > 4 && k < damage; k++) {
        size_t at = next() % (*size - 3) & ~(size_t)3;
        put(*data + at, next() % 3 ? next() % 64 : 0xFFFFFFFFu - next() % 4);
    }
    return 1;
}

int main(void)
{
    const uint32_t all = (2u << WHEEL_MAX) - 2;
    int id, i, left, top, on, refused = 0;
    make_files();
    assert(!weapon_wheel_pictures(atlas, read_file, &serve));              /* no files: names */
    serve = 1;
    assert(weapon_wheel_pictures(atlas, read_file, &serve) == all);
    for (id = 1; id <= WHEEL_MAX; id++)
        for (i = 0; i < 2; i++) {
            int x, y;
            weapon_wheel_picture_place(id, i, &left, &top);
            for (on = 0, y = 0; y < WHEEL_PICTURE_HEIGHT; y++)
                for (x = 0; x < WHEEL_PICTURE_WIDTH; x++) {
                    uint32_t p = atlas[(top + y) * WHEEL_ATLAS_WIDTH + left + x];
                    if (p >> 24 != 255) continue;
                    on++;
                    if (i) assert((p >> 16 & 255) == (p >> 8 & 255) && (p & 255) == (p >> 8 & 255));
                    else assert((p >> 16 & 255) > (p & 255) + 100);        /* red */
                }
            assert(on > 200);
        }
    for (i = 0; i < WHEEL_FONT_HEIGHT * WHEEL_ATLAS_WIDTH; i++) assert(!atlas[i]);     /* the font's part is let be */
    serve = 2;
    for (i = 0; i < 25; i++) refused += weapon_wheel_pictures(atlas, read_file, &serve) != all;
    assert(refused > 0);
    puts("PASS weapon pictures: both kinds of model drawn in colour and grey, damaged files refused");
    return 0;
}
