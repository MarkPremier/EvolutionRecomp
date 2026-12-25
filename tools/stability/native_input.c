/* Controllers without the USB bus: the title's seven XAPI input calls,
 * answered from the host's pads: values, stack and memory. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static unsigned char memory[8u << 20];
ptrdiff_t g_xbox_mem_offset;
#define TUROK_MEM32(va) (*(volatile uint32_t *)((uintptr_t)(va) + g_xbox_mem_offset))
#define TUROK_MEM16(va) (*(volatile uint16_t *)((uintptr_t)(va) + g_xbox_mem_offset))
#define TUROK_MEM8(va) (*(volatile uint8_t *)((uintptr_t)(va) + g_xbox_mem_offset))
uint32_t g_eax, g_esp;

#include "native_input_under_test.inc"

static uint32_t s_there, s_packet, s_rumble[4];
static int s_started, s_generated;
static uint8_t s_state[18];
void xbox_NativePadsStart(int count) { s_started = count; s_there = (1u << count) - 1u; }
uint32_t xbox_NativePadsConnected(void) { return s_there; }
int xbox_NativePadState(int pad, uint32_t *packet, uint8_t state[18])
{
    if (pad < 0 || pad > 3 || !(s_there >> pad & 1u)) return 0;
    *packet = s_packet;
    memcpy(state, s_state, 18);
    return 1;
}
void xbox_NativePadRumble(int pad, uint16_t left, uint16_t right)
{
    if (pad >= 0 && pad < 4) s_rumble[pad] = (uint32_t)left << 16 | right;
}
#define GENERATED(name) void name(void) { s_generated++; }
GENERATED(sub_001F40F6_gen) GENERATED(sub_001F40FB_gen) GENERATED(sub_001F411D_gen) GENERATED(sub_001F3FCD_gen)
GENERATED(sub_001F4023_gen) GENERATED(sub_001F402F_gen) GENERATED(sub_001F409E_gen)

#define STACK 0x300000u
#define OUT   0x310000u
#define PADS  0x1F3254u

/* As the title calls it: the return address, then the arguments. */
static uint32_t call(void (*function)(void), int count, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t arguments[4] = {a, b, c, d};
    int i;
    g_esp = STACK;
    for (i = count - 1; i >= 0; i--) { g_esp -= 4; TUROK_MEM32(g_esp) = arguments[i]; }
    g_esp -= 4; TUROK_MEM32(g_esp) = 0xBEEF;
    g_eax = 0xDEAD;
    function();
    assert(g_esp == STACK);                    /* each takes its own arguments off */
    return g_eax;
}

int main(void)
{
    uint32_t pad[4], i;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;

    call(sub_001F40F6, 2, 2, OUT, 0, 0);
    assert(s_started == 4);
    assert(call(sub_001F40FB, 1, PADS, 0, 0, 0) == 0xF);
    assert(call(sub_001F40FB, 1, 0x1F31D8, 0, 0, 0) == 0);          /* no memory units */
    assert(call(sub_001F411D, 3, PADS, OUT, OUT + 4, 0) == 0);      /* seen already */
    for (i = 0; i < 4; i++) assert((pad[i] = call(sub_001F3FCD, 4, PADS, i, 0, 0)) != 0);
    assert(pad[0] != pad[1] && pad[2] != pad[3]);
    assert(call(sub_001F3FCD, 4, PADS, 4, 0, 0) == 0 && call(sub_001F3FCD, 4, 0x1F31D8, 0, 0, 0) == 0);

    s_packet = 77;
    for (i = 0; i < 18; i++) s_state[i] = (uint8_t)(0x40 + i);
    memset(memory + OUT, 0xCC, 32);
    assert(call(sub_001F402F, 2, pad[2], OUT, 0, 0) == 0);
    assert(TUROK_MEM32(OUT) == 77 && !memcmp(memory + OUT + 4, s_state, 18) && TUROK_MEM8(OUT + 22) == 0xCC);

    TUROK_MEM32(OUT) = 0x3E5;
    TUROK_MEM16(OUT + 0x42) = 0x1234;
    TUROK_MEM16(OUT + 0x44) = 0xABCD;
    assert(call(sub_001F409E, 2, pad[1], OUT, 0, 0) == 0);
    assert(s_rumble[1] == 0x1234ABCDu && TUROK_MEM32(OUT) == 0);
    call(sub_001F4023, 1, pad[1], 0, 0, 0);
    assert(!s_rumble[1]);                                           /* no motor left running */

    s_there = 0x9;                                                  /* two unplugged, then one back */
    assert(call(sub_001F411D, 3, PADS, OUT, OUT + 4, 0) == 1 && !TUROK_MEM32(OUT) && TUROK_MEM32(OUT + 4) == 6);
    assert(call(sub_001F402F, 2, pad[1], OUT, 0, 0) == 0x48F && call(sub_001F409E, 2, pad[1], OUT, 0, 0) == 0x48F);
    s_there = 0xB;
    assert(call(sub_001F411D, 3, PADS, OUT, OUT + 4, 0) == 1 && TUROK_MEM32(OUT) == 2 && !TUROK_MEM32(OUT + 4));
    assert(!s_generated);
    puts("PASS: native controllers: found, opened, read, rumbled, unplugged and closed as the title expects");
    return 0;
}
