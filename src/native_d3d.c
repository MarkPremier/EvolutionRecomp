/*
 * The game's Direct3D 8 library, natively.
 *
 * Turok Evolution has Microsoft's Xbox Direct3D library linked into it. That
 * library's work is to turn Direct3D calls into the graphics chip's commands.
 * Here its functions are native code that hand the same state and draws
 * straight to the host's render thread (gpu_queue.h): no command stream, no
 * chip behind it.
 *
 * The device object, the render state arrays and the resources stay where the
 * game has them, as the game reads and writes several of them itself (its
 * render state macros set the arrays and the dirty flags directly).
 *
 * RECOMP_NATIVE_GPU=compare runs both: each function here first, with what it
 * writes to the game's memory taken back again, then the library's own code.
 * What the two wrote is compared here, and the state of every draw, clear and
 * present in the toolkit (gpu_queue_run.inl).
 */
#include <math.h>
#include <immintrin.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform/xbox_winnt.h"
#include "kernel/gpu_queue.h"
#include "kernel/state_save.h"
#include "video_settings.h"

#if defined(_MSC_VER)
#define THREAD_LOCAL __declspec(thread)
#else
#define THREAD_LOCAL __thread
#endif
#ifndef RECOMP_TLS
#define RECOMP_TLS THREAD_LOCAL
#endif

extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern ptrdiff_t g_xbox_mem_offset;

#define HOST(va)  ((uint8_t *)((uintptr_t)(uint32_t)(va) + g_xbox_mem_offset))
#define M32(va)   (*(volatile uint32_t *)HOST(va))
#define M8(va)    (*(volatile uint8_t *)HOST(va))

/* ── The library's data ─────────────────────────────────────── */

#define DEV         0x001A1F90u     /* the one device object */
#define DIRTY       0x001A1ADCu     /* what the next draw has to work out again */
#define TS(s, n)    (0x001A1AE0u + (uint32_t)(s) * 128u + (uint32_t)(n) * 4u)
#define RS(n)       (0x001A1CE0u + (uint32_t)(n) * 4u)
#define FIXED_VS    0x001A4D98u     /* the vertex shader object made from an FVF code */
/* The command channel's put and get registers were at a chip address (+0x40,
 * +0x44); without the chip, in the end of the command buffer, which only the
 * start-up writes to. */
#define CHANNEL     (dev(D_COMMANDS) + M32(0x001A4EF8u) - 0x80u)

enum {                              /* offsets in the device object */
    D_FLAGS = 0x08, D_STAGE_FORMAT = 0x0C, D_BASE_INDEX = 0x1C, D_ARRAYS_BASE = 0x20,
    D_COMMANDS = 0x24, D_WRITTEN = 0x2C, D_TIME = 0x30,
    D_STAGE_CONTROL = 0x360, D_PS = 0x370, D_PS_FINAL = 0x374, D_PS_ADJUST = 0x378, D_PS_MODES = 0x37C,
    D_VS = 0x380, D_VS_HANDLE = 0x384, D_VS_START = 0x388, D_LIGHTS_ON = 0x398, D_PS_CONSTANT = 0x4AC,
    D_W_NEAR = 0x504, D_W_FAR = 0x508, D_W_INVERSE = 0x50C, D_Z_SCALE = 0x510, D_TEXGEN_NORMALS = 0x514,
    D_SCALE_X = 0x518, D_SCALE_Y = 0x51C, D_SCALE_MIN = 0x520, D_LOD_BIAS = 0x524,
    D_BACK_SCALE_X = 0x528, D_BACK_SCALE_Y = 0x52C, D_CLIP_MATRIX = 0x530,
    D_UP_DWORDS = 0x778, D_UP_RUNS = 0x77C, D_UP_RUN_COUNT = 0x804,
    D_TRANSFORM = 0x810, D_VIEW = 0x810, D_PROJECTION = 0x850, D_TEXTURE_MATRIX = 0x890, D_WORLD = 0x990,
    D_VIEWPORT = 0xA90, D_OFFSET_X = 0xAA8, D_OFFSET_Y = 0xAAC, D_MATERIAL = 0xAB0, D_TEXTURE = 0xB38,
    D_CONSTANTS = 0xC58, D_PROGRAM = 0x1858, D_CONSTANT_MODE = 0x20D8, D_PRESENT_TIME = 0x2124,
    D_TARGET = 0x21B4, D_DEPTH = 0x21B8, D_BUFFER_COUNT = 0x21BC, D_BACK = 0x21C0, D_FRONT = 0x21C4,
    D_SCISSOR_RECTS = 0x2320, D_SCISSOR_COUNT = 0x23A0, D_SCISSOR_EXCLUSIVE = 0x23A4,
    D_CLIP_FIXED = 0x23A8, D_CLIP_PROGRAM = 0x23B0, D_CLIP_KEEP = 0x23B8,
    D_MINIPORT = 0x23C0, D_BLANK_CALLBACK = 0x2550, D_BLANK_EVENT = 0x2554, D_FLIPS = 0x257C,
    D_BLANKS = 0x2580, D_BLANK_MISSED = 0x2584, D_MOVIE_BLANK = 0x2BA8,
    D_PRESENTS = 0x2C10, D_STREAM = 0x2C30
};
enum {                              /* D_FLAGS */
    F_AFFINE = 0x2, F_RECORDING = 0x4, F_PURE = 0x10, F_SPECULAR = 0x40, F_FLIP_LATER = 0x100,
    F_OWN_VIEWPORT = 0x200, F_COPY_SWAP = 0x4000, F_MULTISAMPLE = 0x8000
};
enum { VS_TRANSFORMED = 0x2, VS_PROGRAM = 0x10 };   /* a vertex shader object's flags, +4 */
/* Resources: +0 references and type, +4 data, +8 lock, +12 format, +16 size. */

/* ── Compare: what native code writes, taken back and checked ── */

enum { MODE_OFF, MODE_LIVE, MODE_COMPARE };
static int s_mode;
static RECOMP_TLS int s_inside;     /* in the library's own code: its inner calls are its own */

typedef struct { uint32_t va, was, now; } Written;
static Written s_log[8192];
static uint32_t s_log_count;
static int s_logging;

static void put(uint32_t va, uint32_t value)
{
    if (s_logging) {
        if (s_log_count < sizeof s_log / sizeof *s_log) {
            Written *entry = &s_log[s_log_count++];
            entry->va = va; entry->was = M32(va); entry->now = value;
        }
    }
    M32(va) = value;
}

static void put8(uint32_t va, uint8_t value)
{
    uint32_t word = va & ~3u, shift = (va & 3u) * 8u;
    if (s_logging) put(word, (M32(word) & ~(255u << shift)) | ((uint32_t)value << shift));
    else M8(va) = value;
}

static float as_float(uint32_t bits) { float value; memcpy(&value, &bits, 4); return value; }
static uint32_t as_bits(float value) { uint32_t bits; memcpy(&bits, &value, 4); return bits; }
static float getf(uint32_t va) { return as_float(M32(va)); }
static void putf(uint32_t va, float value) { put(va, as_bits(value)); }
static uint32_t dev(uint32_t offset) { return M32(DEV + offset); }
static float devf(uint32_t offset) { return getf(DEV + offset); }
static void set_dev(uint32_t offset, uint32_t value) { put(DEV + offset, value); }
static uint32_t rs(uint32_t n) { return M32(RS(n)); }
static float rsf(uint32_t n) { return getf(RS(n)); }
static uint32_t ts(uint32_t stage, uint32_t n) { return M32(TS(stage, n)); }
static void dirty(uint32_t bits) { put(DIRTY, M32(DIRTY) | bits); }
static int truncated(double value) { return _mm_cvttss_si32(_mm_set_ss((float)value)); }

static void compare_written(const char *name)
{
    static struct { const char *name; uint32_t va, count; } seen[512];
    static uint32_t seen_count;
    uint32_t i, k;
    for (i = 0; i < s_log_count; i++) {
        const Written *entry = &s_log[i];
        float a, b, size;
        int last = 1;
        if (M32(entry->va) == entry->now) continue;
        for (k = i + 1; k < s_log_count; k++) if (s_log[k].va == entry->va) { last = 0; break; }
        if (!last) continue;
        a = as_float(entry->now);
        b = getf(entry->va);
        size = fabsf(a) > fabsf(b) ? fabsf(a) : fabsf(b);
        if (size > 1e-20f && size < 1e20f && fabsf(a - b) <= size * 1e-4f) continue;    /* rounding */
        for (k = 0; k < seen_count && (seen[k].va != entry->va || seen[k].name != name); k++) {}
        if (k == seen_count) {
            if (seen_count == 512) return;
            seen[seen_count].name = name;
            seen[seen_count++].va = entry->va;
        }
        if (seen[k].count++ < 4)
            fprintf(stderr, "[D3D-COMPARE] %s: %08X (device+%X) library %08X native %08X (%u)\n",
                    name, entry->va, entry->va - DEV, M32(entry->va), entry->now, seen[k].count);
    }
}

static void check_thread(const char *name)
{
    static DWORD first;
    static unsigned said;
    DWORD self = GetCurrentThreadId();
    if (!first) first = self;
    if (first != self && said++ < 16)
        fprintf(stderr, "[D3D-COMPARE] %s: called on another thread (%lu, not %lu)\n",
                name, (unsigned long)self, (unsigned long)first);
}

static void compare(const char *name, void (*native)(void), void (*library)(void))
{
    uint32_t i;
    check_thread(name);
    if (dev(D_FLAGS) & F_RECORDING) {      /* into the game's own buffer: nothing for the queue */
        library();
        return;
    }
    s_logging = 1;
    s_log_count = 0;
    native();
    xbox_GpuFlush();
    s_logging = 0;
    for (i = s_log_count; i-- > 0;) M32(s_log[i].va) = s_log[i].was;
    s_inside++;
    library();
    s_inside--;
    compare_written(name);
}

/* A library function: `library` is its own code. */
#define ARG(n) M32(g_esp + 4u + (n) * 4u)
#define D3D_NAMED(addr, library, args, call)                                     \
    extern void library(void);                                                   \
    static void native_##addr(void) { call; }                                    \
    void sub_##addr(void)                                                        \
    {                                                                            \
        if (s_mode == MODE_OFF || s_inside) { library(); return; }               \
        if (s_mode == MODE_LIVE) {                                               \
            if (dev(D_FLAGS) & F_RECORDING) { library(); return; }               \
            native_##addr();                                                     \
            g_eax = 0;                                                           \
            g_esp += 4u + (args) * 4u;                                           \
            return;                                                              \
        }                                                                        \
        compare("sub_" #addr, native_##addr, library);                           \
    }
#define D3D(addr, args, call) D3D_NAMED(addr, sub_##addr##_gen, args, call)
/* What only waits for the chip, or returns something: nothing to compare. */
#define D3D_LIVE(addr, args, value)                                              \
    extern void sub_##addr##_gen(void);                                          \
    void sub_##addr(void)                                                        \
    {                                                                            \
        if (s_mode != MODE_LIVE) { sub_##addr##_gen(); return; }                 \
        g_eax = (value);                                                         \
        g_esp += 4u + (args) * 4u;                                               \
    }
/* One recomp_manual.c has a lifted version of. */
#define D3D_LIFTED(addr, args, call) D3D_NAMED(addr, sub_##addr##_library, args, call)

/* ── Time: how far drawing has come ─────────────────────────── */

/* The library counts in steps of two: the device's time is the one its next
 * fence gets, and a resource's lock (+8) the time it was last used at, 0 for
 * never. The host's fences count from one. */
static uint32_t s_time_base;
static int s_no_chip;                   /* set before the library's start-up, for good */
static uint32_t s_since_fence;          /* draws */

static uint32_t reached_time(void) { return s_time_base + 2u * xbox_GpuDone(); }

static uint32_t fence(void)
{
    uint32_t time = dev(D_TIME);
    if (s_mode == MODE_LIVE) { xbox_GpuFence(); s_since_fence = 0; }
    set_dev(D_TIME, time + 2u);
    return time;
}

/* Now and then between draws, so that a wait for one of them is not one for
 * all that came after. */
static void drew(void)
{
    if (s_mode == MODE_LIVE && ++s_since_fence >= 32u) fence();
}

static int waits_for(uint32_t time) { return dev(D_TIME) - time < dev(D_TIME) - reached_time(); }

static uint32_t block(uint32_t time)
{
    if (s_mode != MODE_LIVE || !waits_for(time)) return 0;
    if (time == dev(D_TIME)) fence();
    xbox_GpuWait((time - s_time_base) / 2u);
    return 0;
}

/* BlockOnTime's caller in recomp_manual.c asks: 1 when the wait was done here. */
int native_d3d_block(uint32_t time)
{
    if (s_mode != MODE_LIVE) return s_no_chip;      /* the library's start-up: nothing is drawing */
    block(time);
    return 1;
}

/* RECOMP_NATIVE_GPU: unset or 1 native, 0 the library's own code with an
 * emulated chip behind it, compare both, each checked against the other. */
static int wanted_mode(void)
{
    const char *wanted = getenv("RECOMP_NATIVE_GPU");
    return !wanted ? MODE_LIVE : !strcmp(wanted, "compare") ? MODE_COMPARE : atoi(wanted) ? MODE_LIVE : MODE_OFF;
}

/* 1 when this run has no graphics chip (main.c asks before there is one). */
int native_d3d_without_chip(void)
{
    static int decided;
    if (!decided) {
        s_no_chip = wanted_mode() == MODE_LIVE;
        decided = 1;
    }
    return s_no_chip;
}

/* KickOff's caller there: 1 when there is no chip to tell. What the library
 * still writes (its start-up's commands) counts as read. */
int native_d3d_kick(void)
{
    uint32_t written;
    if (!s_no_chip) return 0;
    written = dev(0);
    M32(DEV + D_WRITTEN) = written;
    M32(CHANNEL + 0x40u) = M32(CHANNEL + 0x44u) = written & 0x0FFFFFFFu;
    if (s_mode == MODE_LIVE) xbox_GpuFlush();
    return 1;
}

static uint32_t parent_of(uint32_t resource)
{
    return (M32(resource) & 0x70000u) == 0x50000u ? M32(resource + 20u) : 0;
}

/* Set in the device (a target, a texture), so any draw may use it. */
static int device_has(uint32_t resource)
{
    uint32_t parent = parent_of(resource);
    return (M32(resource) & 0x780000u) || (parent && (M32(parent) & 0x780000u));
}

static uint32_t block_on(uint32_t resource)
{
    uint32_t parent = parent_of(resource), lock;
    if (device_has(resource)) return block(dev(D_TIME));
    lock = M32((parent ? parent : resource) + 8u);
    return lock ? block(lock) : 0;
}

static uint32_t is_busy(uint32_t resource)
{
    uint32_t parent = parent_of(resource), lock;
    if (device_has(resource)) return 1;
    if (parent) resource = parent;
    lock = M32(resource + 8u);
    if (lock && waits_for(lock)) return 1;
    put(resource + 8u, 0);
    return 0;
}

static uint32_t lock_vertices(uint32_t buffer, uint32_t flags)
{
    if (!(flags & 0xA0u)) block_on(buffer);
    return M32(buffer + 4u) | 0x80000000u;
}

/* ── Fields of the host's state that are not one plain word ─── */

#define AT(field, index) (offsetof(GpuState, field) + (size_t)(index) * sizeof(((GpuState *)0)->field[0]))
static void set_float(size_t offset, float value) { xbox_GpuSet32(offset, as_bits(value)); }

static size_t texture_at(uint32_t stage)
{
    return stage ? AT(extra_tex, stage - 1u) : offsetof(GpuState, tex);
}
#define TEX_SET(stage, field, value) xbox_GpuSet32(texture_at(stage) + offsetof(Texture, field), (uint32_t)(value))

static void unpack_color(uint32_t color, float out[4])
{
    out[0] = (float)((color >> 16) & 255u) / 255.0f;
    out[1] = (float)((color >> 8) & 255u) / 255.0f;
    out[2] = (float)(color & 255u) / 255.0f;
    out[3] = (float)(color >> 24) / 255.0f;
}

static void set_factor(uint32_t stage, uint32_t which, uint32_t color)
{
    float value[4];
    unpack_color(color, value);
    xbox_GpuPut(AT(combiners.factors, stage) + which * 16u, value, sizeof value);
}

static uint32_t s_attributes;       /* the vertex attributes with a constant value */
static void constant_attribute(uint32_t attribute, float x, float y, float z, float w)
{
    float value[4];
    value[0] = x; value[1] = y; value[2] = z; value[3] = w;
    xbox_GpuPut(AT(uniform_attr, attribute), value, sizeof value);
    if (!(s_attributes & (1u << attribute))) {
        s_attributes |= 1u << attribute;
        GPU_SET(uniform_valid, s_attributes);
    }
}

static void constants(uint32_t slot, const void *data, uint32_t vectors)
{
    xbox_GpuPut(AT(vp_constants, slot), data, (size_t)vectors * 16u);
}

static uint32_t linear_pitch(uint32_t pitch) { return pitch == 8192u ? 7680u : pitch; }

/* ── Matrices ───────────────────────────────────────────────── */

typedef struct { float m[4][4]; } Matrix;

static void load(Matrix *out, uint32_t va) { memcpy(out, HOST(va), sizeof *out); }

static void multiply(Matrix *out, const Matrix *a, const Matrix *b)
{
    int r, c;
    Matrix result;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            result.m[r][c] = a->m[r][0] * b->m[0][c] + a->m[r][1] * b->m[1][c] +
                             a->m[r][2] * b->m[2][c] + a->m[r][3] * b->m[3][c];
    *out = result;
}

/* Into the constants, which hold matrices by column. */
static void matrix_constants(uint32_t slot, const Matrix *matrix)
{
    float by_column[4][4];
    int r, c;
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) by_column[r][c] = matrix->m[c][r];
    constants(slot, by_column, 4);
}

/* The library's 1/sqrt: an estimate and one step of refinement. */
static float inverse_root(float x)
{
    int32_t bits = (int32_t)(0xBE800000u - as_bits(x)) >> 1;
    float y = as_float((uint32_t)bits);
    y = as_float(as_bits((1.47f - 0.47f * x * y * y) * y) & 0x7FFFFFFFu);
    return 0.5f * y * (3.0f - x * y * y);
}

static void normalize(float v[3])
{
    float scale = inverse_root(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    v[0] *= scale; v[1] *= scale; v[2] *= scale;
}

/* The upper three rows of the inverse, for normals. With normals normalized
 * afterwards the library leaves out the division by the determinant, but for
 * its sign. */
static void inverse_rows(float out[12], const Matrix *matrix, int divide)
{
    const float (*m)[4] = matrix->m;
    double c[4][4], s0, s1, s2, s3, s4, s5, c0, c1, c2, c3, c4, c5, determinant, scale;
    int i, k;
    s0 = (double)m[0][0] * m[1][1] - (double)m[1][0] * m[0][1];
    s1 = (double)m[0][0] * m[1][2] - (double)m[1][0] * m[0][2];
    s2 = (double)m[0][0] * m[1][3] - (double)m[1][0] * m[0][3];
    s3 = (double)m[0][1] * m[1][2] - (double)m[1][1] * m[0][2];
    s4 = (double)m[0][1] * m[1][3] - (double)m[1][1] * m[0][3];
    s5 = (double)m[0][2] * m[1][3] - (double)m[1][2] * m[0][3];
    c5 = (double)m[2][2] * m[3][3] - (double)m[3][2] * m[2][3];
    c4 = (double)m[2][1] * m[3][3] - (double)m[3][1] * m[2][3];
    c3 = (double)m[2][1] * m[3][2] - (double)m[3][1] * m[2][2];
    c2 = (double)m[2][0] * m[3][3] - (double)m[3][0] * m[2][3];
    c1 = (double)m[2][0] * m[3][2] - (double)m[3][0] * m[2][2];
    c0 = (double)m[2][0] * m[3][1] - (double)m[3][0] * m[2][1];
    determinant = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    c[0][0] =  m[1][1] * c5 - m[1][2] * c4 + m[1][3] * c3;
    c[0][1] = -m[0][1] * c5 + m[0][2] * c4 - m[0][3] * c3;
    c[0][2] =  m[3][1] * s5 - m[3][2] * s4 + m[3][3] * s3;
    c[0][3] = -m[2][1] * s5 + m[2][2] * s4 - m[2][3] * s3;
    c[1][0] = -m[1][0] * c5 + m[1][2] * c2 - m[1][3] * c1;
    c[1][1] =  m[0][0] * c5 - m[0][2] * c2 + m[0][3] * c1;
    c[1][2] = -m[3][0] * s5 + m[3][2] * s2 - m[3][3] * s1;
    c[1][3] =  m[2][0] * s5 - m[2][2] * s2 + m[2][3] * s1;
    c[2][0] =  m[1][0] * c4 - m[1][1] * c2 + m[1][3] * c0;
    c[2][1] = -m[0][0] * c4 + m[0][1] * c2 - m[0][3] * c0;
    c[2][2] =  m[3][0] * s4 - m[3][1] * s2 + m[3][3] * s0;
    c[2][3] = -m[2][0] * s4 + m[2][1] * s2 - m[2][3] * s0;
    scale = determinant == 0.0 ? 0.0 : divide ? 1.0 / determinant : determinant < 0.0 ? -1.0 : 1.0;
    for (i = 0; i < 3; i++) for (k = 0; k < 4; k++) out[i * 4 + k] = (float)(c[i][k] * scale);
}

/* ── Surfaces ───────────────────────────────────────────────── */

static uint32_t surface_width(uint32_t surface)
{
    uint32_t size = M32(surface + 16u);
    return size ? (size & 0xFFFu) + 1u : 1u << ((M32(surface + 12u) >> 20) & 15u);
}

static uint32_t surface_height(uint32_t surface)
{
    uint32_t size = M32(surface + 16u);
    return size ? ((size >> 12) & 0xFFFu) + 1u : 1u << ((M32(surface + 12u) >> 24) & 15u);
}

static uint32_t format_of(uint32_t resource) { return (M32(resource + 12u) >> 8) & 255u; }
/* Bits: 0 a swizzled format, 2-5 its bits per texel. */
static uint32_t format_traits(uint32_t format) { return M8(0x001A06C8u + format); }

static uint32_t surface_pitch(uint32_t surface)
{
    uint32_t width, format;
    if (M32(surface + 16u)) return ((M32(surface + 16u) >> 24) + 1u) * 64u;
    width = 1u << ((M32(surface + 12u) >> 20) & 15u);
    format = format_of(surface);
    if (format == 12u) return width * 2u;
    if (format == 14u || format == 15u) return width * 4u;
    return (format_traits(format) & 0x3Cu) * width >> 3;
}

/* The word that describes a colour and a depth surface together. */
static uint32_t target_format(uint32_t color, uint32_t depth)
{
    uint32_t format = format_of(color), word, texture = M32(color + 12u);
    int linear = 1;
    switch (format) {
    case 0x05: word = 3; linear = 0; break;     case 0x11: word = 3; break;
    case 0x06: word = 8; linear = 0; break;     case 0x12: word = 8; break;
    case 0x07: word = 4; linear = 0; break;     case 0x1E: word = 4; break;
    case 0x03: word = 1; linear = 0; break;     case 0x1C: word = 1; break;
    case 0x13: word = 9; break;                 case 0x17: word = 10; break;
    default:   word = 0; break;
    }
    word |= linear ? 0x100u : (((texture & 0xF00000u) | 0x2000u) >> 4) | (texture & 0xF000000u);
    if (depth) {
        uint32_t kind = format_of(depth);
        return word | (kind == 0x2Cu || kind == 0x2Du || kind == 0x30u || kind == 0x31u ? 0x10u : 0x20u);
    }
    return word | ((format_traits(format) & 0x3Cu) == 0x20u ? 0x20u : 0x10u);
}

extern void sub_00195BD0(void);
static void destroy(uint32_t resource)
{
    if (s_mode != MODE_LIVE) return;
    g_esp -= 8u;
    M32(g_esp + 4u) = resource;
    M32(g_esp) = 0;
    sub_00195BD0();
}

static void unuse(uint32_t resource)        /* one of the device's own references */
{
    uint32_t count = M32(resource) - 0x80000u;
    put(resource, count);
    if (!(count & 0x78FFFFu)) destroy(resource);
}

static void surface_use(uint32_t surface)
{
    uint32_t head = M32(surface);
    if (!(head & 0x780000u) && (head & 0x70000u) == 0x50000u && M32(surface + 20u))
        put(M32(surface + 20u), M32(M32(surface + 20u)) + 0x80000u);
    put(surface, M32(surface) + 0x80000u);
}

static void surface_unuse(uint32_t surface)
{
    uint32_t head = M32(surface);
    if ((head & 0x780000u) == 0x80000u) {
        if ((head & 0x70000u) == 0x50000u && M32(surface + 20u)) unuse(M32(surface + 20u));
        if (!(M32(surface) & 0xFFFFu)) { destroy(surface); return; }
    }
    put(surface, M32(surface) - 0x80000u);
}

static void in_use(uint32_t surface)        /* until the draws recorded so far are done */
{
    uint32_t owner = M32(surface + 20u) ? M32(surface + 20u) : surface;
    put(owner + 8u, dev(D_TIME));
}

/* ── Viewport ───────────────────────────────────────────────── */

static uint32_t vertex_flags(void) { return M32(dev(D_VS) + 4u); }
static int half_pixel(void) { return (dev(D_FLAGS) & F_MULTISAMPLE) && rs(152); }

/* The program that carries screen-space vertices through, and its constants. */
static void transformed_program(void)
{
    float value[8];
    double half;
    uint32_t program, count = 12;
    if (!(vertex_flags() & VS_TRANSFORMED)) return;
    if (!rs(93)) program = 0x001A0B60u;
    else if (dev(D_FLAGS) & F_AFFINE) { program = 0x001A0AB0u; count = 11; }
    else program = 0x001A09F0u;
    half = half_pixel() ? 0.5 : 0.0;
    value[0] = devf(D_SCALE_X);
    value[1] = devf(D_SCALE_Y);
    value[2] = devf(D_Z_SCALE);
    value[3] = rs(143) == 2u ? (float)((double)devf(D_Z_SCALE) * devf(D_W_INVERSE)) : 1.0f;
    value[4] = (float)(devf(D_OFFSET_X) - half);
    value[5] = (float)(devf(D_OFFSET_Y) - half);
    value[6] = value[7] = 0.0f;
    constants(0, value, 2);
    xbox_GpuProgram(0, (const uint32_t *)HOST(program), count);
}

static void viewport_state(void)
{
    double x = (double)dev(D_VIEWPORT) * devf(D_SCALE_X) + devf(D_OFFSET_X);
    double y = (double)dev(D_VIEWPORT + 4) * devf(D_SCALE_Y) + devf(D_OFFSET_Y);
    double near_z = devf(D_VIEWPORT + 16), far_z = devf(D_VIEWPORT + 20), z = devf(D_Z_SCALE);
    uint32_t keep = dev(D_CLIP_KEEP), clip;
    if (half_pixel()) { x -= 0.5; y -= 0.5; }
    if (vertex_flags() & (VS_TRANSFORMED | VS_PROGRAM)) {
        if (!(dev(D_FLAGS) & F_OWN_VIEWPORT)) {
            float w = (float)((double)dev(D_VIEWPORT + 8) * devf(D_SCALE_X) * 0.5);
            float h = (float)((double)dev(D_VIEWPORT + 12) * devf(D_SCALE_Y) * -0.5);
            float offset[4], scale[4];
            offset[0] = (float)(w + x); offset[1] = (float)(y - h);
            offset[2] = (float)(near_z * z); offset[3] = 0.0f;
            scale[0] = w; scale[1] = h; scale[2] = (float)((far_z - near_z) * z); scale[3] = 0.0f;
            GPU_PUT(viewport_offset, offset, 16);
            GPU_PUT(viewport_scale, scale, 16);
            constants(59, offset, 1);
            constants(58, scale, 1);
        }
        clip = D_CLIP_PROGRAM;
        if (!(keep & 2u)) {
            putf(DEV + clip, rs(143) == 2u ? (float)((double)devf(D_W_INVERSE) * devf(D_W_NEAR) * z) : 0.0f);
            putf(DEV + clip + 4u, (float)z);
        }
    } else {
        float offset[4];
        offset[0] = (float)x; offset[1] = (float)y; offset[2] = offset[3] = 0.0f;
        GPU_PUT(viewport_offset, offset, 16);
        constants(59, offset, 1);
        clip = D_CLIP_FIXED;
        if (!(keep & 1u)) {
            if (rs(143) == 2u) {
                putf(DEV + clip, (float)((double)devf(D_W_INVERSE) * devf(D_W_NEAR) * z));
                putf(DEV + clip + 4u, (float)z);
            } else {
                putf(DEV + clip, (float)(near_z * z));
                putf(DEV + clip + 4u, (float)(far_z * z));
            }
        }
    }
    GPU_SET(depth_clip_min, dev(clip));
    GPU_SET(depth_clip_max, dev(clip + 4u));
}

/* Projection and viewport in one matrix. */
static void clip_matrix(void)
{
    double w = (double)dev(D_VIEWPORT + 8) * devf(D_SCALE_X) * 0.5;
    double h = (double)dev(D_VIEWPORT + 12) * devf(D_SCALE_Y) * -0.5;
    double z = devf(D_Z_SCALE), near_z = devf(D_VIEWPORT + 16), far_z = devf(D_VIEWPORT + 20);
    double scale = rs(143) == 2u ? devf(D_W_INVERSE) * z : 1.0;
    Matrix projection, viewport, result;
    int r, c;
    memset(&viewport, 0, sizeof viewport);
    viewport.m[0][0] = (float)(w * scale);
    viewport.m[1][1] = (float)(h * scale);
    viewport.m[2][2] = (float)((far_z - near_z) * z * scale);
    viewport.m[3][0] = (float)(w * scale);
    viewport.m[3][1] = (float)(-h * scale);
    viewport.m[3][2] = (float)(near_z * z * scale);
    viewport.m[3][3] = (float)scale;
    load(&projection, DEV + D_PROJECTION);
    multiply(&result, &projection, &viewport);
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++)
        putf(DEV + D_CLIP_MATRIX + (uint32_t)(r * 16 + c * 4), result.m[r][c]);
    dirty(0x200u);
}

static void depth_control(void)
{
    uint32_t value = rs(160) ? 0x10100001u : 0x100001u, depth = dev(D_DEPTH);
    if (rs(143) == 2u) value |= 0x10000u;
    if (depth) {
        uint32_t format = format_of(depth);
        if (format == 0x2Bu || format == 0x2Du || format == 0x2Fu || format == 0x31u) value |= 0x1000u;
    }
    GPU_SET(control0, value);
}

static void scissors(uint32_t count, uint32_t exclusive, uint32_t rects)
{
    double sx = devf(D_SCALE_X), sy = devf(D_SCALE_Y);
    int32_t own[4];
    uint32_t i, k;
    if (!count) {
        own[0] = (int32_t)dev(D_VIEWPORT);
        own[1] = (int32_t)dev(D_VIEWPORT + 4);
        own[2] = own[0] + (int32_t)dev(D_VIEWPORT + 8);
        own[3] = own[1] + (int32_t)dev(D_VIEWPORT + 12);
    }
    GPU_SET(window_clip_type, exclusive & 1u);
    GPU_SET(window_clip_valid, 1);
    for (i = 0; i < (count ? count : 1u); i++) {
        int32_t rect[4];
        if (count) memcpy(rect, HOST(rects + i * 16u), 16);
        else memcpy(rect, own, 16);
        if (i < 8) {
            uint32_t left = (uint32_t)truncated((float)(rect[0] * sx) + 0.5), right = (uint32_t)truncated(rect[2] * sx + 0.5);
            uint32_t top = (uint32_t)truncated((float)(rect[1] * sy) + 0.5), bottom = (uint32_t)truncated(rect[3] * sy + 0.5);
            xbox_GpuSet32(AT(window_clip_horizontal, i), ((right - 1u) << 16) | left);
            xbox_GpuSet32(AT(window_clip_vertical, i), ((bottom - 1u) << 16) | top);
        }
        for (k = 0; k < 4; k++) set_dev(D_SCISSOR_RECTS + i * 16u + k * 4u, (uint32_t)rect[k]);
    }
    set_dev(D_SCISSOR_COUNT, count ? count : 1u);
    set_dev(D_SCISSOR_EXCLUSIVE, exclusive);
}

static void set_viewport(uint32_t viewport)
{
    uint32_t target = dev(D_TARGET), surface = target == dev(D_BACK) ? dev(D_FRONT) : target;
    uint32_t x = M32(viewport), y = M32(viewport + 4u);
    uint32_t right = x + M32(viewport + 8u), bottom = y + M32(viewport + 12u);
    uint32_t width = surface_width(surface), height = surface_height(surface);
    uint32_t near_z = M32(viewport + 16u), far_z = M32(viewport + 20u);
    if (right >= width) right = width;
    if (bottom >= height) bottom = height;
    set_dev(D_VIEWPORT, x);
    set_dev(D_VIEWPORT + 4, y);
    set_dev(D_VIEWPORT + 8, right - x);
    set_dev(D_VIEWPORT + 12, bottom - y);
    set_dev(D_VIEWPORT + 16, near_z);
    set_dev(D_VIEWPORT + 20, far_z);
    clip_matrix();
    scissors(0, 0, 0);
    viewport_state();
    dirty(0x100u);
}

/* ── Render states ──────────────────────────────────────────── */

static uint32_t s_depth_bias;       /* polygon offset for points, lines, triangles */

/* The states that are one word of the chip's own, by its method. */
static void plain_state(uint32_t method, uint32_t value)
{
    uint32_t i;
    switch (method) {
    case 0x01FC: xbox_GpuMarker(value); return;
    case 0x0260: case 0x0264: case 0x0268: case 0x026C: case 0x0270: case 0x0274: case 0x0278: case 0x027C:
        xbox_GpuSet32(AT(combiners.alpha_input, (method - 0x0260u) >> 2), value); return;
    case 0x0288: case 0x028C: xbox_GpuSet32(AT(combiners.final_input, (method - 0x0288u) >> 2), value); return;
    case 0x0300: GPU_SET(alpha_enable, value); return;
    case 0x0304: GPU_SET(blend_enable, value); return;
    case 0x0310: GPU_SET(dither_enable, value); return;
    case 0x0330: case 0x0334: case 0x0338:
        i = 1u << ((method - 0x0330u) >> 2);
        s_depth_bias = value ? s_depth_bias | i : s_depth_bias & ~i;
        GPU_SET(polygon_offset_enable, s_depth_bias);
        return;
    case 0x033C: GPU_SET(alpha_func, value); return;
    case 0x0340: GPU_SET(alpha_ref, value & 255u); return;
    case 0x0344: GPU_SET(blend_sfactor, value); return;
    case 0x0348: GPU_SET(blend_dfactor, value); return;
    case 0x034C: GPU_SET(blend_constant, value); return;
    case 0x0350: GPU_SET(blend_equation, value); return;
    case 0x0354: GPU_SET(depth_func, value); return;
    case 0x0358: GPU_SET(color_mask, value); return;
    case 0x035C: GPU_SET(depth_mask, value); return;
    case 0x0360: GPU_SET(stencil_write_mask, value & 255u); return;
    case 0x0364: GPU_SET(stencil_func, value); return;
    case 0x0368: GPU_SET(stencil_ref, value & 255u); return;
    case 0x036C: GPU_SET(stencil_read_mask, value & 255u); return;
    case 0x0374: GPU_SET(stencil_depth_fail, value); return;
    case 0x0378: GPU_SET(stencil_pass, value); return;
    case 0x037C: GPU_SET(shade_mode, value); return;
    case 0x0384: GPU_SET(polygon_offset_scale, value); return;
    case 0x0388: GPU_SET(polygon_offset_bias, value); return;
    case 0x09F8: GPU_SET(swath_width, value); return;
    case 0x147C: GPU_SET(stipple_enable, value); return;
    case 0x17F8: GPU_SET(shader_clip_mode, value); return;
    case 0x1D78: GPU_SET(zmin_max_control, value); return;
    case 0x1D90: GPU_SET(clear_color, value); return;
    case 0x1E20: case 0x1E24: set_factor(8, (method - 0x1E20u) >> 2, value); return;
    case 0x1E60: GPU_SET(combiners.control, value); GPU_SET(combiner_control, value); return;
    case 0x1E74: GPU_SET(shader_dot_mapping, value); return;
    case 0x1E78: GPU_SET(shader_other_stage_input, value); return;
    default: break;
    }
    if (method >= 0x0A60u && method < 0x0AA0u) {
        i = (method - 0x0A60u) >> 2;
        set_factor(i & 7u, i >> 3, value);
    }
    else if (method >= 0x0AA0u && method < 0x0AC0u) xbox_GpuSet32(AT(combiners.alpha_output, (method - 0x0AA0u) >> 2), value);
    else if (method >= 0x0AC0u && method < 0x0AE0u) xbox_GpuSet32(AT(combiners.rgb_input, (method - 0x0AC0u) >> 2), value);
    else if (method >= 0x1E40u && method < 0x1E60u) xbox_GpuSet32(AT(combiners.rgb_output, (method - 0x1E40u) >> 2), value);
    else {
        static unsigned said;
        if (said++ < 16) fprintf(stderr, "[D3D] state %04X = %08X has no native meaning\n", method, value);
    }
}

static void skinning(uint32_t value) { dirty(0x200u); GPU_SET(skin_mode, value); put(RS(137), value); }

static void fog_color(uint32_t value)
{
    float color[4];
    unpack_color(value, color);
    GPU_PUT(combiners.fog_color, color, 16);
    put(RS(138), value);
}

static void fill_mode(uint32_t front, uint32_t back)
{
    GPU_SET(polygon_front, front);
    GPU_SET(polygon_back, rs(141) ? back : front);
}
static void front_fill(uint32_t value) { fill_mode(value, rs(140)); put(RS(139), value); }
static void back_fill(uint32_t value) { put(RS(140), value); fill_mode(rs(139), value); }
static void two_sided(uint32_t value) { dirty(0x1000u); put(RS(141), value); fill_mode(rs(139), rs(140)); }
static void normalize_normals(uint32_t value) { GPU_SET(normalization_enable, value); dirty(0x200u); put(RS(142), value); }

static void depth_enable(uint32_t value)
{
    uint32_t was = rs(143);
    GPU_SET(depth_enable, value && dev(D_DEPTH));
    GPU_SET(zmin_max_control, rs(82));
    put(RS(143), value);
    if (was == 2u || value == 2u) {
        clip_matrix();
        transformed_program();
        depth_control();
        viewport_state();
    }
}

static void stencil_enable(uint32_t value)
{
    GPU_SET(stencil_enable, value && dev(D_DEPTH));
    put(RS(144), value);
}
static void stencil_fail(uint32_t value) { GPU_SET(stencil_fail, value); put(RS(145), value); }

static void cull_mode(uint32_t value)
{
    GPU_SET(cull_enable, value != 0);
    if (value) GPU_SET(cull_face, 0x404u + (value != rs(146)));
    put(RS(147), value);
}
static void front_face(uint32_t value) { GPU_SET(front_face, value); put(RS(146), value); cull_mode(rs(147)); }

static void texture_factor(uint32_t value)
{
    uint32_t i;
    if (!dev(D_PS)) for (i = 0; i < 16; i++) set_factor(i & 7u, i >> 3, value);
    put(RS(148), value);
}

static void shadow_function(uint32_t value) { GPU_SET(shadow_func, value - 0x200u); put(RS(156), value); }

static void line_width(uint32_t value) { put(RS(157), value); }     /* lines are one pixel wide here */

/* What the settings of multisampling change of the picture is the half pixel. */
static void multisample_enable(uint32_t value)
{
    put(RS(152), value);
    transformed_program();
    viewport_state();
}

static void dither(uint32_t value)
{
    uint32_t on = (format_traits(format_of(dev(D_TARGET))) & 0x3Cu) == 0x20u ? 0u : value;
    if (on != (dev(D_FLAGS) & 1u)) set_dev(D_FLAGS, dev(D_FLAGS) ^ 1u);
    put(RS(159), value);
}

D3D_LIFTED(001924B0, 0, plain_state(g_ecx & 0x1FFCu, g_edx))
D3D(00192D20, 1, skinning(ARG(0)))
D3D(00192890, 1, fog_color(ARG(0)))
D3D_LIFTED(00192C00, 1, front_fill(ARG(0)))
D3D(00192C50, 1, back_fill(ARG(0)))
D3D(00192CB0, 1, two_sided(ARG(0)))
D3D(00192990, 1, normalize_normals(ARG(0)))
D3D(00193920, 1, depth_enable(ARG(0)))
D3D(001939B0, 1, stencil_enable(ARG(0)))
D3D(00193A40, 1, stencil_fail(ARG(0)))
D3D(00192950, 1, front_face(ARG(0)))
D3D(001928E0, 1, cull_mode(ARG(0)))
D3D(001929D0, 1, texture_factor(ARG(0)))
D3D(00192BA0, 1, put(RS(150), ARG(0)))                      /* logic operations: never used */
D3D(00192810, 1, put(RS(151), ARG(0)))                      /* smoothed edges */
D3D(00193CA0, 1, multisample_enable(ARG(0)))
D3D(00193D20, 1, put(RS(153), ARG(0)))
D3D(00192850, 1, shadow_function(ARG(0)))
D3D(00192A30, 1, line_width(ARG(0)))
D3D(00193D70, 1, put(RS(158), ARG(0)))
D3D(00192AA0, 1, dither(ARG(0)))
D3D(00193AB0, 1, put(RS(160), ARG(0)); depth_control())
D3D(00193AE0, 1, put(RS(161), ARG(0)))                      /* how the chip skips hidden pixels */
D3D(00193B50, 1, put(RS(162), ARG(0)))
D3D(00193BC0, 1, put(RS(163), ARG(0)))                      /* how it rounds and compresses */
D3D(00193BE0, 1, put(RS(164), ARG(0)))
D3D(00193C00, 1, put(RS(165), ARG(0)))

/* ── Render targets and clears ──────────────────────────────── */

static void present_now(void)
{
    xbox_GpuPresent();
}

static void set_target(uint32_t color, uint32_t depth, uint32_t viewport)
{
    uint32_t back = dev(D_BACK), front = dev(D_FRONT), samples, width, height, format, old, flags;
    uint32_t color_pitch, depth_pitch;
    float sx = 1.0f, sy = 1.0f, smallest;
    if (!color) color = dev(D_TARGET);
    color_pitch = surface_pitch(color);
    depth_pitch = depth ? surface_pitch(depth) : color_pitch;
    width = surface_width(color);
    height = surface_height(color);
    if (color == back) {
        uint32_t w, h;
        samples = rs(154);
        sx = devf(D_BACK_SCALE_X);
        sy = devf(D_BACK_SCALE_Y);
        w = (uint32_t)truncated((double)surface_width(front) * sx + 0.5);
        h = (uint32_t)truncated((double)surface_height(front) * sy + 0.5);
        if (w < width) width = w;
        if (h < height) height = h;
    } else samples = rs(155);
    format = target_format(color, depth);
    flags = dev(D_FLAGS) & ~(uint32_t)F_MULTISAMPLE;
    if (samples && !(format & 0x200u)) {
        flags |= F_MULTISAMPLE;
        sx *= 0.5f;
        width = (width + 1u) >> 1;
        if (samples == 2u) { sy *= 0.5f; height = (height + 1u) >> 1; format |= 0x2000u; }
        else format |= 0x1000u;
    }
    set_dev(D_FLAGS, flags);
    surface_use(color);
    if ((old = dev(D_TARGET)) != 0) { in_use(old); surface_unuse(old); }
    set_dev(D_TARGET, color);
    if ((old = dev(D_DEPTH)) != 0) { in_use(old); surface_unuse(old); }
    set_dev(D_DEPTH, depth);
    if (depth) {
        static const uint32_t largest[4] = {0x4B7FFFFFu, 0x7149F2CAu, 0x477FFF00u, 0x43FFF800u};
        surface_use(depth);
        set_dev(D_Z_SCALE, largest[(format_of(depth) - 0x2Au) & 3u]);
    }
    GPU_SET(pitch, linear_pitch(color_pitch & 0xFFFFu));
    GPU_SET(depth_pitch, depth_pitch & 0xFFFFu);
    GPU_SET(color_offset, M32(color + 4u));
    GPU_SET(depth_offset, depth ? M32(depth + 4u) : 0);
    GPU_SET(clip_x, 0);
    GPU_SET(clip_w, width);
    GPU_SET(clip_y, 0);
    GPU_SET(clip_h, height);
    depth_control();
    GPU_SET(depth_enable, rs(143) && depth);
    GPU_SET(stencil_enable, rs(144) && depth);
    if ((flags & F_FLIP_LATER) && color == back) {
        set_dev(D_FLAGS, flags & ~(uint32_t)F_FLIP_LATER);
        present_now();
    }
    GPU_SET(format, format);
    putf(DEV + D_SCALE_Y, sy);
    putf(DEV + D_SCALE_X, sx);
    smallest = sx < sy ? sx : sy;
    if (smallest != devf(D_SCALE_MIN)) {
        putf(DEV + D_SCALE_MIN, smallest);
        set_dev(D_LOD_BIAS, M32(0x001A0720u + 4u * (uint32_t)truncated(smallest + smallest + 0.5)));
        dirty(0x100u);
        line_width(rs(157));
    }
    transformed_program();
    set_viewport(viewport);
    dither(rs(159));
}

static uint32_t clear_depth_value(uint32_t format, float z)
{
    uint32_t bits[2];
    double wide;
    int value;
    switch ((format - 0x2Au) & 3u) {
    case 0:                                         /* 24 bits and stencil */
        value = truncated((double)z * 16777215.0);
        if (value > 0xFFFFFF) value = 0xFFFFFF;
        return value < 0 ? 0u : (uint32_t)value << 8;
    case 1:                                         /* 24-bit float and stencil */
        if (z == 0.0f) return 0;
        wide = z * 1e30;
        memcpy(bits, &wide, 8);
        return ((bits[1] + 0xF8000000u) & 0xFFFFFFF0u) << 4;
    case 2:                                         /* 16 bits */
        value = truncated((double)z * 65535.0);
        if (value > 0xFFFF) value = 0xFFFF;
        return value < 0 ? 0u : (uint32_t)value;
    default:                                        /* 16-bit float */
        if (z == 0.0f) return 0;
        wide = z * 511.9375;
        memcpy(bits, &wide, 8);
        return ((bits[1] >> 8) - 0x8000u) & 0xFFFFu;
    }
}

static void clear(uint32_t count, uint32_t rects, uint32_t flags, uint32_t color, float z, uint32_t stencil)
{
    uint32_t target = dev(D_TARGET), depth = dev(D_DEPTH), format = format_of(target), word = 0, value = 0, i;
    int32_t vx = (int32_t)dev(D_VIEWPORT), vy = (int32_t)dev(D_VIEWPORT + 4);
    int32_t vr = vx + (int32_t)dev(D_VIEWPORT + 8), vb = vy + (int32_t)dev(D_VIEWPORT + 12);
    double sx = devf(D_SCALE_X), sy = devf(D_SCALE_Y);
    int swizzled = format_traits(format) & 1u;
    if (swizzled) {
        word = target_format(target, depth);
        GPU_SET(format, (word & ~0x200u) | 0x100u);
    }
    if (flags & 0xF0u) {
        if (format == 0x03u || format == 0x1Cu)
            color = (((((color >> 3) & 0x1F0000u) | (color & 0xFC00u)) >> 2) | (color & 0xF8u)) >> 3;
        else if (format == 0x05u || format == 0x11u)
            color = (((((color >> 3) & 0x1F0000u) | (color & 0xF800u)) >> 3) | (color & 0xF8u)) >> 3;
    }
    if (!depth) flags &= ~3u;
    if (depth || flags) {
        if (depth && (flags & 1u)) value = clear_depth_value(format_of(depth), z);
        for (i = 0; i < (count ? count : 1u); i++) {
            int32_t rect[4];
            uint32_t left, top, right, bottom;
            if (count) memcpy(rect, HOST(rects + i * 16u), 16);
            else { rect[0] = vx; rect[1] = vy; rect[2] = vr; rect[3] = vb; }
            if (rect[0] < vx) rect[0] = vx;
            if (rect[1] < vy) rect[1] = vy;
            if (rect[2] > vr) rect[2] = vr;
            if (rect[3] > vb) rect[3] = vb;
            if (rect[0] >= rect[2] || rect[1] >= rect[3]) continue;
            left = (uint32_t)truncated(rect[0] * sx + 0.5);
            right = (uint32_t)truncated(rect[2] * sx + 0.5);
            top = (uint32_t)truncated(rect[1] * sy + 0.5);
            bottom = (uint32_t)truncated(rect[3] * sy + 0.5);
            GPU_SET(clear_rect_x, left & 0xFFFFu);
            GPU_SET(clear_rect_w, (right - 1u) & 0xFFFFu);
            GPU_SET(clear_rect_y, top & 0xFFFFu);
            GPU_SET(clear_rect_h, (bottom - 1u) & 0xFFFFu);
            GPU_SET(depth_clear, value | stencil);
            GPU_SET(clear_color, color);
            xbox_GpuClear(flags);
        }
    }
    if (swizzled) GPU_SET(format, word);
}

D3D(001933D0, 3, set_target(ARG(0), ARG(1), ARG(2)))
D3D(00194D40, 1, set_viewport(ARG(0)))
D3D(00195500, 3, scissors(ARG(0), ARG(1), ARG(2)))
D3D(001956A0, 2,
    putf(DEV + D_OFFSET_X, (float)(0.53125 + as_float(ARG(0))));
    putf(DEV + D_OFFSET_Y, (float)(0.53125 + as_float(ARG(1))));
    transformed_program();
    viewport_state())
D3D(001956F0, 6, clear(ARG(0), ARG(1), ARG(2), ARG(3), as_float(ARG(4)), ARG(5)))

/* ── Transforms ─────────────────────────────────────────────── */

static void set_transform(uint32_t which, uint32_t matrix)
{
    uint32_t i, flags;
    for (i = 0; i < 16; i++) set_dev(D_TRANSFORM + which * 64u + i * 4u, M32(matrix + i * 4u));
    dirty(M32(0x001A0948u + which * 4u));
    if (which == 1u) {
        double zz = getf(matrix + 0x28u), zw = getf(matrix + 0x2Cu);
        double tz = getf(matrix + 0x38u), tw = getf(matrix + 0x3Cu);
        float near_w = 0.0f, far_w = 1.0f;
        if (zz != zw && zz != 0.0) {
            near_w = (float)(tw - tz / zz * zw);
            far_w = (float)((tw - tz) / (zz - zw) * zw + tw);
        }
        putf(DEV + D_W_NEAR, near_w);
        putf(DEV + D_W_FAR, far_w);
        putf(DEV + D_W_INVERSE, (float)(1.0 / far_w));
        flags = dev(D_FLAGS) & ~(uint32_t)F_AFFINE;
        if (getf(matrix + 0x0Cu) == 0.0f && getf(matrix + 0x1Cu) == 0.0f && zw == 0.0 && tw == 1.0) flags |= F_AFFINE;
        set_dev(D_FLAGS, flags);
        clip_matrix();
        transformed_program();
    }
}
D3D_LIFTED(00194980, 2, set_transform(ARG(0), ARG(1)))

/* ── Textures and their states ──────────────────────────────── */

static void set_texture(uint32_t stage, uint32_t texture)
{
    uint32_t old = dev(D_TEXTURE + stage * 4u), format, size, kind, words[2];
    if (old) { put(old + 8u, dev(D_TIME)); unuse(old); }
    set_dev(D_TEXTURE + stage * 4u, texture);
    if (!texture) {
        TEX_SET(stage, control0, 0);
        set_dev(D_STAGE_FORMAT + stage * 4u, 0xFFFFFFFFu);
        dirty(0x4800u);
        return;
    }
    put(texture, M32(texture) + 0x80000u);
    format = M32(texture + 12u);
    size = M32(texture + 16u);
    words[0] = xbox_GpuAddress(M32(texture + 4u));
    words[1] = M32(texture + 4u);
    xbox_GpuPut(texture_at(stage) + offsetof(Texture, offset), words, 8);
    TEX_SET(stage, color, (format >> 8) & 255u);
    TEX_SET(stage, raw_format, format);
    if (size) {
        TEX_SET(stage, pitch, linear_pitch(((size >> 24) + 1u) * 64u));
        TEX_SET(stage, width, (size & 0xFFFu) + 1u);
        TEX_SET(stage, height, ((size >> 12) & 0xFFFu) + 1u);
    } else {
        TEX_SET(stage, width, 1u << ((format >> 20) & 15u));
        TEX_SET(stage, height, 1u << ((format >> 24) & 15u));
    }
    TEX_SET(stage, valid, words[0] != 0);
    kind = format & 0xF4u;
    if (dev(D_STAGE_FORMAT + stage * 4u) != kind) {
        set_dev(D_STAGE_FORMAT + stage * 4u, kind);
        dirty(0x4000u);
        if (!old) {
            TEX_SET(stage, control0, dev(D_STAGE_CONTROL + stage * 4u));
            dirty(0x800u);
        }
    }
}

/* Texture coordinates `value`: a set of the vertex's, or made from it. */
static void texcoord_index(uint32_t stage, uint32_t value)
{
    uint32_t made = value & 0xFFFF0000u, mode = 0, normals = 0, set = value, old, modes[3];
    put(TS(stage, 28), value);
    if (made) {
        constant_attribute(9u + stage, 0.0f, 0.0f, 0.0f, 1.0f);
        set = stage;
        if (made > 0x30000u) mode = 0x2401;
        else if (made == 0x30000u) { mode = 0x8512; normals = 1; }
        else if (made == 0x10000u) { mode = 0x8511; normals = 1; }
        else mode = 0x2400;
    }
    put8(0x002499B5u + stage, (uint8_t)(set + 9u));
    modes[0] = modes[1] = modes[2] = mode;
    xbox_GpuPut(AT(texgen, stage), modes, 12);
    old = dev(D_TEXGEN_NORMALS);
    if (!old && normals) dirty(0x200u);
    set_dev(D_TEXGEN_NORMALS, (old & ~(1u << stage)) | (normals << stage));
    dirty(0x47Fu);
}

/* The bump environment's six values, states 22 to 27, of texture stage `to`. */
static void bump_value(uint32_t to, uint32_t which, uint32_t value)
{
    static const uint8_t place[4] = {0, 1, 3, 2};
    size_t at = texture_at(to);
    if (which < 4u) xbox_GpuSet32(at + offsetof(Texture, bump_matrix) + place[which] * 4u, value);
    else xbox_GpuSet32(at + (which == 4u ? offsetof(Texture, bump_scale) : offsetof(Texture, bump_offset)), value);
}

static void bump_state(uint32_t stage, uint32_t state, uint32_t value)
{
    uint32_t to = dev(D_PS) ? stage : stage + 1u;       /* fixed function: it bends the next stage's */
    if (to & 3u) bump_value(to, state - 22u, value);
    put(TS(stage, state), value);
}

static void all_bump_states(void)
{
    uint32_t from = dev(D_PS) ? 1u : 0u, to, i;
    for (to = 1; to < 4; to++) for (i = 0; i < 6; i++) bump_value(to, i, ts(from + to - 1u, 22u + i));
}

D3D_LIFTED(00195170, 2, set_texture(ARG(0), ARG(1)))
D3D(00192D70, 2, texcoord_index(ARG(0), ARG(1)))
D3D(00192E80, 3, bump_state(ARG(0), ARG(1), ARG(2)))
D3D_LIFTED(00192EF0, 2, TEX_SET(ARG(0), border_color, ARG(1)); put(TS(ARG(0), 29), ARG(1)))
D3D(00192F30, 2, TEX_SET(ARG(0), color_key, ARG(1)); put(TS(ARG(0), 30), ARG(1)))

/* ── Pixel shaders ──────────────────────────────────────────── */

static void set_pixel_shader(uint32_t shader)
{
    uint32_t old = dev(D_PS), definition, modes, i;
    float factors[16][4];
    set_dev(D_PS, shader);
    if (!shader) {
        dirty(dev(D_PS_FINAL) ? 0x6800u : 0x4800u);
        texture_factor(rs(148));
        all_bump_states();
        GPU_SET(shader_other_stage_input, 0x210000u);
        return;
    }
    definition = M32(shader + 8u);
    modes = M32(definition + 0xD8u);
    set_dev(D_PS_FINAL, M32(definition + 0x24u) | M32(definition + 0x20u));
    set_dev(D_PS_ADJUST, M32(definition + 0xECu) & 0x100u);
    set_dev(D_PS_MODES, modes);
    dirty(0x4000u);
    if (!(dev(D_FLAGS) & F_PURE)) {
        for (i = 0; i < 57; i++) put(RS(i), M32(definition + i * 4u));
        put(RS(136), modes);
    }
    if (!old) all_bump_states();
    GPU_PUT(combiners.alpha_input, HOST(definition), 32);
    for (i = 0; i < 16; i++) unpack_color(M32(definition + 0x28u + i * 4u), factors[(i & 7u) * 2u + (i >> 3)]);
    GPU_PUT(combiners.factors, factors, sizeof factors);
    GPU_PUT(combiners.alpha_output, HOST(definition + 0x68u), 32);
    GPU_PUT(combiners.rgb_input, HOST(definition + 0x88u), 32);
    GPU_SET(shader_clip_mode, M32(definition + 0xA8u));
    set_factor(8, 0, M32(definition + 0xACu));
    set_factor(8, 1, M32(definition + 0xB0u));
    GPU_PUT(combiners.rgb_output, HOST(definition + 0xB4u), 32);
    GPU_SET(combiners.control, M32(definition + 0xD4u));
    GPU_SET(combiner_control, M32(definition + 0xD4u));
    GPU_SET(shader_dot_mapping, M32(definition + 0xDCu));
    GPU_SET(shader_other_stage_input, M32(definition + 0xE0u));
    if (dev(D_PS_FINAL)) GPU_PUT(combiners.final_input, HOST(definition + 0x20u), 8);
}

static uint32_t channel(float value)
{
    double v = value > 1.0f ? 1.0 : value < 0.0f ? 0.0 : value;
    return (uint32_t)truncated(v * 255.0 + 0.5) & 255u;
}

/* Which constants a shader's stages take from a register is in three words of
 * its definition, a hexadecimal digit for each. */
static void set_pixel_constants(uint32_t first, uint32_t data, uint32_t count)
{
    uint32_t definition = M32(dev(D_PS) + 8u), n, i;
    for (n = 0; n < count; n++, data += 16u) {
        uint32_t reg = first + n;
        uint32_t color = channel(getf(data + 12u)) << 24 | channel(getf(data)) << 16 |
                         channel(getf(data + 4u)) << 8 | channel(getf(data + 8u));
        set_dev(D_PS_CONSTANT + reg * 4u, color);
        for (i = 0; i < 8; i++)
            if (((M32(definition + 0xE4u) >> (i * 4u)) & 15u) == reg) { set_factor(i, 0, color); put(RS(10u + i), color); }
        for (i = 0; i < 8; i++)
            if (((M32(definition + 0xE8u) >> (i * 4u)) & 15u) == reg) { set_factor(i, 1, color); put(RS(18u + i), color); }
        for (i = 0; i < 2; i++)
            if (((M32(definition + 0xECu) >> (i * 4u)) & 15u) == reg) { set_factor(8, i, color); put(RS(43u + i), color); }
        if (!reg) GPU_PUT(shader_eye_vector, HOST(data), 12);
    }
}

D3D(00196160, 1, set_pixel_shader(ARG(0)))
D3D_LIFTED(00196340, 3, set_pixel_constants(ARG(0), ARG(1), ARG(2)))

/* ── Vertex shaders ─────────────────────────────────────────── */

/* `dwords` of constants, for the library's own copy too. */
static void vertex_constants(uint32_t slot, uint32_t data, uint32_t dwords, int copy)
{
    uint32_t i;
    if (!dwords) return;
    xbox_GpuPut(AT(vp_constants, slot), HOST(data), (size_t)dwords * 4u);
    if (!copy) return;
    if (s_logging) for (i = 0; i < dwords; i++) set_dev(D_CONSTANTS + slot * 16u + i * 4u, M32(data + i * 4u));
    else memcpy(HOST(DEV + D_CONSTANTS + slot * 16u), HOST(data), (size_t)dwords * 4u);
}

/* A shader's object keeps its program as the chip's commands: instructions,
 * and the constants its declaration sets. */
static void load_program(uint32_t handle, uint32_t slot)
{
    uint32_t object = handle - 1u, at = object + 0x114u, end = at + M32(object + 12u) * 4u, constant = 0;
    while (at < end) {
        uint32_t head = M32(at), words = (head >> 18) & 0x7FFu, method = head & 0x1FFCu;
        at += 4u;
        if (method >= 0x0B00u && method < 0x0B80u) {
            xbox_GpuProgram(slot, (const uint32_t *)HOST(at), words / 4u);
            slot += words / 4u;
        } else if (method == 0x1EA4u) constant = M32(at);
        else if (method >= 0x0B80u && method < 0x0C00u) {
            vertex_constants(constant, at, words, 0);
            constant += words / 4u;
        } else {
            fprintf(stderr, "[D3D] vertex shader %08X: %08X is not part of a program\n", handle, head);
            break;
        }
        at += words * 4u;
    }
}

static void select_program(uint32_t handle, uint32_t start)
{
    if (handle) {
        uint32_t object = handle - 1u;
        set_dev(D_VS_HANDLE, handle);
        set_dev(D_VS, object);
        dirty(0x1070u);
        GPU_SET(transform_execution_mode, 6);
        GPU_SET(transform_cxt_write_en, M32(object + 4u) & 1u);
        viewport_state();
    }
    GPU_SET(vp_start, start);
    set_dev(D_VS_START, start);
}

/* The object for a vertex format code (FVF): what each attribute is. */
static void format_object(uint32_t object, uint32_t code)
{
    uint32_t flags = 0, coordinates = 0, at, position = code & 0xEu, i, sets = (code >> 8) & 15u, sizes = code >> 16;
    for (i = 0; i < 16; i++) put(object + 0x1Cu + i * 16u, 2);
    at = 0;
    if (position == 4u) { flags |= VS_TRANSFORMED; put(object + 0x1Cu, 0x42); at = 16; }
    else if (position) {
        put(object + 0x1Cu, 0x32);
        at = 12;
        if (position >= 6u) {
            uint32_t weights = ((position - 6u) >> 1) + 1u;
            put(object + 0x28u, 12);
            put(object + 0x2Cu, (weights << 4) | 2u);
            at = 12u + weights * 4u;
        }
    }
    if (code & 0x10u) { put(object + 0x38u, at); put(object + 0x3Cu, 0x32); at += 12u; }
    if (code & 0x40u) { put(object + 0x48u, at); put(object + 0x4Cu, 0x40); at += 4u; flags |= 0x400u; }
    if (code & 0x80u) { put(object + 0x58u, at); put(object + 0x5Cu, 0x40); at += 4u; flags |= 0x800u; }
    for (i = 0; i < sets; i++, sizes >>= 2) {
        uint32_t parts = M32(0x001A0C20u + (sizes & 3u) * 4u);
        put(object + 0xACu + i * 16u, (parts << 4) | 2u);
        put(object + 0xA8u + i * 16u, at);
        at += parts * 4u;
        coordinates |= parts << (i * 8u);
    }
    put(object + 4u, flags);
    put(object + 0x10u, coordinates);
}

static void set_vertex_shader(uint32_t handle)
{
    uint32_t old = dev(D_VS), old_flags = M32(old + 4u), old_coordinates = M32(old + 16u), object, flags;
    if (handle & 1u) object = handle - 1u;
    else { object = FIXED_VS; format_object(object, handle); }
    dirty(0x70u);
    if (old_coordinates != M32(object + 16u)) dirty(0x400u);
    flags = M32(object + 4u);
    if (old_flags != flags) dirty(0x1600u);
    set_dev(D_VS, object);
    set_dev(D_VS_HANDLE, handle);
    if (flags & VS_PROGRAM) {
        load_program(handle, 0);
        select_program(handle, 0);
        return;
    }
    set_dev(D_VS_START, 0);
    if (!(flags & 0x400u)) constant_attribute(3, 1.0f, 1.0f, 1.0f, 1.0f);
    if (!(flags & 0x800u)) constant_attribute(4, 0.0f, 0.0f, 0.0f, 0.0f);
    if (!(flags & 0x1000u)) constant_attribute(7, 1.0f, 1.0f, 1.0f, 1.0f);
    if (!(flags & 0x2000u)) constant_attribute(8, 0.0f, 0.0f, 0.0f, 0.0f);
    if (flags & VS_TRANSFORMED) {
        GPU_SET(vp_start, 0);
        GPU_SET(transform_execution_mode, 6);
        viewport_state();
        transformed_program();
    } else {
        GPU_SET(transform_execution_mode, 4);
        viewport_state();
    }
}

/* The mode without the library's own constants, and back. */
static void constant_mode(uint32_t mode)
{
    static const float identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    static const float plane[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    uint32_t flags = dev(D_FLAGS), n;
    set_dev(D_FLAGS, mode & 0x10u ? flags | F_OWN_VIEWPORT : flags & ~(uint32_t)F_OWN_VIEWPORT);
    mode &= ~0x10u;
    set_dev(D_CONSTANT_MODE, mode);
    if (mode) return;
    dirty(0x1600u);
    constants(0x3C, HOST(0x001A09C0u), 3);
    for (n = 0; n < 4; n++) constants(64u + n * 8u, identity, 4);
    GPU_PUT(fog_plane, plane, 16);
}

D3D_LIFTED(001973B0, 0, vertex_constants(g_ecx, g_edx, 4, 1))
D3D(00197410, 0, vertex_constants(g_ecx, g_edx, 16, 1))
D3D_LIFTED(001975A0, 1, vertex_constants(g_ecx, g_edx, ARG(0), !(dev(D_FLAGS) & F_PURE)))
D3D(001979D0, 1, set_vertex_shader(ARG(0)))
D3D(00197770, 1, constant_mode(ARG(0)))

/* ── What a draw works out first ────────────────────────────── */

static void point_state(void)
{
    double size = rsf(116);
    uint32_t value;
    if (!rs(119)) {
        size *= devf(D_SCALE_MIN);
        if (size < rsf(117)) size = rsf(117);
        if (size > rsf(123)) size = rsf(123);
        if (size > 64.0) size = 64.0;
    }
    value = (uint32_t)truncated(size * 8.0 + 0.5);
    GPU_SET(point_params_enable, rs(119));
    GPU_SET(point_smooth_enable, rs(118));
    GPU_SET(point_size, value > 0x1FFu ? 0x1FFu : value);
}

/* How a stage's texture is looked up: flat, in three dimensions, as a cube. */
static uint32_t lookup_mode(uint32_t texture)
{
    uint32_t format = M32(texture + 12u), kind = (format >> 8) & 255u;
    if (format & 4u) return 3;
    if ((format & 0xF0u) == 0x30u || (kind >= 0x2Au && kind <= 0x31u)) return 2;
    return 1;
}

static void stage_modes(void)
{
    uint32_t program = 0, modes = dev(D_PS_MODES);
    int stage;
    if (dev(D_PS) && !dev(D_PS_ADJUST)) program = modes;
    else for (stage = 3; stage >= 0; stage--) {
        uint32_t texture = dev(D_TEXTURE + (uint32_t)stage * 4u), mode;
        if (dev(D_PS)) {
            mode = (modes >> (stage * 5)) & 31u;
            if (!texture && mode != 4u && mode != 5u && mode != 10u && mode != 17u) mode = 0;
            else if (mode >= 1u && mode <= 3u) mode = lookup_mode(texture);
            else if (mode == 13u || mode == 14u) mode = 13u + ((M32(texture + 12u) >> 2) & 1u);
        } else if (!texture) mode = 0;
        else if (stage && ts((uint32_t)stage - 1u, 12) == 0x19u) mode = 6;
        else if (stage && ts((uint32_t)stage - 1u, 12) == 0x1Au) mode = 7;
        else mode = lookup_mode(texture);
        program = (program << 5) | mode;
    }
    GPU_SET(shader_stage_program, program);
}

static void texture_states(uint32_t stages)
{
    uint32_t stage;
    for (stage = 0; stage < 4; stage++) {
        uint32_t control, address, filter, magnify, minify, kernel = 0x2000u, sign;
        int bias;
        if (!(stages & (1u << stage))) continue;
        address = ts(stage, 0) | ts(stage, 1) << 8 | ts(stage, 2) << 16 | rs(98u + (ts(stage, 28) & 0xFFFFu));
        control = ts(stage, 7) << 26 | ts(stage, 11) | ts(stage, 9) | 0x3FFC0u;
        if (dev(D_TEXTURE + stage * 4u)) control |= 0x40000000u;
        magnify = ts(stage, 3);
        minify = ts(stage, 4);
        if (magnify >= 3u || minify >= 3u) {
            if (minify <= 3u && magnify <= 3u) {                /* anisotropic */
                uint32_t most = ts(stage, 8);
                minify = magnify = most ? 2u : 1u;
                if (most) control |= (most - 1u) << 4;
            } else {
                if (minify == 5u || magnify == 5u) kernel = 0x4000u;
                kernel |= 0x70000u;
                minify = 2;
                magnify = 4;
            }
        }
        set_dev(D_STAGE_CONTROL + stage * 4u, control | 0x40000000u);
        bias = truncated(((double)getf(TS(stage, 6)) + devf(D_LOD_BIAS)) * 256.0 + 0.5);
        if (bias < -0x1000) bias = -0x1000;
        if (bias > 0xFFF) bias = 0xFFF;
        sign = ts(stage, 12) >= 0x19u ? 0xC0000000u : ts(stage, 10);
        filter = M32(0x001A0D74u + (minify * 3u + ts(stage, 5)) * 4u) | ((uint32_t)bias & 0x1FFFu) |
                 magnify << 24 | sign | kernel;
        TEX_SET(stage, addr_u, address & 15u);
        TEX_SET(stage, addr_v, (address >> 8) & 15u);
        TEX_SET(stage, addr_w, (address >> 16) & 15u);
        TEX_SET(stage, filter, filter);
        TEX_SET(stage, control0, control);
    }
}

static void fog_state(void)
{
    int own_final = dev(D_PS) && dev(D_PS_FINAL);
    uint32_t final[2];
    transformed_program();
    final[1] = 0x1C80u;
    if (rs(92)) {
        uint32_t mode = rs(93), kind = 0x2601u, source = rs(97) ? 1u : 2u;
        float parameters[3];
        parameters[2] = 0.0f;
        if (!mode) { source = 0; parameters[0] = parameters[1] = 1.0f; }
        else if (mode == 3u) {
            double start = rsf(94), end = rsf(95), scale = end == start ? 8192.0 : 1.0 / (end - start);
            parameters[0] = (float)(end * scale + 1.0);
            parameters[1] = (float)-scale;
        } else {
            kind = mode == 1u ? 0x800u : 0x801u;
            parameters[0] = 1.5f;
            parameters[1] = (float)((double)rsf(96) * getf(mode == 1u ? 0x00209270u : 0x0020926Cu));
        }
        GPU_SET(fog_gen_mode, source);
        GPU_SET(fog_enable, 1);
        GPU_SET(fog_mode, kind);
        GPU_PUT(fog_parameters, parameters, 12);
        final[0] = rs(103) ? 0x130E0300u : 0x130C0300u;
    } else {
        GPU_SET(fog_enable, 0);
        final[0] = rs(103) ? 0xEu : 0xCu;
    }
    if (!own_final) GPU_PUT(combiners.final_input, final, 8);
}

/* One argument of a fixed-function stage as a combiner input: `how` says which
 * of the four inputs it goes to and whether inverted or its alpha. */
static uint32_t stage_input(uint32_t argument, uint32_t state, uint32_t how)
{
    uint32_t from, word;
    switch (argument & 15u) {
    case 0:  from = 4; break;                                           /* diffuse */
    case 1:  from = state & 0x10u ? 4u : 12u; break;                    /* the stage before */
    case 2:  from = dev(D_TEXTURE + (state & 3u) * 4u) ? 8u + (state & 3u) : 0xFFFFFFFFu; break;
    case 3:  from = 1; break;                                           /* texture factor */
    case 4:  from = 5; set_dev(D_FLAGS, dev(D_FLAGS) | F_SPECULAR); break;
    default: from = 13; break;                                          /* temporary */
    }
    word = (((how | state | argument) >> 1) & 0x10u) | (((how ^ argument) & 0x10u) << 1) | (how & 0x40u) | from;
    return word << ((how >> 13) & 0x18u);
}

/* The combiners that do what the fixed-function texture stages say. */
static void stage_combiners(void)
{
    uint32_t in[2][8], out[2][8];       /* colour, alpha */
    uint32_t before = dev(D_FLAGS), start = rs(118) ? 3u : 0u, stage = start, used = 0, state;
    if (dev(D_PS)) return;
    set_dev(D_FLAGS, before & ~(uint32_t)F_SPECULAR);
    memset(in, 0, sizeof in);
    memset(out, 0, sizeof out);
    state = start | 0x10u;
    for (;;) {
        uint32_t target = ts(stage, 20) == 5u ? 0xD00u : 0xC00u, n = stage;
        int part, finished = 0;
        for (part = 0; part < 2; part++) {
            uint32_t base = part ? 16u : 12u, op = ts(n, base);
            uint32_t a0 = ts(n, base + 1u), a1 = ts(n, base + 2u), a2 = ts(n, base + 3u);
            uint32_t input, output = target;
#define INPUT(argument, how) stage_input(argument, state, how)
            switch (op) {
            case 1:                                                     /* off */
                if (state & 0x10u) {
                    input = (state & 0x20u) << 0x17 | 0x4200000u;
                    if (!(state & 0x20u)) {
                        in[0][used] = input;
                        out[0][used] = target;
                        in[1][used] = input | 0x10000000u;
                        out[1][used] = target;
                        used++;
                        finished = 1;
                    }
                } else { input = 0; output = 0; }
                break;
            case 2:  input = INPUT(a1, 0x30000) | 0x200000u; break;
            case 3:  input = INPUT(a2, 0) | 0x2000u; break;
            case 4:  input = INPUT(a1, 0x30000) | INPUT(a2, 0x20000); break;
            case 5:  output |= 0x10000u; input = INPUT(a1, 0x30000) | INPUT(a2, 0x20000); break;
            case 6:  output |= 0x20000u; input = INPUT(a1, 0x30000) | INPUT(a2, 0x20000); break;
            case 7:  input = INPUT(a1, 0x30000) | 0x202000u | INPUT(a2, 0); break;
            case 8:  output |= 0x8000u; input = INPUT(a1, 0x30000) | 0x202000u | INPUT(a2, 0); break;
            case 9:  output |= 0x18000u; input = INPUT(a1, 0x30000) | 0x202000u | INPUT(a2, 0); break;
            case 10: input = INPUT(a1, 0x30000) | 0x204000u | INPUT(a2, 0); break;
            case 11: input = INPUT(a1, 0x30000) | 0x200000u | INPUT(a1, 0x10010) | INPUT(a2, 0); break;
            case 12: case 13: case 14: case 15:                         /* by an alpha */
                input = INPUT(a1, 0x30000) | INPUT(op - 12u, 0x20020) | INPUT(op - 12u, 0x10030) | INPUT(a2, 0); break;
            case 16: input = INPUT(a1, 0x30000) | 0x200000u | INPUT(2, 0x10030) | INPUT(a2, 0); break;
            case 17: input = INPUT(a1, 0x30000) | (state & 0x10u ? INPUT(2, 0x20000) : 0x200000u); break;
            case 18: input = INPUT(a1, 0x30000) | 0x200000u | INPUT(a1, 0x10020) | INPUT(a2, 0); break;
            case 19: input = INPUT(a1, 0x30000) | INPUT(a2, 0x20000) | INPUT(a1, 0x10020) | 0x20u; break;
            case 20: input = INPUT(a1, 0x30000) | 0x200000u | INPUT(a1, 0x10030) | INPUT(a2, 0); break;
            case 21: input = INPUT(a1, 0x30010) | INPUT(a2, 0x20000) | INPUT(a1, 0x10020) | 0x20u; break;
            case 22:                                                    /* dot product: alpha too */
                input = INPUT(a1, 0x30040) | INPUT(a2, 0x20040);
                output = (target | 0x820000u) >> 4;
                in[1][used] = out[1][used] = 0;
                state |= 0x80u;
                break;
            case 23: input = INPUT(a0, 0x30000) | 0x200000u | INPUT(a1, 0x10000) | INPUT(a2, 0); break;
            case 24: input = INPUT(a0, 0x30000) | INPUT(a1, 0x20000) | INPUT(a0, 0x10010) | INPUT(a2, 0); break;
            default: input = INPUT(1, 0x30000) | 0x200000u; break;         /* bump environments: as before */
            }
#undef INPUT
            if (finished) break;
            if ((input & 0xFF000000u) == 0xFF000000u)                   /* no texture there */
                input = ((~state & 0x10u) << 0x17) | 0x4200000u | ((state & 0x20u) << 0x17);
            in[part][used] = input;
            out[part][used] = output;
            if (state & 0x80u) break;
            state |= 0xE8u;
        }
        if (finished) break;
        used++;
        stage++;
        if (stage == 4u || ts(stage, 12) == 1u) break;
        state = stage;
    }
    GPU_SET(combiners.control, used);
    GPU_SET(combiner_control, used);
    GPU_PUT(combiners.rgb_input, in[0], 32);
    GPU_PUT(combiners.rgb_output, out[0], 32);
    GPU_PUT(combiners.alpha_input, in[1], 32);
    GPU_PUT(combiners.alpha_output, out[1], 32);
    if (((dev(D_FLAGS) ^ before) & F_SPECULAR) && !rs(103)) GPU_SET(specular_enable, (dev(D_FLAGS) >> 6) & 1u);
}

static int own_constants(void) { return (dev(D_CONSTANT_MODE) & ~0x10u) == 1u; }

/* Texture matrices, as the library lays them out for two or three coordinates
 * in and two to four out. */
static void texture_matrices(void)
{
    uint32_t stage;
    if ((vertex_flags() & (VS_TRANSFORMED | VS_PROGRAM)) || own_constants()) return;
    for (stage = 0; stage < 4; stage++) {
        uint32_t flags = ts(stage, 21), index = ts(stage, 28), parts, outputs = flags & 255u, projected = (flags >> 8) & 1u;
        float out[4][4];
        Matrix m;
        int c, last;
        xbox_GpuSet32(AT(texture_matrix_enable, stage), flags != 0);
        if (!flags) continue;
        if (index & 0xFFFF0000u) parts = 3;
        else {
            parts = (M32(dev(D_VS) + 16u) >> ((index & 0xFFFFu) * 8u)) & 255u;
            if (!parts) parts = 2;
        }
        load(&m, DEV + D_TEXTURE_MATRIX + stage * 64u);
        memset(out, 0, sizeof out);
        last = (int)outputs;
        for (c = 0; c < 4; c++) {
            int row = c;
            if (c >= last && !(c < 2)) continue;
            if (projected && c == last - 1) row = 3;                    /* the last one divides */
            if (parts == 2u) {
                out[row][0] = m.m[0][c]; out[row][1] = m.m[1][c]; out[row][2] = 0.0f; out[row][3] = m.m[2][c];
            } else {
                out[row][0] = m.m[0][c]; out[row][1] = m.m[1][c]; out[row][2] = m.m[2][c]; out[row][3] = m.m[3][c];
            }
        }
        if (!(projected && last >= 3) && last < 4) { out[3][0] = out[3][1] = out[3][2] = 0.0f; out[3][3] = 1.0f; }
        constants(68u + stage * 8u, out, 4);
    }
}

/* The specular curve for a power: two values of the library's table. */
static void specular_curve(float power, float *first, float *second)
{
    if (power < 1.0f) {
        double t = power == 0.0f ? 0.0 : (float)exp(-(double)getf(0x001A0D98u) / power);
        *first = (float)-t;
        *second = (float)(1.0 - (1.0 - t) * power);
    } else {
        float at = (float)(log((double)power) * getf(0x001A0D9Cu) * 3.0);
        int i = truncated(at);
        double part = (double)at - i, rest = 1.0 - part;
        *first = (float)(rest * getf(0x001A0E20u + (uint32_t)i * 4u) + part * getf(0x001A0E24u + (uint32_t)i * 4u));
        *second = (float)(rest * getf(0x001A0DA0u + (uint32_t)i * 4u) + part * getf(0x001A0DA4u + (uint32_t)i * 4u));
    }
}

static void specular_state(void)
{
    float power = devf(D_MATERIAL + 0x40), value[6];
    specular_curve(power, &value[0], &value[1]);
    value[2] = (float)((double)value[0] + 1.0 - value[1]);
    specular_curve(power * 0.5f, &value[3], &value[4]);
    value[5] = (float)((double)value[3] + 1.0 - value[4]);
    GPU_PUT(specular_params, value, 24);
    set_float(offsetof(GpuState, specular_power),
              value[1] > 0.0f && value[2] < 1.0f ? value[2] - value[0] * 2.0f : 1.0f);
}

/* Which of the material's colours come from the vertex: two bits each,
 * emissive, ambient, diffuse, specular. */
static uint32_t vertex_material(void)
{
    uint32_t value = 0, i, flags = vertex_flags();
    if (!rs(105)) return 0;
    for (i = 106; i <= 113; i++) value = value << 2 | rs(i);
    if (!(flags & 0x400u)) value &= 0xFFFFFFAAu;
    if (!(flags & 0x800u)) value &= 0xFFFFFF55u;
    if (!(flags & 0x1000u)) value &= 0xFFFFAAFFu;
    if (!(flags & 0x2000u)) value &= 0xFFFF55FFu;
    return value;
}

static void transformed_point(float out[3], uint32_t from, float w)
{
    Matrix view;
    float x = getf(from), y = getf(from + 4u), z = getf(from + 8u);
    int c;
    load(&view, DEV + D_VIEW);
    for (c = 0; c < 3; c++) out[c] = view.m[0][c] * x + view.m[1][c] * y + view.m[2][c] * z + view.m[3][c] * w;
}

static void light_colors(uint32_t n, uint32_t light, uint32_t material)
{
    static const struct { uint32_t of_light, of_material, from_vertex; } kinds[3] = {
        {0x24, 0x10, 0x0C}, {0x04, 0x00, 0x30}, {0x14, 0x20, 0xC0}};    /* ambient, diffuse, specular */
    float value[3][3];
    int kind, c;
    for (kind = 0; kind < 3; kind++) for (c = 0; c < 3; c++) {
        double color = getf(light + kinds[kind].of_light + (uint32_t)c * 4u);
        if (!(material & kinds[kind].from_vertex)) color *= devf(D_MATERIAL + kinds[kind].of_material + (uint32_t)c * 4u);
        value[kind][c] = (float)color;
    }
    xbox_GpuPut(AT(light_ambient, n), value[0], 12);
    xbox_GpuPut(AT(light_diffuse, n), value[1], 12);
    xbox_GpuPut(AT(light_specular, n), value[2], 12);
}

static void lighting_state(void)
{
    uint32_t specular = rs(103) || (dev(D_FLAGS) & F_SPECULAR), control = 1, material, light, n = 0, mask = 0;
    float color[4], scene[3], emission[3];
    int c;
    if ((vertex_flags() & (VS_TRANSFORMED | VS_PROGRAM)) || !rs(102) || own_constants()) {
        GPU_SET(lighting_enable, 0);
        GPU_SET(specular_enable, specular);
        GPU_SET(light_control, 0x20001u);
        return;
    }
    if (specular) {
        if (rs(104) && dev(D_LIGHTS_ON)) control = 0x10001u;
        specular_state();
    }
    GPU_SET(light_control, control);
    GPU_SET(lighting_enable, 1);
    GPU_SET(specular_enable, 1);
    material = vertex_material();
    GPU_SET(color_material, material);
    unpack_color(rs(115), color);
    for (c = 0; c < 3; c++) {
        double ambient = (double)color[c];
        float own = devf(D_MATERIAL + 0x30 + (uint32_t)c * 4u);
        if (material & 0x0Cu) { scene[c] = own; emission[c] = (float)ambient; }
        else {
            ambient *= devf(D_MATERIAL + 0x10 + (uint32_t)c * 4u);
            if (material & 3u) { scene[c] = (float)ambient; emission[c] = 1.0f; }
            else { scene[c] = (float)(ambient + own); emission[c] = 0.0f; }
        }
    }
    GPU_PUT(scene_ambient, scene, 12);
    GPU_PUT(material_emission, emission, 12);
    GPU_SET(material_alpha, dev(D_MATERIAL + 0x0C));
    for (light = dev(D_LIGHTS_ON); light && n < 8u; light = M32(light + 0x8Cu), n++) {
        uint32_t type = M32(light);
        float v[4];
        light_colors(n, light, material);
        if (type == 3u) {                                               /* from one direction */
            float half[3];
            transformed_point(v, light + 0x6Cu, 0.0f);
            normalize(v);
            half[0] = v[0]; half[1] = v[1]; half[2] = v[2] - 1.0f;
            normalize(half);
            set_float(AT(light_local_position, n) + 12u, 1e30f);
            xbox_GpuPut(AT(light_infinite_half_vector, n), half, 12);
            xbox_GpuPut(AT(light_infinite_direction, n), v, 12);
            mask |= 1u << (n * 2u);
            continue;
        }
        transformed_point(v, light + 0x34u, 1.0f);
        v[3] = getf(light + 0x4Cu);
        xbox_GpuPut(AT(light_local_position, n), v, 16);
        xbox_GpuPut(AT(light_local_attenuation, n), HOST(light + 0x54u), 12);
        if (type == 1u) { mask |= 2u << (n * 2u); continue; }
        mask |= 3u << (n * 2u);
        transformed_point(v, light + 0x6Cu, 0.0f);
        normalize(v);
        for (c = 0; c < 3; c++) v[c] *= getf(light + 0x84u);
        v[3] = getf(light + 0x88u);
        xbox_GpuPut(AT(light_spot_direction, n), v, 16);
    }
    GPU_SET(light_enable_mask, mask);
}

static void transform_state(uint32_t flags)
{
    Matrix view, world, model, clip, whole;
    float rows[12];
    int normals = dev(D_TEXGEN_NORMALS) || rs(102), divide = !rs(142);
    uint32_t n;
    if ((flags & 0x80000000u) || (vertex_flags() & (VS_TRANSFORMED | VS_PROGRAM)) || own_constants()) return;
    load(&view, DEV + D_VIEW);
    load(&world, DEV + D_WORLD);
    load(&clip, DEV + D_CLIP_MATRIX);
    multiply(&model, &world, &view);
    matrix_constants(8, &model);
    if (normals) { inverse_rows(rows, &model, divide); constants(12, rows, 3); }
    if (!rs(137)) {
        multiply(&whole, &model, &clip);
        matrix_constants(0, &whole);
        return;
    }
    matrix_constants(0, &clip);
    for (n = 1; n < 4; n++) {
        load(&world, DEV + D_WORLD + n * 64u);
        multiply(&model, &world, &view);
        matrix_constants(8u + n * 8u, &model);
        if (normals) { inverse_rows(rows, &model, divide); constants(12u + n * 8u, rows, 3); }
    }
}

static void pending_state(void)
{
    uint32_t flags = M32(DIRTY);
    if (flags & 0x100u) point_state();
    if (flags & 0x4000u) stage_modes();
    if (flags & 0x800u) stage_combiners();
    if (flags & 0xFu) texture_states(flags & 0xFu);
    if (flags & 0x2000u) fog_state();
    if (flags & 0x400u) texture_matrices();
    if (flags & 0x1000u) lighting_state();
    if (flags & 0x200u) transform_state(flags);
    put(DIRTY, flags & 0xC0000070u);
}

/* ── Vertices ───────────────────────────────────────────────── */

static uint32_t attribute_map(uint32_t object) { return 0x002499ACu + (M32(object + 4u) & VS_PROGRAM); }

static uint32_t s_strides[NV_VERTEX_ATTRS];
static int s_formats_lost;      /* the end of a frame drew with formats of its own */

/* Vertices in buffers: the arrays the shader object reads from the streams. */
static void vertex_arrays(uint32_t base)
{
    uint32_t flags = M32(DIRTY), object, map, i;
    put(DIRTY, flags & 0xFFFFFFAFu);
    if (flags & 0x3FFFFF8Fu) pending_state();
    if (flags & 0x40000000u) return;
    if (s_formats_lost) { s_formats_lost = 0; flags |= 0x50u; }
    if (!(flags & 0x40u) && dev(D_ARRAYS_BASE) == base) return;
    set_dev(D_ARRAYS_BASE, base);
    object = dev(D_VS);
    map = attribute_map(object);
    for (i = 0; i < 16; i++) {
        uint32_t entry = object + 0x14u + M8(map + i) * 16u, stream = DEV + D_STREAM + M32(entry) * 12u;
        uint32_t format = M32(entry + 8u), stride = M32(stream), buffer = M32(stream + 8u);
        if (flags & 0x10u) {
            uint32_t words[3];
            words[0] = format & 15u; words[1] = (format >> 4) & 15u; words[2] = (stride | format >> 8) & 255u;
            s_strides[i] = words[2];
            xbox_GpuPut(AT(attr, i) + offsetof(VertexAttr, type), words, 12);
        }
        if (format != 2u && buffer)
            xbox_GpuSet32(AT(attr, i) + offsetof(VertexAttr, offset),
                          xbox_GpuAddress(M32(buffer + 4u) + M32(entry + 4u) + M32(stream + 4u) + base * stride));
    }
}

/* Vertices given with the draw: the parts of one that the shader reads. */
static void inline_arrays(void)
{
    uint32_t flags = M32(DIRTY), object, map, i, total = 0, end = 0, runs = 0, first = 0;
    if (flags & 0x3FFFFF8Fu) { pending_state(); flags = M32(DIRTY); }
    if (!(flags & 0x20u) && !s_formats_lost) return;
    s_formats_lost = 0;
    put(DIRTY, (flags & ~0x20u) | 0x50u);
    object = dev(D_VS);
    map = attribute_map(object);
    for (i = 0; i < 16; i++) {
        uint32_t entry = object + 0x14u + M8(map + i) * 16u, format = M32(entry + 8u), at, size, words[3];
        words[0] = format & 15u; words[1] = (format >> 4) & 15u; words[2] = (format >> 8) & 255u;
        xbox_GpuPut(AT(attr, i) + offsetof(VertexAttr, type), words, 12);
        if (format == 2u) continue;
        at = M32(entry + 4u);
        size = ((uint32_t)M8(0x001A09B0u + ((format >> 4) & 15u)) * M8(0x001A09B8u + (format & 15u)) + 3u) >> 2;
        if (!runs) { first = at; set_dev(D_UP_RUNS + 8u, size); runs = 1; }
        else if (at == end) set_dev(D_UP_RUNS + runs * 8u, dev(D_UP_RUNS + runs * 8u) + size);
        else {
            set_dev(D_UP_RUNS + runs * 8u + 4u, at - end);
            set_dev(D_UP_RUNS + runs * 8u + 8u, size);
            runs++;
        }
        total += size;
        end = at + size * 4u;
    }
    set_dev(D_UP_DWORDS, total);
    set_dev(D_UP_RUN_COUNT, runs);
    set_dev(D_UP_RUNS, first);
    set_dev(D_UP_RUNS + 4u, first - end);
}

static void draw_vertices_up(uint32_t primitive, uint32_t count, uint32_t data, uint32_t stride)
{
    static uint32_t *packed;
    static uint32_t capacity;
    uint32_t dwords, runs, i, k, total, skip, from;
    uint32_t *out;
    inline_arrays();
    dwords = dev(D_UP_DWORDS);
    runs = dev(D_UP_RUN_COUNT);
    from = data + dev(D_UP_RUNS);
    skip = dev(D_UP_RUNS + 4u) + stride;
    set_dev(D_UP_RUNS + 4u + runs * 8u, skip);
    total = dwords * count;
    drew();
    if (runs == 1u && !skip) { xbox_GpuDrawInline(primitive, HOST(from), total); return; }
    if (total > capacity) {
        free(packed);
        capacity = total * 2u;
        packed = (uint32_t *)malloc((size_t)capacity * 4u);
        if (!packed) { capacity = 0; return; }
    }
    out = packed;
    for (i = 0; i < count; i++)
        for (k = 1; k <= runs; k++) {
            uint32_t size = dev(D_UP_RUNS + k * 8u);
            memcpy(out, HOST(from), size * 4u);
            out += size;
            from += size * 4u + dev(D_UP_RUNS + 4u + k * 8u);
        }
    xbox_GpuDrawInline(primitive, packed, total);
}

/* The models come from the disc with their draws ready made. */
static void run_draws(uint32_t buffer)
{
    vertex_arrays(0);
    xbox_GpuDrawList(M32(buffer) & 0x80000000u ? M32(buffer + 4u) : xbox_GpuAddress(M32(buffer + 4u)),
                     M32(buffer + 12u) - 4u);
    if (!(M32(buffer) & 0x80000000u)) put(buffer + 8u, dev(D_TIME));
    drew();
}

D3D_LIFTED(0019B2E0, 0, pending_state())
D3D(001967E0, 4, draw_vertices_up(ARG(0), ARG(1), ARG(2), ARG(3)))
D3D(00196940, 3, vertex_arrays(0); drew(); xbox_GpuDraw(ARG(0), ARG(1), ARG(2)))
D3D(001969E0, 3, vertex_arrays(dev(D_BASE_INDEX)); drew(); xbox_GpuDrawIndexed(ARG(0), (const uint16_t *)HOST(ARG(2)), ARG(1)))
D3D_LIFTED(00197B60, 2, run_draws(ARG(0)))

/* BeginPushBuffer: until the end of it the library's own code writes the
 * draws into the title's buffer, in the form run_draws reads. */
static void begin_recording(void)
{
    vertex_arrays(0);
    if (s_mode == MODE_LIVE) {
        extern void sub_00197DD0_gen(void);
        uint32_t esp = g_esp;
        s_inside++;
        sub_00197DD0_gen();
        s_inside--;
        g_esp = esp;
    }
}
D3D(00197DD0, 1, begin_recording())

/* How many pixels of something are seen. Every test is answered with "all of
 * it" (sub_00194B40, recomp_manual.c), so there is nothing to count. */
extern void sub_00195360(void);
static uint32_t end_visibility_test(uint32_t index)
{
    g_esp -= 8u;                                    /* the slot for its answer */
    M32(g_esp + 4u) = index;
    M32(g_esp) = 0;
    sub_00195360();
    return g_eax ? 0u : 0x8007000Eu;
}
D3D_LIVE(00195330, 0, 0)
D3D_LIVE(001953D0, 1, end_visibility_test(ARG(0)))

D3D_LIVE(001985A0, 1, fence())
D3D_LIVE(00198960, 0, block(dev(D_TIME)))
D3D_LIVE(00198980, 1, block_on(ARG(0)))
D3D_LIVE(00198A00, 1, block_on(ARG(0)))
D3D_LIVE(00195D80, 1, is_busy(ARG(0)))
D3D_LIVE(00196700, 2, lock_vertices(ARG(0), ARG(1)))

/* Room for the chip's commands: only code of the library that has no native
 * version asks for it. What it writes goes nowhere. */
static uint32_t s_unused_commands;
static uint32_t command_room(const char *who)
{
    static unsigned said;
    if (dev(0) != s_unused_commands && said++ < 8)
        fprintf(stderr, "[D3D] %s: %u bytes of commands with no native version, the first %08X\n",
                who, dev(0) - s_unused_commands, M32(s_unused_commands));
    set_dev(0, s_unused_commands);
    return s_unused_commands;
}
extern void sub_00198790_gen(void);
void sub_00198790(void)
{
    if (s_mode != MODE_LIVE || (dev(D_FLAGS) & F_RECORDING)) { sub_00198790_gen(); return; }
    g_eax = command_room("make room");
    g_esp += 12u;
}

/* ── The frame's end ────────────────────────────────────────── */

/* Any render or texture state by its number, for the picture's copy. */
static void set_state(uint32_t state, uint32_t value)
{
    if (state < 92u) { plain_state(M32(0x001FA5B0u + state * 4u) & 0x1FFCu, value); put(RS(state), value); return; }
    if (state < 136u) { dirty(M32(0x001FA390u + state * 4u)); put(RS(state), value); return; }
    switch (state) {
    case 139: front_fill(value); break;
    case 140: back_fill(value); break;
    case 144: stencil_enable(value); break;
    case 147: cull_mode(value); break;
    case 160: put(RS(160), value); depth_control(); break;
    default:  put(RS(state), value); break;         /* 149-151, 153, 155: no effect of their own */
    }
}

static void set_texture_state(uint32_t stage, uint32_t state, uint32_t value)
{
    if (state == 28u) { texcoord_index(stage, value); return; }
    if (state < 12u) dirty(1u << stage);
    else if (state == 12u) dirty(value >= 0x19u ? 0x480Fu : 0x4800u);
    else dirty(M32(0x001FA4A8u + state * 4u));
    put(TS(stage, state), value);
}

static void reference(uint32_t surface)
{
    uint32_t head = M32(surface);
    if (!(head & 0xFFFFu) && (head & 0x70000u) == 0x50000u && M32(surface + 20u)) reference(M32(surface + 20u));
    put(surface, M32(surface) + 1u);
}

static void release(uint32_t surface)
{
    uint32_t head = M32(surface);
    if ((head & 0xFFFFu) == 1u) {
        if ((head & 0x70000u) == 0x50000u && M32(surface + 20u)) release(M32(surface + 20u));
        if (!(M32(surface) & 0x780000u)) { destroy(surface); return; }
    }
    put(surface, M32(surface) - 1u);
}

/* The states the copy sets and puts back, {state, value} (the library's tables). */
enum { COPY_STATES = 0x001A0810, COPY_STATE_COUNT = 19, COPY_STAGE_STATES = 0x001A07B8, COPY_STAGE_STATE_COUNT = 11 };

/* The texture set, onto the target: the drawn picture into the front buffer,
 * scaled by the texture unit, as one triangle over all of it; or, with `from`
 * and `to` (left, top, right, bottom), a part of it to a part of that. */
static void copy_picture(const int32_t *from, const int32_t *to)
{
    uint32_t shader = dev(D_PS), next_op = ts(1, 12), filter = to ? 2u : rs(126), width, height, i, target;
    uint32_t states[COPY_STATE_COUNT], stage_states[COPY_STAGE_STATE_COUNT], shader_states[57], shader_modes = rs(136);
    static const uint32_t formats[3][2] = {{2, 4}, {0, 4}, {2, 2}};
    static const uint32_t at[3] = {0, 3, 9};
    uint32_t corners = to ? 4u : 3u;
    float corner[4][7], x, y, u = 0.0f, v = 0.0f, sx = devf(D_BACK_SCALE_X), sy = devf(D_BACK_SCALE_Y);
    uint32_t none[3] = {2, 0, 0}, flags;
    for (i = 0; i < COPY_STATE_COUNT; i++) states[i] = rs(M32(COPY_STATES + i * 8u));
    for (i = 0; i < COPY_STAGE_STATE_COUNT; i++) stage_states[i] = ts(0, M32(COPY_STAGE_STATES + i * 8u));
    for (i = 0; i < 57; i++) shader_states[i] = rs(i);

    for (i = 0; i < COPY_STATE_COUNT; i++) set_state(M32(COPY_STATES + i * 8u), M32(COPY_STATES + i * 8u + 4u));
    for (i = 0; i < COPY_STAGE_STATE_COUNT; i++)
        set_texture_state(0, M32(COPY_STAGE_STATES + i * 8u), M32(COPY_STAGE_STATES + i * 8u + 4u));
    set_pixel_shader(0);
    if (ts(0, 4) != filter) set_texture_state(0, 4, filter);
    if (ts(0, 3) != filter) set_texture_state(0, 3, filter);
    if (ts(1, 12) != 1u) set_texture_state(1, 12, 1);
    pending_state();
    xbox_GpuProgram(0, (const uint32_t *)HOST(0x001A08A8u), 2);
    GPU_SET(transform_execution_mode, 6);
    GPU_SET(transform_cxt_write_en, 0);
    GPU_SET(vp_start, 0);
    set_float(offsetof(GpuState, depth_clip_min), 0.0f);
    GPU_SET(depth_clip_max, 0x4B7FFFFFu);

    target = dev(D_TARGET);
    width = surface_width(target);
    height = surface_height(target);
    if (!to && (ts(0, 4) == 4u || ts(0, 4) == 5u)) {
        if (sx == 2.0f) u = 0.5f;
        if (sy == 2.0f) v = 0.5f;
    }
    x = -devf(D_OFFSET_X);
    y = -devf(D_OFFSET_Y);
    for (i = 0; i < corners; i++) {
        float w = i == 1 ? (float)width : 0.0f, h = i == 2 ? (float)height : 0.0f;
        uint32_t white = 0xFFFFFFFFu, right = i == 1 || i == 2, bottom = i >= 2;
        corner[i][0] = w * 4.0f + x;
        corner[i][1] = h * 4.0f + y;
        corner[i][2] = 0.0f;
        corner[i][3] = 1.0f;
        memcpy(&corner[i][4], &white, 4);
        corner[i][5] = w * sx * 4.0f + u;
        corner[i][6] = h * sy * 4.0f + v;
        if (to) {
            corner[i][0] = (float)to[right ? 2 : 0] + x;
            corner[i][1] = (float)to[bottom ? 3 : 1] + y;
            corner[i][5] = (float)from[right ? 2 : 0];
            corner[i][6] = (float)from[bottom ? 3 : 1];
        }
    }
    for (i = 0; i < 16; i++) xbox_GpuPut(AT(attr, i) + offsetof(VertexAttr, type), none, 8);
    for (i = 0; i < 3; i++) xbox_GpuPut(AT(attr, at[i]) + offsetof(VertexAttr, type), formats[i], 8);
    s_formats_lost = 1;
    constant_attribute(9, corner[corners - 1u][5], corner[corners - 1u][6], 0.0f, 1.0f);
    xbox_GpuDrawInline(to ? 8 : 5, corner, corners * 7u);

    set_pixel_shader(shader);
    if (next_op != ts(1, 12)) set_texture_state(1, 12, next_op);
    flags = dev(D_FLAGS) & F_PURE;
    for (i = 0; i < COPY_STATE_COUNT; i++) {
        uint32_t state = M32(COPY_STATES + i * 8u);
        if (flags && state < 92u) continue;             /* a "pure" device: the title sets them itself */
        if (states[i] != rs(state)) set_state(state, states[i]);
    }
    for (i = 0; i < COPY_STAGE_STATE_COUNT; i++) {
        uint32_t state = M32(COPY_STAGE_STATES + i * 8u);
        if (stage_states[i] != ts(0, state)) set_texture_state(0, state, stage_states[i]);
    }
    if (!flags) {
        if (shader) {
            uint32_t definition = M32(shader + 8u);
            int final = M32(definition + 0x20u) || M32(definition + 0x24u);
            for (i = 0; i < 57; i++) if (final || i < 8u || i > 9u) set_state(i, shader_states[i]);
            put(RS(136), shader_modes);
        }
        xbox_GpuProgram(0, (const uint32_t *)HOST(DEV + D_PROGRAM), 2);
    }
    flags = vertex_flags();
    if (flags & (VS_TRANSFORMED | VS_PROGRAM)) {
        GPU_SET(transform_execution_mode, 6);
        GPU_SET(transform_cxt_write_en, flags & 1u);
        GPU_SET(vp_start, dev(D_VS_START));
    } else GPU_SET(transform_execution_mode, 4);
    viewport_state();
}

/* ── The movie ─────────────────────────────────────────────── */

/* A movie's frames are YUV pictures in the game's memory, which the chip's
 * overlay put over the picture on its way to the screen. Here the last one
 * given is a texture, drawn over the finished frame. */
static struct { int on; uint32_t surface; int32_t from[4], to[4]; } s_movie;

static void movie_update(uint32_t surface, uint32_t from, uint32_t to)
{
    uint32_t i;
    for (i = 0; i < 4; i++) {
        s_movie.from[i] = (int32_t)M32(from + i * 4u);
        s_movie.to[i] = (int32_t)M32(to + i * 4u);
    }
    s_movie.from[0] &= ~1;                          /* two texels share their colour */
    s_movie.from[1] &= ~1;
    s_movie.surface = surface;
    s_movie.on = 1;
    M32(DEV + D_MOVIE_BLANK) = dev(D_BLANKS);
}

static uint32_t movie_off(void) { s_movie.on = 0; return 0; }

/* The end of a frame where what is drawn is not what is shown: multisampled,
 * or of another size. `flags`: 1 copy, 4 back to drawing. */
static void copy_swap(uint32_t flags)
{
    enum { KEPT_TARGET = 0x223C, KEPT_DEPTH = 0x2240, KEPT_TEXTURE = 0x2244, KEPT_VIEWPORT = 0x2248 };
    uint32_t i, front = dev(D_FRONT), kept;
    if (flags & 3u) {
        if (dev(D_BUFFER_COUNT) == 3u) {
            uint32_t other = dev(D_FRONT + 4), data = M32(front + 4u), lock = M32(front + 8u);
            uint32_t other_data = M32(other + 4u), other_lock = M32(other + 8u);
            put(other + 4u, data);
            put(other + 8u, lock);
            put(front + 8u, other_lock);
            put(front + 4u, other_data);
        }
        set_dev(KEPT_TARGET, dev(D_TARGET));
        reference(dev(D_TARGET));
        set_dev(KEPT_DEPTH, dev(D_DEPTH));
        if (dev(D_DEPTH)) reference(dev(D_DEPTH));
        set_dev(KEPT_TEXTURE, dev(D_TEXTURE));
        if (dev(D_TEXTURE)) reference(dev(D_TEXTURE));
        for (i = 0; i < 6; i++) set_dev(KEPT_VIEWPORT + i * 4u, dev(D_VIEWPORT + i * 4u));
        set_target(front, 0, 0x001A0710u);
        set_texture(0, dev(D_BACK));
        /* The chip was told to flip first and copied after it, in the blank:
         * what it showed is this copy. The host shows what is there when told. */
        if (s_mode != MODE_LIVE) present_now();
        if (flags & 1u) copy_picture(NULL, NULL);
        if (s_mode == MODE_LIVE) {
            if (s_movie.on) {
                set_texture(0, s_movie.surface);
                copy_picture(s_movie.from, s_movie.to);
            }
            present_now();
        }
    }
    if (flags & 4u) {
        set_target(dev(KEPT_TARGET), dev(KEPT_DEPTH), DEV + KEPT_VIEWPORT);
        release(dev(KEPT_TARGET));
        if (dev(KEPT_DEPTH)) release(dev(KEPT_DEPTH));
        kept = dev(KEPT_TEXTURE);
        set_texture(0, kept);
        if (kept) release(kept);
    }
}

static void swap(uint32_t flags)
{
    uint32_t count = dev(D_BUFFER_COUNT), back = dev(D_BACK), front, presents, i;
    if (!flags) flags = 5;
    /* No more than a frame ahead of the one being drawn. */
    if (!(dev(D_FLAGS) & F_COPY_SWAP) || (flags & 3u)) {
        fence();
        presents = dev(D_PRESENTS);
        if (dev(D_PRESENT_TIME + ((presents - 1u) & 1u) * 4u)) block(dev(D_PRESENT_TIME + ((presents - 1u) & 1u) * 4u));
        if (s_mode == MODE_LIVE) set_dev(D_PRESENTS, presents + 1u);
    }
    if (dev(D_FLAGS) & F_COPY_SWAP) copy_swap(flags);
    else {
        /* The buffers' memory goes round; the surfaces stay. */
        uint32_t data = M32(dev(D_BACK + (count - 1u) * 4u) + 4u);
        uint32_t lock = M32(dev(D_BACK + (count - 1u) * 4u) + 8u);
        for (i = count - 1u; i > 0; i--) {
            uint32_t to = dev(D_BACK + i * 4u), from = dev(D_BACK + (i - 1u) * 4u);
            put(to + 4u, M32(from + 4u));
            put(to + 8u, M32(from + 8u));
        }
        put(back + 4u, data);
        put(back + 8u, lock);
        if (dev(D_TARGET) != back && rs(127) != 0x80000000u) set_dev(D_FLAGS, dev(D_FLAGS) | F_FLIP_LATER);
        else present_now();
        GPU_SET(color_offset, data);
    }
    if (flags & 4u) {
        uint32_t time;
        front = dev(D_FRONT);
        if (M32(front + 20u)) front = M32(front + 20u);
        put(front + 8u, dev(D_TIME));
        time = fence();
        if (s_mode == MODE_LIVE) set_dev(D_PRESENT_TIME + (dev(D_PRESENTS) & 1u) * 4u, time);
    }
    if (s_mode == MODE_LIVE && dev(0) != s_unused_commands) command_room("the frame");
    /* The game reads the pads next. In a menu, not before it has to: the
     * answer is on the screen up to three frames sooner (issue #63). */
    if (s_mode == MODE_LIVE && video_settings_menu_open()) xbox_GpuLateStart();
}
D3D_NAMED(001947C0, sub_001947C0_gen, 1, swap(ARG(0)))

/* ── Starting ───────────────────────────────────────────────── */

/* What the library's start-up left in the device before native code takes
 * part: everything a draw could use. */
static void take_over(void)
{
    static const float zero[4] = {0, 0, 0, 0}, eye[4] = {0, 0, 0, 1};
    uint32_t i;
    GPU_SET(composite_valid, 0xFFFFu);
    GPU_SET(depth_range_valid, 3);
    GPU_SET(combiners_configured, 1);
    GPU_SET(shader_eye_vector_valid, 7);
    GPU_SET(constant_load, 0);
    GPU_PUT(fog_plane, zero, 16);
    constants(56, eye, 1);
    for (i = 0; i < 4; i++) TEX_SET(i, control0_valid, 1);
    /* the library's own order: matrices, render states, texture states */
    constant_mode(0);
    if (dev(D_VS)) set_vertex_shader(dev(D_VS_HANDLE) ? dev(D_VS_HANDLE) : 2u);
    set_target(dev(D_TARGET), dev(D_DEPTH), DEV + D_VIEWPORT);
    for (i = 0; i < 57; i++) {
        uint32_t method = M32(0x001FA5B0u + i * 4u) & 0x1FFCu;
        plain_state(method, rs(i));
    }
    for (; i < 83; i++) plain_state(M32(0x001FA5B0u + i * 4u) & 0x1FFCu, rs(i));
    skinning(rs(137));
    fog_color(rs(138));
    two_sided(rs(141));
    normalize_normals(rs(142));
    depth_enable(rs(143));
    stencil_enable(rs(144));
    stencil_fail(rs(145));
    front_face(rs(146));
    texture_factor(rs(148));
    shadow_function(rs(156));
    GPU_SET(shader_other_stage_input, 0x210000u);
    all_bump_states();
    for (i = 0; i < 4; i++) {
        TEX_SET(i, border_color, ts(i, 29));
        TEX_SET(i, color_key, ts(i, 30));
        TEX_SET(i, control0, 0);
        texcoord_index(i, ts(i, 28));
    }
}

/* ── Without the chip ───────────────────────────────────────── */

/* The library's lowest layer started the chip, answered its interrupts and
 * stopped it again. With native drawing there is none (xbox_Nv2aNone): what
 * the layer keeps for the rest of the library is set up here, and the rest of
 * it has nothing to do. */
extern int xbox_SetVblankRoutine(void (*routine)(void));
extern int xbox_KeObjectSignal(uint32_t guest_va);
typedef void (*guest_function)(void);
extern guest_function recomp_lookup(uint32_t va);
extern guest_function recomp_lookup_manual(uint32_t va);

#define WITHOUT_CHIP(addr, args, value)                                          \
    extern void sub_##addr##_gen(void);                                          \
    void sub_##addr(void)                                                        \
    {                                                                            \
        if (!s_no_chip) { sub_##addr##_gen(); return; }                          \
        g_eax = (value);                                                         \
        g_esp += 4u + (args) * 4u;                                               \
    }

/* Every vertical blank, on the kernel's timer thread: counted, the event
 * BlockUntilVerticalBlank waits for, and the game's own routine, given {blanks,
 * flips, 2 if a blank came with no new picture}. */
static void vertical_blank(void)
{
    uint32_t blanks = dev(D_BLANKS) + 1u, flags = 0, callback, stack = g_esp;
    M32(DEV + D_BLANKS) = blanks;
    if (dev(D_BLANK_MISSED) == blanks) {
        M32(DEV + D_BLANK_MISSED) = blanks + 1u;
        flags = 2;
    }
    xbox_KeObjectSignal(DEV + D_BLANK_EVENT);
    callback = dev(D_BLANK_CALLBACK);
    if (callback) {
        guest_function routine = recomp_lookup_manual(callback);
        if (!routine) routine = recomp_lookup(callback);
        if (!routine) return;
        M32(stack - 12u) = blanks;
        M32(stack - 8u) = dev(D_FLIPS);
        M32(stack - 4u) = flags;
        M32(stack - 16u) = stack - 12u;
        M32(stack - 20u) = 0;
        g_esp = stack - 20u;
        routine();
        g_esp = stack;
    }
}

static uint32_t start_miniport(void)
{
    uint32_t m = DEV + D_MINIPORT, i, table;
    static const uint32_t events[2] = {0x194, 0x1A4};
    M32(m) = 0xFD000000u;                           /* a name for the display, to the kernel's calls */
    for (i = 0; i < 2; i++) {                       /* two events, set and with no one waiting */
        uint32_t event = m + events[i], list = event + 8u;
        M8(event) = 0;
        M8(event + 2u) = 4;
        M32(event + 4u) = 1;
        M32(list) = M32(list + 4u) = list;
    }
    for (table = 0; table < 2; table++)             /* the gamma ramps */
        for (i = 0; i < 0x300u; i++) M8(m + 0x1DCu + table * 0x300u + i) = (uint8_t)i;
    M32(m + 0xA0u) = 1;
    M32(m + 0x820u) = M32(m + 0x824u) = 0;
    M32(m + 0x840u) = M32(m + 0x844u) = 0xFFFFFFFFu;
    return 1;
}

static uint32_t start_channel(uint32_t out)
{
    M32(out) = CHANNEL;
    return 1;
}

/* A tile was how the chip packed a surface in memory: kept for GetTile. */
static uint32_t set_tile(uint32_t index, uint32_t tile)
{
    uint32_t to = DEV + 0x2260u + index * 24u, i;
    int none = !tile || !M32(tile + 4u);
    for (i = 0; i < 6; i++) M32(to + i * 4u) = none ? 0 : M32(tile + i * 4u);
    if (!none && !(M32(tile) & 0x80000000u)) M32(to + 16u) = M32(to + 20u) = 0;
    return 0;
}

WITHOUT_CHIP(0019E3B6, 0, start_miniport())
WITHOUT_CHIP(0019E0EB, 5, 1)                        /* a DMA object */
WITHOUT_CHIP(0019DE73, 5, start_channel(ARG(4)))
WITHOUT_CHIP(0019DED6, 1, 1)                        /* an object into the channel */
WITHOUT_CHIP(0019E1BA, 3, 1)                        /* an engine's object */
WITHOUT_CHIP(0019E2B5, 0, (g_edx = 0))              /* the chip's clock */
WITHOUT_CHIP(0019E2E8, 3, 0)                        /* its alarm */
WITHOUT_CHIP(0019E7C8, 0, 0)                        /* the end */
WITHOUT_CHIP(00195430, 2, set_tile(ARG(0), ARG(1)))
WITHOUT_CHIP(00197FA0, 5, (movie_update(ARG(0), ARG(1), ARG(2)), 0))
WITHOUT_CHIP(00198120, 1, movie_off())
D3D_LIVE(001952F0, 0, reached_time() != dev(D_TIME) - 2u)

extern void sub_001965F0_gen(void);
void sub_001965F0(void)                     /* CreateDevice */
{
    int mode = native_d3d_without_chip() ? MODE_LIVE : wanted_mode();
    uint32_t result, serial, i;
    if (mode == MODE_LIVE) {
        if (!xbox_GpuStart(GPU_QUEUE_DRAW)) exit(1);        /* it said why */
        s_mode = MODE_OFF;                  /* a device again: from the start */
    }
    s_inside++;
    sub_001965F0_gen();
    s_inside--;
    result = g_eax;
    if (mode == MODE_OFF || s_mode != MODE_OFF || (int32_t)result < 0) return;
    if (mode == MODE_COMPARE && !xbox_GpuStart(GPU_QUEUE_COMPARE)) return;
    s_logging = 1;                          /* the device itself stays as the library made it */
    s_log_count = 0;
    take_over();
    s_logging = 0;
    for (i = s_log_count; i-- > 0;) M32(s_log[i].va) = s_log[i].was;
    if (mode == MODE_LIVE) {
        M32(DIRTY) |= 0x7F7Fu;
        serial = xbox_GpuFence();
        s_time_base = dev(D_TIME) - 2u - 2u * serial;
        s_unused_commands = dev(0);
        xbox_SetVblankRoutine(vertical_blank);
    }
    s_mode = mode;
    fprintf(stderr, "[D3D] native library: %s\n", mode == MODE_LIVE ? "in use" : "compared with the game's own");
    if (mode == MODE_LIVE) clear(0, 0, 3, 0, 1.0f, 0);      /* the start-up's own */
    g_eax = result;
}

/* A quick save's part (quick_save.c). The library's time goes on from the
 * save's, the host's fences from their own: all before the load is done. */
void native_d3d_state(XboxState *state)
{
    uint32_t time = dev(D_TIME);
    if (!xbox_StateBlock(state, "d3d", 1)) {
        xbox_StateRefuse(state, "it was made by another version");
        return;
    }
    xbox_StateValue(state, &time, sizeof time);
    xbox_StateBytes(state, &s_attributes, sizeof s_attributes);
    xbox_StateBytes(state, &s_depth_bias, sizeof s_depth_bias);
    xbox_StateBytes(state, s_strides, sizeof s_strides);
    xbox_StateBytes(state, &s_formats_lost, sizeof s_formats_lost);
    xbox_StateBytes(state, &s_unused_commands, sizeof s_unused_commands);
    xbox_StateBytes(state, &s_movie, sizeof s_movie);
    if (state->pass != XBOX_STATE_LOAD) return;
    s_time_base = time - 2u - 2u * xbox_GpuFence();
    s_since_fence = 0;
}
