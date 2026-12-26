/* Exercise the real Xbox distance/visibility gates around the native wrapper. */
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
static unsigned char memory[4u << 20];
ptrdiff_t g_xbox_mem_offset;
__declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
__declspec(thread) double g_fp_stack[8];
__declspec(thread) int g_fp_top, g_fp_cmp;
__declspec(thread) uint16_t g_fp_control_word = 0x37f, g_fp_cc;
#define TUROK_MEM32(va) (*(uint32_t *)(memory + (va)))
static float scale;
float video_settings_draw_distance(void) { return scale; }
void sub_00052000(void);
void sub_00052010(void);
/* For the update trace, which these cases leave off. */
void sub_00100B00(void) {}
float video_settings_wide_factor(void) { return 1.0f; }
static float guest_float(uint32_t va) { float value; memcpy(&value, memory + va, 4); return value; }
static double view_row(uint32_t camera, uint32_t m, double x, double y, double z) { (void)camera; (void)m; (void)x; (void)y; return z; }
#include "pickup_distance_under_test.inc"
#include "pickup_distance_generated.inc"
/* The wrapper runs the native lift (src/native/sub_0003B110.c) when there is
 * one, else the generated code: both are checked, against the same cases. */
static int use_native;
#include "pickup_distance_native.inc"   /* empty without the native lift */
int sub_0003B110_lifted(void)
{
#ifdef HAVE_NATIVE_PICKUP
    if (use_native) { sub_0003B110_native(); return 1; }
#endif
    return 0;
}
void sub_00052000(void) { g_eax = 1; g_esp += 4; }
void sub_00052010(void) { g_eax = 0x20000; g_esp += 8; }
static void put(uint32_t at, float value) { memcpy(memory + at, &value, 4); }
#ifdef HAVE_GENERATED_PICKUP
/* The actor's update gate, less the game object's own say. */
static int game_holds;   /* the game object's own say: too far from the player */
void sub_000D5530(void) {}   /* the sound engine; sound_replay.c has the water */
void sub_0003B210(void) { sub_0003B1B0(); if (game_holds) g_eax = 0; }

/* Past 60 units the game holds everything; what is drawn of the wildlife
 * and the pickups updates all the same, nothing else does. */
static int far_updates(uint32_t table, int drawn)
{
    const uint32_t actor = 0x10000;
    int updated;
    TUROK_MEM32(actor) = table; memory[actor + 0x53] = (unsigned char)drawn;
    put(actor + 0x1D0, 0); put(actor + 0x38, 100);
    g_ecx = actor; g_esp = 0x30000; g_fp_top = 0; game_holds = 1;
    sound_reach_sub_0003B210();
    updated = g_eax != 0; game_holds = 0;
    assert(g_esp == 0x30004 && g_fp_top == 0);
    return updated;
}

static void far_wildlife(void)
{
    const uint32_t kinds[] = {0x21B0D0, 0x21A7B0, 0x21A240, 0x21C0C0, 0x21BAF0, 0x1FCFB8, 0x210450, 0x2255F0};
    for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        assert(far_updates(kinds[i], 1));
        assert(!far_updates(kinds[i], 0));
    }
    assert(!far_updates(0x123456, 1));           /* enemies stay asleep */
    assert(!far_updates(NULL_ACTOR_VTABLE, 1));
    puts("PASS: drawn wildlife and pickups update past the game's 60 units; hidden ones and other actors do not");
}

/* A placed sound: an actor whose link plays `flags` out to `range` when it
 * first updates, and which has a sound in `state` (0: none yet). */
static int sound_updates(uint32_t table, float distance, float reach, int range, int flags, int state)
{
    const uint32_t actor = 0x10000, links = 0x11000, link = 0x11100, play = 0x11200, sounds = 0x11300;
    int updated;
    TUROK_MEM32(actor + 0x1C0) = links;
    TUROK_MEM32(links + 4) = links + 0x20; TUROK_MEM32(links + 8) = links + 0x24;
    TUROK_MEM32(links + 0x20) = link;
    TUROK_MEM32(link + 0xC) = link + 0x20; TUROK_MEM32(link + 0x10) = link + 0x28;
    TUROK_MEM32(link + 0x20) = play + 0x80; TUROK_MEM32(link + 0x24) = play; /* another event first */
    TUROK_MEM32(play + 0x80) = 0x204BA0; TUROK_MEM32(play) = 0x204B9C;
    TUROK_MEM32(play + 0x2C) = 1; TUROK_MEM32(play + 0x28) = (uint32_t)flags; TUROK_MEM32(play + 0x68) = (uint32_t)range;
    TUROK_MEM32(actor + 0x1E0) = state ? sounds : 0;
    TUROK_MEM32(sounds) = sounds + 0x20; TUROK_MEM32(sounds + 4) = sounds + 0x54;
    TUROK_MEM32(sounds + 0x30) = (uint32_t)state << 8 | 0x40u; TUROK_MEM32(sounds + 0x34) = 1;
    TUROK_MEM32(actor) = table; memory[actor + 0x53] = 0;
    put(actor + 0x1D0, reach); put(actor + 0x38, distance);
    g_ecx = actor; g_esp = 0x30000; g_fp_top = 0;
    sound_reach_sub_0003B210();
    updated = g_eax != 0;
    assert(g_esp == 0x30004 && g_fp_top == 0 && *(float *)(memory + actor + 0x1D0) == reach);
    TUROK_MEM32(actor + 0x1C0) = TUROK_MEM32(actor + 0x1E0) = 0;
    return updated;
}

static void placed_sounds(void)
{
    enum { LOOP = 8, PLAYING = 1, SILENCED = 3 };
    /* Chapter 4 Level 2's waterfall: updates within 15 units, carries 120. */
    assert(sound_updates(NULL_ACTOR_VTABLE, 10, 15, 120, LOOP, 0));
    assert(sound_updates(NULL_ACTOR_VTABLE, 100, 15, 120, LOOP, 0));        /* starts in earshot */
    assert(!sound_updates(NULL_ACTOR_VTABLE, 130, 15, 120, LOOP, 0));
    assert(sound_updates(NULL_ACTOR_VTABLE, 1000, 15, 120, LOOP, PLAYING)); /* so its update can silence it */
    assert(!sound_updates(NULL_ACTOR_VTABLE, 130, 15, 120, LOOP, SILENCED));
    assert(sound_updates(NULL_ACTOR_VTABLE, 100, 15, 120, LOOP, SILENCED)); /* and bring it back */
    /* Everything else keeps the level's distance. */
    assert(!sound_updates(NULL_ACTOR_VTABLE, 20, 15, 120, 0, 0));           /* not a loop */
    assert(!sound_updates(NULL_ACTOR_VTABLE, 90, 80, 30, LOOP, PLAYING));   /* updates past its range already */
    assert(!sound_updates(NULL_ACTOR_VTABLE, 20, 15, -1, LOOP, PLAYING));   /* no range: meant to be heard anywhere */
    assert(!sound_updates(0x123456, 20, 15, 120, LOOP, PLAYING));           /* enemies and the rest */
    assert(sound_updates(NULL_ACTOR_VTABLE, 1000, 0, 120, LOOP, 0));        /* always updates */
    puts("PASS: placed looping sounds start in earshot, are silenced past their range and come back; other actors keep their distance");
}

static int updates(uint32_t table, int visible, float distance, float reach)
{
    const uint32_t actor = 0x10000;
    TUROK_MEM32(actor) = table;
    memory[actor + 0x53] = (unsigned char)visible;
    put(actor + 0x1D0, reach); put(actor + 0x38, distance);
    g_ecx = actor; g_esp = 0x30000;
    g_ebx = 11; g_esi = 22; g_edi = 33; g_seh_ebp = 44;
    g_fp_top = 0;
    sub_0003B1B0();
    assert(g_esp == 0x30004 && g_ebx == 11 && g_esi == 22 && g_edi == 33 && g_fp_top == 0);
    assert(*(float *)(memory + actor + 0x1D0) == reach);
    return g_eax != 0;
}
int main(void)
{
    const uint32_t pickups[] = {0x1FCFB8, 0x210450, 0x2255F0};
    g_xbox_mem_offset = (ptrdiff_t)memory;
    memory[0x20000 + 0x1E] = 1; /* A live player at the origin. */
#ifdef HAVE_NATIVE_PICKUP
    for (use_native = 0; use_native < 2; use_native++)
#endif
    for (int s = 1; s <= 8; s *= 2) {
        scale = (float)s;
        for (unsigned i = 0; i < sizeof pickups / sizeof pickups[0]; i++) {
            assert(updates(pickups[i], 1, 2, 5));
            assert(updates(pickups[i], 1, 20, 5));
            assert(updates(pickups[i], 1, 1000, 5));
            assert(!updates(pickups[i], 0, 20, 5));
            TUROK_MEM32(0x10000 + 0x1D4) = 1; /* Original hidden-update prohibition. */
            assert(!updates(pickups[i], 0, 2, 5));
            TUROK_MEM32(0x10000 + 0x1D4) = 0;
        }
        {
            const uint32_t wildlife[] = {0x21B0D0, 0x21A7B0, 0x21C0C0, 0x21BAF0};
            for (unsigned i = 0; i < sizeof wildlife / sizeof wildlife[0]; i++) {
                assert(updates(wildlife[i], 1, 1000, 5)); /* On screen: every setting. */
                assert(updates(wildlife[i], 0, 2, 5));
                assert(!updates(wildlife[i], 0, 20, 5)); /* Off screen: the original cutoff. */
            }
        }
        assert(!updates(0x123456, 1, 20, 5)); /* AI/scenery cutoff is untouched. */
        assert(updates(0x123456, 1, 20, 0)); /* Original unlimited actors. */
        TUROK_MEM32(0x10000 + 0x7F8) = 3;
        assert(updates(FLYING_INDIGENOUS_AI_VTABLE, 0, 6, 5) == (s > 1)); /* Off-screen butterflies scale. */
        TUROK_MEM32(0x10000 + 0x7F8) = 2;
        assert(!updates(FLYING_INDIGENOUS_AI_VTABLE, 0, 6, 5));
        assert(updates(FLYING_INDIGENOUS_AI_VTABLE, 1, 1000, 5)); /* On-screen birds update. */
    }
    scale = 1;
    placed_sounds();
    far_wildlife();
    puts(use_native ? "PASS: the native update distance passes every case the generated code does" :
                      "SKIP: no native update distance to compare");
    puts("PASS: visible pickups and wildlife update at all draw distances; hidden actors, AI, butterflies, guest ABI and AU_D are preserved");
    return 0;
}
#else
int main(void) { puts("SKIP: regenerate the Xbox functions for pickup distance integration checks"); return 0; }
#endif
