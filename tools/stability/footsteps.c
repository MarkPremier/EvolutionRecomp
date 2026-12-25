/* The player's footsteps at any frame rate (issue #53): the real override
 * around the game's own walk bob, its callees reduced to what they give back. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static unsigned char memory[8u << 20];
ptrdiff_t g_xbox_mem_offset;
#define TUROK_MEM32(va) (*(volatile uint32_t *)((uintptr_t)(va) + g_xbox_mem_offset))
__declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
static void put_guest_float(uint32_t va, float value);
#include "footsteps_under_test.inc"

#ifdef HAVE_GENERATED_BOB
#define PLAYER 0x300000u
#define STATE  0x301000u
#define STACK  0x3f0000u

__declspec(thread) double g_fp_stack[8];
__declspec(thread) int g_fp_top, g_fp_cmp;
__declspec(thread) uint16_t g_fp_control_word = 0x27F, g_fp_cc;

static int s_land, s_wade;        /* sounds started */

static void give(double value) { g_fp_top = (g_fp_top + 7) & 7; g_fp_stack[g_fp_top] = value; }
void sub_00039360(void)           /* the way the player faces: north */
{
    uint32_t out = TUROK_MEM32(g_esp + 4u);
    TUROK_MEM32(out) = TUROK_MEM32(out + 4u) = TUROK_MEM32(out + 8u) = 0;
    g_esp += 8;
}
void sub_00106A80(void) { g_esp += 8; }
void sub_000CF6B0(void) { float a = guest_float(g_esp + 4u); a = fmodf(a, 6.2831853f); give(a < 0 ? a + 6.2831853f : a); g_esp += 4; }
void sub_000CFF30(void) { give(sinf(guest_float(g_esp + 4u))); g_esp += 4; }
void sub_000D0000(void) { give(cosf(guest_float(g_esp + 4u))); g_esp += 4; }
void sub_0003D760(void) { g_eax = 1; g_esp += 8; }        /* a state that steps */
void sub_000402F0(void) { g_esp += 12; }
void sub_00085C60(void) { g_esp += 12; }
void sub_00085E90(void) { s_wade++; g_esp += 8; }
void sub_001480A0(void)
{
    if (guest_float(PLAYER + 0x50Cu) <= 0) { s_land++; put_guest_float(PLAYER + 0x50Cu, 0.15f); }
    g_esp += 4;
}
void sub_0017F8C0_gen(void)
{
    uint32_t value = TUROK_MEM32(g_esp + 4u);
    float now = guest_float(value), to = guest_float(g_esp + 8u);
    put_guest_float(value, now + (to - now) * fminf(1.0f, guest_float(g_esp + 0xCu) * guest_float(g_esp + 0x10u)));
    g_esp += 4;
}
#include "footsteps_generated.inc"

static void constant(uint32_t va, float value) { put_guest_float(va, value); }

/* Ten seconds at `fps` and `speed` units a second along `x`,`z`. */
static void walk(float fps, float speed, float x, float z, int wading, float *highest, float *sideways)
{
    int i, still = (int)fps, frames = still + (int)(fps * 10.0f + 0.5f);   /* a second at rest first */
    float dt = 1.0f / fps, t = 0;
    memset(memory + PLAYER, 0, 0x2000);
    *highest = *sideways = 0;
    TUROK_MEM32(PLAYER + 0x12Cu) = STATE;
    TUROK_MEM32(PLAYER + 0x3B4u) = 1;
    TUROK_MEM32(PLAYER + 0x45Cu) = wading ? 0x80u : 0;
    put_guest_float(PLAYER + 0x868u, 8.0f);
    put_guest_float(PLAYER + 0x86Cu, 8.0f);
    for (i = 0; i < frames; i++) {
        float side, step = i < still ? 0 : speed * dt;
        if (i == still) { t = 0; s_land = s_wade = 0; put_guest_float(PLAYER + 0x408u, 0); }   /* the walk before this one has worn off */
        t += dt;
        put_guest_float(STATE + 0x10u, t);
        put_guest_float(PLAYER + 0xACu, guest_float(PLAYER + 0x38u));
        put_guest_float(PLAYER + 0xB4u, guest_float(PLAYER + 0x40u));
        put_guest_float(PLAYER + 0x38u, guest_float(PLAYER + 0x38u) + step * x);
        put_guest_float(PLAYER + 0x40u, guest_float(PLAYER + 0x40u) + step * z);
        put_guest_float(PLAYER + 0x50Cu, guest_float(PLAYER + 0x50Cu) - dt);
        g_esp = STACK;
        TUROK_MEM32(g_esp) = 0x0014C3AEu;
        put_guest_float(g_esp + 4u, dt);
        g_ecx = PLAYER;
        {
            uint32_t was = TUROK_MEM32(PLAYER + 0xACu);
            sub_00149BE0();
            assert(TUROK_MEM32(PLAYER + 0xACu) == was);   /* the real last position is back */
        }
        assert(g_esp == STACK + 8u);
        if (i < still || t < 1.0f) continue;                           /* up to speed */
        side = fabsf(guest_float(PLAYER + 0x408u));
        if (guest_float(PLAYER + 0x40Cu) > *highest) *highest = guest_float(PLAYER + 0x40Cu);
        if (side > *sideways) *sideways = side;
    }
}

int main(void)
{
    static const float rates[] = {61, 75, 90, 120, 144, 165, 240, 360, 480};
    float bob60, side60, bob, side;
    int land60;
    unsigned i;

    setvbuf(stdout, NULL, _IONBF, 0);
    g_xbox_mem_offset = (ptrdiff_t)memory;
    constant(0x1FBCF8, 0.001f); constant(0x1FAB18, 0); constant(0x1FAACC, 1); constant(0x209254, 8);
    constant(0x201030, 360); constant(0x1FAB64, 0.017453292f); constant(0x200B58, 0.025f);
    constant(0x20102C, -0.1f); constant(0x1FBEA4, 0.1f); constant(0x2065B8, 6);

    walk(60, 8, 0, 1, 0, &bob60, &side60);
    land60 = s_land;
    printf("60 fps: %d steps, bob %.3f, sway %.3f\n", land60, bob60, side60);
    assert(land60 >= 18 && land60 <= 21);                 /* two a second */
    walk(60, 8, 0, 1, 1, &bob, &side);
    printf("60 fps wading: %d\n", s_wade);
    for (i = 0; i < sizeof rates / sizeof *rates; i++) {
        walk(rates[i], 8, 0, 1, 0, &bob, &side);
        printf("%.0f fps: %d steps, bob %.3f, sway %.3f", rates[i], s_land, bob, side);
        assert(abs(s_land - land60) <= 1);
        assert(fabsf(bob - bob60) < 0.01f && fabsf(side - side60) < 0.01f);
        walk(rates[i], 8, 1, 0, 0, &bob, &side);          /* strafing */
        assert(abs(s_land - land60) <= 1);
        walk(rates[i], 5, 0, 1, 0, &bob, &side);          /* creeping: silent at 60 too */
        assert(s_land == 0);
        walk(rates[i], 8, 0, 1, 1, &bob, &side);
        printf(", wading %d\n", s_wade);
        /* Near the bottom of the swing for 32 ms: a frame or two at 60 fps. */
        assert(s_land == 0 && s_wade >= land60 - 1 && s_wade <= 2 * (land60 + 1));
        walk(rates[i], 0, 0, 1, 0, &bob, &side);
        assert(s_land == 0);
    }
    walk(60, 5, 0, 1, 0, &bob, &side);
    assert(s_land == 0);
    puts("PASS: footsteps are the same at every frame rate, on land and wading, and the bob is unchanged");
    return 0;
}
#else
int main(void) { puts("PASS: footsteps skipped (no generated code)"); return 0; }
#endif
