/* The toolkit's saved state (kernel/state_save.c) with modules of our own: a
 * round trip, a refusal that changes nothing, blocks of other versions, and
 * files that are damaged, cut short or not there. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define abort() assert(!"the load failed half way")
#include "../../../xboxrecomp_fork/src/kernel/state_save.c"
#undef abort
#undef NDEBUG
#include <assert.h>

STATE_TLS uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp = 0x1000, g_ebp, g_seh_ebp, g_fs_base = 0x4000, g_eflags;
STATE_TLS double g_fp_stack[8];
STATE_TLS int g_fp_top, g_fp_cmp, g_df;
STATE_TLS uint16_t g_fp_control_word, g_fp_cc;
static int s_held, s_guard, s_threads, s_done;
static uint8_t s_memory[70000];
static uint32_t s_title, s_added;
static int s_refuse, s_with_added = 1;

void xbox_GuestAudioGuardEnter(void) { s_guard++; }
void xbox_GuestAudioGuardLeave(void) { s_guard--; }
int xbox_GuestThreadsRunning(void) { return s_threads; }
int xbox_IrqlRaisedCount(void) { return 0; }
int xbox_GpuQueueUse(void) { return GPU_QUEUE_DRAW; }
void xbox_GpuSettle(int replacing) { (void)replacing; }
void xbox_GpuStateVisit(XboxState *state) { (void)state; }
void xbox_BridgeState(XboxState *state) { (void)state; }
void xbox_BridgeStateDone(XboxState *state) { (void)state; s_done++; }
void xbox_ClockState(XboxState *state) { (void)state; }
void xbox_SoundState(XboxState *state) { (void)state; assert(state->pass == XBOX_STATE_CHECK || s_held); }
void xbox_SoundHold(int on) { s_held += on ? 1 : -1; }
int xbox_SoundInUse(void) { return 1; }
void xbox_MemoryState(XboxState *state)
{
    if (!xbox_StateBlock(state, "memory", 1)) { xbox_StateRefuse(state, "no memory"); return; }
    xbox_StateBytes(state, s_memory, sizeof s_memory);
}
static void title(XboxState *state)
{
    xbox_StateVariable(state, "title", &s_title, sizeof s_title);
    if (s_with_added) xbox_StateVariable(state, "added", &s_added, sizeof s_added);
    if (s_refuse && state->pass == XBOX_STATE_CHECK) xbox_StateRefuse(state, "no");
}
static void fill(uint8_t seed) { for (size_t i = 0; i < sizeof s_memory; i++) s_memory[i] = (uint8_t)(i * 7 + seed); }
static int is(uint8_t seed) { for (size_t i = 0; i < sizeof s_memory; i++) if (s_memory[i] != (uint8_t)(i * 7 + seed)) return 0; return 1; }

int main(void)
{
    const char *why, *path = "quick_save_test.sav";
    size_t size, read;
    uint8_t *data, *again;
    FILE *file;
    fill(1); s_title = 11; s_added = 22; g_eax = 33; g_fp_stack[3] = 1.5;
    s_with_added = 0;
    data = xbox_StateTake(title, &size, &why);
    assert(data && !why && size > sizeof s_memory && !s_held && !s_guard);
    s_with_added = 1;
    fill(2); s_title = 0; g_eax = 0; g_fp_stack[3] = 0;
    /* refused: nothing changes */
    s_refuse = 1; assert(!xbox_StateGive(data, size, title, &why) && !strcmp(why, "no")); s_refuse = 0;
    g_esp += 4; assert(!xbox_StateGive(data, size, title, &why) && why); g_esp -= 4;
    s_threads = 1; assert(!xbox_StateGive(data, size, title, &why)); s_threads = 0;
    assert(!xbox_StateGive(data, size - 100, title, &why));
    assert(is(2) && !s_title && !g_eax && !s_held && !s_guard);
    /* a file, and back; a variable it does not have is cleared */
    assert(xbox_StateWriteFile(path, data, size));
    again = xbox_StateReadFile(path, &read, &why);
    assert(again && !why && read == size && !memcmp(again, data, size));
    assert(xbox_StateGive(again, read, title, &why) && !why);
    assert(is(1) && s_title == 11 && s_added == 0 && g_eax == 33 && g_fp_stack[3] == 1.5 && !s_held && !s_guard);
    free(again);
    /* what the game adds after the end (quick_save.c's level and time) is not read */
    file = fopen(path, "ab"); fwrite("TEsave1 level and time", 1, 22, file); fclose(file);
    again = xbox_StateReadFile(path, &read, &why);
    assert(again && !why && read == size && !memcmp(again, data, size));
    free(again);
    /* one bit, a cut, nothing */
    file = fopen(path, "r+b"); fseek(file, 5000, SEEK_SET); read = (size_t)fgetc(file); fseek(file, 5000, SEEK_SET); fputc((int)read ^ 4, file); fclose(file);
    assert(!xbox_StateReadFile(path, &read, &why) && strstr(why, "damaged"));
    file = fopen(path, "wb"); fwrite(data, 1, 10, file); fclose(file);
    assert(!xbox_StateReadFile(path, &read, &why) && strstr(why, "damaged"));
    remove(path);
    assert(!xbox_StateReadFile(path, &read, &why) && strstr(why, "none"));
    free(data);
    puts("PASS: a saved state comes back whole, or is refused with nothing changed");
    return 0;
}
