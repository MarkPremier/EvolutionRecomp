/* The native mixer (native_sound.c) beside the emulated chip's voice
 * processor: the same sounds, set in the same way, have to come out the same.
 * Then what only the mixer promises. Generated sound, no game. */
#include <assert.h>
#include "../../../xboxrecomp_fork/src/apu/apu_vp.c"

static uint8_t ram[1u << 20];
MCPXAPUState *g_state;
struct McpxApuDebug g_dbg, g_dbg_cache;
int g_dbg_voice_monitor = -1;
uint64_t g_dbg_muted_voices[4];
__declspec(thread) uint32_t g_esp;
ptrdiff_t g_xbox_mem_offset;

/* A quick save of the mixer's alone, in memory (test_saved). */
#include "kernel/state_save.h"
static uint8_t s_state[4u << 20];
void xbox_SoundHold(int on);
void xbox_SoundState(XboxState *state);
ptrdiff_t xbox_GetMemoryOffset(void) { return g_xbox_mem_offset; }
int xbox_StateBlock(XboxState *state, const char *name, uint32_t version) { (void)state; (void)name; (void)version; return 1; }
void xbox_StateRefuse(XboxState *state, const char *why) { state->refused = why; }
void xbox_StateValue(XboxState *state, void *data, size_t bytes)
{
    assert(state->at + bytes <= sizeof s_state);
    if (state->pass == XBOX_STATE_SAVE) memcpy(s_state + state->at, data, bytes);
    else memcpy(data, s_state + state->at, bytes);
    state->at += bytes;
}
void xbox_StateBytes(XboxState *state, void *data, size_t bytes)
{
    if (state->pass == XBOX_STATE_CHECK) state->at += bytes;
    else xbox_StateValue(state, data, bytes);
}
static MCPXAPUState *s_chip;
static float s_chip_bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], s_bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME];

#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

uint8_t *mcpx_apu_ram_address(uint64_t address, uint32_t bytes)
{
    CHECK(address + bytes <= sizeof ram);
    return ram + address;
}
void mcpx_apu_wake(MCPXAPUState *d) { (void)d; }
uint8_t *mcpx_apu_ds_address(uint64_t address, uint32_t bytes) { return mcpx_apu_ram_address(address, bytes); }
void mcpx_apu_ram_copy(uint64_t address, void *destination, uint32_t bytes)
{
    memcpy(destination, mcpx_apu_ram_address(address, bytes), bytes);
}

#define DATA 0x40000u

/* One voice as the title would set it on the chip. */
typedef struct Sound {
    const char *name;
    uint16_t voice;
    int adpcm, bits, channels, pitch;
    int low_pass, stream, place;
    uint32_t samples;
    int32_t loop;
    double close;          /* what is left of the difference, dB under the sound */
} Sound;

static void reg(uint16_t v, uint32_t at, uint32_t value) { ds_stl(0x1000 + v * NV_PAVS_SIZE + at, value); }

static void programme(uint32_t bytes)     /* hum, whistle and hiss, as bytes of any format */
{
    uint32_t noise = 12345;
    for (uint32_t i = 0; i < bytes / 2; i++) {
        noise = noise * 1664525u + 1013904223u;
        ((int16_t *)(ram + DATA))[i] = (int16_t)(9000 * sin(i * 0.031) + 5000 * sin(i * 0.71) + (int16_t)(noise >> 16) / 8);
    }
}

static void adpcm_blocks(uint32_t bytes)  /* any nibbles are a sound; quiet ones */
{
    uint32_t noise = 777;
    for (uint32_t i = 0; i < bytes; i++) {
        noise = noise * 1664525u + 1013904223u;
        ram[DATA + i] = (uint8_t)(noise >> 24 & 0xBBu);
    }
}

static void set_both(const Sound *s)
{
    const uint16_t v = s->voice;
    const uint32_t size = s->bits == 8 ? 0 : s->bits == 16 ? 1 : s->bits == 24 ? 2 : 3;
    const uint32_t container = s->adpcm ? 2 : s->bits == 8 ? 0 : s->bits == 16 ? 1 : 3;
    static const uint8_t bins[8] = {0, 1, 2, 4, 5, 3, 10, 11};
    uint16_t volume[8] = {0, 300, 640, 1000, 200, 100, 0xFFF, 50};
    const int16_t cutoff[2] = {-9000, -9000};
    const uint16_t damping[2] = {0x6000, 0x6000};
    XboxSoundFormat format = {(uint8_t)s->adpcm, (uint8_t)s->bits, (uint8_t)s->channels, (uint8_t)s->channels};
    uint32_t fmt = container << 30 | size << 28 | (s->channels == 2) << 27 | (s->loop >= 0) << 25 | (uint32_t)s->stream << 24 |
                   1u << 23 | (uint32_t)(s->channels - 1) << 16 | 11u << 5 | 10u;

    memset(ram, 0, DATA);
    memset(s_chip->vp.ends, 0, sizeof s_chip->vp.ends);
    memset(s_chip->vp.tails, 0, sizeof s_chip->vp.tails);
    memset(&s_chip->vp.filters[v].hrtf, 0, sizeof s_chip->vp.filters[v].hrtf);
    s_chip->regs[NV_PAPU_VPVADDR] = 0x1000;
    s_chip->regs[NV_PAPU_FENADDR] = 0x20000;
    s_chip->regs[NV_PAPU_VPSGEADDR] = 0x30000;
    s_chip->regs[NV_PAPU_VPSSLADDR] = 0x38000;
    s_chip->regs[NV_PAPU_TVL2D] = v;
    s_chip->regs[NV_PAPU_TVL3D] = s_chip->regs[NV_PAPU_TVLMP] = 0xFFFF;
    for (uint32_t p = 0; p < 128; p++) ds_stl(0x30000 + p * 8, DATA + p * 4096);
    s_chip->vp.hrtf_submix[0] = 6; s_chip->vp.hrtf_submix[1] = 8; s_chip->vp.hrtf_submix[2] = 7; s_chip->vp.hrtf_submix[3] = 9;
    memset(s_chip->vp.submix_headroom, 1, sizeof s_chip->vp.submix_headroom);

    reg(v, NV_PAVS_VOICE_CFG_VBIN, 0u | 1u << 5 | 2u << 10 | 4u << 16 | 5u << 21 | 3u << 26);
    reg(v, NV_PAVS_VOICE_CFG_FMT, fmt);
    reg(v, NV_PAVS_VOICE_CFG_MISC, (uint32_t)s->low_pass << 16);
    reg(v, NV_PAVS_VOICE_CFG_HRTF_TARGET, 0xFFFF);
    reg(v, NV_PAVS_VOICE_CUR_PSH_SAMPLE, s->loop >= 0 ? (uint32_t)s->loop : 0);
    reg(v, NV_PAVS_VOICE_PAR_NEXT, s->samples - 1);
    reg(v, NV_PAVS_VOICE_TAR_VOLA, (uint32_t)volume[0] << 4 | (volume[6] & 0xFu) | (uint32_t)volume[1] << 20 | (volume[7] & 0xFu) << 16);
    reg(v, NV_PAVS_VOICE_TAR_VOLB, (uint32_t)volume[2] << 4 | (volume[6] >> 4 & 0xFu) | (uint32_t)volume[3] << 20 | (volume[7] >> 4 & 0xFu) << 16);
    reg(v, NV_PAVS_VOICE_TAR_VOLC, (uint32_t)volume[4] << 4 | (volume[6] >> 8 & 0xFu) | (uint32_t)volume[5] << 20 | (volume[7] >> 8 & 0xFu) << 16);
    reg(v, NV_PAVS_VOICE_TAR_FCA, (uint16_t)cutoff[0] | (uint32_t)damping[0] << 16);
    reg(v, NV_PAVS_VOICE_TAR_FCB, (uint16_t)cutoff[1] | (uint32_t)damping[1] << 16);
    reg(v, NV_PAVS_VOICE_TAR_PITCH_LINK, (uint32_t)(uint16_t)s->pitch << 16 | 0xFFFF);
    voice_set_mask(s_chip, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 1);

    xbox_sound_reset();
    for (int b = 0; b < 32; b++) xbox_SoundHeadroom(b, 1);
    xbox_SoundFormat(v, &format);
    xbox_SoundBins(v, bins);
    xbox_SoundVolumes(v, volume);
    xbox_SoundPitch(v, s->pitch);
    xbox_SoundLowPass(v, s->low_pass, cutoff, damping);
    if (s->place) {
        uint8_t tap[2][31];
        for (int k = 0; k < 31; k++) {
            tap[0][k] = (uint8_t)((k * 37 + 11) % 100 / (1 + k / 4) | (k & 1) << 7);
            tap[1][k] = (uint8_t)((k * 53 + 5) % 90 / (1 + k / 3) | (k % 3 == 1) << 7);
            s_chip->vp.hrtf.current_entry = 3;
            set_hrir_coeff_tar(s_chip, 0, k, tap[0][k]);
            set_hrir_coeff_tar(s_chip, 1, k, tap[1][k]);
        }
        s_chip->vp.hrtf.entries[3].itd = -7.0f;
        hrtf_filter_set_target_params(&s_chip->vp.filters[v].hrtf, s_chip->vp.hrtf.entries[3].hrir, -7.0f);
        reg(v, NV_PAVS_VOICE_CFG_HRTF_TARGET, 3);
        xbox_SoundPlace(v, tap[0], tap[1], -7);
    }
    if (s->stream) {                      /* three packets in the first slot, one in the second */
        const uint32_t bytes = s->adpcm ? 36u * s->channels : (uint32_t)(s->bits / 8 * s->channels), unit = s->adpcm ? 64 : 1;
        uint32_t at = 0;
        xbox_SoundStream(v);
        for (int p = 0; p < 4; p++) {
            const uint32_t n = s->samples / 4 / 64 * 64;
            ds_stl(0x38000 + (uint32_t)(p < 3 ? p : 16) * 8, DATA + at / unit * bytes);
            ds_stl(0x38004 + (uint32_t)(p < 3 ? p : 16) * 8, n | container << 16 | (uint32_t)(s->channels - 1) << 18 | (s->channels == 2) << 23);
            CHECK(xbox_SoundPacket(v, p == 3, ram + DATA + at / unit * bytes, n));
            at += n;
        }
        s_chip->vp.ssl[v].base[0] = 0; s_chip->vp.ssl[v].count[0] = 3;
        s_chip->vp.ssl[v].base[1] = 16; s_chip->vp.ssl[v].count[1] = 1;
        s_chip->vp.ssl[v].ssl_index = s_chip->vp.ssl[v].ssl_seg = 0;
        xbox_SoundCommit(&v, 1, 0);
        xbox_SoundCommit(&v, 1, 1);
    } else {
        xbox_SoundBuffer(v, ram + DATA, s->samples, s->loop);
    }
    voice_reset_filters(s_chip, v);
    xbox_SoundStart(&v, 1, 0, 0, -1);
}

static void block(uint16_t v)
{
    const int slot = s_chip->vp.ssl[v].ssl_index;
    memset(s_chip_bins, 0, sizeof s_chip_bins);
    mcpx_apu_vp_frame(s_chip, s_chip_bins);
    if (s_chip->vp.ssl[v].ssl_index != slot) s_chip->vp.ssl[v].count[slot] = 0;   /* as DirectSound does when told */
    memset(s_bins, 0, sizeof s_bins);
    xbox_sound_mix(s_bins);
}

static void test_same(void)
{
    static const Sound k_sounds[] = {
        {"16 bits, looping",         100, 0, 16, 1,     0, 0, 0, 0, 5000,  700, 100},
        {"16 bits at 22 kHz",        101, 0, 16, 1,  4596, 0, 0, 0, 6000,    0, 100},
        {"stereo, raised in pitch",  102, 0, 16, 2, -1500, 0, 0, 0, 9000, 1000, 100},
        {"8 bits",                   103, 0,  8, 1,  4096, 0, 0, 0, 5000,    0, 100},
        {"32 bits, stereo",          104, 0, 32, 2,     0, 0, 0, 0, 5000,    0, 100},
        {"ADPCM",                    105, 1, 16, 1,  4596, 0, 0, 0, 6400,  640, 100},
        {"ADPCM, stereo",            106, 1, 16, 2,   500, 0, 0, 0, 6400,    0, 100},
        {"through its low-pass",     107, 0, 16, 1,   500, 1, 0, 0, 6000,    0, 100},
        {"stereo through it",        108, 0, 16, 2,   500, 1, 0, 0, 6000,    0, 100},
        {"a stream",                 109, 0, 16, 2,   500, 0, 1, 0, 12800,  -1, 100},
        {"a stream of ADPCM",        110, 1, 16, 2,  4596, 0, 1, 0, 6400,   -1, 100},
        {"placed in space",           10, 0, 16, 1,  1000, 0, 0, 1, 9000,    0, 60},
        {"placed, with its low-pass", 11, 1, 16, 1,  4596, 1, 0, 1, 6400,    0, 60},
    };
    int failed = 0;
    for (int i = 0; i < (int)(sizeof k_sounds / sizeof *k_sounds); i++) {
        const Sound *s = &k_sounds[i];
        double power = 0, apart = 0, chip = 0, under;
        if (s->adpcm) adpcm_blocks(0x80000); else programme(0x80000);
        set_both(s);
        for (int n = 0; n < 150; n++) {
            block(s->voice);
            if (s->place && n < 60) continue; /* the chip's filters come from nothing, the mixer's start there */
            for (int b = 0; b < NUM_MIXBINS; b++)
                for (int k = 0; k < NUM_SAMPLES_PER_FRAME; k++) {
                    const double x = s_chip_bins[b][k], y = s_bins[b][k];
                    chip += x * x; power += y * y; apart += (x - y) * (x - y);
                }
        }
        under = 10 * log10((chip + 1e-30) / (apart + 1e-30));
        printf("  %-26s %6.1f dB apart, levels %.3f dB\n", s->name, under, 10 * log10((power + 1e-30) / (chip + 1e-30)));
        if (under < s->close || chip < 1e-3) failed = 1;
    }
    CHECK(!failed);
    puts("PASS: the native mixer plays each kind of sound as the emulated chip does");
}

/* ---- what only the mixer promises ---- */

static int16_t s_flat[48000];

static float mixed(int bin)               /* one block; its last sample there */
{
    memset(s_bins, 0, sizeof s_bins);
    xbox_sound_mix(s_bins);
    return s_bins[bin][NUM_SAMPLES_PER_FRAME - 1];
}

static void flat_voice(uint16_t v, uint32_t samples, int32_t loop)
{
    static const uint8_t bins[8] = {0};
    const uint16_t volume[8] = {0, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF};
    const XboxSoundFormat format = {0, 16, 1, 1};
    xbox_SoundFormat(v, &format);
    xbox_SoundBins(v, bins);
    xbox_SoundVolumes(v, volume);
    xbox_SoundBuffer(v, (const uint8_t *)s_flat, samples, loop);
}

static void test_control(void)
{
    const uint16_t both[2] = {100, 101}, one = 100;
    uint32_t before;
    for (int i = 0; i < 48000; i++) s_flat[i] = 8192;            /* a quarter */
    xbox_sound_reset();
    flat_voice(100, 48000, 0);
    flat_voice(101, 48000, 0);
    CHECK(mixed(0) == 0.0f);
    xbox_SoundStart(both, 2, 0, 1, -1);                          /* paused: not a sound */
    CHECK(mixed(0) == 0.0f && xbox_SoundPosition(100) == 0);
    xbox_SoundPause(both, 2, 0);
    for (int i = 0; i < 20; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5] - 0.5f) < 1e-3f);
    CHECK(xbox_SoundPosition(100) == xbox_SoundPosition(101) && xbox_SoundPosition(100) > 0);

    xbox_SoundPause(&one, 1, 1);
    mixed(0);
    before = xbox_SoundPosition(100);
    CHECK(s_bins[0][0] > 0.4f && s_bins[0][31] < s_bins[0][0]);  /* it dies away and does not step */
    for (int i = 0; i < 20; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5] - 0.25f) < 1e-3f && xbox_SoundPosition(100) == before);
    xbox_SoundSeek(&one, 1, 30000);
    CHECK(xbox_SoundPosition(100) == 30000);
    xbox_SoundPause(&one, 1, 0);
    mixed(0);
    CHECK(xbox_SoundPosition(100) >= 30000 && xbox_SoundPosition(100) < 31000);

    xbox_SoundStop(both, 2);
    for (int i = 0; i < 40; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5]) < 1e-5f && !xbox_SoundEvents(100) && !xbox_sound_waiting());
    puts("PASS: sounds started together stay together; pause, jump and stop leave no step");
}

static void test_finish(void)
{
    const uint16_t one = 100;
    int blocks = 0;
    xbox_sound_reset();
    flat_voice(100, 320, -1);
    xbox_SoundStart(&one, 1, 0, 0, -1);
    while (!xbox_SoundEvents(100) && blocks < 100) { mixed(0); blocks++; }
    CHECK(xbox_SoundEvents(100) == XBOX_SOUND_FINISHED && xbox_sound_waiting());
    CHECK(blocks >= 10 && blocks < 30 && xbox_SoundPosition(100) < 320);
    xbox_SoundHeard(100, XBOX_SOUND_FINISHED);
    CHECK(!xbox_SoundEvents(100) && !xbox_sound_waiting());

    flat_voice(100, 48000, 0);                                   /* looping, until it is let go */
    xbox_SoundStart(&one, 1, 0, 0, -1);
    for (int i = 0; i < 20; i++) mixed(0);
    xbox_SoundRelease(&one, 1, 10);
    for (blocks = 0; !xbox_SoundEvents(100) && blocks < 100; blocks++) {
        const float was = s_bins[0][NUM_SAMPLES_PER_FRAME - 1];
        CHECK(mixed(0) <= was + 1e-4f);
    }
    CHECK(xbox_SoundEvents(100) == XBOX_SOUND_FINISHED && blocks == 11);
    xbox_SoundFree(100);
    CHECK(!xbox_SoundEvents(100));

    for (int late = 8; late < 16; late++) {                      /* played again as it ends */
        flat_voice(100, 320, -1);
        xbox_SoundStart(&one, 1, 0, 0, -1);
        for (int i = 0; i < late; i++) mixed(0);
        flat_voice(100, 48000, 0);
        xbox_SoundSeek(&one, 1, 0);
        for (int i = 0; i < 20; i++) mixed(0);
        CHECK(xbox_SoundEvents(100) || fabsf(s_bins[0][5] - 0.25f) < 1e-3f);
        xbox_SoundFree(100);
    }
    puts("PASS: a sound tells of its end once it has been heard, and one let go dies away");
}

static void test_stream(void)
{
    const uint16_t one = 100;
    const uint8_t *data = (const uint8_t *)s_flat;
    int n = 0;
    xbox_sound_reset();
    flat_voice(100, 0, -1);
    xbox_SoundStream(100);
    for (int i = 0; i < 20; i++) n += xbox_SoundPacket(100, 0, data, 64);
    CHECK(n == XBOX_SOUND_PACKETS);
    xbox_SoundCommit(&one, 1, 0);
    CHECK(!xbox_SoundPacket(100, 0, data, 64));                  /* it is being played */
    xbox_SoundStart(&one, 1, 0, 0, -1);
    for (n = 0; !xbox_SoundEvents(100) && n < 200; n++) mixed(0);
    CHECK(xbox_SoundEvents(100) == XBOX_SOUND_SLOT0 && n >= 28 && n <= 34);
    for (int i = 0; i < 60; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5]) < 1e-4f && xbox_SoundEvents(100) == XBOX_SOUND_SLOT0);   /* late: silence, and no end */
    CHECK(xbox_SoundPacket(100, 1, data, 6400));
    xbox_SoundCommit(&one, 1, 1);
    for (int i = 0; i < 20; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5] - 0.25f) < 1e-3f);
    xbox_SoundDrop(100, 0);
    CHECK(!xbox_SoundEvents(100));
    xbox_SoundDrop(100, 1);                                      /* taken back in the middle */
    CHECK(xbox_SoundPosition(100) == 0);
    puts("PASS: a stream says which slot is free, waits in silence for the next, and gives packets back");
}

static void test_submix(void)
{
    const uint16_t source = 100, into = 101;
    xbox_sound_reset();
    flat_voice(100, 48000, 0);
    flat_voice(101, 0, -1);
    { static const uint8_t bins[8] = {20, 20, 20, 20, 20, 20, 20, 20}; xbox_SoundBins(100, bins); }
    xbox_SoundSubmix(101, 20, 1);
    { const uint16_t half[8] = {385, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF}; xbox_SoundVolumes(101, half); }
    xbox_SoundStart(&into, 1, 0, 0, -1);
    xbox_SoundStart(&source, 1, 0, 0, 101);
    for (int i = 0; i < 20; i++) mixed(0);
    CHECK(fabsf(s_bins[0][5] - 0.125f) < 1e-3f && s_bins[20][5] == 0.0f);
    puts("PASS: a submix plays what was mixed into it in the same block, and leaves its bin empty");
}

static void test_fault(void)
{
    const uint16_t both[2] = {100, 101};
    uint8_t *gone = VirtualAlloc(NULL, 4096, MEM_RESERVE, PAGE_NOACCESS);
    int faults = 0;
    CHECK(gone);
    xbox_sound_reset();
    flat_voice(100, 48000, 0);
    flat_voice(101, 48000, 0);
    xbox_SoundBuffer(100, gone, 2048, 0);
    xbox_SoundStart(both, 2, 0, 0, -1);
    for (int i = 0; i < 20; i++) {
        __try { mixed(0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { faults++; xbox_sound_faulted(); }
    }
    CHECK(faults == 1 && xbox_SoundEvents(100) == XBOX_SOUND_FINISHED);
    CHECK(fabsf(s_bins[0][5] - 0.25f) < 1e-3f);
    xbox_SoundStop(both, 2);                                     /* no lock was left held */
    VirtualFree(gone, 0, MEM_RELEASE);
    puts("PASS: a sound whose data is gone is stopped, and the others play on");
}

/* The title's threads at it while it mixes. */
static void state_pass(int pass)
{
    XboxState state = {0};
    state.pass = pass;
    xbox_SoundHold(1);
    xbox_SoundState(&state);
    xbox_SoundHold(0);
    CHECK(!state.refused);
}

#define AFTER 120                         /* blocks heard after the save */

static void heard(float *out, int bin)
{
    for (int n = 0; n < AFTER; n++) {
        memset(s_bins, 0, sizeof s_bins);
        xbox_sound_mix(s_bins);
        memcpy(out + n * NUM_SAMPLES_PER_FRAME, s_bins[bin], sizeof s_bins[bin]);
    }
}

/* How far `b`, `lag` samples late, is under `a`, in dB. */
static double under_at(const float *a, const float *b, double lag)
{
    const int whole = (int)floor(lag);
    double sinc[64], power = 0, apart = 0;
    for (int t = 0; t < 64; t++) {
        const double x = t - 31 - (lag - whole), w = cos(3.14159265358979 * x / 66);
        sinc[t] = (fabs(x) < 1e-9 ? 1 : sin(3.14159265358979 * x) / (3.14159265358979 * x)) * w * w;
    }
    for (int k = 10 * NUM_SAMPLES_PER_FRAME; k < (AFTER - 10) * NUM_SAMPLES_PER_FRAME; k++) {
        double y = 0;
        for (int t = 0; t < 64; t++) y += sinc[t] * b[k + whole + t - 31];
        power += (double)a[k] * a[k]; apart += (a[k] - y) * (a[k] - y);
    }
    return power < 1e-6 ? -999 : 10 * log10(power / (apart + 1e-30));
}

/* Saved in the middle and put back over other sounds, with the guest's memory
 * at another address, each sound goes on where it was. */
static void test_saved(void)
{
    static const Sound k_sounds[] = {
        {"looping",       100, 0, 16, 1,    0, 0, 0, 0, 5000, 700, 30},
        {"at 22 kHz",     101, 0, 16, 1, 4596, 0, 0, 0, 6000,   0, 30},
        {"ADPCM",         105, 1, 16, 2,  500, 0, 0, 0, 6400,   0, 30},
        {"with low-pass", 107, 0, 16, 1,  500, 1, 0, 0, 6000,   0, 30},
        {"a stream",      109, 0, 16, 2,  500, 0, 1, 0, 25600, -1, 30},
        {"placed",         10, 0, 16, 1, 1000, 0, 0, 1, 9000,   0, 25},
    };
    static float before[AFTER * NUM_SAMPLES_PER_FRAME], after[AFTER * NUM_SAMPLES_PER_FRAME];
    static uint8_t moved[sizeof ram];
    int failed = 0;
    for (int i = 0; i < (int)(sizeof k_sounds / sizeof *k_sounds); i++) {
        const Sound *s = &k_sounds[i];
        const uint16_t other = 120;
        const int bin = s->place ? 6 : 0;
        double best = -999, lag_best = 0;
        uint32_t at;
        if (s->adpcm) adpcm_blocks(0x80000); else programme(0x80000);
        g_xbox_mem_offset = (ptrdiff_t)ram;
        set_both(s);
        for (int n = 0; n < 60; n++) { memset(s_bins, 0, sizeof s_bins); xbox_sound_mix(s_bins); }
        at = xbox_SoundPosition(s->voice);
        state_pass(XBOX_STATE_SAVE);
        heard(before, bin);
        xbox_SoundStop(&s->voice, 1);                            /* and something else is playing */
        flat_voice(other, 48000, 0);
        xbox_SoundStart(&other, 1, 0, 0, -1);
        heard(after, 0);
        CHECK(fabsf(s_bins[0][5] - 0.125f) < 1e-3f);
        state_pass(XBOX_STATE_CHECK);                            /* changes nothing */
        heard(after, 0);
        CHECK(fabsf(s_bins[0][5] - 0.125f) < 1e-3f);
        memcpy(moved, ram, sizeof ram);
        memset(ram, 0, sizeof ram);
        g_xbox_mem_offset = (ptrdiff_t)moved;
        state_pass(XBOX_STATE_LOAD);
        CHECK(xbox_SoundPosition(s->voice) == at);
        heard(after, bin);
        for (double lag = -96; lag <= 96; lag += 0.25) {         /* the resampler starts afresh: how far off */
            const double under = under_at(before, after, lag);
            if (under > best) { best = under; lag_best = lag; }
        }
        for (double step = 0.125; step > 0.001; step /= 2) {
            const double less = under_at(before, after, lag_best - step), more = under_at(before, after, lag_best + step);
            if (less > best && less >= more) { best = less; lag_best -= step; }
            else if (more > best) { best = more; lag_best += step; }
        }
        printf("  %-26s %6.1f dB apart, %.2f ms off\n", s->name, best, lag_best / 48.0);
        if (best < s->close || fabs(lag_best) > 48) failed = 1;
        xbox_sound_reset();
    }
    CHECK(!failed);
    puts("PASS: a saved sound goes on where it was, over whatever played since");
}

static volatile LONG s_over;
static DWORD WINAPI title_thread(LPVOID parameter)
{
    uint32_t r = (uint32_t)(uintptr_t)parameter * 7919u + 1u;
    const uint16_t base = (uint16_t)(100 + 8 * (uintptr_t)parameter);
    while (!s_over) {
        uint16_t v;
        r = r * 1664525u + 1013904223u;
        v = base + (r >> 8 & 7u);
        switch (r >> 24 & 7u) {
        case 0: xbox_SoundStop(&v, 1); flat_voice(v, 1000 + (r >> 12 & 0xFFFu), r & 0x800000u ? 0 : -1); xbox_SoundStart(&v, 1, 0, 0, -1); break;
        case 1: xbox_SoundStop(&v, 1); break;
        case 2: xbox_SoundPause(&v, 1, r >> 23 & 1u); break;
        case 3: xbox_SoundSeek(&v, 1, r >> 12 & 0x3FFu); break;
        case 4: xbox_SoundPitch(v, (int)(r >> 10 & 0xFFFu) - 2048); break;
        case 5: xbox_SoundRelease(&v, 1, 4); break;
        case 6: xbox_SoundFree(v); break;
        default: xbox_SoundHeard(v, xbox_SoundEvents(v)); xbox_SoundPosition(v); break;
        }
    }
    return 0;
}

static void test_threads(void)
{
    HANDLE threads[4];
    ULONGLONG until = GetTickCount64() + 2000;
    unsigned blocks = 0;
    xbox_sound_reset();
    s_over = 0;
    for (uintptr_t i = 0; i < 4; i++) CHECK((threads[i] = CreateThread(NULL, 0, title_thread, (LPVOID)i, 0, NULL)) != NULL);
    while (GetTickCount64() < until) {
        mixed(0);
        for (int n = 0; n < NUM_SAMPLES_PER_FRAME; n++) CHECK(s_bins[0][n] > -20.0f && s_bins[0][n] < 20.0f);
        blocks++;
    }
    s_over = 1;
    CHECK(WaitForMultipleObjects(4, threads, TRUE, 5000) == WAIT_OBJECT_0);
    for (int i = 0; i < 4; i++) CloseHandle(threads[i]);
    CHECK(blocks > 1500);                                        /* at the least as fast as it is played */
    puts("PASS: four threads changing sounds neither stop nor break the mix");
}

int main(void)
{
    s_chip = calloc(1, sizeof *s_chip);
    g_state = s_chip;
    mcpx_apu_vp_init(s_chip);
    test_same();
    test_control();
    test_finish();
    test_stream();
    test_submix();
    test_fault();
    test_saved();
    test_threads();
    return 0;
}
