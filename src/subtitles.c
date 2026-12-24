#include <string.h>

#include "subtitles.h"
#include "weapon_wheel.h"

/* ── The text ─────────────────────────────────────────────────── */

/* By recording and time: `from` milliseconds after its start, `text` is shown,
 * until the recording's next. Each language has recordings of its own, and so
 * a text of its own: what its actors say (UTF-8). */
enum { CALL, STORY };
typedef struct Cue { uint32_t recording, from; int story; const char *speaker, *text; } Cue;
#define SAY(recording, from, story, speaker, text) {recording, from, story, speaker, text},
static const Cue k_english[] = {
#include "subtitles_text.inc"
};
static const Cue k_french[] = {
#include "subtitles_french.inc"
};
static const Cue k_german[] = {
#include "subtitles_german.inc"
};
static const Cue k_spanish[] = {
#include "subtitles_spanish.inc"
};
static const Cue k_italian[] = {
#include "subtitles_italian.inc"
};
#undef SAY
#define TEXT(cues) {cues, (int)(sizeof cues / sizeof *cues)}
static const struct { const Cue *cues; int count; } k_texts[] = {
    TEXT(k_english), TEXT(k_french), TEXT(k_german), TEXT(k_spanish), TEXT(k_italian),
};
#undef TEXT
#define TEXTS ((int)(sizeof k_texts / sizeof *k_texts))

#define SHOWN_LEAST_MS 1400u            /* a shout is over before it is read */
#define SHOWN_AFTER_MS 350u             /* and any line stays this long after its last word */
#define FADE_MS        150u

/* A recording's first cue, and how many it has; NULL: none. */
static const Cue *first_cue(uint32_t recording, int *count)
{
    int text;
    for (text = 0; text < TEXTS; text++) {
        const Cue *cues = k_texts[text].cues;
        int low = 0, high = k_texts[text].count;
        while (low < high) {
            int middle = (low + high) / 2;
            if (cues[middle].recording < recording) low = middle + 1;
            else high = middle;
        }
        for (high = low; high < k_texts[text].count && cues[high].recording == recording;) high++;
        *count = high - low;
        if (*count) return cues + low;
    }
    return NULL;
}

int subtitles_wanted(uint32_t recording, int wanted)
{
    int count;
    const Cue *cue = wanted > 0 ? first_cue(recording, &count) : NULL;
    return cue && (wanted > 1 || cue->story);
}

int subtitles_line(uint32_t recording, uint32_t age, uint32_t quiet, SubtitleLine *line)
{
    int count;
    const Cue *cue = first_cue(recording, &count);
    uint32_t left;
    if (!cue) return 0;
    left = age < SHOWN_LEAST_MS ? SHOWN_LEAST_MS - age : 0;
    if (quiet < SHOWN_AFTER_MS && left < SHOWN_AFTER_MS - quiet) left = SHOWN_AFTER_MS - quiet;
    if (!left) return 0;
    for (; count > 1 && cue[1].from <= age; count--) cue++;
    if (age < cue->from || !*cue->text) return 0;           /* nothing said just then */
    line->speaker = cue->speaker;
    line->text = cue->text;
    line->story = cue->story;
    line->shown = left < FADE_MS ? (float)left / FADE_MS : 1.0f;
    return 1;
}

/* ── The picture ──────────────────────────────────────────────── */

#define SIZE    0.040f                  /* a row's letters, in picture heights */
#define ROW     0.043f
#define GAP     0.012f                  /* between two speakers */
#define ROWS    3                       /* a line's, at most */
#define SHADOW  0.0022f
#define PLATE   0.012f                  /* the dark behind a row, past its ends */

typedef struct Row { size_t from, length; float width; } Row;

/* `text` into rows no wider than `room`, broken at spaces, as even as they
 * come: the narrowest room that needs no more of them. How many. */
static int rows_at(const char *text, float room, Row *rows)
{
    size_t i = 0, length = strlen(text);
    int count = 0;
    while (i < length && count < ROWS) {
        size_t end = i, next = i;
        while (next < length) {
            size_t word = next;
            while (word < length && text[word] == ' ') word++;
            while (word < length && text[word] != ' ') word++;
            if (end > i && weapon_wheel_text_width(text + i, word - i, SIZE) > room) break;
            end = next = word;
        }
        rows[count].from = i;
        rows[count].length = end - i;
        rows[count++].width = weapon_wheel_text_width(text + i, end - i, SIZE);
        for (i = end; i < length && text[i] == ' '; i++) {}
    }
    return i < length ? ROWS + 1 : count;
}

static int break_rows(const char *text, float room, Row *rows)
{
    int count = rows_at(text, room, rows), i;
    float narrow = room / 3, wide = room;
    if (count > 1 && count <= ROWS) {
        for (i = 0; i < 8; i++) {
            float middle = (narrow + wide) / 2;
            if (rows_at(text, middle, rows) <= count) wide = middle;
            else narrow = middle;
        }
        count = rows_at(text, wide, rows);
    }
    return count > ROWS ? ROWS : count;
}

int subtitles_build(const SubtitleLine *lines, int count, float aspect, int low, float *out)
{
    float room = (aspect > 0.5f ? aspect : 4.0f / 3) * 0.86f, bottom = low ? 0.480f : 0.335f;
    int line, row, vertices = 0, first = count > SUBTITLE_LINES ? count - SUBTITLE_LINES : 0;
    if (room > 1.15f) room = 1.15f;
    for (line = count - 1; line >= first; line--) {
        const float shown = lines[line].shown, plate[4] = {0, 0, 0, 0.45f * shown}, shadow[4] = {0, 0, 0, 0.9f * shown},
                    said[4] = {1, 1, 1, shown}, named[4] = {1.0f, 0.80f, 0.28f, shown};
        char text[320];
        size_t name = strlen(lines[line].speaker);
        Row rows[ROWS];
        int n;
        if (name) name += 2;            /* ": " */
        if (name + strlen(lines[line].text) >= sizeof text) continue;
        strcpy(text, lines[line].speaker);
        if (name) strcat(text, ": ");
        strcat(text, lines[line].text);
        n = break_rows(text, room, rows);
        for (row = n - 1; row >= 0; row--) {
            const char *start = text + rows[row].from;
            size_t length = rows[row].length, coloured = row == 0 && name <= length ? name : 0;
            float y = bottom - ROW / 2, half = rows[row].width / 2, split = weapon_wheel_text_width(start, coloured, SIZE);
            if (vertices + 6 + 12 * (int)length > SUBTITLE_VERTICES) return vertices;
            vertices += weapon_wheel_plate(-half - PLATE, bottom - ROW, half + PLATE, bottom, plate, out + vertices * WHEEL_FLOATS);
            vertices += weapon_wheel_text(start, length, SHADOW, y + SHADOW, SIZE, shadow, out + vertices * WHEEL_FLOATS);
            if (coloured)
                vertices += weapon_wheel_text(start, coloured, -half + split / 2, y, SIZE, named, out + vertices * WHEEL_FLOATS);
            vertices += weapon_wheel_text(start + coloured, length - coloured, split / 2, y, SIZE, said,
                                          out + vertices * WHEEL_FLOATS);
            bottom -= ROW;
        }
        bottom -= GAP;
    }
    return vertices;
}
