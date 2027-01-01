/* Bodies that stay (bodies.h). */
#include "bodies.h"
#include "kernel/state_save.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_MSC_VER)
#define RECOMP_TLS __declspec(thread)
#else
#define RECOMP_TLS _Thread_local
#endif

/* How the game takes a dead enemy away (sub_0013D000, its update while dead,
 * this-call, ret 4, the frame's seconds): +0x52C counts the time since death;
 * from 3.5 s it fades the body and sinks it into the ground, and at 5 s puts
 * it in state 0x3E, "Limbo", where it is hidden and then deleted. Much of the
 * game waits for that: a generator's door opens once its spawns are gone, an
 * alarm stands down once no soldier is left near it. An earlier option held
 * the clock, so the enemy stayed and those never came.
 *
 * Here the enemy goes when it always did. What stays is its model, in the
 * pose it lay in: it is handed to a plain "Actor" (vtable 0x225808, what the
 * scenery is), which nothing in the game counts or waits for.
 *
 *   model +0x18 its actor
 *   actor +0x1E in the world, +0x20 to be deleted, +0x23 its matrix is out of
 *   date, +0x30 bit 0x40 drawn, bits 0x210000 casts a shadow, +0x38 its place,
 *   +0x44 its radius, +0x48 its level, +0x78 its model, +0x7C its scale,
 *   +0x12C its state (the number first), +0x130 its matrix and +0x170 the
 *   inverse, +0x214 where it is filed for drawing, +0x5AA it comes back
 *
 * Shots hit it as they hit the dead. What the level's sweep (sub_00053F50)
 * asks of an actor is +0x30 bit 0x80, its shapes at +0x8C and a category at
 * +0x24 that the mover looks for; the shapes lie along the joints of its
 * skeleton, +0x1E4, and its surface picks what a hit looks like. The game puts its dead
 * in category 0x8000 (sub_0013CF20), which only shots look for: nobody walks
 * into them, and nobody's sight stops at them. So the body gets the shapes,
 * the skeleton, the surface and that category; it has no health and counts
 * for nothing still. The surface is one number of many things at +0x1F4,
 * at its +0x10 (sub_0007ECE0 asks there when neither the hit nor the shape
 * has one): 4 is flesh, and each weapon has a spurt of blood for it; with none
 * a shot raises the dust it does from stone. What moves an actor is there too, at
 * its +0x20, and stays with the enemy: it calls the actor by the enemy's
 * table, where a plain actor's has long ended (at +0x190), every frame. Which
 * parts of a model are hidden, a leg shot off, is the actor's as well, at
 * +0x1CC, and goes with the model. */

#define ACTOR_VTABLE   0x00225808u
#define NAME_ACTOR     0x001FB254u      /* "Actor" */
#define NAME_NONE      0x001FB25Au      /* "" */
#define GAME           0x00250A84u
#define LIMBO          0x3Eu
#define LEFT_MAX       256
#define FADE_SECONDS   1.5f
#define THE_DEAD       0x8000u          /* a category (above) */
#define SURFACE        0x10u            /* at an actor's +0x1F4 (above) */
#define HUMAN_VTABLE   0x0021DF50u      /* HumanAI */
#define HUMAN_DAMAGE   0x001356D0u      /* its TakeDamage */
#define ENGINE_MODEL   0x002084A0u      /* the engine's jointed model */
#define NAME_FIREBONE  0x0020D1A0u      /* "FireBone" */
#define TWITCH_ANGLE   0x0021E550u
#define TWITCHES       16
#define TWITCH_SIZE    0x8C0u

extern ptrdiff_t g_xbox_mem_offset;
extern int video_settings_keep_bodies(void);
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
typedef void (*GameFunction)(void);
extern GameFunction recomp_lookup(uint32_t va);
extern GameFunction recomp_lookup_manual(uint32_t va);
extern void sub_0013D000_gen(void);
extern void sub_0013FDC0_gen(void);
extern void sub_00044BA0_gen(void);
extern void sub_0003F380(void);         /* actor: SetPosition(place) */
extern void sub_00055520(void);         /* level: Add(actor, parent) */
extern void sub_0003F510(void);         /* actor: SetScale(scale) */
extern void sub_00035330(void);         /* actor: bring its matrix up to date */
extern void sub_00040DB0(void);         /* actor: SetAlpha(alpha) */
extern void sub_001250D0(void);         /* a thing worn: to its place on its owner */
extern void sub_00125C50(void);         /* a thing strapped on: the same */
extern void sub_000899E0(void);         /* the level's drawing grid: File(actor, where) */
extern void sub_0015F0A0(void);         /* a plain actor's TakeDamage(record, 1) */
extern void sub_00040C90(void);         /* actor: have what +0x1F4 is, below */
extern void sub_000810A0(void);         /* skeleton: Joint(name), -1 for none */
extern void sub_000810C0(void);         /* skeleton: one more uses it */
extern void sub_00040460(void);         /* actor: JointMatrix(joint, matrix) */
extern void sub_00133D20(void);         /* a human: start the twitch */
extern void sub_0012FEE0(void);         /* a human: end it */
extern void sub_000385E0(void);         /* quaternion: from (axis, angle) */
extern void sub_000CBA40(void);         /* malloc */
extern void sub_000382B0(void);         /* matrix: turn into its inverse */

#define MEM(va) (*(volatile uint32_t *)((uintptr_t)(uint32_t)(va) + g_xbox_mem_offset))
#define BYTE(va) (*(volatile uint8_t *)((uintptr_t)(uint32_t)(va) + g_xbox_mem_offset))
#define HALF(va) (*(volatile uint16_t *)((uintptr_t)(uint32_t)(va) + g_xbox_mem_offset))

/* What was left: `owner` is who had it, while the game still has them. A body
 * and what it wore or held share a `group`; the oldest group goes first. */
typedef struct Left {
    uint32_t stand, model, level, owner, group;
    clock_t fading;
    int body, human;                    /* not gear; a HumanAI */
    uint16_t twitch[2];                 /* +0x88A and +0x88C, the joints a shot moves */
    int joint;                          /* the body's that it is worn or held at, or -1 */
} Left;
static Left s_left[LEFT_MAX];
static unsigned s_count;
static uint32_t s_group;
static uint32_t s_ending;               /* the enemy whose update is running */

/* A human shot turns at two joints for a moment (sub_00133D20). What turns
 * them, sub_00133B00, is called as the model is posed and finds the turn in
 * the HumanAI it was given; a body's is one of these, of which only that much
 * is filled in. */
static uint32_t s_twitches, s_twitch_stand[TWITCHES];
static float s_twitch_due;
static int s_twitch_step = 1;
static unsigned s_next_twitch, s_twitch_turns;

static float real(uint32_t va) { uint32_t w = MEM(va); float f; memcpy(&f, &w, 4); return f; }
static void put_real(uint32_t va, float f) { uint32_t w; memcpy(&w, &f, 4); MEM(va) = w; }
static void push(uint32_t value) { g_esp -= 4; MEM(g_esp) = value; }

static int trace(void)
{
    static int on = -1;
    if (on < 0) on = getenv("RECOMP_BODY_TRACE") != NULL;
    return on;
}

/* A this-call into the game by its address: the arguments are pushed, last
 * first; it takes them off itself. */
static uint32_t call(void (*function)(void), uint32_t self)
{
    g_ecx = self;
    push(0);                            /* return address */
    function();
    return g_eax;
}

static uint32_t call_virtual(uint32_t self, uint32_t slot)
{
    GameFunction function = recomp_lookup_manual(MEM(MEM(self) + slot));
    if (!function) function = recomp_lookup(MEM(MEM(self) + slot));
    if (!function) return 0;
    return call(function, self);
}

/* While a body's update runs, nothing of it fades. */
int bodies_hold_alpha(void)
{
    return s_ending != 0;
}

/* How many bodies stay; beyond it the oldest fades. */
static unsigned bodies_kept(void)
{
    static int kept = -1;
    if (kept < 0) {
        const char *value = getenv("RECOMP_BODIES");
        kept = value ? atoi(value) : 40;
        if (kept < 1) kept = 1;
    }
    return (unsigned)kept;
}

static void swap(uint32_t a, uint32_t b)
{
    uint32_t w = MEM(a);
    MEM(a) = MEM(b);
    MEM(b) = w;
}

/* Joints that `user` turns as the model is posed: it is about to be deleted. */
static void let_go_of_joints(uint32_t model, uint32_t user)
{
    uint32_t engine = MEM(model + 4u), turns, i, count;
    if (!engine || MEM(engine) != ENGINE_MODEL || !(turns = MEM(engine + 0x2D4u))) return;
    count = MEM(MEM(engine + 0x5Cu) + 0x44u);
    for (i = 0; i < count && i < 256; i++, turns += 0x10u) {
        if (MEM(turns + 8u) != user) continue;
        if (trace() && MEM(turns))
            fprintf(stderr, "[BODY] %08X still turned joint %u through %08X\n", user, i, MEM(turns + 0xCu));
        MEM(turns) = 0;
        MEM(turns + 8u) = 0;
    }
}

/* Pose a body again, no time later: the game does it from an animation's own
 * step (sub_0003B660), which a plain actor has none of, and only as a model is
 * posed are its joints turned. */
static void pose(uint32_t stand)
{
    uint32_t group = 0, matrix, i, j;
    uint32_t moved = g_esp -= 8u;       /* from and to, in the animation */
    MEM(moved) = MEM(moved + 4u) = 0;
    push(moved + 4u); push(moved); push(0);
    call_virtual(MEM(stand + 0x78u), 4u);
    g_esp += 8u;

    /* What it wears and holds goes along (sub_001250D0, sub_00125C50). */
    for (i = 0; i < s_count; i++)
        if (s_left[i].stand == stand) group = s_left[i].group;
    matrix = g_esp -= 0x40u;
    for (i = 0; i < s_count; i++) {
        uint32_t item = s_left[i].stand;
        if (s_left[i].group != group || s_left[i].joint < 0) continue;
        push(matrix); push((uint32_t)s_left[i].joint); call(sub_00040460, stand);
        for (j = 0; j < 0x40u; j += 4u) MEM(item + 0x130u + j) = MEM(item + 0x170u + j) = MEM(matrix + j);
        call(sub_000382B0, item + 0x170u);
        push(item + 0x160u); call(sub_0003F380, item);
        BYTE(item + 0x23u) = 0;
        BYTE(item + 0x4Eu) = 0xFu;
    }
    g_esp += 0x40u;
}

/* No twitch left on this body. */
static void end_twitch(uint32_t stand)
{
    unsigned i;
    for (i = 0; i < TWITCHES; i++) {
        if (s_twitch_stand[i] != stand) continue;
        s_twitch_stand[i] = 0;
        let_go_of_joints(MEM(s_twitches + i * TWITCH_SIZE + 0x78u), s_twitches + i * TWITCH_SIZE);
    }
}

/* A cleared block for this body's twitch, or 0: one is running, and as far as
 * the game lets it before the next (sub_001356D0). */
static uint32_t twitch_block(uint32_t stand, uint32_t model, const uint16_t joints[2])
{
    uint32_t block, i;
    unsigned slot;
    if (!s_twitches) {
        push(TWITCHES * TWITCH_SIZE); s_twitches = call(sub_000CBA40, 0); g_esp += 4u;
        if (!s_twitches) return 0;
    }
    for (slot = 0; slot < TWITCHES && s_twitch_stand[slot] != stand; slot++) ;
    if (slot < TWITCHES) {
        if ((int16_t)HALF(s_twitches + slot * TWITCH_SIZE + 0x88Eu) <= 0x19) return 0;
    } else {
        for (slot = 0; slot < TWITCHES && s_twitch_stand[slot]; slot++) ;
        if (slot == TWITCHES) {
            uint32_t other;
            slot = s_next_twitch++ % TWITCHES;
            other = s_twitch_stand[slot];
            end_twitch(other);
            pose(other);
        }
    }
    block = s_twitches + slot * TWITCH_SIZE;
    for (i = 0; i < TWITCH_SIZE; i += 4u) MEM(block + i) = 0;
    MEM(block) = HUMAN_VTABLE;
    MEM(block + 0x78u) = model;
    HALF(block + 0x88Au) = joints[0];
    HALF(block + 0x88Cu) = joints[1];
    s_twitch_stand[slot] = stand;
    return block;
}

/* The enemy was in the middle of one: it goes on. */
static void go_on_twitching(uint32_t self, const Left *left)
{
    float size = 0;
    uint32_t block, i;
    if (left->twitch[0] == 0xFFFFu || (int16_t)HALF(self + 0x88Eu) < 0 || HALF(self + 0x88Eu) >= 0x31u) return;
    for (i = 0; i < 16u; i += 4u) size += real(self + 0x834u + i) * real(self + 0x834u + i);
    if (!(size > 0.5f && size < 1.5f) || !(block = twitch_block(left->stand, left->model, left->twitch))) return;
    for (i = 0x834u; i < 0x860u; i += 4u) MEM(block + i) = MEM(self + i);
    HALF(block + 0x88Eu) = HALF(self + 0x88Eu);
    call(sub_00133D20, block);
    if (trace()) fprintf(stderr, "[BODY] %u: goes on twitching from step %u\n", left->group, HALF(self + 0x88Eu));
}

/* Hand `self`'s model, as it stands now, to a new plain actor; a body with
 * what makes shots hit it. */
static void leave_model(uint32_t self, int body)
{
    uint32_t level = MEM(self + 0x48u), model = MEM(self + 0x78u), stand, i;
    if (!level || !model || s_count == LEFT_MAX) return;

    /* game->Create(level, name, class, properties) */
    push(0); push(NAME_ACTOR); push(NAME_NONE); push(level);
    stand = call_virtual(MEM(GAME), 0x54u);
    if (!stand) return;
    push(self + 0x38u); call(sub_0003F380, stand);          /* its place */
    push(0); push(stand); call(sub_00055520, level);        /* into the level */
    call_virtual(stand, 0xB8u);
    if (!(MEM(stand + 0x34u) & 0x400u)) call_virtual(stand, 0xBCu);

    MEM(stand + 0x78u) = model;
    MEM(self + 0x78u) = 0;
    if (MEM(model + 0x18u) == self) MEM(model + 0x18u) = stand;
    let_go_of_joints(model, self);
    swap(stand + 0x1CCu, self + 0x1CCu);
    for (i = 0; i < 12; i += 4) MEM(stand + 0x7Cu + i) = MEM(self + 0x7Cu + i);
    for (i = 0; i < 0x80; i += 4) MEM(stand + 0x130u + i) = MEM(self + 0x130u + i);
    MEM(stand + 0xA8u) = MEM(self + 0xA8u);
    MEM(stand + 0x1B8u) = MEM(self + 0x1B8u);
    MEM(stand + 0x44u) = MEM(self + 0x44u);
    MEM(stand + 0x30u) |= 0x40u | (MEM(self + 0x30u) & 0x210000u);
    BYTE(stand + 0x23u) = 0;
    if (body && MEM(self + 0x8Cu) && MEM(self + 0x1E4u) && !MEM(stand + 0x1E4u)) {
        swap(stand + 0x8Cu, self + 0x8Cu);      /* each deletes the one it has */
        call(sub_00040C90, stand);              /* one of its own, with nothing in it but */
        if (MEM(stand + 0x1F4u) && MEM(self + 0x1F4u))
            MEM(MEM(stand + 0x1F4u) + SURFACE) = MEM(MEM(self + 0x1F4u) + SURFACE);
        MEM(stand + 0x1E4u) = MEM(self + 0x1E4u);
        call(sub_000810C0, MEM(stand + 0x1E4u));
        MEM(stand + 0x24u) = THE_DEAD;
        MEM(stand + 0x30u) |= 0x80u;
    }
    push(stand + 0x214u); push(stand); call(sub_000899E0, MEM(level + 0x1Cu));

    s_left[s_count].stand = stand;
    s_left[s_count].model = model;
    s_left[s_count].level = level;
    s_left[s_count].owner = self;
    s_left[s_count].group = s_group;
    s_left[s_count].fading = 0;
    s_left[s_count].joint = -1;
    s_left[s_count].body = body;
    s_left[s_count].human = body && MEM(MEM(self) + 0xE0u) == HUMAN_DAMAGE;
    if (s_left[s_count].human) {
        s_left[s_count].twitch[0] = HALF(self + 0x88Au);
        s_left[s_count].twitch[1] = HALF(self + 0x88Cu);
    }
    s_count++;
    if (trace())
        fprintf(stderr, "[BODY] %u: %08X (vtable %08X) leaves model %08X to %08X at %.1f %.1f %.1f\n", s_group, self,
                MEM(self), model, stand, real(self + 0x38u), real(self + 0x3Cu), real(self + 0x40u));
    if (s_left[s_count - 1].human) go_on_twitching(self, &s_left[s_count - 1]);
}

static void leave_body(uint32_t self)
{
    uint32_t i, item, next;
    s_group++;
    if (BYTE(self + 0x372u) == 1) {     /* drawn at another size (sub_00167720) */
        push(self + 0x2C8u); call(sub_0003F510, self);
        call(sub_00035330, self);
    }
    /* What it wears and has strapped on are actors that take their place from
     * its joints as it is drawn, and go when it does. */
    if (BYTE(self + 0x368u))
        for (i = 0; i < 3; i++) {
            item = MEM(self + 0x340u + i * 0x10u);
            if (!BYTE(self + 0x344u + i * 0x10u) || !item || MEM(item + 0x234u) || MEM(item + 0x240u) != self) continue;
            call(sub_001250D0, item);
            if (BYTE(item + 0x1Eu)) {
                unsigned before = s_count;
                leave_model(item, 0);
                if (s_count > before) s_left[before].joint = (int16_t)HALF(item + 0x25Cu);
            }
        }
    if (BYTE(self + 0x5B4u))
        for (i = 0; i < 5; i++) {
            item = MEM(self + 0x714u + i * 0x18u);
            if (!BYTE(self + 0x70Du + i * 0x18u) || BYTE(self + 0x70Cu + i * 0x18u) || !item ||
                MEM(item + 0x23Cu) != self) continue;
            call(sub_00125C50, item);
            if (BYTE(item + 0x1Eu)) {
                unsigned before = s_count;
                leave_model(item, 0);
                if (s_count > before && !BYTE(item + 0x2B9u) && !BYTE(item + 0x2BBu))
                    s_left[before].joint = (int16_t)HALF(item + 0x2ACu);
            }
        }
    for (item = MEM(self + 0x6Cu); item; item = next) {     /* what is stuck in it */
        next = MEM(item + 0x14u);
        call(sub_00035330, item);
        if (BYTE(item + 0x1Eu) && (MEM(item + 0x30u) & 0x40u)) leave_model(item, 0);
    }
    leave_model(self, 1);
}

void bodies_update(void)
{
    uint32_t self = g_ecx, place[3], shadow, drawn, state, i;
    if (!video_settings_keep_bodies() || BYTE(self + 0x5AAu)) { sub_0013D000_gen(); return; }
    for (i = 0; i < 3; i++) place[i] = MEM(self + 0x38u + i * 4u);
    shadow = MEM(self + 0x30u) & 0x10000u;
    drawn = MEM(self + 0x30u) & 0x40u;      /* not, once blown apart */
    state = MEM(self + 0x12Cu) ? MEM(MEM(self + 0x12Cu)) : 0;
    s_ending = self;
    sub_0013D000_gen();
    s_ending = 0;
    MEM(self + 0x30u) |= shadow;
    if (MEM(self + 0x3Cu) != place[1]) {                    /* sunk a little */
        push(place[2]); push(place[1]); push(place[0]);
        push(g_esp); call(sub_0003F380, self);
        g_esp += 12;
        call(sub_00035330, self);
    }
    /* (Already there: blown apart as it lay, sub_0013C600; its gibs are what is left.) */
    if (state != LIMBO && MEM(self + 0x12Cu) && MEM(MEM(self + 0x12Cu)) == LIMBO) {
        if (trace())
            fprintf(stderr, "[BODY] %08X goes from state %X, flags %08X, +5C3 %u, worn %u, held %u%s\n", self, state,
                    MEM(self + 0x30u) | drawn, BYTE(self + 0x5C3u), BYTE(self + 0x368u), BYTE(self + 0x5B4u),
                    drawn ? "" : ": not drawn, nothing left");
        if (drawn) leave_body(self);
    }
}

/* The game brings an actor back (its Reset, sub_0013FDC0): its model with it. */
void bodies_returned(uint32_t self)
{
    unsigned i;
    uint32_t group = 0;
    for (i = 0; i < s_count; i++)
        if (s_left[i].owner == self) group = s_left[i].group;
    if (!group) return;
    for (i = 0; i < s_count; i++) {     /* and to what it wore, theirs */
        uint32_t stand = s_left[i].stand, model = s_left[i].model, owner = s_left[i].owner;
        unsigned before = s_count;
        if (s_left[i].group != group || !owner || MEM(owner + 0x78u) || MEM(stand + 0x78u) != model) continue;
        end_twitch(stand);
        if (s_left[i].body && MEM(stand + 0x24u) == THE_DEAD) swap(stand + 0x8Cu, owner + 0x8Cu);
        swap(stand + 0x1CCu, owner + 0x1CCu);
        MEM(stand + 0x78u) = 0;
        MEM(owner + 0x78u) = model;
        if (MEM(model + 0x18u) == stand) MEM(model + 0x18u) = owner;
        if (trace()) fprintf(stderr, "[BODY] %u: %08X is back and has its model again\n", group, owner);
        call_virtual(stand, 0xD0u);     /* what stood in for it goes (bodies_deleted) */
        if (s_count == before) bodies_deleted(stand);
        i--;
    }
}

/* The game is deleting this actor (its Destroy, sub_00044BA0). */
void bodies_deleted(uint32_t actor)
{
    unsigned i;
    for (i = 0; i < s_count; i++) {
        if (s_left[i].owner == actor) s_left[i].owner = 0;
        if (s_left[i].stand == actor) {
            end_twitch(actor);
            memmove(s_left + i, s_left + i + 1, (s_count - i - 1) * sizeof *s_left);
            s_count--;
            i--;
        }
    }
}

/* Once a frame of `level`. */
void bodies_frame(uint32_t level, float seconds)
{
    unsigned i, groups = 0, over;
    uint32_t last = 0;
    /* A twitch is 49 steps, one each time the model is posed: at most 60 a
     * second, the living's and the bodies'. */
    s_twitch_due = seconds > 0.0f ? s_twitch_due + seconds * 60.0f : 0.0f;
    s_twitch_step = s_twitch_due >= 0.98f;
    if (s_twitch_step) s_twitch_due = s_twitch_due < 2.0f ? s_twitch_due - 1.0f : 0.0f;
    if (!s_count) return;
    for (i = 0; i < TWITCHES && seconds > 0.0f; i++) {
        uint32_t stand = s_twitch_stand[i];
        if (!stand || MEM(stand + 0x48u) != level) continue;
        pose(stand);
        if ((int16_t)HALF(s_twitches + i * TWITCH_SIZE + 0x88Eu) >= 0x31) s_twitch_stand[i] = 0;
    }
    for (i = 0; i < s_count; i++)
        if (s_left[i].group != last && !s_left[i].fading) { last = s_left[i].group; groups++; }
    over = !video_settings_keep_bodies() ? groups : groups > bodies_kept() ? groups - bodies_kept() : 0;
    for (i = 0, last = 0; i < s_count && over; i++) {
        if (s_left[i].fading) continue;
        if (s_left[i].group != last) {
            if (last && !--over) break;
            last = s_left[i].group;
        }
        s_left[i].fading = clock();
        if (!s_left[i].fading) s_left[i].fading = 1;
    }
    for (i = 0; i < s_count; i++) {
        uint32_t stand = s_left[i].stand;
        float seconds, alpha;
        uint32_t bits;
        if (!s_left[i].fading || s_left[i].level != level) continue;
        seconds = (float)(clock() - s_left[i].fading) / CLOCKS_PER_SEC;
        if (seconds >= FADE_SECONDS) {
            unsigned before = s_count;
            call_virtual(stand, 0xD0u);
            if (s_count == before) bodies_deleted(stand);
            i--;
            continue;
        }
        alpha = 1.0f - seconds / FADE_SECONDS;
        memcpy(&bits, &alpha, 4);
        push(bits); call(sub_00040DB0, stand);
        MEM(stand + 0x30u) &= ~0x10000u;
    }
}

void bodies_reset(void)
{
    s_count = 0;
    memset(s_twitch_stand, 0, sizeof s_twitch_stand);
}

/* The rest is what a shot does to a body: the twitch that the game's own
 * TakeDamage gives a human already dead (sub_001356D0), and no more of it.
 * There a part comes off or it is blown apart as well; on one that has lain a
 * while that looked odd, so whatever hits it, it stays whole. */

static uint32_t joint_of(uint32_t stand, uint32_t name)
{
    push(name);
    return call(sub_000810A0, MEM(stand + 0x1E4u));
}

static void joint_place(uint32_t stand, uint32_t joint, float place[3])
{
    uint32_t matrix, i;
    if (joint == 0xFFFFFFFFu) { for (i = 0; i < 3; i++) place[i] = real(stand + 0x38u + i * 4u); return; }
    matrix = g_esp -= 0x40u;
    push(matrix); push(joint); call(sub_00040460, stand);
    for (i = 0; i < 3; i++) place[i] = real(matrix + 0x30u + i * 4u);
    g_esp += 0x40u;
}

/* Turned about the axis across the shot, less and less over 49 poses. */
static void twitch(const Left *left, uint32_t record)
{
    uint32_t kind = MEM(record + 4u), shot = MEM(record + 0xCu), dummy, axis, i;
    float at[3], way[3], arm[3], turn[3] = { 1.0f, 1.0f, 1.0f }, length;
    if (left->twitch[0] == 0xFFFFu || kind == 7u || kind == 0xBu) return;
    if (!(dummy = twitch_block(left->stand, left->model, left->twitch))) return;
    if (shot) {
        joint_place(left->stand, joint_of(left->stand, NAME_FIREBONE), at);
        for (i = 0; i < 3; i++) {
            way[i] = real(shot + 0x28u + i * 4u);
            arm[i] = real(shot + 0x14u + i * 4u) - at[i];
        }
        for (i = 0; i < 3; i++)         /* z, x, y: as the joints lie */
            turn[(i + 1) % 3] = arm[(i + 1) % 3] * way[(i + 2) % 3] - arm[(i + 2) % 3] * way[(i + 1) % 3];
    }
    length = sqrtf(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2]);
    if (!(length > 1e-6f)) { turn[0] = length = 1.0f; turn[1] = turn[2] = 0.0f; }
    axis = g_esp -= 12u;
    for (i = 0; i < 3; i++) put_real(axis + i * 4u, turn[i] / length);
    push(MEM(TWITCH_ANGLE)); push(axis); call(sub_000385E0, dummy + 0x834u);
    g_esp += 12u;
    put_real(dummy + 0x858u, 1.0f);
    put_real(dummy + 0x85Cu, (++s_twitch_turns & 1u) ? 1.0f : -1.0f);
    call(sub_00133D20, dummy);
    if (trace())
        fprintf(stderr, "[BODY] %u: joints %u and %u turn, %08X\n", left->group, left->twitch[0], left->twitch[1], dummy);
}

/* In place of sub_00133B00, what turns a joint as a twitching model is posed. */
extern void sub_00133B00(void);
void bodies_twitch_joint(void)
{
    uint32_t who = MEM(g_esp + 0x14u);
    uint16_t step = who ? HALF(who + 0x88Eu) : 0;
    sub_00133B00();
    if (who && !s_twitch_step && step < 0x30u && HALF(who + 0x88Eu) == step + 1u) HALF(who + 0x88Eu) = step;
}

/* In place of sub_0015F0A0, the plain actors' TakeDamage (this-call, the
 * record and 1): amount, kind, by whom, the shot, what it hit. */
void bodies_damage(void)
{
    uint32_t self = g_ecx, record = MEM(g_esp + 4u);
    unsigned i;
    for (i = 0; i < s_count; i++) {
        Left *left = &s_left[i];
        if (left->stand != self) continue;
        if (!left->body || !BYTE(self + 0x1Eu) || MEM(self + 0x24u) != THE_DEAD) break;
        if (trace())
            fprintf(stderr, "[BODY] %u: %08X hit for %.1f, kind %u\n", left->group, self, real(record), MEM(record + 4u));
        if (left->human) twitch(left, record);
        break;
    }
    g_ecx = self;
    sub_0015F0A0();
}

/* What a quick save keeps of them; a fade under way by how far it is. */
void bodies_state(XboxState *state)
{
    static Left left[LEFT_MAX];
    const clock_t now = clock();
    unsigned i;
    memcpy(left, s_left, sizeof left);
    for (i = 0; i < LEFT_MAX; i++) if (left[i].fading) left[i].fading = now - left[i].fading + 1;
    xbox_StateVariable(state, "bodies", left, sizeof left);
    xbox_StateVariable(state, "body count", &s_count, sizeof s_count);
    xbox_StateVariable(state, "body group", &s_group, sizeof s_group);
    xbox_StateVariable(state, "twitches", &s_twitches, sizeof s_twitches);
    xbox_StateVariable(state, "twitch stands", s_twitch_stand, sizeof s_twitch_stand);
    xbox_StateVariable(state, "twitch next", &s_next_twitch, sizeof s_next_twitch);
    if (state->pass != XBOX_STATE_LOAD) return;
    for (i = 0; i < LEFT_MAX; i++) if (left[i].fading) left[i].fading = now - left[i].fading + 1;
    memcpy(s_left, left, sizeof left);
    s_twitch_due = 0.0f;
    s_twitch_step = 1;
    s_ending = 0;
}
