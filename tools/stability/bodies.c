/* Keep bodies: what a dead enemy hands to the plain actor that stands in for
 * it, and what it must not (issue #55): the real src/bodies.c, with the game's
 * functions it calls as far as the hand-over goes. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>

static unsigned char memory[8u << 20];
ptrdiff_t g_xbox_mem_offset;
#if defined(_MSC_VER)
__declspec(thread) uint32_t g_eax, g_ecx, g_edx, g_esp;
#else
_Thread_local uint32_t g_eax, g_ecx, g_edx, g_esp;
#endif
#include "bodies_under_test.inc"

/* Quick saves are not tried here (quick_save.c). */
void xbox_StateVariable(XboxState *state, const char *name, void *data, size_t bytes)
{
    (void)state; (void)name; (void)data; (void)bytes;
}

#define GAME_OBJECT  0x300000u
#define GAME_TABLE   0x301000u
#define ACTOR_TABLE  0x302000u
#define ENEMY_TABLE  0x303000u
#define LEVEL_OBJECT 0x304000u
#define ENEMY        0x310000u
#define ENEMY_EXTRA  0x311000u          /* +0x1F4 */
#define ENEMY_SHAPES 0x312000u
#define MOVER        0x313000u
#define FLESH        4u
#define PLAYER       0x31u
#define SKELETON     0x315000u
#define MODEL        0x316000u
#define STATE        0x317000u
#define CREATE       0x1111u
#define NOTHING      0x2222u
#define DESTROY      0x3333u

static uint32_t next_block = 0x400000u;
static int keep = 1, skeleton_users;
static uint32_t block(uint32_t size) { uint32_t at = next_block; next_block += (size + 15u) & ~15u; return at; }
static void leave(uint32_t arguments) { g_esp += 4u + arguments; }

int video_settings_keep_bodies(void) { return keep; }
/* The time is up: Limbo. */
void sub_0013D000_gen(void) { MEM(STATE) = LIMBO; }
void sub_0013FDC0_gen(void) {}
void sub_00044BA0_gen(void) {}

static void create(void)                /* game->Create: a plain actor */
{
    g_eax = block(0x260u);
    MEM(g_eax) = ACTOR_TABLE;
    leave(16u);
}
static void nothing(void) { leave(0); }
static void destroy(void) { bodies_deleted(g_ecx); leave(0); }
GameFunction recomp_lookup_manual(uint32_t va) { return va == CREATE ? create : va == NOTHING ? nothing : va == DESTROY ? destroy : NULL; }
GameFunction recomp_lookup(uint32_t va) { (void)va; return NULL; }

/* sub_00040C90: a new, empty one if the actor has none. */
void sub_00040C90(void)
{
    if (!MEM(g_ecx + 0x1F4u)) MEM(g_ecx + 0x1F4u) = block(0x54u);
    leave(0);
}
void sub_000810C0(void) { assert(g_ecx == SKELETON); skeleton_users++; leave(0); }

#define STUB(name, bytes) void name(void) { leave(bytes); }
STUB(sub_0003F380, 4u) STUB(sub_00055520, 8u) STUB(sub_0003F510, 4u) STUB(sub_00035330, 0) STUB(sub_00040DB0, 4u)
STUB(sub_001250D0, 0) STUB(sub_00125C50, 0) STUB(sub_000899E0, 8u) STUB(sub_0015F0A0, 8u) STUB(sub_000810A0, 4u)
STUB(sub_00040460, 8u) STUB(sub_00133D20, 0) STUB(sub_0012FEE0, 0)
STUB(sub_000385E0, 8u) STUB(sub_000CBA40, 0) STUB(sub_000382B0, 0)
STUB(sub_00133B00, 0)

static void enemy(void)
{
    uint32_t i;
    for (i = 0; i < 0x8000u; i += 4u) MEM(ENEMY + i) = 0;
    MEM(GAME) = GAME_OBJECT; MEM(GAME_OBJECT) = GAME_TABLE; MEM(GAME_TABLE + 0x54u) = CREATE;
    MEM(ACTOR_TABLE + 0xB8u) = MEM(ACTOR_TABLE + 0xBCu) = NOTHING; MEM(ACTOR_TABLE + 0xD0u) = DESTROY;
    MEM(ENEMY) = ENEMY_TABLE;
    BYTE(ENEMY + 0x1Eu) = 1;
    MEM(ENEMY + 0x30u) = 0x40u;
    MEM(ENEMY + 0x48u) = LEVEL_OBJECT;
    MEM(ENEMY + 0x78u) = MODEL; MEM(MODEL + 0x18u) = ENEMY;
    MEM(ENEMY + 0x8Cu) = ENEMY_SHAPES;
    MEM(ENEMY + 0x12Cu) = STATE;
    MEM(ENEMY + 0x1E4u) = SKELETON;
    MEM(ENEMY + 0x1F4u) = ENEMY_EXTRA;
    MEM(ENEMY_EXTRA + 0x20u) = MOVER;
    MEM(ENEMY_EXTRA + 0x10u) = FLESH;
    MEM(ENEMY_EXTRA + 0x50u) = PLAYER;
}

int main(void)
{
    uint32_t stand, extra, i, stack;
    g_xbox_mem_offset = (ptrdiff_t)memory;
    stack = g_esp = 0x2F0000u;

    enemy();
    g_ecx = ENEMY; bodies_update();
    assert(g_esp == stack && s_count == 1);
    stand = s_left[0].stand;
    assert(MEM(stand + 0x78u) == MODEL && MEM(MODEL + 0x18u) == stand && !MEM(ENEMY + 0x78u));
    assert(MEM(stand + 0x8Cu) == ENEMY_SHAPES && MEM(stand + 0x24u) == THE_DEAD && skeleton_users == 1);
    /* Of what is at +0x1F4 only the surface, by which it bleeds, in one of the body's own. */
    extra = MEM(stand + 0x1F4u);
    assert(extra && extra != ENEMY_EXTRA && MEM(ENEMY + 0x1F4u) == ENEMY_EXTRA);
    for (i = 0; i < 0x54u; i += 4u) assert(MEM(extra + i) == (i == 0x10u ? FLESH : 0u));
    assert(MEM(ENEMY_EXTRA + 0x20u) == MOVER && MEM(ENEMY_EXTRA + 0x10u) == FLESH);

    bodies_returned(ENEMY);             /* the game brings it back: all of it */
    assert(s_count == 0 && g_esp == stack);
    assert(MEM(ENEMY + 0x78u) == MODEL && MEM(MODEL + 0x18u) == ENEMY && !MEM(stand + 0x78u));
    assert(MEM(ENEMY + 0x8Cu) == ENEMY_SHAPES && MEM(ENEMY + 0x1F4u) == ENEMY_EXTRA && MEM(ENEMY_EXTRA + 0x20u) == MOVER);

    enemy();                            /* one with nothing at +0x1F4 */
    MEM(ENEMY + 0x1F4u) = 0;
    g_ecx = ENEMY; bodies_update();
    assert(s_count == 1 && !MEM(ENEMY + 0x1F4u) && !MEM(MEM(s_left[0].stand + 0x1F4u) + 0x10u));
    bodies_reset();

    keep = 0; enemy();                  /* off: as the title has it */
    g_ecx = ENEMY; bodies_update();
    assert(s_count == 0 && MEM(ENEMY + 0x78u) == MODEL);
    puts("a body left behind gets its surface alone; what moves the enemy stays the enemy's");
    return 0;
}
