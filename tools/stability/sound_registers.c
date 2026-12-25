/* The sound chip's registers without faults: the native volume and pitch
 * updates against the game's own, by every register access and call they make. */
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
__declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
typedef struct MCPXAPUState MCPXAPUState;
static int s_apu;
MCPXAPUState *g_apu_state = (MCPXAPUState *)&s_apu;

#include "sound_registers_under_test.inc"

/* What was done, in order: a tag and up to five values. */
static uint32_t s_log[2][512][6];
static unsigned s_logged, s_free;
static int s_side;
static void note(uint32_t tag, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    uint32_t *entry = s_log[s_side][s_logged++];
    assert(s_logged < 512);
    entry[0] = tag; entry[1] = a; entry[2] = b; entry[3] = c; entry[4] = d; entry[5] = e;
}
uint64_t mcpx_apu_mmio_read(MCPXAPUState *d, uint64_t addr, unsigned int size)
{
    assert(d == g_apu_state && size == 4);
    note('r', (uint32_t)addr, 0, 0, 0, 0);
    s_free += 7;                             /* the queue empties as it is asked */
    return s_free;
}
void mcpx_apu_mmio_write(MCPXAPUState *d, uint64_t addr, uint64_t val, unsigned int size)
{
    assert(d == g_apu_state && size == 4);
    note('w', (uint32_t)addr, (uint32_t)val, 0, 0, 0);
}

#ifdef HAVE_GENERATED_SOUND_REGISTERS
#define SELF   0x300000u
#define VOICES 0x310000u
#define STACK  0x3f0000u
#define APU_READ(at) ((uint32_t)mcpx_apu_mmio_read(g_apu_state, (uint32_t)(at) - 0xFE800000u, 4))
#define APU_WRITE(at, value) mcpx_apu_mmio_write(g_apu_state, (uint32_t)(at) - 0xFE800000u, (value), 4)

__declspec(thread) double g_fp_stack[8];
__declspec(thread) int g_fp_top, g_fp_cmp;
__declspec(thread) uint16_t g_fp_control_word = 0x27F, g_fp_cc;

static void called(uint32_t tag, uint32_t argument)
{
    note(tag, g_ecx, g_esp, TUROK_MEM32(g_esp), g_ebp ^ g_seh_ebp ^ g_esi ^ g_edi, argument);
    note(tag, g_ebp, g_seh_ebp, g_esi, g_edi, g_ebx);
    g_eax = 0xAAAA0000u + tag; g_ecx = 0xCCCC0000u + tag; g_edx = 0xDDDD0000u + tag;
}
void sub_001B1FFE(void) { called(1, TUROK_MEM32(g_ecx + 4u)); g_esp += 4; }
void sub_001B2031(void) { called(2, TUROK_MEM32(g_ecx + 4u)); g_esp += 4; }
void sub_001B31CE(void)
{
    uint32_t out = TUROK_MEM32(g_esp + 4u), i;
    called(3, out);
    for (i = 0; i < 9; i++) TUROK_MEM32(out + i * 4u) = 0x1000u + i;
    g_esp += 8;
}
void sub_001B2E38(void) { called(4, TUROK_MEM32(g_esp + 4u)); g_esp += 8; }
#include "sound_registers_generated.inc"

static void run(void (*update)(void), int side, unsigned flags, unsigned voices, unsigned state, uint32_t out[9])
{
    unsigned i;
    memset(memory + SELF, 0, 0x100);
    memset(memory + STACK - 0x100, 0x55, 0x200);
    TUROK_MEM8(SELF + 0x12u) = (uint8_t)flags;
    TUROK_MEM8(SELF + 0x64u) = (uint8_t)voices;
    for (i = 0; i < 3; i++) TUROK_MEM16(SELF + 0xCu + i * 2u) = (uint16_t)(5 + 40 * i);
    TUROK_MEM32(0x1CBE08u) = VOICES;
    for (i = 0; i < 256; i++) {
        TUROK_MEM32(VOICES + i * 0x80u + 0x54u) = state;
        TUROK_MEM32(VOICES + i * 0x80u + 0x58u) = 0xAB000000u + i * 0x101u;
    }
    s_side = side; s_logged = 0; s_free = 0;
    g_eax = 1; g_ecx = SELF; g_edx = 2; g_ebx = 3; g_esi = 4; g_edi = 5; g_ebp = 6; g_seh_ebp = 7; g_esp = STACK;
    update();
    out[0] = g_eax; out[1] = g_ecx; out[2] = g_edx; out[3] = g_ebx; out[4] = g_esi; out[5] = g_edi;
    out[6] = g_ebp; out[7] = g_seh_ebp; out[8] = g_esp;
}

static void compare(const char *name, void (*native)(void), void (*original)(void))
{
    unsigned flags, voices, state, writes = 0, i;
    for (flags = 0; flags < 4; flags++)
        for (voices = 1; voices <= 3; voices++)
            for (state = 0; state < 2; state++) {
                uint32_t a[9], b[9];
                unsigned logged;
                memset(s_log, 0, sizeof s_log);
                run(original, 0, flags, voices, state << 20, a);
                logged = s_logged;
                run(native, 1, flags, voices, state << 20, b);
                assert(logged == s_logged);
                assert(!memcmp(s_log[0], s_log[1], sizeof s_log[0]));
                assert(!memcmp(a, b, sizeof a));
                assert(b[8] == STACK + 4u && b[4] == 4 && b[5] == 5);
                for (i = 0; i < logged; i++) writes += s_log[1][i][0] == 'w';
            }
    assert(writes);
    printf("PASS: %s, %u register writes as the original's\n", name, writes);
}
#endif

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)memory;
#ifdef HAVE_GENERATED_SOUND_REGISTERS
    compare("voice volumes", sub_001B3F21, sub_001B3F21_gen);
    compare("voice pitch", sub_001B3BCA, sub_001B3BCA_gen);
#else
    puts("SKIP: the sound registers' comparison needs the generated code");
#endif
    return 0;
}
