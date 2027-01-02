/* Texture export and import (src/texture_pack.c, issue #61), on a small game
 * folder made here: one archive with four textures and a level that names
 * them. What is exported is found again as the same texture. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/texture_pack.c"
#include "kernel/texture_image.c"

static uint64_t given_hashes[16];
static char given_paths[16][PATH_ROOM];
static volatile long given_count = -1;
uint64_t nv2a_gpu_texture_hash(const void *bytes, size_t size)
{
    const uint8_t *data = (const uint8_t *)bytes;
    uint64_t hash = 0xCBF29CE484222325ull;
    while (size--) hash = (hash ^ *data++) * 0x100000001B3ull;
    return hash;
}
void nv2a_gpu_set_texture_files(const uint64_t *hashes, const char *const *paths, uint32_t count)
{
    uint32_t i;
    assert(count <= 16);
    for (i = 0; i < count; i++) { given_hashes[i] = hashes[i]; snprintf(given_paths[i], PATH_ROOM, "%s", paths[i]); }
    given_count = (long)count;
}

static uint8_t files[8][400];
static uint32_t sizes[8], keys[8];
static int file_count;
static void put32(uint8_t *at, uint32_t value) { memcpy(at, &value, 4); }

/* An 8x4 texture of the kind `format`, with `levels` levels, its bytes from `seed`. */
static uint64_t add_texture(const char *name, int format, int levels, int seed)
{
    uint8_t *file = files[file_count];
    uint32_t table = levels > 1 ? ((uint32_t)levels * 8 + 15) & ~15u : 0, bytes = format == 0x30 ? 16 : format == 0x32 ? 32 : 128, i;
    if (levels > 1) bytes += bytes / 2;
    put32(file + 4, 0x12345678); put32(file + 8, table + bytes); put32(file + 16, 4u << 16 | 8);
    file[28] = 0xFF; file[29] = (uint8_t)format; file[31] = (uint8_t)(levels - 1);
    if (table) put32(file + 32, table);
    for (i = 0; i < bytes; i++) file[32 + table + i] = (uint8_t)(i * 37 + seed);
    sizes[file_count] = 32 + table + bytes;
    keys[file_count++] = key_of(name, strlen(name), "");
    return nv2a_gpu_texture_hash(file + 32 + table, bytes);
}

static void write_archive(void)
{
    FILE *out = fopen("texture_test_game" SEP "supertree0.tre", "wb");
    uint32_t count = (uint32_t)file_count, offset = 4 + 16 * count, i;
    assert(out);
    fwrite(&count, 4, 1, out);
    for (i = 0; i < count; i++) {
        uint32_t record[4] = {offset, sizes[i], keys[i], 0};
        fwrite(record, 4, 4, out);
        offset += sizes[i];
    }
    for (i = 0; i < count; i++) fwrite(files[i], 1, sizes[i], out);
    fclose(out);
}

static int exists(const char *path, uint32_t *pixels, uint32_t *alpha)
{
    size_t size;
    uint8_t *data = whole_file(path, &size);
    TextureImage image;
    const char *why;
    if (!data) return 0;
    assert(texture_image_read(data, size, &image, &why) && image.width == 8 && image.height == 4);
    memcpy(pixels, image.data, 8 * 4 * 4);
    *alpha = (uint32_t)image.has_alpha;
    free(image.data); free(data);
    return 1;
}

static void wait_for_files(void)
{
    int turns = 0;
    while (given_count < 0 && turns++ < 500)
#ifdef _WIN32
        Sleep(10);
#else
        usleep(10000);
#endif
    assert(given_count >= 0);
}

static uint64_t hash_of(const char *end)
{
    long i;
    for (i = 0; i < given_count; i++) {
        size_t length = strlen(given_paths[i]);
        if (length >= strlen(end) && !strcmp(given_paths[i] + length - strlen(end), end)) return given_hashes[i];
    }
    return 0;
}

/* The pictures the settings change a copy of (issue #64). */
static uint32_t *own_pixels[2], own_width[2];
static int own_calls;
static uint64_t own_hashes[2];
static void own(uint64_t hash, uint32_t *pixels, uint32_t width, uint32_t height)
{
    int at = hash == own_hashes[0] ? 0 : 1;
    assert(hash == own_hashes[at] && (pixels ? width && height : !width && !height));
    free(own_pixels[at]);
    own_pixels[at] = pixels; own_width[at] = width; own_calls++;
}

static void copy_file(const char *from, const char *to)
{
    size_t size;
    uint8_t *data = whole_file(from, &size);
    FILE *out = fopen(to, "wb");
    assert(data && out && fwrite(data, 1, size, out) == size);
    fclose(out); free(data);
}

#define E "texture_export" SEP "textures" SEP
int main(void)
{
    char result[600];
    uint32_t pixels[32], alpha, x;
    uint64_t rock, both, other, light, clear;
    static const char level[] = "\1\2D:\\Data\\Textures\\\\Rock.TGA\0junk data/textures/both.bmp;data\\textures\\both.tga "
                                "data\\levels\\one\\lightmaps\\page0.tga data\\hud\\clear.tga data\\nothing.tga data\\textures\\again.bmp";
    make_folder("texture_test_game"); make_folder("textures"); make_folder("textures" SEP "My pack"); make_folder("textures" SEP "textures");
    rock = add_texture("textures\\rock.tgax", 0x30, 2, 1);
    both = add_texture("textures\\both.bmpx", 0x2A, 1, 2);
    other = add_texture("textures\\both.tgax", 0x29, 1, 3);
    light = add_texture("levels\\one\\lightmaps\\page0.tgax", 0x30, 1, 4);
    clear = add_texture("hud\\clear.tgax", 0x32, 1, 5);
    assert(add_texture("textures\\again.bmpx", 0x30, 2, 1) == rock);      /* the same picture */
    memcpy(files[file_count], level, sizeof level);
    sizes[file_count] = sizeof level; keys[file_count++] = key_of("levels\\one\\level.atr", 20, "");
    write_archive();
    remove("texture_export" SEP "levels" SEP "one" SEP "lightmaps" SEP "page0.png");      /* an earlier run's */

    assert(texture_pack_export("texture_test_game", ".", 0, result, sizeof result) && !strncmp(result, "4 textures", 10));
    assert(!exists("texture_export" SEP "levels" SEP "one" SEP "lightmaps" SEP "page0.png", pixels, &alpha));
    assert(exists(E "again.png", pixels, &alpha) && !exists(E "rock.png", pixels, &alpha));      /* once, by its first name */
    assert(exists(E "both.png", pixels, &alpha) && !alpha);
    /* 8x4 swizzled: x's lowest bit, y's, x's, y's, x's */
    for (x = 0; x < 8; x++) {
        const uint8_t *at = files[1] + 32 + 4 * ((x & 1) | (x & 2) << 1 | (x & 4) << 2);
        assert(pixels[x] == (0xFF000000u | (uint32_t)at[2] << 16 | (uint32_t)at[1] << 8 | at[0]));
    }
    assert(exists(E "both.tgax.png", pixels, &alpha) && alpha);
    assert(exists("texture_export" SEP "hud" SEP "clear.png", pixels, &alpha) && alpha && pixels[0] >> 24 == (files[4][32] & 15u) * 17u);
    assert(texture_pack_export("texture_test_game", ".", 1, result, sizeof result) && !strncmp(result, "5 textures", 10));
    assert(!texture_pack_export("no_such_folder", ".", 0, result, sizeof result) && *result);

    /* Each file found by its path: as exported, without the first "textures",
     * in a pack's folder, in capitals; one of no texture's is left out. */
#define COPY(to) do { FILE *f = fopen("textures" SEP to, "wb"); assert(f); fputc(0, f); fclose(f); } while (0)
    COPY("textures" SEP "both.tgax.png"); COPY("textures" SEP "Rock.PNG"); COPY("both.dds"); COPY("My pack" SEP "nothing.png"); COPY("readme.txt");
    make_folder("textures" SEP "My pack" SEP "hud"); COPY("My pack" SEP "hud" SEP "clear.dds");
    texture_pack_use("texture_test_game", ".", 1);
    wait_for_files();
    assert(given_count == 4);
    assert(hash_of("both.tgax.png") == other && hash_of("Rock.PNG") == rock && hash_of("both.dds") == both && hash_of("clear.dds") == clear);
    assert(light != clear);
    given_count = -1;
    texture_pack_use("texture_test_game", ".", 0);
    assert(given_count == 0);

    /* A watched texture's file is handed over as its picture; one that cannot
     * be read, or none, as no picture; and none once turned off. */
    copy_file("texture_export" SEP "hud" SEP "clear.png", "textures" SEP "My pack" SEP "hud" SEP "clear.png");
    remove("textures" SEP "My pack" SEP "hud" SEP "clear.dds");
    own_hashes[0] = clear; own_hashes[1] = rock;
    texture_pack_watch(own_hashes, 2, own);
    given_count = -1;
    texture_pack_use("texture_test_game", ".", 1);
    wait_for_files();
    { int turns = 0; while (own_calls < 2 && turns++ < 500)
#ifdef _WIN32
        Sleep(10);
#else
        usleep(10000);
#endif
    }
    assert(own_calls == 2 && own_pixels[0] && own_width[0] == 8 && !own_pixels[1]);
    assert(own_pixels[0][0] >> 24 == (files[4][32] & 15u) * 17u);
    texture_pack_use("texture_test_game", ".", 0);
    assert(own_calls == 4 && !own_pixels[0] && !own_pixels[1]);
    remove("textures" SEP "My pack" SEP "hud" SEP "clear.png");

    /* A damaged texture is no texture. */
    { Texture texture; uint32_t cut; for (cut = 0; cut < sizes[0]; cut++) texture_open(files[0], cut, &texture);
      assert(!texture_open(files[0], sizes[0] - 1, &texture) && texture_open(files[0], sizes[0], &texture)); }
    puts("Texture export and import test passed");
    return 0;
}
