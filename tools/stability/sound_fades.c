/* Sound fades last as long at any frame rate as at 60: the real override, and
 * the engine's own arithmetic (sub_000D8A70: whole steps, one an update). */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static unsigned char memory[4u << 20];
static ptrdiff_t g_xbox_mem_offset;
#define TUROK_MEM32(va) (*(volatile uint32_t *)((uintptr_t)(va) + g_xbox_mem_offset))
#define SOUND_ENGINE 0x00254530u
static double s_now;
static unsigned video_settings_ticks(void) { return (unsigned)s_now; }
#include "sound_fades_under_test.inc"

#define ENGINE 0x300000u

static float engine_rate(void) { uint32_t bits = TUROK_MEM32(ENGINE + 0x24u); float rate; memcpy(&rate, &bits, 4); return rate; }
static void play(double fps, double seconds)
{
    int i, n = (int)(fps * seconds);
    for (i = 0; i < n; i++) { s_now += 1000.0 / fps; sound_fades(); }
}
/* How long the engine takes over a fade asked for now. */
static double fade(double fps, float seconds) { return (int)(engine_rate() * seconds) / fps; }

int main(void)
{
    static const double rates[] = { 75, 120, 144, 165, 240, 480 };
    static const float asked[] = { 0.25f, 0.5f, 1.0f, 3.0f, 4.0f };
    unsigned r, a;
    float twenty = 20.0f;
    uint32_t bits;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    memcpy(&bits, &twenty, 4);

    play(60, 1);                                  /* no engine yet */
    TUROK_MEM32(SOUND_ENGINE) = ENGINE;
    TUROK_MEM32(ENGINE + 0x24u) = bits;
    play(30, 2); assert(engine_rate() == 20.0f);  /* 60 and below: the game's own */
    play(59, 2); assert(engine_rate() == 20.0f);
    for (r = 0; r < sizeof rates / sizeof *rates; r++) {
        play(rates[r], 2);
        for (a = 0; a < sizeof asked / sizeof *asked; a++) {
            double at_60 = (int)(20.0f * asked[a]) / 60.0, now = fade(rates[r], asked[a]);
            assert(fabs(now - at_60) <= at_60 * 0.02 + 1.0 / rates[r]);
        }
    }
    play(30, 2); assert(engine_rate() == 20.0f);  /* and back */
    puts("sound fades: as long at 75 to 480 fps as at 60");
    return 0;
}
