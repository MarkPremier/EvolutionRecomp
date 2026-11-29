/* The Win32 calls video_settings.c makes that the toolkit's POSIX layer
 * (platform/win32_compat.h) does not provide, for the Linux GPU build:
 * turok_settings.ini (GetPrivateProfileStringA / WritePrivateProfileStringA),
 * file checks, the monitor's mode (SDL), and resources (none on Linux). Only
 * video_settings.c includes this, and only off Windows. */
#ifndef VIDEO_SETTINGS_POSIX_H
#define VIDEO_SETTINGS_POSIX_H

#include "platform/win32_compat.h"
#include <SDL.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* MSVC spellings: the guest registers are thread-local (as recomp_manual.c's
 * RECOMP_TLS), environment and 64-bit seeks. */
#define __declspec(attribute) VS_DECLSPEC_##attribute
#define VS_DECLSPEC_thread _Thread_local
#define _putenv_s(name, value) setenv((name), (value), 1)
#define _fseeki64(file, offset, origin) fseeko((file), (off_t)(offset), (origin))

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
#ifndef FILE_ATTRIBUTE_NORMAL
#define FILE_ATTRIBUTE_NORMAL 0x80
#endif
#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#endif

static inline DWORD vs_GetFileAttributesA(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
#define GetFileAttributesA vs_GetFileAttributesA

static inline BOOL vs_DeleteFileA(const char *path) { return unlink(path) == 0; }
#define DeleteFileA vs_DeleteFileA

/* Guest RAM, mapped for the whole run (xbox_MemoryLayoutInit: 128 MB from
 * Xbox VA 0x10000 -- the heap, the stack and the XBE's own sections). Without
 * SEH, the menu's thread reads and writes only inside it: a pointer the game
 * has not set yet (or one outside RAM) counts as unreadable, as the Windows
 * build's __except does. */
static inline int vs_guest_ram(uint32_t va, uint32_t size)
{
    return va >= 0x10000u && va <= 0x08000000u - size;
}

/* A NUL-terminated guest string into `out` (truncated to fit); 0 if it does
 * not start in guest RAM. */
extern ptrdiff_t g_xbox_mem_offset;
static inline int vs_guest_string(char *out, size_t size, uint32_t va)
{
    size_t n = 0;
    if (!size || !vs_guest_ram(va, 1)) return 0;
    while (n + 1 < size && vs_guest_ram(va + (uint32_t)n, 1)) {
        char c = *(const volatile char *)((uintptr_t)(va + (uint32_t)n) + g_xbox_mem_offset);
        if (!c) break;
        out[n++] = c;
    }
    out[n] = 0;
    return 1;
}

/* ── The monitor ─────────────────────────────────────────────── */

#ifndef ENUM_CURRENT_SETTINGS
#define ENUM_CURRENT_SETTINGS ((DWORD)-1)
#endif
typedef struct { DWORD dmSize, dmPelsWidth, dmPelsHeight, dmDisplayFrequency; } DEVMODEA;

/* The first display's current mode; FALSE until SDL's video is up (the
 * caller then falls back to 4:3 and 59.94 Hz, as on a failed Windows call). */
static inline BOOL vs_EnumDisplaySettingsA(const char *device, DWORD mode_number, DEVMODEA *mode)
{
    SDL_DisplayMode display;
    (void)device; (void)mode_number;
    if (!SDL_WasInit(SDL_INIT_VIDEO) || SDL_GetCurrentDisplayMode(0, &display) != 0) return FALSE;
    mode->dmPelsWidth = (DWORD)display.w;
    mode->dmPelsHeight = (DWORD)display.h;
    mode->dmDisplayFrequency = display.refresh_rate > 0 ? (DWORD)display.refresh_rate : 0;
    return TRUE;
}
#define EnumDisplaySettingsA vs_EnumDisplaySettingsA

/* ── Resources: the Windows build embeds the PC menu arrow; this one has
 * none, so the PC install's (pc_game_dir) or the system's arrow is used. */

typedef void *HRSRC;
typedef void *HGLOBAL;
#ifndef RT_RCDATA
#define RT_RCDATA ((const char *)10)
#endif
static inline HRSRC vs_FindResourceA(void *module, const char *name, const char *type)
{
    (void)module; (void)name; (void)type;
    return NULL;
}
static inline HGLOBAL vs_LoadResource(void *module, HRSRC resource) { (void)module; (void)resource; return NULL; }
static inline void *vs_LockResource(HGLOBAL data) { (void)data; return NULL; }
static inline DWORD vs_SizeofResource(void *module, HRSRC resource) { (void)module; (void)resource; return 0; }
#define FindResourceA vs_FindResourceA
#define LoadResource vs_LoadResource
#define LockResource vs_LockResource
#define SizeofResource vs_SizeofResource

/* ── turok_settings.ini ──────────────────────────────────────── */

/* The file's text, NUL-terminated (an empty string when it does not exist);
 * NULL only when out of memory. */
static inline char *vs_ini_read(const char *file)
{
    FILE *f = fopen(file, "rb");
    long size;
    char *text;
    if (!f) return calloc(1, 1);
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) size = 0;
    text = malloc((size_t)size + 1);
    if (text) text[fread(text, 1, (size_t)size, f)] = 0;
    fclose(f);
    return text;
}

/* The trimmed [section] name or key of a line [start, end): its bounds. */
static inline void vs_ini_trim(const char **start, const char **end)
{
    while (*start < *end && (**start == ' ' || **start == '\t')) (*start)++;
    while (*end > *start && ((*end)[-1] == ' ' || (*end)[-1] == '\t' || (*end)[-1] == '\r')) (*end)--;
}

static inline int vs_ini_is(const char *start, const char *end, const char *name)
{
    size_t length = strlen(name);
    return (size_t)(end - start) == length && !strncasecmp(start, name, length);
}

/* Find `key` in `section`: the value's bounds, and where the section's last
 * line ends (for an insert; NULL when the section is missing). */
static inline int vs_ini_find(const char *text, const char *section, const char *key,
                              const char **value, const char **value_end,
                              const char **line, const char **line_end, const char **section_end)
{
    const char *p = text;
    int inside = 0;
    *section_end = NULL;
    while (*p) {
        const char *start = p, *end = strchr(p, '\n'), *a, *b;
        if (!end) end = p + strlen(p);
        p = *end ? end + 1 : end;
        a = start; b = end;
        vs_ini_trim(&a, &b);
        if (a < b && *a == '[') {
            const char *close = memchr(a, ']', (size_t)(b - a));
            if (close) {
                const char *n = a + 1, *m = close;
                vs_ini_trim(&n, &m);
                inside = vs_ini_is(n, m, section);
                if (inside) *section_end = p;
            }
            continue;
        }
        if (!inside) continue;
        *section_end = p;
        if (a == b || *a == ';' || *a == '#') continue;
        {
            const char *equals = memchr(a, '=', (size_t)(b - a)), *k = a, *ke;
            if (!equals) continue;
            ke = equals;
            vs_ini_trim(&k, &ke);
            if (!key || !vs_ini_is(k, ke, key)) continue;
            *value = equals + 1; *value_end = b;
            vs_ini_trim(value, value_end);
            *line = start; *line_end = p;
            return 1;
        }
    }
    return 0;
}

static inline DWORD vs_GetPrivateProfileStringA(const char *section, const char *key, const char *fallback,
                                                char *out, DWORD size, const char *file)
{
    char *text;
    const char *value, *value_end, *line, *line_end, *section_end;
    size_t length;
    if (!out || !size) return 0;
    text = vs_ini_read(file);
    if (text && section && key &&
        vs_ini_find(text, section, key, &value, &value_end, &line, &line_end, &section_end)) {
        length = (size_t)(value_end - value);
        if (length >= size) length = size - 1;
        memcpy(out, value, length);
    } else {
        length = fallback ? strlen(fallback) : 0;
        if (length >= size) length = size - 1;
        if (length) memcpy(out, fallback, length);
    }
    out[length] = 0;
    free(text);
    return (DWORD)length;
}
#define GetPrivateProfileStringA vs_GetPrivateProfileStringA

/* Set (or, with a NULL value, remove) `key` in `section`, writing the file
 * through a temporary beside it so a crash never leaves half a file. */
static inline BOOL vs_WritePrivateProfileStringA(const char *section, const char *key, const char *value,
                                                 const char *file)
{
    char *text = vs_ini_read(file), *temp;
    const char *v, *ve, *line = NULL, *line_end = NULL, *section_end = NULL;
    FILE *f;
    int found, ok;
    size_t temp_size;
    if (!text || !section || !key) { free(text); return FALSE; }
    found = vs_ini_find(text, section, key, &v, &ve, &line, &line_end, &section_end);
    temp_size = strlen(file) + sizeof ".tmp";
    temp = malloc(temp_size);
    if (!temp) { free(text); return FALSE; }
    snprintf(temp, temp_size, "%s.tmp", file);
    f = fopen(temp, "wb");
    if (!f) { free(temp); free(text); return FALSE; }
    if (found) {
        fwrite(text, 1, (size_t)(line - text), f);
        if (value) fprintf(f, "%s=%s\n", key, value);
        fputs(line_end, f);
    } else if (!value) {
        fputs(text, f);
    } else if (section_end) {
        fwrite(text, 1, (size_t)(section_end - text), f);
        if (section_end > text && section_end[-1] != '\n') fputc('\n', f);
        fprintf(f, "%s=%s\n", key, value);
        fputs(section_end, f);
    } else {
        size_t length = strlen(text);
        fputs(text, f);
        if (length && text[length - 1] != '\n') fputc('\n', f);
        fprintf(f, "[%s]\n%s=%s\n", section, key, value);
    }
    ok = fflush(f) == 0 && !ferror(f);
    ok = fclose(f) == 0 && ok;
    ok = ok && rename(temp, file) == 0;
    if (!ok) unlink(temp);
    free(temp);
    free(text);
    return ok;
}
#define WritePrivateProfileStringA vs_WritePrivateProfileStringA

/* turok_settings.ini: RECOMP_SETTINGS_INI, else
 * $XDG_CONFIG_HOME/evolutionrecomp/turok_settings.ini (~/.config/...), so it
 * outlives replacing the release folder and stays apart from Windows' file. */
static inline void vs_settings_path(char *path, size_t size)
{
    const char *env = getenv("RECOMP_SETTINGS_INI"), *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char dir[MAX_PATH];
    if (env && *env) { snprintf(path, size, "%s", env); return; }
    if (config && *config) snprintf(dir, sizeof dir, "%s/evolutionrecomp", config);
    else snprintf(dir, sizeof dir, "%s/.config/evolutionrecomp", home && *home ? home : ".");
    {   /* mkdir -p */
        char *p;
        for (p = dir + 1; *p; p++)
            if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
        mkdir(dir, 0755);
    }
    snprintf(path, size, "%s/turok_settings.ini", dir);
}

#endif
