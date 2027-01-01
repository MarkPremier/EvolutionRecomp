/* Exercise the real VP and resampler with generated PCM, without a game. */
#include <assert.h>
#include "../../../xboxrecomp_fork/src/apu/apu_vp.c"

static uint8_t ram[1u << 20];
MCPXAPUState *g_state;
struct McpxApuDebug g_dbg, g_dbg_cache;
int g_dbg_voice_monitor = -1;
uint64_t g_dbg_muted_voices[4];
__declspec(thread) uint32_t g_esp;
ptrdiff_t g_xbox_mem_offset;

/* The library's part of a quick save, which is not tried here (native_sound.c). */
#include "kernel/state_save.h"
ptrdiff_t xbox_GetMemoryOffset(void) { return g_xbox_mem_offset; }
int xbox_StateBlock(XboxState *state, const char *name, uint32_t version) { (void)state; (void)name; (void)version; return 0; }
void xbox_StateBytes(XboxState *state, void *data, size_t bytes) { (void)state; (void)data; (void)bytes; }
void xbox_StateValue(XboxState *state, void *data, size_t bytes) { (void)state; (void)data; (void)bytes; }
void xbox_StateRefuse(XboxState *state, const char *why) { (void)state; (void)why; }

uint8_t *mcpx_apu_ram_address(uint64_t address, uint32_t bytes)
{
    assert(address + bytes <= sizeof ram);
    return ram + address;
}
static unsigned s_wakes;
void mcpx_apu_wake(MCPXAPUState *d) { (void)d; s_wakes++; }
uint8_t *mcpx_apu_ds_address(uint64_t address, uint32_t bytes)
{
    return mcpx_apu_ram_address(address, bytes);
}
void mcpx_apu_ram_copy(uint64_t address, void *destination, uint32_t bytes)
{
    memcpy(destination, mcpx_apu_ram_address(address, bytes), bytes);
}

static void setup(MCPXAPUState *d, uint16_t v, unsigned length, int looping)
{
    memset(ram, 0, sizeof ram);
    memset(d->vp.ends, 0, sizeof d->vp.ends);      /* nothing left of an earlier test's sounds */
    memset(d->vp.tails, 0, sizeof d->vp.tails);
    d->regs[NV_PAPU_VPVADDR] = 0x1000;
    d->regs[NV_PAPU_FENADDR] = 0x20000;
    d->regs[NV_PAPU_VPSGEADDR] = 0x30000;
    d->regs[NV_PAPU_TVL2D] = v;
    d->regs[NV_PAPU_TVL3D] = d->regs[NV_PAPU_TVLMP] = 0xFFFF;
    ds_stl(0x30000, 0x40000);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                   NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE, 0xFFFF);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE, 1);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE, 1);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_LOOP, looping);
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 1);
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_EACUR, 5);
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_EFCUR, 5);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_ENVA, NV_PAVS_VOICE_CFG_ENVA_EA_SUSTAINLEVEL, 255);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_ENVF, NV_PAVS_VOICE_CFG_ENVA_EA_SUSTAINLEVEL, 255);
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_NEXT, NV_PAVS_VOICE_PAR_NEXT_EBO, length - 1);
    ds_stl(0x1000 + v * NV_PAVS_SIZE + NV_PAVS_VOICE_TAR_VOLA, 0xFFFFFFFF);
    ds_stl(0x1000 + v * NV_PAVS_SIZE + NV_PAVS_VOICE_TAR_VOLB, 0xFFFFFFFF);
    ds_stl(0x1000 + v * NV_PAVS_SIZE + NV_PAVS_VOICE_TAR_VOLC, 0xFFFFFFFF);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME0, 0);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V0BIN, 0);
    for (unsigned i = 0; i < length; i++) ((int16_t *)(ram + 0x40000))[i] = 8192;
    voice_reset_filters(d, v);
}

typedef struct {
    MCPXAPUState *d;
    uint16_t v;
    HANDLE entered, done;
} LockWorker;

static DWORD WINAPI lock_worker(LPVOID parameter)
{
    LockWorker *worker = parameter;
    SetEvent(worker->entered);
    voice_lock(worker->d, worker->v, true);
    SetEvent(worker->done);
    return 0;
}

static void test_lock_handoff(MCPXAPUState *d, uint16_t v)
{
    LockWorker workers[2] = {{0}};
    HANDLE threads[2];
    assert(mcpx_apu_voice_idle_begin(d, v));
    for (unsigned i = 0; i < 2; i++) {
        workers[i].d = d; workers[i].v = v + (uint16_t)i;
        workers[i].entered = CreateEventA(NULL, TRUE, FALSE, NULL);
        workers[i].done = CreateEventA(NULL, TRUE, FALSE, NULL);
        threads[i] = CreateThread(NULL, 0, lock_worker, &workers[i], 0, NULL);
        assert(threads[i]);
        assert(WaitForSingleObject(workers[i].entered, 2000) == WAIT_OBJECT_0);
    }
    assert(WaitForSingleObject(workers[0].done, 20) == WAIT_TIMEOUT);
    assert(WaitForSingleObject(workers[1].done, 2000) == WAIT_OBJECT_0);
    mcpx_apu_voice_idle_end(d, v);
    for (unsigned i = 0; i < 2; i++) {
        assert(WaitForSingleObject(workers[i].done, 2000) == WAIT_OBJECT_0);
        assert(WaitForSingleObject(threads[i], 2000) == WAIT_OBJECT_0);
        CloseHandle(threads[i]); CloseHandle(workers[i].entered); CloseHandle(workers[i].done);
        voice_lock(d, workers[i].v, false);
    }
    puts("PASS: voice updates wait for their own slice; other voices remain independent");
}

/* The title locks a sound that is playing to move it, and a frame comes round
 * meanwhile. The mixer has to wait: leaving the voice out for that frame is a
 * hole in the sound, a click at each end of it (issue #51). */
static DWORD WINAPI unlock_worker(LPVOID parameter)
{
    LockWorker *worker = parameter;
    WaitForSingleObject(worker->entered, 2000);
    Sleep(5);
    voice_lock(worker->d, worker->v, false);
    return 0;
}

static void test_no_gap_while_locked(MCPXAPUState *d, uint16_t v)
{
    static float expected[24][NUM_SAMPLES_PER_FRAME], heard[24][NUM_SAMPLES_PER_FRAME];
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME];
    for (int pass = 0; pass < 2; pass++) {
        setup(d, v, 4096, 1);
        for (unsigned frame = 0; frame < 24; frame++) {
            LockWorker worker = {d, v, NULL, NULL};
            HANDLE thread = NULL;
            if (pass && frame >= 8 && !(frame % 4)) {
                worker.entered = CreateEventA(NULL, TRUE, FALSE, NULL);
                thread = CreateThread(NULL, 0, unlock_worker, &worker, 0, NULL);
                assert(thread);
                voice_lock(d, v, true);
                SetEvent(worker.entered);
            }
            memset(bins, 0, sizeof bins);
            mcpx_apu_vp_frame(d, bins);
            memcpy((pass ? heard : expected)[frame], bins[0], sizeof bins[0]);
            if (thread) {
                assert(WaitForSingleObject(thread, 2000) == WAIT_OBJECT_0);
                CloseHandle(thread); CloseHandle(worker.entered);
            }
        }
    }
    assert(fabsf(expected[20][0]) > 0.1f);
    if (memcmp(expected, heard, sizeof expected)) {
        puts("FAIL: a sound dropped out while the game was changing it");
        exit(1);
    }
    puts("PASS: a sound plays on without a gap while the game changes it");
}

/* A sound placed on one side: that ear hears it louder and first, through the
 * title's own filters, whose bytes are sign and magnitude (issue #51). */
static void test_3d_placement(MCPXAPUState *d)
{
    const uint16_t v = 5;
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], level[2][NUM_MIXBINS];
    for (int side = 0; side < 2; side++) {
        const uint8_t near_ear = 0x60, far_ear = 0x20, small_negative = 0x83;   /* 96, 32, -3 */
        setup(d, v, 4096, 1);
        d->regs[NV_PAPU_TVL2D] = 0xFFFF;
        d->regs[NV_PAPU_TVL3D] = v;
        for (unsigned i = 0; i < 4096; i++) ((int16_t *)(ram + 0x40000))[i] = 8192;
        /* front left, back left, front right, back right, as DirectSound has them */
        fe_method(d, NV1BA0_PIO_SET_HRTF_SUBMIXES, 6 | 8 << 8 | 7 << 16 | 9 << 24);
        voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME2, 0);
        fe_method(d, NV1BA0_PIO_SET_CURRENT_HRTF_ENTRY, 3);
        for (unsigned slot = 0; slot < 15; slot++) fe_method(d, NV1BA0_PIO_SET_HRIR + slot * 4, 0);
        fe_method(d, NV1BA0_PIO_SET_HRIR, (uint32_t)(side ? far_ear : near_ear) | (uint32_t)(side ? near_ear : far_ear) << 8 |
                                          (uint32_t)small_negative << 16 | (uint32_t)small_negative << 24);
        fe_method(d, NV1BA0_PIO_SET_HRIR_X, 0);
        assert(fabsf(d->vp.hrtf.entries[3].hrir[0][1] + 3 / 128.0f) < 1e-6f);
        d->regs[NV_PAPU_FECV] = v;
        fe_method(d, NV1BA0_PIO_SET_VOICE_TAR_HRTF, 3);
        for (unsigned frame = 0; frame < 60; frame++) {
            memset(bins, 0, sizeof bins);
            mcpx_apu_vp_frame(d, bins);
        }
        for (int b = 0; b < NUM_MIXBINS; b++) level[side][b] = bins[b][NUM_SAMPLES_PER_FRAME - 1];
    }
    if (!(level[0][6] > level[0][7] * 2) || !(level[1][7] > level[1][6] * 2) ||
        fabsf(level[0][6] - level[1][7]) > 1e-4f || fabsf(level[0][7] - level[1][6]) > 1e-4f || !(level[0][7] > 0)) {
        printf("FAIL: a 3D sound is not placed: left %.4f %.4f, right %.4f %.4f\n",
               level[0][6], level[0][7], level[1][6], level[1][7]);
        exit(1);
    }
    puts("PASS: a sound at one side is louder in that ear, and filters read as the title wrote them");
}

/* A placed voice marked for the centre (mcpx_apu_mark_voices): all of it in
 * the centre's bin, as loud as it was, its send to the effects kept, and
 * there without a step; started anew it is where the title puts it again. */
static void test_marked_voices(MCPXAPUState *d)
{
    const uint16_t v = 5;
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], last = 0, step = 0;
    double placed = 0, centre = 0, left_over = 0, send[2] = {0};
    uint32_t mark[8] = {1u << 5};
    setup(d, v, 2048, 1);                                              /* a page: all the test maps */
    d->regs[NV_PAPU_TVL2D] = 0xFFFF;
    d->regs[NV_PAPU_TVL3D] = v;
    for (unsigned i = 0; i < 2048; i++) ((int16_t *)(ram + 0x40000))[i] = (int16_t)(4096 * sin(i * 6.2831853 / 64));
    fe_method(d, NV1BA0_PIO_SET_HRTF_SUBMIXES, 6 | 8 << 8 | 7 << 16 | 9 << 24);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME0, 0x200);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME1, 0x200);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME2, 0x200);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME3, 0x200);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLC, NV_PAVS_VOICE_TAR_VOLC_VOLUME4, 0x200);
    voice_set_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V4BIN, 10);
    fe_method(d, NV1BA0_PIO_SET_CURRENT_HRTF_ENTRY, 3);
    for (unsigned slot = 0; slot < 15; slot++) fe_method(d, NV1BA0_PIO_SET_HRIR + slot * 4, 0);
    fe_method(d, NV1BA0_PIO_SET_HRIR, 0x5D | 0x5D << 8);
    fe_method(d, NV1BA0_PIO_SET_HRIR_X, 0);
    d->regs[NV_PAPU_FECV] = v;
    fe_method(d, NV1BA0_PIO_SET_VOICE_TAR_HRTF, 3);
    mcpx_apu_mark_voices(NULL);
    for (unsigned frame = 0; frame < 160; frame++) {
        if (frame == 80) mcpx_apu_mark_voices(mark);
        memset(bins, 0, sizeof bins);
        mcpx_apu_vp_frame(d, bins);
        for (unsigned i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            if (frame >= 40 && frame < 80) for (int b = 6; b < 10; b++) placed += bins[b][i] * bins[b][i];
            if (frame >= 40 && frame < 80) send[0] += bins[10][i] * bins[10][i];
            if (frame >= 120) {
                centre += bins[2][i] * bins[2][i];
                for (int b = 6; b < 10; b++) left_over += bins[b][i] * bins[b][i];
                send[1] += bins[10][i] * bins[10][i];
            }
            step = fmaxf(step, fabsf(bins[2][i] - last));
            last = bins[2][i];
        }
    }
    {
        if (!(placed > 0) || !(send[0] > 0) || centre < placed * 0.9 || centre > placed * 1.1 || left_over > placed * 1e-6 || fabs(send[0] - send[1]) > send[0] * 0.02) {
            printf("FAIL: marked for the centre: %.4f placed, %.4f in the centre, %.6f left, send %.4f then %.4f\n",
                   placed, centre, left_over, send[0], send[1]);
            exit(1);
        }
    }
    if (step > 0.03f) { printf("FAIL: the centre steps by %.4f\n", step); exit(1); }
    fe_method(d, NV1BA0_PIO_VOICE_OFF, v);
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 1);
    assert(voice_marked(v));
    voice_unmark(v);
    assert(!voice_marked(v));
    mcpx_apu_mark_voices(NULL);
    puts("PASS: a voice marked for the centre goes there whole, as loud as it was, without a step");
}

/* The title turns a sound that is playing down to nothing: it goes there over
 * a block, not in one step, which is a tick. One that starts is at its volume
 * from its first block, and a steady one is left exactly as it is. */
static void test_volume_change(MCPXAPUState *d, uint16_t v)
{
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], last = 0, step = 0, steady;
    setup(d, v, 4096, 1);
    for (unsigned frame = 0; frame < 24; frame++) {
        memset(bins, 0, sizeof bins);
        mcpx_apu_vp_frame(d, bins);
        if (!frame && d->vp.filters[v].gain[0] != 1.0f) { puts("FAIL: a sound did not start at its volume"); exit(1); }
    }
    steady = last = bins[0][NUM_SAMPLES_PER_FRAME - 1];
    assert(steady > 0.2f);
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME0, 0xFFF);
    for (unsigned frame = 0; frame < 2; frame++) {
        memset(bins, 0, sizeof bins);
        mcpx_apu_vp_frame(d, bins);
        for (unsigned i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            step = fmaxf(step, fabsf(bins[0][i] - last));
            last = bins[0][i];
        }
    }
    if (step > steady / 16 || last != 0.0f) {
        printf("FAIL: a sound turned down steps by %.4f of %.4f, ending at %.4f\n", step, steady, last);
        exit(1);
    }
    puts("PASS: a sound turned down while it plays goes there smoothly");
}

/* The title stops a sound mid-wave, starts it again from the top while it
 * plays, or pauses it: what was heard dies away, it is not cut off. */
static void test_stopped_sound(MCPXAPUState *d, uint16_t v)
{
    static const char *const how[] = {"stopped", "restarted", "paused"};
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME];
    for (int action = 0; action < 3; action++) {
        float last = 0, step = 0, steady;
        setup(d, v, 4096, 1);
        for (unsigned frame = 0; frame < 24; frame++) {
            memset(bins, 0, sizeof bins);
            mcpx_apu_vp_frame(d, bins);
        }
        steady = last = bins[0][NUM_SAMPLES_PER_FRAME - 1];
        if (fabsf(steady - 0.25f) > 1e-3f || d->vp.tails[0] != 0.0f) {
            printf("FAIL: a sound that plays on is at %.4f, not 0.25\n", steady);
            exit(1);
        }
        if (action == 0) fe_method(d, NV1BA0_PIO_VOICE_OFF, v);
        else if (action == 1) {
            memset(ram + 0x40000, 0, 4096 * 2);        /* and it begins with silence */
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO, 0);
            voice_reset_filters(d, v);
        } else fe_method(d, NV1BA0_PIO_VOICE_PAUSE, v | NV1BA0_PIO_VOICE_PAUSE_ACTION);
        for (unsigned frame = 0; frame < 40; frame++) {
            memset(bins, 0, sizeof bins);
            mcpx_apu_vp_frame(d, bins);
            for (unsigned i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
                step = fmaxf(step, fabsf(bins[0][i] - last));
                last = bins[0][i];
            }
        }
        if (step > steady / 32 || last != 0.0f || d->vp.tails[0] != 0.0f) {
            printf("FAIL: a sound that is %s steps by %.4f of %.4f, ending at %.6f\n", how[action], step, steady, last);
            exit(1);
        }
    }
    puts("PASS: a sound that is stopped, restarted or paused dies away without a click");
}

#define OVERLAP_SLICES 160
static void render_overlap(MCPXAPUState *d, int mode, unsigned impact_at,
                           float output[OVERLAP_SLICES][NUM_SAMPLES_PER_FRAME])
{
    const uint16_t shot = 64, impact = 65;
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME];
    setup(d, shot, 4096, 0);
    memcpy(ram + 0x1000 + impact * NV_PAVS_SIZE, ram + 0x1000 + shot * NV_PAVS_SIZE, NV_PAVS_SIZE);
    voice_set_mask(d, impact, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 0);
    voice_set_mask(d, impact, NV_PAVS_VOICE_CUR_PSL_START, NV_PAVS_VOICE_CUR_PSL_START_BA, 4096);
    voice_set_mask(d, impact, NV_PAVS_VOICE_PAR_NEXT, NV_PAVS_VOICE_PAR_NEXT_EBO, 31);
    ds_stl(0x30008, 0x50000);
    for (unsigned i = 0; i < 32; i++) ((int16_t *)(ram + 0x50000))[i] = -4096;
    if (mode == 1)
        voice_set_mask(d, shot, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 0);
    for (unsigned frame = 0; frame < OVERLAP_SLICES; frame++) {
        if (frame == impact_at && mode != 0) {
            /* Start the impact immediately after the shot in the same list,
             * routing both into the same mixbin. Use the actual PIO start. */
            fe_method(d, NV1BA0_PIO_SET_ANTECEDENT_VOICE, shot);
            fe_method(d, NV1BA0_PIO_VOICE_ON, impact | (5u << 28) | (5u << 24));
        }
        memset(bins, 0, sizeof bins);
        mcpx_apu_vp_frame(d, bins);
        memcpy(output[frame], bins[0], sizeof output[frame]);
    }
}

static void test_shot_impact_overlap(MCPXAPUState *d)
{
    static float shot[OVERLAP_SLICES][NUM_SAMPLES_PER_FRAME];
    static float impact[OVERLAP_SLICES][NUM_SAMPLES_PER_FRAME];
    static float together[OVERLAP_SLICES][NUM_SAMPLES_PER_FRAME];
    const unsigned delays[] = {0, 1, 4, 24};
    for (unsigned delay = 0; delay < sizeof delays / sizeof *delays; delay++) {
        float impact_peak = 0;
        render_overlap(d, 0, delays[delay], shot);
        render_overlap(d, 1, delays[delay], impact);
        render_overlap(d, 2, delays[delay], together);
        for (unsigned frame = 0; frame < OVERLAP_SLICES; frame++)
            for (unsigned sample = 0; sample < NUM_SAMPLES_PER_FRAME; sample++) {
                impact_peak = fmaxf(impact_peak, fabsf(impact[frame][sample]));
                assert(fabsf(together[frame][sample] - shot[frame][sample] - impact[frame][sample]) < 0.00001f);
            }
        assert(impact_peak > 0);
        assert(together[delays[delay] + 12][0] > 0.2f);
    }
    puts("PASS: immediate and delayed impacts mix with the continuing shot; neither replaces the other");
}

static void test_stale_idle(MCPXAPUState *d)
{
    const uint16_t v = 64;
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME];
    for (unsigned restart = 0; restart < 32; restart++) {
        setup(d, v, 1024, 1);
        d->regs[NV_PAPU_FECTL] = 0;
        d->regs[NV_PAPU_FETFORCE1] = NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE;
        voice_off(d, v);
        fe_method(d, SE2FE_IDLE_VOICE, v);
        assert(d->regs[NV_PAPU_FECTL] & NV_PAPU_FECTL_FETRAPREASON_REQUESTED);
        /* The title removes/restarts the old voice before the ISR catches up. */
        d->regs[NV_PAPU_TVL2D] = 0xFFFF;
        fe_method(d, NV1BA0_PIO_SET_ANTECEDENT_VOICE, 1u << 16);
        fe_method(d, NV1BA0_PIO_VOICE_ON, v | (5u << 28) | (5u << 24));
        int idle = mcpx_apu_voice_idle_begin(d, v);
        /* Emulate the ISR's idle dispatch: a stale trap would unlink the
         * restarted voice but leave its hardware ACTIVE bit set. */
        if (idle) {
            d->regs[NV_PAPU_TVL2D] = 0xFFFF;
            mcpx_apu_voice_idle_end(d, v);
        }
        d->regs[NV_PAPU_FECTL] = 0;  /* the caller acknowledges the trap */
        memset(bins, 0, sizeof bins); mcpx_apu_vp_frame(d, bins);
        assert(d->regs[NV_PAPU_TVL2D] == v);
        assert(voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO) > 0);
        float peak = 0;
        for (unsigned i = 0; i < NUM_SAMPLES_PER_FRAME; i++) peak = fmaxf(peak, fabsf(bins[0][i]));
        assert(peak > 0);
    }
    /* A genuinely idle voice must still be reported and retired normally. */
    voice_off(d, v); d->regs[NV_PAPU_FECTL] = 0;
    fe_method(d, SE2FE_IDLE_VOICE, v);
    assert(mcpx_apu_voice_idle_begin(d, v));
    mcpx_apu_voice_idle_end(d, v);
    voice_lock(d, v, true);
    assert(!mcpx_apu_voice_idle_begin(d, v));
    voice_lock(d, v, false);
    d->regs[NV_PAPU_FECTL] = 0;
    assert(!mcpx_apu_voice_idle_begin(NULL, v));
    assert(!mcpx_apu_voice_idle_begin(d, MCPX_HW_MAX_VOICES));
    puts("PASS: 32 stop/restart races preserve the new sound; genuine idle reports are retained");
}

/* The title's Stop spins until its voice is reported idle: that is done
 * between frames, not at the next one. */
static void test_stop_reported(MCPXAPUState *d)
{
    const uint16_t v = 90, other = 91;
    setup(d, v, 1024, 1);
    setup(d, other, 1024, 1);                 /* linked after v, still playing */
    d->regs[NV_PAPU_TVL2D] = v;
    voice_set_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK, NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE, other);
    voice_set_mask(d, other, NV_PAVS_VOICE_TAR_PITCH_LINK, NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE, 0xFFFF);
    d->regs[NV_PAPU_FETFORCE1] = NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE;
    d->regs[NV_PAPU_FECTL] &= ~NV_PAPU_FECTL_FEMETHMODE;
    memset((void *)g_stopped, 0, sizeof g_stopped);
    assert(!mcpx_apu_vp_report_stopped(d));   /* nothing stopped */

    s_wakes = 0;
    fe_method(d, NV1BA0_PIO_VOICE_OFF, v);
    assert(s_wakes == 1);
    voice_lock(d, v, true);
    assert(!mcpx_apu_vp_report_stopped(d));   /* the title is at it */
    voice_lock(d, v, false);
    assert(s_wakes == 2);
    assert(mcpx_apu_vp_report_stopped(d));
    assert(d->regs[NV_PAPU_FEDECMETH] == SE2FE_IDLE_VOICE && d->regs[NV_PAPU_FEDECPARAM] == v && d->set_irq);
    assert(!mcpx_apu_vp_report_stopped(d));   /* once */

    fe_method(d, NV1BA0_PIO_VOICE_OFF, other);
    assert(!mcpx_apu_vp_report_stopped(d));   /* not over a trap still to be answered */
    d->regs[NV_PAPU_FECTL] &= ~NV_PAPU_FECTL_FEMETHMODE;
    assert(mcpx_apu_vp_report_stopped(d) && d->regs[NV_PAPU_FEDECPARAM] == other);

    d->regs[NV_PAPU_FECTL] &= ~NV_PAPU_FECTL_FEMETHMODE;
    fe_method(d, NV1BA0_PIO_VOICE_OFF, v);
    d->regs[NV_PAPU_TVL2D] = 0xFFFF;
    fe_method(d, NV1BA0_PIO_SET_ANTECEDENT_VOICE, 1u << 16);
    fe_method(d, NV1BA0_PIO_VOICE_ON, v);     /* started again meanwhile */
    assert(!mcpx_apu_vp_report_stopped(d));
    d->set_irq = false;
    puts("PASS: a stopped voice is reported between frames, once, and not if locked, restarted or behind another trap");
}

int main(void)
{
    const uint16_t v = 64;
    float bins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME] = {{0}};
    MCPXAPUState *d = calloc(1, sizeof *d);
    assert(d);
    /* Long enough for a busy machine; the voices left locked below cost it once a frame. */
    _putenv_s("RECOMP_APU_LOCK_WAIT", "300000");
    g_state = d; mcpx_apu_vp_init(d); mcpx_apu_vp_reset(d);
    test_lock_handoff(d, v);
    setup(d, v, 1024, 1);
    voice_lock(d, v, true);
    mcpx_apu_vp_frame(d, bins);
    if (voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO) != 0) {
        puts("FAIL: the mixer consumed samples while the game held the voice lock");
        return 1;
    }
    voice_lock(d, v, false);
    mcpx_apu_vp_frame(d, bins);
    assert(voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO) != 0);
    puts("PASS: locked voices wait; unlocked voices resume");

    setup(d, v, 1024, 1);
    for (unsigned n = 1; n <= 16; n++) {
        uint16_t other = v + (uint16_t)n;
        memcpy(ram + 0x1000 + other * NV_PAVS_SIZE, ram + 0x1000 + v * NV_PAVS_SIZE, NV_PAVS_SIZE);
        voice_set_mask(d, other - 1, NV_PAVS_VOICE_TAR_PITCH_LINK,
                       NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE, other);
        voice_reset_filters(d, other);
    }
    voice_lock(d, v, true);
    mcpx_apu_vp_frame(d, bins);
    assert(!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO));
    for (unsigned n = 1; n <= 16; n++)
        assert(voice_get_mask(d, v + (uint16_t)n, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO));
    voice_lock(d, v, false);
    mcpx_apu_vp_frame(d, bins);
    assert(voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO));
    puts("PASS: a voice resumes correctly while sixteen other sounds play");

    const unsigned lengths[] = {1, 2, 32, 33, 95, 1024};
    const int pitches[] = {-4096, 0, 4096};
    for (unsigned length = 0; length < sizeof lengths / sizeof *lengths; length++)
        for (unsigned pitch = 0; pitch < sizeof pitches / sizeof *pitches; pitch++) {
            setup(d, v, lengths[length], 0);
            voice_set_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                           NV_PAVS_VOICE_TAR_PITCH_LINK_PITCH, (uint16_t)pitches[pitch]);
            float peak = 0;
            unsigned frames;
            for (frames = 0; frames < 256; frames++) {
                memset(bins, 0, sizeof bins);
                mcpx_apu_vp_frame(d, bins);
                for (unsigned i = 0; i < NUM_SAMPLES_PER_FRAME; i++) peak = fmaxf(peak, fabsf(bins[0][i]));
                if (!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE)) break;
            }
            unsigned expected_frames = (unsigned)(lengths[length] * pow(2.0, -pitches[pitch] / 4096.0));
            if ((expected_frames && peak == 0) || frames >= 256) {
                fprintf(stderr, "FAIL: %u source samples at pitch %d: peak %.6f, %u slices\n",
                        lengths[length], pitches[pitch], peak, frames);
                return 1;
            }
        }
    puts("PASS: short and long one-shots reach the mix and complete at half/normal/double pitch");

    setup(d, v, 33, 0);
    float samples[32][2];
    assert(voice_get_samples(d, v, samples, 32) == 32);
    assert(!d->vp.filters[v].resample_source_ended);
    assert(voice_get_samples(d, v, samples, 32) == 1);
    assert(d->vp.filters[v].resample_source_ended);
    puts("PASS: the inclusive final source sample is preserved");

    setup(d, v, 1024, 1);
    fe_method(d, NV1BA0_PIO_VOICE_PAUSE, v | NV1BA0_PIO_VOICE_PAUSE_ACTION);
    mcpx_apu_vp_frame(d, bins);
    assert(!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO));
    fe_method(d, NV1BA0_PIO_VOICE_PAUSE, v);
    mcpx_apu_vp_frame(d, bins);
    assert(voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_CBO));
    fe_method(d, NV1BA0_PIO_VOICE_OFF, v);
    assert(!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE));
    puts("PASS: loops, pause/resume, explicit stop, and resampler restart remain functional");
    test_no_gap_while_locked(d, v);
    test_volume_change(d, v);
    test_stopped_sound(d, v);
    test_3d_placement(d);
    test_marked_voices(d);
    test_shot_impact_overlap(d);
    test_stale_idle(d);
    test_stop_reported(d);
    for (unsigned voice = 0; voice < MCPX_HW_MAX_VOICES; voice++)
        if (d->vp.filters[voice].resampler) src_delete(d->vp.filters[voice].resampler);
    mcpx_apu_vp_finalize(d); free(d);
    return 0;
}
