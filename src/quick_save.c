/* Quick save and quick load (issue #62): F5 and F9, rows of PC Controls.
 *
 * The console's own save keeps which level has been reached, and nothing of
 * it. This one is the whole game as it stands (the toolkit's state_save.h):
 * a load goes on from that very frame, after a restart as well. Each of the
 * game's four files has one of its own, and ten more made and loaded on the
 * pause menu's Save and Load pages (video_settings.c): saves/game1/quick.sav
 * and save01.sav to save10.sav, beside turok_settings.ini, "nofile" for a game
 * begun without saving. The quick save before the last is kept as well. At the
 * title no file is chosen yet: F9 loads the newest quick save of all.
 *
 * All of it happens at the start of sub_0002F580, the first thing in the main
 * loop's round: nothing of the game's is under way then. The file is written
 * by a thread of its own. The game's own saves are not touched. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#define SEP "\\"
#else
#include "video_settings_posix.h"
#include <sys/stat.h>
#include <unistd.h>
#define SEP "/"
#endif
#include "kernel/state_save.h"
#include "video_settings.h"
#include "bodies.h"
#include "quick_save.h"

extern void overlay_notice(const char *text);
extern void recomp_manual_state(XboxState *state);
extern int recomp_manual_can_save(void);
extern int recomp_manual_could_save(void);
extern void native_d3d_state(XboxState *state);

/* What these parts keep, and what the game's own code patches into its
 * memory, belong together: another number, and older saves are refused. */
#define QUICK_SAVE_VERSION 1u

/* After the save itself, at the file's end (the toolkit does not read on to
 * it): what the pages show of it. */
typedef struct { char mark[8], level[64]; int64_t when; } SaveAbout;
static const char k_about_mark[8] = "TEsave1";

static struct { char path[600]; uint8_t *data; size_t size; SaveAbout about; int row; } s_write;
static HANDLE s_writer;
static int s_kept;
static volatile LONG s_written;                 /* 1 done, -1 failed; told by the game's thread */

static void game_state(XboxState *state)
{
    if (!xbox_StateBlock(state, "turok", QUICK_SAVE_VERSION)) {
        xbox_StateRefuse(state, "it was made by another version");
        return;
    }
    native_d3d_state(state);
    video_settings_state(state);
    recomp_manual_state(state);
    bodies_state(state);
}

#define SAVE_FILES 5            /* the game's four, and 0: none */

static void make_folder(const char *path)
{
#ifdef _WIN32
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0777);
#endif
}

static void save_path(int file, int row, int make, char *path, size_t size)
{
    char folder[512], name[32] = "nofile";
    if (file) snprintf(name, sizeof name, "game%d", file);
    video_settings_folder(folder, sizeof folder);
    if (make) {
        snprintf(path, size, "%s" SEP "saves", folder);
        make_folder(path);
        snprintf(path, size, "%s" SEP "saves" SEP "%s", folder, name);
        make_folder(path);
    }
    if (row) snprintf(path, size, "%s" SEP "saves" SEP "%s" SEP "save%02d.sav", folder, name, row);
    else snprintf(path, size, "%s" SEP "saves" SEP "%s" SEP "quick.sav", folder, name);
}

/* 1: there is a save at `path`, and *about is its (blank if it has none). */
static int save_about(const char *path, SaveAbout *about)
{
    FILE *file = fopen(path, "rb");
    memset(about, 0, sizeof *about);
    if (!file) return 0;
    if (fseek(file, -(long)sizeof *about, SEEK_END) || fread(about, sizeof *about, 1, file) != 1 ||
            memcmp(about->mark, k_about_mark, sizeof k_about_mark))
        memset(about, 0, sizeof *about);
    about->level[sizeof about->level - 1] = 0;
    fclose(file);
    return 1;
}

static int add_about(const char *path, const SaveAbout *about)
{
    FILE *file = fopen(path, "ab");
    int good;
    if (!file) return 0;
    good = fwrite(about, sizeof *about, 1, file) == 1;
    return fclose(file) == 0 && good;
}

/* The file whose quick save is the newest; -1 if there is none. */
static int newest_file(void)
{
    char path[600];
    SaveAbout about;
    int64_t newest = 0;
    int file, found = -1;
    for (file = 0; file < SAVE_FILES; file++) {
        save_path(file, 0, 0, path, sizeof path);
        if (!save_about(path, &about) || (found >= 0 && about.when <= newest)) continue;
        newest = about.when;
        found = file;
    }
    return found;
}

static int put_in_place(const char *from, const char *to)
{
#ifdef _WIN32
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(from, to) == 0;
#endif
}

/* The save before is given up only once the new one is whole on the disk. */
static DWORD WINAPI write_save(LPVOID unused)
{
    char last[620], fresh[620];
    int good;
    (void)unused;
    snprintf(last, sizeof last, "%s.old", s_write.path);
    snprintf(fresh, sizeof fresh, "%s.new", s_write.path);
    good = xbox_StateWriteFile(fresh, s_write.data, s_write.size) && add_about(fresh, &s_write.about);
    if (good) {
        if (!s_write.row) put_in_place(s_write.path, last);
        good = put_in_place(fresh, s_write.path);
    }
    if (!good) remove(fresh);
    free(s_write.data);
    s_write.data = NULL;
    InterlockedExchange(&s_written, good ? 1 : -1);
    return 0;
}

static void writer_wait(void)
{
    if (!s_writer) return;
    WaitForSingleObject(s_writer, INFINITE);
    CloseHandle(s_writer);
    s_writer = NULL;
}

static void quick_save(int row)
{
    const char *why = NULL;
    DWORD began = GetTickCount();
    if (!recomp_manual_can_save()) {
        fprintf(stderr, "[QUICK] not saved: not in play\n");
        overlay_notice("Cannot save here");
        return;
    }
    writer_wait();                              /* the one before is still being written */
    s_write.data = xbox_StateTake(game_state, &s_write.size, &why);
    if (!s_write.data) {
        fprintf(stderr, "[QUICK] not saved: %s\n", why);
        overlay_notice("Cannot save here");
        return;
    }
    save_path(video_settings_game_file(), row, 1, s_write.path, sizeof s_write.path);
    s_write.row = row;
    memset(&s_write.about, 0, sizeof s_write.about);
    memcpy(s_write.about.mark, k_about_mark, sizeof k_about_mark);
    snprintf(s_write.about.level, sizeof s_write.about.level, "%s", video_settings_level_name());
    s_write.about.when = (int64_t)time(NULL);
    fprintf(stderr, "[QUICK] saved: %u MB in %u ms, game file %d, save %d, %s\n", (unsigned)(s_write.size >> 20),
            (unsigned)(GetTickCount() - began), video_settings_game_file(), row, s_write.about.level);
    s_written = 0;
    s_writer = CreateThread(NULL, 0, write_save, NULL, 0, NULL);
    if (!s_writer) write_save(NULL);
}

static void quick_load(int file, int row)
{
    char path[600];
    const char *why = NULL;
    size_t size;
    uint8_t *data;
    DWORD began = GetTickCount();
    int good;
    if (video_settings_loading_level()) return;
    writer_wait();
    if (file < 0) {
        fprintf(stderr, "[QUICK] not loaded: there is none\n");
        overlay_notice("No quick save yet");
        return;
    }
    save_path(file, row, 0, path, sizeof path);
    data = xbox_StateReadFile(path, &size, &why);
    if (!data) {
        fprintf(stderr, "[QUICK] not loaded: %s\n", why);
        overlay_notice(!strcmp(why, "there is none") ? (row ? "No save here" : "No quick save yet") :
                       row ? "The save cannot be loaded" : "The quick save cannot be loaded");
        return;
    }
    video_settings_hold(1);
    good = xbox_StateGive(data, size, game_state, &why);
    video_settings_hold(0);
    free(data);
    if (good) fprintf(stderr, "[QUICK] loaded in %u ms: game file %d, save %d\n", (unsigned)(GetTickCount() - began), file, row);
    else fprintf(stderr, "[QUICK] not loaded after %u ms: %s\n", (unsigned)(GetTickCount() - began), why);
    overlay_notice(good ? row ? "Save loaded" : "Quick save loaded" :
                   row ? "The save cannot be loaded" : "The quick save cannot be loaded");
}

/* ── The Save and Load pages ──────────────────────────────────────
 *
 * A save is of play, so one chosen on the Save page is made after the menus
 * are left, in the first frame that can be saved; a load goes straight from
 * the page. A row that has a save asks once more before it is replaced. */
#define SAVE_WAIT 8000u
static struct { int there; SaveAbout about; } s_rows[SAVE_ROWS];
static int s_page, s_ask = -1, s_save_row = -1, s_load_row = -1;
static DWORD s_save_asked;

void quick_save_page(int page)
{
    char path[600];
    int row;
    s_page = page;
    s_ask = -1;
    if (!page) return;
    writer_wait();
    for (row = 0; row < SAVE_ROWS; row++) {
        save_path(video_settings_game_file(), row, 0, path, sizeof path);
        s_rows[row].there = save_about(path, &s_rows[row].about);
    }
}

void quick_save_row(int row, int focus, char label[SAVE_LABEL], char value[SAVE_VALUE])
{
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char title[SAVE_LABEL];
    const SaveAbout *about = &s_rows[row].about;
    time_t when = (time_t)about->when;
    const struct tm *at = when ? localtime(&when) : NULL;
    if (s_ask >= 0 && focus != s_ask) s_ask = -1;       /* moved away: not replaced */
    snprintf(value, SAVE_VALUE, " ");
    if (row == s_ask) {
        snprintf(label, SAVE_LABEL, "Replace this save?");
        snprintf(value, SAVE_VALUE, "Select again");
        return;
    }
    if (!s_rows[row].there) {
        snprintf(label, SAVE_LABEL, row ? "Empty" : "Quick: empty");
        return;
    }
    video_settings_level_title(about->level, title, sizeof title);
    snprintf(label, SAVE_LABEL, "%s%.36s", row ? "" : "Quick: ", title);
    if (at) snprintf(value, SAVE_VALUE, "%d %s %02d:%02d", at->tm_mday, months[at->tm_mon % 12], at->tm_hour, at->tm_min);
}

int quick_save_choose(int row)
{
    if (row < 0 || row >= SAVE_ROWS) return 0;
    if (s_page == SAVE_PAGE_LOAD) {
        if (s_rows[row].there) s_load_row = row;
        return 0;
    }
    if (s_page != SAVE_PAGE_SAVE) return 0;
    if (!recomp_manual_could_save()) {
        overlay_notice("Cannot save here");
        return 0;
    }
    if (s_rows[row].there && s_ask != row) {
        s_ask = row;
        return 0;
    }
    s_ask = -1;
    s_save_row = row;
    s_save_asked = GetTickCount();
    return 1;
}

void quick_save_new_game(void)
{
    char path[600], last[620];
    writer_wait();
    save_path(video_settings_game_file(), 0, 0, path, sizeof path);
    snprintf(last, sizeof last, "%s.old", path);
    if (put_in_place(path, last))
        fprintf(stderr, "[QUICK] new game in file %d: its quick save is put aside\n", video_settings_game_file());
}

/* What the pages asked for. */
static void page_frame(void)
{
    int row;
    if (s_load_row >= 0) {
        row = s_load_row;
        s_load_row = s_save_row = -1;
        quick_load(video_settings_game_file(), row);
    } else if (s_save_row >= 0 && (recomp_manual_can_save() || GetTickCount() - s_save_asked > SAVE_WAIT)) {
        row = s_save_row;
        s_save_row = -1;
        quick_save(row);        /* too late: says so */
    }
}

/* For tests: RECOMP_QUICK_TEST="s20 l25 l40" saves and loads at those seconds
 * (r: what the toolkit would have to make again, to the log); "w2 s0 l5" counts
 * on from two seconds after the game could first be saved. */
static int test_keys(void)
{
    static const char *text;
    static DWORD started, possible;
    static int read;
    char *end;
    int key;
    long at;
    if (!read) { read = 1; text = getenv("RECOMP_QUICK_TEST"); started = GetTickCount(); }
    while (text && *text == ' ') text++;
    if (!text || !*text) return 0;
    key = *text == 's' ? 1 : *text == 'r' ? 4 : 2;
    at = strtol(text + 1, &end, 10);
    if (*text == 'w') {
        if (!recomp_manual_can_save()) possible = 0;
        else if (!possible) possible = GetTickCount();
        if (!possible || GetTickCount() - possible < (DWORD)at * 1000u) return 0;
        started = GetTickCount();
        fprintf(stderr, "[QUICK] the game can be saved\n");
        text = end;
        return 0;
    }
    if (GetTickCount() - started < (DWORD)at * 1000u) return 0;
    text = end;
    return key;
}

void quick_save_frame(void)
{
    static int held;
    int down = video_settings_quick_keys(), pressed;
    LONG written = InterlockedExchange(&s_written, 0);
    pressed = (down < 0 ? 0 : down & ~held) | test_keys();
    held = down;                        /* -1: a key just chosen counts as held */
    if (!s_kept) { s_kept = 1; xbox_StateKeepFile("d:\\patch0.tre"); }     /* made anew at each start */
    if (written) {
        fprintf(stderr, "[QUICK] file %s\n", written > 0 ? "written" : "could not be written");
        overlay_notice(written > 0 ? s_write.row ? "Game saved" : "Quick save made" :
                       s_write.row ? "The save could not be written" : "The quick save could not be written");
    }
    if (pressed & 4) xbox_StateReport();
    if (pressed & 1) quick_save(0);
    else if (pressed & 2) {
        s_save_row = -1;
        quick_load(video_settings_at_title() ? newest_file() : video_settings_game_file(), 0);
    } else page_frame();
}
