/* Texture export and import (issue #61).
 *
 * Export writes each texture of the disc's supertrees as a PNG, under its own
 * path in the game's data: data\textures\...\rock.tgax becomes
 * texture_export\textures\...\rock.png. Import is the same path in a folder
 * named textures: each file there is matched with the game's texture of that
 * path, whose bytes' hash is what the renderer knows it by when it is drawn
 * (nv2a_gpu_set_texture_files). Nothing of the game's data is changed.
 *
 * A .tre holds no names, only the CRC-32 of each path, but the level, model
 * and menu files (and default.xbe) name every texture they use: export finds
 * the paths there. Import needs none of that, as the player's file has it.
 *
 * A texture's file (.tgax, .bmpx): u32 0, a pointer, u32 size; at +16 u16
 * width and height; at +29 the format (0x30 DXT1, 0x32 DXT3, 0x29 A8R8G8B8 and
 * 0x2A X8R8G8B8 swizzled, 0x35 a bump map, which is no picture) and at +31 the
 * number of levels less one. With more than one, +32 has a table of them, {u32
 * offset, u16, u16}, the offsets from +32; else the pixels are at +32. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define SEP "\\"
#define seek64 _fseeki64
#define make_folder(path) _mkdir(path)
#else
#include <dirent.h>
#include <pthread.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#define SEP "/"
#define seek64 fseeko
#define make_folder(path) mkdir(path, 0755)
#endif
#include "texture_pack.h"
#include "kernel/texture_image.h"
#include "d3d/d3d8_swizzle.h"

#ifndef _WIN32
#define _stricmp strcasecmp
#define _strdup strdup
#endif
#define PATH_ROOM 1024
#define NAME_ROOM 200      /* a path in the game's data */

extern void nv2a_gpu_set_texture_files(const uint64_t *hashes, const char *const *paths, uint32_t count);
extern uint64_t nv2a_gpu_texture_hash(const void *bytes, size_t size);

/* ---- the archives ---- */

typedef struct Entry {
    uint32_t offset, size, key, crc;
    int tree;
    char *name;            /* export: a texture's path below data\, once found */
} Entry;

typedef struct Archives {
    FILE *files[16];
    Entry *entries;        /* by key, one of each: the first supertree's, which the game reads */
    size_t count;
} Archives;

static uint32_t crc_step(uint32_t crc, uint8_t byte)
{
    static const uint32_t nibble[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    crc ^= byte;
    crc = crc >> 4 ^ nibble[crc & 15];
    return crc >> 4 ^ nibble[crc & 15];
}

/* The key of data\<name><extension>: the CRC-32 of "d:\data\...". */
static uint32_t key_of(const char *name, size_t length, const char *extension)
{
    uint32_t crc = 0xFFFFFFFFu;
    const char *start = "d:\\data\\";
    while (*start) crc = crc_step(crc, (uint8_t)*start++);
    while (length--) crc = crc_step(crc, (uint8_t)*name++);
    while (*extension) crc = crc_step(crc, (uint8_t)*extension++);
    return ~crc;
}

static int entry_order(const void *a, const void *b)
{
    const Entry *x = (const Entry *)a, *y = (const Entry *)b;
    return x->key != y->key ? (x->key < y->key ? -1 : 1) : x->tree - y->tree;
}

static void archives_close(Archives *archives)
{
    size_t index;
    int tree;
    for (tree = 0; tree < 16; tree++) if (archives->files[tree]) fclose(archives->files[tree]);
    for (index = 0; index < archives->count; index++) free(archives->entries[index].name);
    free(archives->entries);
    memset(archives, 0, sizeof *archives);
}

static int archives_open(Archives *archives, const char *game_dir)
{
    size_t index, kept = 0;
    int tree;
    memset(archives, 0, sizeof *archives);
    for (tree = 0; tree < 16; tree++) {
        char path[PATH_ROOM];
        uint32_t count, i;
        Entry *more;
        snprintf(path, sizeof path, "%s" SEP "supertree%d.tre", game_dir, tree);
        if (!(archives->files[tree] = fopen(path, "rb"))) break;
        if (fread(&count, 4, 1, archives->files[tree]) != 1 || count > 1000000 ||
                !(more = (Entry *)realloc(archives->entries, (archives->count + count + 1) * sizeof *more))) break;
        archives->entries = more;
        for (i = 0; i < count; i++) {
            Entry *entry = &more[archives->count];
            memset(entry, 0, sizeof *entry);
            if (fread(entry, 16, 1, archives->files[tree]) != 1) break;
            entry->tree = tree;
            archives->count++;
        }
    }
    if (!archives->count) { archives_close(archives); return 0; }
    qsort(archives->entries, archives->count, sizeof *archives->entries, entry_order);
    for (index = 0; index < archives->count; index++)
        if (!kept || archives->entries[index].key != archives->entries[kept - 1].key) archives->entries[kept++] = archives->entries[index];
    archives->count = kept;
    return 1;
}

static Entry *archives_find(Archives *archives, uint32_t key)
{
    size_t low = 0, high = archives->count;
    while (low < high) {
        size_t middle = (low + high) / 2;
        if (archives->entries[middle].key < key) low = middle + 1; else high = middle;
    }
    return low < archives->count && archives->entries[low].key == key ? &archives->entries[low] : NULL;
}

/* The first `size` bytes of a file (all of it: its own size). */
static uint8_t *archives_read(Archives *archives, const Entry *entry, size_t size)
{
    FILE *file = archives->files[entry->tree];
    uint8_t *data;
    if (size > entry->size || !size || !(data = (uint8_t *)malloc(size))) return NULL;
    if (seek64(file, entry->offset, SEEK_SET) || fread(data, 1, size, file) != size) { free(data); return NULL; }
    return data;
}

/* ---- a texture's file ---- */

typedef struct Texture {
    uint32_t width, height, levels, format;
    const uint8_t *data;       /* every level, one after another */
    size_t size;
} Texture;

static uint32_t word(const uint8_t *at) { return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24; }

/* Whether a file that begins so is a texture. */
static int texture_header(const uint8_t *file, size_t size, Texture *texture)
{
    if (size < 40 || word(file) || !word(file + 8) || word(file + 8) > size - 32) return 0;
    texture->width = word(file + 16) & 0xFFFFu; texture->height = word(file + 16) >> 16;
    texture->format = file[29]; texture->levels = file[31] + 1u;
    if (!texture->width || !texture->height || texture->width > 4096 || texture->height > 4096 ||
            (texture->width & (texture->width - 1)) || (texture->height & (texture->height - 1)) || texture->levels > 13) return 0;
    return texture->format == 0x30 || texture->format == 0x32 || texture->format == 0x29 || texture->format == 0x2A ||
           texture->format == 0x35;
}

static int texture_open(const uint8_t *file, size_t size, Texture *texture)
{
    uint32_t first;
    size_t need;
    if (!texture_header(file, size, texture)) return 0;
    first = texture->levels > 1 ? word(file + 32) : 0;
    if (first >= word(file + 8)) return 0;
    texture->data = file + 32 + first;
    texture->size = word(file + 8) - first;
    need = (size_t)texture->width * texture->height;
    need = texture->format == 0x30 ? need / 2 : texture->format == 0x32 ? need : texture->format == 0x35 ? need * 2 : need * 4;
    return texture->size >= need;
}

static uint32_t *texture_pixels(const Texture *texture)
{
    size_t count = (size_t)texture->width * texture->height, index;
    uint32_t *pixels = (uint32_t *)malloc(count * 4);
    if (!pixels) return NULL;
    if (texture->format == 0x30 || texture->format == 0x32) {
        if (!texture_image_unblock(texture->format == 0x30 ? TEXTURE_IMAGE_BC1 : TEXTURE_IMAGE_BC2, texture->data, texture->size,
                                   texture->width, texture->height, pixels)) { free(pixels); return NULL; }
    } else {
        xbox_unswizzle_rect(pixels, texture->data, texture->width, texture->height, 4);
        if (texture->format == 0x2A) for (index = 0; index < count; index++) pixels[index] |= 0xFF000000u;
    }
    return pixels;
}

/* ---- export ---- */

static const char *const k_extensions[] = {".bmp", ".bmpx", ".tga", ".tgax"};   /* in the order export meets them */

static int picture_extension(const uint8_t *at, const uint8_t *end)
{
    static const char *const known[] = {"tga", "bmp", "tif", "psd", "jpg", "png", "pcx", "dds"};
    size_t i;
    if (end - at < 3) return 0;
    for (i = 0; i < sizeof known / sizeof *known; i++)
        if (tolower(at[0]) == known[i][0] && tolower(at[1]) == known[i][1] && tolower(at[2]) == known[i][2]) return 1;
    return 0;
}

/* The paths of pictures in a file's strings, "...data\textures\rock.tga",
 * given to the textures of that path. */
static void find_names(Archives *archives, const uint8_t *data, size_t size)
{
    const uint8_t *at = data, *end = data + size;
    while (end - at > 8) {
        char name[NAME_ROOM];
        size_t length = 0, i;
        const uint8_t *from;
        if ((at[0] | 32) != 'd' || (at[1] | 32) != 'a' || (at[2] | 32) != 't' || (at[3] | 32) != 'a' ||
                (at[4] != '\\' && at[4] != '/')) { at++; continue; }
        at += 5;
        for (from = at; from < end && *from >= 32 && *from < 127 && length < sizeof name - 8; from++) {
            char letter = *from == '/' ? '\\' : (char)tolower(*from);
            if (letter == '.' && picture_extension(from + 1, end)) {
                name[length] = 0;
                for (i = 0; i < sizeof k_extensions / sizeof *k_extensions; i++) {
                    Entry *entry = archives_find(archives, key_of(name, length, k_extensions[i]));
                    if (!entry || entry->name || !(entry->name = (char *)malloc(length + 8))) continue;
                    snprintf(entry->name, length + 8, "%s%s", name, k_extensions[i]);
                }
                break;
            }
            if (letter != '\\' || (length && name[length - 1] != '\\')) name[length++] = letter;
        }
    }
}

typedef struct Job {           /* a picture to write */
    const char *name;
    Entry *entry;
    uint64_t hash;
} Job;

static int job_order(const void *a, const void *b) { return strcmp(((const Job *)a)->name, ((const Job *)b)->name); }

/* The folders of a file's path made. */
static void make_folders(char *path, size_t from)
{
    char *at;
    for (at = path + from; *at; at++)
        if (*at == *SEP) { *at = 0; make_folder(path); *at = *SEP; }
}

static int write_picture(Archives *archives, const Job *job, const Job *before, const char *folder)
{
    uint8_t *file = archives_read(archives, job->entry, job->entry->size), *png = NULL;
    uint32_t *pixels = NULL;
    size_t size = 0, stem = (size_t)(strrchr(job->name, '.') - job->name), index;
    char path[PATH_ROOM], *at;
    Texture texture;
    int alpha = 0, good = 0;
    FILE *out;
    if (file && texture_open(file, job->entry->size, &texture) && (pixels = texture_pixels(&texture)) != NULL) {
        for (index = 0; index < (size_t)texture.width * texture.height && !alpha; index++) alpha = pixels[index] >> 24 != 255;
        png = texture_image_png(pixels, texture.width, texture.height, alpha, &size);
    }
    /* rock.bmpx beside a rock.tgax: rock.tgax.png, the other rock.png */
    if (before && !strncmp(before->name, job->name, stem + 1)) stem = strlen(job->name);
    snprintf(path, sizeof path, "%s" SEP "%.*s.png", folder, (int)stem, job->name);
    for (at = path + strlen(folder); *at; at++) if (*at == '\\') *at = *SEP;
    make_folders(path, strlen(folder) + 1);
    if (png && (out = fopen(path, "wb")) != NULL) {
        good = fwrite(png, 1, size, out) == size;
        good &= !fclose(out);
    }
    free(file); free(pixels); free(png);
    return good;
}

static uint8_t *whole_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    uint8_t *data = NULL;
    long length;
    if (!file) return NULL;
    fseek(file, 0, SEEK_END); length = ftell(file); rewind(file);
    if (length > 0 && (data = (uint8_t *)malloc((size_t)length)) != NULL && fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

int texture_pack_export(const char *game_dir, const char *folder, int lightmaps, char *result, size_t result_size)
{
    Archives archives;
    size_t index, jobs = 0, size, unnamed = 0, written = 0, same = 0, light = 0, bumps = 0;
    char path[PATH_ROOM], out[PATH_ROOM];
    uint8_t *data, *is_texture;
    Job *list;
    snprintf(out, sizeof out, "%s" SEP "texture_export", folder);
    if (!archives_open(&archives, game_dir)) {
        snprintf(result, result_size, "The game's archives (supertree0.tre and on) could not be read in %s.", game_dir);
        return 0;
    }
    is_texture = (uint8_t *)calloc(archives.count, 1);
    list = (Job *)calloc(archives.count, sizeof *list);
    if (!is_texture || !list) { free(is_texture); free(list); archives_close(&archives); return 0; }
    printf("Looking for the textures' names...\n");
    for (index = 0; index < archives.count; index++) {
        Texture texture;
        if (archives.entries[index].size < 40 || !(data = archives_read(&archives, &archives.entries[index], 40))) continue;
        is_texture[index] = (uint8_t)texture_header(data, archives.entries[index].size, &texture);
        free(data);
    }
    for (index = 0; index < archives.count; index++) {
        if (is_texture[index] || !(data = archives_read(&archives, &archives.entries[index], archives.entries[index].size))) continue;
        find_names(&archives, data, archives.entries[index].size);
        free(data);
    }
    snprintf(path, sizeof path, "%s" SEP "default.xbe", game_dir);
    if ((data = whole_file(path, &size)) != NULL) { find_names(&archives, data, size); free(data); }
    for (index = 0; index < archives.count; index++) {
        Entry *entry = &archives.entries[index];
        Texture texture;
        if (!is_texture[index]) continue;
        if (!(data = archives_read(&archives, entry, entry->size)) || !texture_open(data, entry->size, &texture)) { free(data); continue; }
        if (!entry->name) unnamed++;
        else if (texture.format == 0x35) bumps++;
        else if (!lightmaps && strstr(entry->name, "\\lightmaps\\")) light++;
        else {
            list[jobs].name = entry->name; list[jobs].entry = entry;
            list[jobs++].hash = nv2a_gpu_texture_hash(texture.data, texture.size);
        }
        free(data);
    }
    qsort(list, jobs, sizeof *list, job_order);
    make_folder(out);
    printf("Writing the pictures to %s\n", out);
    {
        /* One of each picture: the game has some under more than one name. */
        size_t slots = 1, slot, failed = 0, shown = 0;
        uint64_t *seen;
        while (slots < jobs * 2 + 2) slots *= 2;
        seen = (uint64_t *)calloc(slots, sizeof *seen);
        for (index = 0; seen && index < jobs; index++) {
            for (slot = (size_t)(list[index].hash & (slots - 1)); seen[slot] && seen[slot] != list[index].hash; slot = (slot + 1) & (slots - 1)) {}
            if (seen[slot]) { same++; continue; }
            seen[slot] = list[index].hash;
            if (write_picture(&archives, &list[index], index ? &list[index - 1] : NULL, out)) written++; else failed++;
            if (index * 10 / jobs > shown) { shown = index * 10 / jobs; printf("  %u%%\n", (unsigned)shown * 10); }
        }
        free(seen);
        size = (size_t)snprintf(result, result_size, "%u textures written to %s", (unsigned)written, out);
        if (failed && size < result_size)
            size += (size_t)snprintf(result + size, result_size - size, "\n%u could not be written: is the disk full, or the folder read-only?", (unsigned)failed);
    }
    if (same) printf("%u more are the same picture as one of these under another name.\n", (unsigned)same);
    if (light) printf("%u light maps left out (--export-textures=all writes them too).\n", (unsigned)light);
    if (bumps) printf("%u bump maps left out: they are not pictures.\n", (unsigned)bumps);
    if (unnamed) printf("%u left out as nothing in the game names them.\n", (unsigned)unnamed);
    free(list); free(is_texture);
    archives_close(&archives);
    return written != 0;
}

/* ---- import ---- */

#define WATCH_MAX 8
typedef struct Own { uint32_t *pixels, width, height; } Own;
typedef struct Found {
    uint64_t *hashes;
    char **paths;
    uint32_t count, room, unknown;
    Own own[WATCH_MAX];            /* the watched ones' pictures (texture_pack_watch) */
} Found;
static const uint64_t *s_watched;
static uint32_t s_watched_count;
static TexturePackOwn s_own;

void texture_pack_watch(const uint64_t *hashes, uint32_t count, TexturePackOwn own)
{
    s_watched = hashes; s_watched_count = count < WATCH_MAX ? count : WATCH_MAX; s_own = own;
}

/* A file's picture as the renderer's loader has it (texture_loader.cpp): saved
 * without transparency, it keeps that of the game's `texture`. */
static void read_own(Own *own, const char *path, const Texture *texture)
{
    size_t size;
    uint8_t *file = whole_file(path, &size);
    TextureImage image;
    const char *why = "it cannot be read";
    free(own->pixels);
    memset(own, 0, sizeof *own);
    if (!file) return;             /* the renderer says so, when it is drawn */
    if (texture_image_read(file, size, &image, &why)) {
        uint32_t *pixels = NULL, *original;
        if (image.format == TEXTURE_IMAGE_BGRA) {
            pixels = (uint32_t *)image.data;
            if (!image.has_alpha && (original = texture_pixels(texture)) != NULL) {
                texture_image_take_alpha(&image, original, texture->width, texture->height);
                free(original);
            }
        } else if (image.format == TEXTURE_IMAGE_BC7)
            fprintf(stderr, "[TEXTURES] %s: this one is best a PNG: a BC7 file cannot be resized, and is not used with a "
                    "smaller crosshair or for a scope on a wide screen\n", path);
        else if ((pixels = (uint32_t *)malloc((size_t)image.width * image.height * 4)) != NULL &&
                 !texture_image_unblock(image.format, image.data, image.size, image.width, image.height, pixels)) {
            free(pixels);
            pixels = NULL;
        }
        if (pixels != (uint32_t *)image.data) free(image.data);
        if (pixels) { own->pixels = pixels; own->width = image.width; own->height = image.height; }
    }
    free(file);
}

static int match_name(Archives *archives, Found *found, const char *path, const char *stem, size_t length)
{
    size_t i;
    /* rock.png is rock.bmpx, or without one rock.tgax; rock.tgax.png is that one. */
    for (i = 0; i <= sizeof k_extensions / sizeof *k_extensions; i++) {
        Entry *entry = archives_find(archives, key_of(stem, length, i ? k_extensions[i - 1] : ""));
        uint8_t *data;
        Texture texture;
        int good;
        if (!entry || !(data = archives_read(archives, entry, entry->size))) continue;
        good = texture_open(data, entry->size, &texture) && texture.format != 0x35;
        if (good) {
            if (found->count == found->room) {
                uint32_t room = found->room ? found->room * 2 : 256;
                uint64_t *hashes = (uint64_t *)realloc(found->hashes, room * sizeof *hashes);
                char **paths;
                if (hashes) found->hashes = hashes;
                paths = hashes ? (char **)realloc(found->paths, room * sizeof *paths) : NULL;
                if (!paths) { free(data); return 1; }
                found->paths = paths; found->room = room;
            }
            if ((found->paths[found->count] = _strdup(path)) != NULL) {
                uint64_t hash = nv2a_gpu_texture_hash(texture.data, texture.size);
                uint32_t watched;
                found->hashes[found->count++] = hash;
                for (watched = 0; watched < s_watched_count; watched++)
                    if (s_watched[watched] == hash) read_own(&found->own[watched], path, &texture);
            }
        }
        free(data);
        if (good) return 1;
    }
    return 0;
}

/* `name`: the file's path below textures, by which it is matched: that of an
 * exported one, or that without its own "textures" (most are in there), and
 * either in a folder of a pack's name or more. */
static void match_file(Archives *archives, Found *found, const char *path, const char *name)
{
    char stem[NAME_ROOM];
    const char *dot = strrchr(name, '.'), *at;
    size_t length, i;
    if (!dot || (_stricmp(dot, ".png") && _stricmp(dot, ".dds"))) return;
    for (at = name; at; at = strchr(at, '\\') ? strchr(at, '\\') + 1 : NULL) {
        if ((length = (size_t)(dot - at)) >= sizeof stem - 9) continue;
        memcpy(stem, "textures\\", 9);
        for (i = 0; i < length; i++) stem[9 + i] = at[i] == '/' ? '\\' : (char)tolower((unsigned char)at[i]);
        if (match_name(archives, found, path, stem + 9, length) || match_name(archives, found, path, stem, length + 9)) return;
    }
    if (found->unknown++ < 20) fprintf(stderr, "[TEXTURES] %s: the game has no texture of this path\n", path);
}

static void look_in(Archives *archives, Found *found, const char *folder, const char *name, int depth)
{
    char path[PATH_ROOM], inner[PATH_ROOM];
#ifdef _WIN32
    WIN32_FIND_DATAA file;
    HANDLE search;
    snprintf(path, sizeof path, "%s\\*", folder);
    if ((search = FindFirstFileA(path, &file)) == INVALID_HANDLE_VALUE) return;
    do {
        const char *item = file.cFileName;
        int is_folder = (file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    DIR *search = opendir(folder);
    struct dirent *file;
    if (!search) return;
    while ((file = readdir(search)) != NULL) {
        const char *item = file->d_name;
        struct stat status;
        int is_folder;
#endif
        if (*item == '.') continue;
        if ((size_t)snprintf(path, sizeof path, "%s" SEP "%s", folder, item) >= sizeof path) continue;
        snprintf(inner, sizeof inner, "%s%s%s", name, *name ? "\\" : "", item);
#ifndef _WIN32
        if (stat(path, &status)) continue;
        is_folder = S_ISDIR(status.st_mode);
#endif
        if (!is_folder) match_file(archives, found, path, inner);
        else if (depth < 16) look_in(archives, found, path, inner, depth + 1);
#ifdef _WIN32
    } while (FindNextFileA(search, &file));
    FindClose(search);
#else
    }
    closedir(search);
#endif
}

typedef struct Search {
    char game_dir[PATH_ROOM], folder[PATH_ROOM];
    long turn;
} Search;
static volatile long s_turn;       /* the latest ask: an earlier search's end is not used */
static volatile long s_on;

static void use_none(void)
{
    uint32_t index;
    nv2a_gpu_set_texture_files(NULL, NULL, 0);
    for (index = 0; index < s_watched_count; index++) s_own(s_watched[index], NULL, 0, 0);
}

#ifdef _WIN32
static DWORD WINAPI search_thread(void *context)
#else
static void *search_thread(void *context)
#endif
{
    Search *search = (Search *)context;
    Archives archives;
    Found found = {0};
    uint32_t index;
    if (archives_open(&archives, search->game_dir)) {
        look_in(&archives, &found, search->folder, "", 0);
        archives_close(&archives);
    }
    if (found.count || found.unknown)
        fprintf(stderr, "[TEXTURES] %s: %u textures of the game's have a file there, %u files match none\n",
                search->folder, found.count, found.unknown);
    if (search->turn == s_turn) {
        nv2a_gpu_set_texture_files(found.hashes, (const char *const *)found.paths, found.count);
        for (index = 0; index < s_watched_count; index++) {
            s_own(s_watched[index], found.own[index].pixels, found.own[index].width, found.own[index].height);
            found.own[index].pixels = NULL;
        }
        if (!s_on) use_none();     /* turned off meanwhile */
    }
    for (index = 0; index < s_watched_count; index++) free(found.own[index].pixels);
    while (found.count) free(found.paths[--found.count]);
    free(found.paths); free(found.hashes); free(search);
    return 0;
}

void texture_pack_use(const char *game_dir, const char *folder, int on)
{
    Search *search;
#ifdef _WIN32
    long turn = InterlockedIncrement(&s_turn);
    HANDLE thread;
#else
    long turn = __sync_add_and_fetch(&s_turn, 1);
    pthread_t thread;
#endif
    s_on = on;
    if (!on) { use_none(); return; }
    if (!(search = (Search *)calloc(1, sizeof *search))) return;
    snprintf(search->game_dir, sizeof search->game_dir, "%s", game_dir);
    snprintf(search->folder, sizeof search->folder, "%s" SEP "textures", folder);
    search->turn = turn;
#ifdef _WIN32
    if ((thread = CreateThread(NULL, 0, search_thread, search, 0, NULL)) != NULL) CloseHandle(thread);
    else free(search);
#else
    if (!pthread_create(&thread, NULL, search_thread, search)) pthread_detach(thread);
    else free(search);
#endif
}
