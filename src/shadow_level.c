/* The level's own surfaces for the shadow map (shadow_level.h). */
#include "shadow_level.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* How the game holds them (USA build):
 *   level +0x9C   the first of its objects, each linked to the next at +0x14
 *   object +0     0x225808 for one that does not act: the level itself, which
 *                 stands at the origin, and the things placed in it;
 *                 0x214670 a Door: what a level can move -- gates, slabs,
 *                 lifts and the stone pillars of Through the Jungle
 *          +0x1E shown, +0x30 bits 0x210000 both set: casts a shadow itself,
 *          +0x34 bit 0x1000 not drawn, +0x78 -> +4 its model
 *          +0x130 its place in the world (row vectors, translation last)
 *   model  +4 kind (1 plain, 2 jointed), +0x5C its mesh
 *   mesh   +0x10 materials (16 bytes each, the renderer's number at +4),
 *          +0x44 vertex buffers (12 bytes each, the D3D resource at +8),
 *          +0x60 the top node
 *   node   +4 eight child nodes, +0x4C count and +0x50 the sections
 *   section (0x7C bytes) +0 material, +4 vertex buffer, +0x0C its draw
 *          commands (a D3DPushBuffer: data at +0x10, size at +0x18), +0x3C stride
 *   renderer's material ([0x2515C8] +0x1418 + 4n) +0x12: 2 is see-through
 * A vertex starts with its position. Everything is read, nothing written, and
 * every address and count is checked: a piece that is not as expected is
 * left out, as are see-through surfaces (glass, water, leaves). */

extern ptrdiff_t g_xbox_mem_offset;
extern void nv2a_gpu_set_shadow_level(const float *positions, uint32_t vertices);
extern int nv2a_gpu_shadow_level_wanted(void);

#define RAM_END 0x04000000u

/* Low addresses, and the window at 0x80000000 where contiguous memory --
 * vertices, draw commands -- is: another part of RAM here, not a mirror. */
static const uint8_t *at(uint32_t va, uint32_t bytes)
{
    uint32_t place = va & 0x7FFFFFFFu;
    if (place < 0x10000u || place >= RAM_END || bytes > RAM_END - place) return NULL;
    return (const uint8_t *)((uintptr_t)va + g_xbox_mem_offset);
}

static uint32_t word(uint32_t va)
{
    uint32_t value = 0;
    const uint8_t *p = at(va, 4);
    if (p) memcpy(&value, p, 4);
    return value;
}

static float *s_out;
static uint32_t s_count, s_room;            /* vertices */
static uint32_t s_sections, s_bad, s_seethrough;

static int put_vertex(const uint8_t *vertex)
{
    if (s_count == s_room) {
        uint32_t room = s_room ? s_room * 2 : 1u << 16;
        float *more = (float *)realloc(s_out, (size_t)room * 12);
        if (!more) return 0;
        s_out = more;
        s_room = room;
    }
    memcpy(s_out + (size_t)s_count++ * 3, vertex, 12);
    return 1;
}

static void put_triangles(const uint16_t *index, uint32_t count, uint32_t kind, const uint8_t *vertices,
                          uint32_t stride, uint32_t vertex_count)
{
    uint32_t i, step = kind == 6 ? 1 : 3, k;
    if (kind != 5 && kind != 6) { if (count) s_bad++; return; }
    for (i = 0; i + 2 < count; i += step) {
        if (index[i] == index[i + 1] || index[i] == index[i + 2] || index[i + 1] == index[i + 2]) continue;
        if (index[i] >= vertex_count || index[i + 1] >= vertex_count || index[i + 2] >= vertex_count) { s_bad++; return; }
        for (k = 0; k < 3; k++) if (!put_vertex(vertices + (size_t)index[i + k] * stride)) return;
    }
}

/* The console's draw commands: a method header with its count, then values.
 * BEGIN_END 0x17FC (5 triangles, 6 a strip, 0 the end), two 16-bit indices a
 * value at 0x1800 and one at 0x1808. */
static void put_section(uint32_t mesh, uint32_t section)
{
    static uint16_t index[65536];
    uint32_t buffers = word(mesh + 0x44u), buffer_end = word(mesh + 0x48u), materials = word(mesh + 0x10u);
    uint32_t material = word(section), buffer = word(section + 4u), stride = word(section + 0x3Cu) & 0xFFFFu;
    uint32_t data = word(section + 0x10u), size = word(section + 0x18u), vertex_va, vertex_count, kind = 0, count = 0, place = 0;
    const uint8_t *commands, *vertices;

    if ((word(section + 0x0Cu) >> 31) || !size) return;                   /* no commands */
    if (buffer >= (buffer_end - buffers) / 12u || stride < 12 || stride > 256) { s_bad++; return; }
    material = word(word(0x2515C8u) + 0x1418u + 4u * (word(materials + material * 16u + 4u) & 0x7FFu));
    if (material && word(material + 0x10u) >> 16 == 2u) { s_seethrough++; return; }
    vertex_va = 0x80000000u | word(word(buffers + buffer * 12u + 8u) + 4u);
    vertices = at(vertex_va, stride);
    commands = at(0x80000000u | data, size);
    if (!vertices || !commands) { s_bad++; return; }
    vertex_count = (0x80000000u + RAM_END - vertex_va) / stride;
    s_sections++;
    while (place + 4 <= size) {
        uint32_t header, values, method, v;
        memcpy(&header, commands + place, 4);
        values = header >> 18 & 0x7FFu;
        method = header & 0x1FFCu;
        place += 4;
        if (method != 0x17FCu && method != 0x1800u && method != 0x1808u) break;       /* the padding after them */
        if (values * 4 > size - place) { s_bad++; return; }
        for (v = 0; v < values; v++, place += 4) {
            uint32_t value;
            memcpy(&value, commands + place, 4);
            if (method == 0x17FCu) {
                put_triangles(index, count, kind, vertices, stride, vertex_count);
                kind = value;
                count = 0;
            } else {
                if (count + 2 > sizeof index / sizeof *index) { s_bad++; return; }
                index[count++] = (uint16_t)value;
                if (method == 0x1800u) index[count++] = (uint16_t)(value >> 16);
            }
        }
    }
}

static void put_node(uint32_t mesh, uint32_t node, int depth)
{
    uint32_t i, sections = word(node + 0x50u), count = word(node + 0x4Cu);
    int children = 0;
    if (!at(node, 0x5C) || depth > 12) { s_bad++; return; }
    for (i = 0; i < 8; i++) {
        uint32_t child = word(node + 4u + 4u * i);
        if (child) { children = 1; put_node(mesh, child, depth + 1); }
    }
    if (children) return;
    if (count > 4096u || (count && !at(sections, count * 0x7Cu))) { s_bad++; return; }
    for (i = 0; i < count; i++) put_section(mesh, sections + i * 0x7Cu);
}

static uint32_t mix(uint32_t hash, uint32_t value) { return (hash ^ value) * 16777619u; }

#define STATIC_OBJECT 0x00225808u
#define DOOR_OBJECT 0x00214670u
#define CASTS_SHADOW 0x00210000u     /* as the shadow pass asks (sub_0017E2D0) */

static uint32_t mesh_of(uint32_t object)    /* 0: not a plain shown one */
{
    uint32_t model = word(word(object + 0x78u) + 4u);
    uint32_t kind = word(object);
    /* A door that casts would end its own shadow at itself. */
    if (kind != STATIC_OBJECT && (kind != DOOR_OBJECT || (word(object + 0x30u) & CASTS_SHADOW) == CASTS_SHADOW)) return 0;
    if (!(word(object + 0x1Cu) >> 16 & 0xFFu) || (word(object + 0x34u) & 0x1000u)) return 0;
    return model && word(model + 4u) == 1u ? word(model + 0x5Cu) : 0;
}

/* Whether a piece is at rest. One that moves (a lift, a door, the menu's
 * stage) would have the whole set made again each frame: it is left out until
 * it has stood still for a while. Nor does one that turned out to hold
 * nothing solid count: some of those are shown and hidden several times a
 * second. */
#define REST_FRAMES 60u
static struct { uint32_t object, place, still, empty; } s_rest[4096];   /* empty: the top node nothing came from */

static int rest_of(uint32_t object)   /* its place in the table, or -1: full */
{
    uint32_t i = (object >> 4) * 2654435761u >> 20, n;
    for (n = 0; n < 64u; n++, i = (i + 1) & 4095u)
        if (!s_rest[i].object || s_rest[i].object == object) return (int)i;
    return -1;
}

static int at_rest(uint32_t object, uint32_t place, uint32_t node)
{
    int i = rest_of(object);
    if (i < 0) return 0;
    if (!s_rest[i].object) {
        s_rest[i].object = object;
        s_rest[i].place = place;
        s_rest[i].still = REST_FRAMES;
    } else if (s_rest[i].place != place) {
        s_rest[i].place = place;
        s_rest[i].still = 0;
    } else if (s_rest[i].still < REST_FRAMES) s_rest[i].still++;
    return s_rest[i].still == REST_FRAMES && s_rest[i].empty != node;
}

static uint32_t s_level_hash, s_level_read;     /* what was handed over, and whose */

void shadow_level_reset(void)
{
    memset(s_rest, 0, sizeof s_rest);
    if (s_level_hash) nv2a_gpu_set_shadow_level(NULL, 0);
    s_level_hash = 0;
}

void shadow_level_frame(uint32_t level)
{
    static uint32_t builds;
    static uint32_t pieces[4096], places[4096];
    static int wanted_before;
    struct timespec began, done;
    uint32_t object, mesh, hash = 2166136261u, i, n, count = 0;
    const int wanted = nv2a_gpu_shadow_level_wanted();

    if (wanted != wanted_before) s_level_hash = 0;
    wanted_before = wanted;
    if (!wanted) return;
    /* The front end draws two scenes in turn, a frame each: neither is read. */
    if (level != s_level_read) {
        s_level_read = level;
        shadow_level_reset();
        return;
    }
    for (object = word(level + 0x9Cu), n = 0; object && n < 16384u; object = word(object + 0x14u), n++) {
        uint32_t place = 2166136261u;
        if (!(mesh = mesh_of(object)) || !word(mesh + 0x60u)) continue;
        for (i = 0; i < 16; i++) place = mix(place, word(object + 0x130u + 4u * i));
        if (!at_rest(object, place, word(mesh + 0x60u)) || count == sizeof pieces / sizeof *pieces) continue;
        places[count] = place;
        pieces[count++] = object;
        hash = mix(mix(mix(hash, object), word(mesh + 0x60u)), place);
    }
    if (hash == s_level_hash) return;
    timespec_get(&began, TIME_UTC);
    hash = 2166136261u;                 /* of those with something to them, as from the next frame */
    s_count = s_sections = s_bad = s_seethrough = 0;
    for (n = 0; n < count; n++) {
        const uint8_t *matrix = at(pieces[n] + 0x130u, 64);
        uint32_t from = s_count;
        float m[16];
        if (!matrix) continue;
        memcpy(m, matrix, 64);
        mesh = mesh_of(pieces[n]);
        put_node(mesh, word(mesh + 0x60u), 0);
        if (s_count == from) {
            int rest = rest_of(pieces[n]);
            if (rest >= 0) s_rest[rest].empty = word(mesh + 0x60u);
            continue;
        }
        hash = mix(mix(mix(hash, pieces[n]), word(mesh + 0x60u)), places[n]);
        for (i = from; i < s_count; i++) {
            float *p = s_out + (size_t)i * 3, x = p[0], y = p[1], z = p[2];
            int k;
            for (k = 0; k < 3; k++) p[k] = x * m[k] + y * m[4 + k] + z * m[8 + k] + m[12 + k];
        }
    }
    timespec_get(&done, TIME_UTC);
    s_level_hash = hash;
    s_count -= s_count % 3u;                                              /* out of memory within a triangle */
    if (builds++ < 40u)
        fprintf(stderr, "[SHADOW] level surfaces: %u pieces, %u sections (%u see-through left out), %u triangles, %u not understood, %.1f ms\n",
                count, s_sections, s_seethrough, s_count / 3u, s_bad,
                (done.tv_sec - began.tv_sec) * 1e3 + (done.tv_nsec - began.tv_nsec) / 1e6);
    nv2a_gpu_set_shadow_level(s_out, s_count);
}
