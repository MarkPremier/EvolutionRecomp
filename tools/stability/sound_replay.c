/* A sound played again while it fades out comes back up instead of sinking to
 * silence for good, and Chapter 4's water fades out with distance: the real
 * overrides, with the engine's own steps (sub_000DC450) and its play and stop
 * (sub_000DB9F0, sub_000DBD10) as far as the fade goes. */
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
static uint32_t g_ecx;
#define TUROK_MEM32(va) (*(volatile uint32_t *)((uintptr_t)(va) + g_xbox_mem_offset))
#define SOUND_ENGINE 0x00254530u
#include "sound_replay_under_test.inc"

#define ENGINE 0x300000u
#define SOUND  0x310000u
#define F(o)   guest_float(SOUND + (o))
#define STATE  TUROK_MEM32(SOUND + 0x48u)
#define VOLUME 0x14u
#define KEPT   0x18u
#define TARGET 0x50u
#define STEP   0x54u

static void put(uint32_t va, float value) { memcpy(memory + va, &value, 4); }

/* The title's play: a new start fades in to the volume it finds; one still
 * fading out is only marked as playing. */
void sub_000DB9F0_gen(void)
{
    if (STATE == 7u) { STATE = 5u; return; }
    if (STATE == 5u) return;
    put(SOUND + TARGET, F(VOLUME));
    put(SOUND + STEP, F(VOLUME) / 10.0f);
    put(SOUND + VOLUME, 0.0f);
    STATE = 5u;
}

static void stop(void)
{
    if (STATE != 5u) return;
    put(SOUND + KEPT, F(STEP) == 0.0f ? F(VOLUME) : F(TARGET));
    put(SOUND + TARGET, 0.0f);
    put(SOUND + STEP, -F(VOLUME) / 10.0f);
    STATE = 7u;
}

static void steps(int n)
{
    while (n-- > 0) {
        if (F(STEP) != 0.0f) {
            if (fabsf(F(VOLUME) - F(TARGET)) < fabsf(F(STEP))) { put(SOUND + VOLUME, F(TARGET)); put(SOUND + STEP, 0.0f); }
            else put(SOUND + VOLUME, F(VOLUME) + F(STEP));
        }
        if (STATE == 7u && F(STEP) == 0.0f) { STATE = 0u; put(SOUND + VOLUME, F(KEPT)); }
    }
}

static void play(void) { g_ecx = SOUND; sub_000DB9F0(); }

int main(void)
{
    int at, again;
    float last;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    TUROK_MEM32(SOUND_ENGINE) = ENGINE;
    put(ENGINE + 0x24u, 20.0f);
    put(SOUND + 0x30u, 0.5f);                     /* half a second in: 10 steps */
    put(SOUND + VOLUME, 0.8f);

    play(); steps(20); assert(STATE == 5u && fabsf(F(VOLUME) - 0.8f) < 1e-5f);        /* as the title has it */
    stop(); steps(20); assert(STATE == 0u && fabsf(F(VOLUME) - 0.8f) < 1e-5f);
    for (at = 0; at < 14; at++)                   /* stopped after so many steps, and played again after so many */
        for (again = 0; again < 14; again++) {
            play(); steps(at); stop(); steps(again); play(); steps(30);
            assert(STATE == 5u && F(STEP) == 0.0f && fabsf(F(VOLUME) - 0.8f) < 1e-5f);
            stop(); steps(30); assert(STATE == 0u && fabsf(F(VOLUME) - 0.8f) < 1e-5f);
        }
    play(); steps(30); play(); assert(F(STEP) == 0.0f);                               /* nothing to turn round */
    put(SOUND + 0x30u, 0.0f);                     /* no fade-in: at once */
    stop(); steps(3); play(); steps(2); assert(fabsf(F(VOLUME) - 0.8f) < 1e-5f);

    assert(water_heard(0) == 1.0f && water_heard(20) == 1.0f && water_heard(60) == 0.0f && water_heard(500) == 0.0f);
    for (last = 1.0f, at = 0; at <= 700; at++) {  /* down without a jump */
        float now = water_heard(at / 10.0f);
        assert(now <= last && last - now < 0.003f);
        last = now;
    }
    puts("sounds played again while fading out come back; water fades from 20 to 60 units");
    return 0;
}
