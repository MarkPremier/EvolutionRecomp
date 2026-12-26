#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define COUNT(array) ((int)(sizeof array / sizeof *array))
#include "scene_lines_under_test.inc"

/* The two scenes' events as the disc has them: sound or NULL, second. */
typedef struct Event { const char *sound; float at; } Event;
static const Event k_sergeant[] = {
    {NULL, 0}, {NULL, 5}, {"S=4355", 5}, {NULL, 9}, {"S=4340", 9}, {"S=4346", 14.5f}, {NULL, 21.5f}, {NULL, 22}, {"S=4329", 22.5f}};
static const Event k_father[] = {
    {NULL, 0}, {"S=4387,V=2,0", 0.1f}, {"S=4399", 1}, {NULL, 2}, {"S=4400", 2.5f}, {NULL, 7}, {"S=4400", 7}, {"S=4401", 7.5f},
    {NULL, 8.5f}, {NULL, 12}, {"S=4402", 12}, {NULL, 13}, {"S=4384", 19.75f}, {NULL, 23}, {NULL, 25}};
static const Event k_alarm[] = {
    {NULL, 0}, {"S=1728", 0}, {"S=3001", 0}, {"S=3001", 0}, {"S=3004", 4}, {"S=3004", 4}, {"S=1729", 30}, {"S=3008", 31}};
static const Event k_riders[] = {
    {NULL, 0}, {"S=3423", 16}, {NULL, 22}, {"S=3424", 22}, {NULL, 26}, {"S=3425", 26}, {NULL, 30}, {NULL, 30.5f}};
static const Event k_skip[] = {{NULL, 0}, {"S=4399", 0.1f}, {NULL, 9}};      /* the second's, for a button press */

static Node *leaf(const char *name, uint8_t kind, const void *value, uint32_t size)
{
    Node *node = node_new();
    strcpy(node->name, name);
    node->kind = kind;
    node->flags = 0x40;
    node_set(node, value, size);
    return node;
}

static Node *scene(const Event *events, int count)
{
    Node *root = node_new(), *actor = leaf("ACTOR", 2, "", 0), *link = leaf("LINK", 2, "Intro", 5), *list = node_new();
    int i;
    strcpy(list->name, "EVENTS");
    list->kind = 1;
    for (i = 0; i < count; i++) {
        Node *event = leaf("EVENT", 2, events[i].sound ? "Play sound" : "Turn on", events[i].sound ? 10 : 7);
        node_insert(event, event->count, leaf("ED", 13, &events[i].at, 4));
        if (events[i].sound)
            node_insert(event, event->count, leaf("SOUNDFILE", 15, events[i].sound, (uint32_t)strlen(events[i].sound) + 1));
        node_insert(list, list->count, event);
    }
    node_set(root, "head", 4);
    node_insert(link, 0, list);
    node_insert(actor, 0, leaf("LOGICINITIALATTACKCHANCE", 13, "abcd", 4));     /* the levels' longest name */
    node_insert(actor, 0, link);
    node_insert(root, 0, actor);
    return root;
}

static float at(const Node *root, int event)
{
    float second;
    memcpy(&second, child(root->children[0]->children[0]->children[0]->children[event], "ED")->value, 4);
    return second;
}

int main(void)
{
    /* The end of the speech in the longest of each line's five recordings. */
    static const struct { const char *sound; float length; } k_longest[] = {
        {"S=4355", 8.56f}, {"S=4340", 4.11f}, {"S=4346", 5.51f}, {"S=4399", 0.62f}, {"S=4400", 9.44f}, {"S=4401", 4.26f},
        {"S=4402", 5.97f}, {"S=3001", 4.75f}, {"S=3004", 7.1f}, {"S=3423", 4.85f}, {"S=3424", 4.45f}, {"S=3425", 3.35f}};
    static const struct { const Event *events; int count; float end; } k_scenes[] = {
        {k_sergeant, COUNT(k_sergeant), 2.0f}, {k_father, COUNT(k_father), 5.0f},
        {k_alarm, COUNT(k_alarm), 0}, {k_riders, COUNT(k_riders), 0}};
    int s, i, k;
    Node *skip;
    for (s = 0; s < COUNT(k_scenes); s++) {
        const Event *events = k_scenes[s].events;
        const int count = k_scenes[s].count;
        Node *level = scene(events, count), *again;
        Buffer before = {0}, after = {0};
        size_t j, changed = 0;
        screen_save(level, &before);
        assert(full_lines(level, NULL));
        screen_save(level, &after);
        for (i = 0; i < count; i++) {
            if (i) assert(at(level, i) >= at(level, i - 1));                    /* the same order */
            if (events[i].at < 4) assert(at(level, i) == events[i].at);         /* up to the line, as it was */
            for (k = 0; events[i].sound && k < COUNT(k_longest); k++)
                if (!strcmp(events[i].sound, k_longest[k].sound) && !(i && events[i - 1].at == 7)) {
                    int next = i + 1;
                    while (next < count && (!events[next].sound || !strcmp(events[next].sound, events[i].sound))) next++;
                    if (events[i].sound[2] == '4' && i + 1 < count && events[i].at == 2.5f) next = 6;   /* its own stop */
                    if (next < count) assert(at(level, next) >= at(level, i) + k_longest[k].length);
                }
        }
        assert(at(level, count - 1) == events[count - 1].at + k_scenes[s].end); /* all of what is left waits */
        assert(before.size == after.size);
        for (j = 0; j < before.size; j++) changed += before.data[j] != after.data[j];
        assert(changed && changed <= 4u * (size_t)count);
        assert((again = screen_load(&after)) != NULL);
        node_free(again);
        node_free(level);
        free(before.data);
        free(after.data);
    }
    skip = scene(k_skip, COUNT(k_skip));
    assert(!full_lines(skip, NULL) && at(skip, 2) == 9);                        /* skipping a scene is as quick as before */
    node_free(skip);
    puts("PASS: four scenes let each line end, in every language, and keep their order and their skipping");
    return 0;
}
