/* The story videos' subtitles (src/recomp_manual.c): the game's own frames run
 * on under a video and clear the text of what is said in play, so a video's
 * must be left alone while it plays, and go when it is over or skipped. */
#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "weapon_wheel.h"
#include "subtitles.h"

static uint8_t memory[0x300000];
static ptrdiff_t g_xbox_mem_offset;
static uint32_t g_eax, g_ecx, g_edx, g_esp, ticks = 5000, shown, asked, at;
static int language = 1;
typedef void (*recomp_func_t)(void);
#define TUROK_MEM32(va) (*(volatile uint32_t *)((uintptr_t)(va) + g_xbox_mem_offset))
static recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }
static recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
static float guest_float(uint32_t va) { float value; memcpy(&value, memory + va, 4); return value; }
static uint32_t video_settings_ticks(void) { return ticks; }
static int video_settings_subtitles(void) { return 2; }
static int video_settings_playing(void) { return 0; }        /* a video: no level on the screen */
static int video_settings_in_cutscene(void) { return 0; }
static int video_settings_language(void) { return language; }
static float nv2a_gpu_presented_aspect(void) { return 4.0f / 3; }
static void nv2a_gpu_overlay(const float *vertices, uint32_t count, uint32_t milliseconds, float backdrop)
{
    (void)vertices; (void)milliseconds; (void)backdrop;
    shown = count;
}
int subtitles_wanted(uint32_t recording, int setting) { (void)recording; (void)setting; return 1; }
int subtitles_line(uint32_t recording, uint32_t age, uint32_t quiet, SubtitleLine *line)
{
    (void)quiet;
    at = age;
    asked = recording;
    line->speaker = ""; line->text = "x"; line->shown = 1; line->story = 1;
    return 1;
}
int subtitles_build(const SubtitleLine *lines, int count, float aspect, int low, float *vertices)
{
    (void)lines; (void)aspect; (void)low; (void)vertices;
    return count * 6;
}
#include "movie_subtitles_under_test.inc"

#define VIDEO 0x1000u

static void video(const char *file)
{
    memset(memory + VIDEO, 0, 0x200);
    strcpy((char *)memory + VIDEO + 0x1C, file);
}

int main(void)
{
    static const uint32_t recordings[] = {0, 11304, 0, 11305, 11306, 0, 11308, 11307};
    int i;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    video("d:\\data\\video\\English\\GameStar.xmv");
    /* The game's frame and the video's in either order: always there. */
    for (i = 0; i < 200; i++) {
        ticks += 16;
        if (i % 3 != 1) subtitles();
        if (i) assert(shown);
        if (i % 2 == 0) video_subtitles(VIDEO, 1);
        assert(shown);
        subtitles();
        assert(shown);
    }
    /* Over: gone at once. */
    TUROK_MEM32(VIDEO + 0x138u) = 1;
    video_subtitles(VIDEO, 0);
    assert(!shown);
    /* Skipped, with no last frame: gone soon after. */
    ticks += 5000;
    TUROK_MEM32(VIDEO + 0x138u) = 0;
    video_subtitles(VIDEO, 1);
    assert(shown);
    ticks += 300;
    subtitles();
    assert(!shown);
    /* The text of the chosen language, whichever file plays. */
    for (language = 0; language < 8; language++)
        if (recordings[language]) {
            video_subtitles(VIDEO, 1);
            assert(asked == recordings[language]);
        }
    /* A video with nothing said. */
    video("d:\\data\\video\\intro.xmv");
    video_subtitles(VIDEO, 1);
    assert(!shown);
    /* One right after another, the first played out or skipped, with or without
     * something said in it: the second's text starts at its start. */
    for (i = 0; i < 4; i++) {
        int k, played = i & 1 ? 1500 : 90;
        language = 1;
        ticks += 5000;
        video(i & 2 ? "d:\\data\\video\\English\\tarkeen.xmv" : "d:\\data\\video\\scity.xmv");
        for (k = 0; k < played; k++) ticks += 33, video_subtitles(VIDEO, 1);
        if (i & 1) TUROK_MEM32(VIDEO + 0x138u) = 1, video_subtitles(VIDEO, 0);
        ticks += 200;
        video("d:\\data\\video\\English\\Tyrannus.xmv");
        video_subtitles(VIDEO, 1);
        assert(asked == 11316 && at == 33);
        for (k = 0; k < 299; k++) ticks += 33, video_subtitles(VIDEO, 1);
        assert(at == 10000);
        /* The same file again, once it was over. */
        TUROK_MEM32(VIDEO + 0x138u) = 1; video_subtitles(VIDEO, 0);
        TUROK_MEM32(VIDEO + 0x138u) = 0; ticks += 200; video_subtitles(VIDEO, 1);
        assert(at == 33);
    }
    printf("PASS movie subtitles: each video's from its own start, steady under the game's frames, gone when the video is, in the chosen language\n");
    return 0;
}
