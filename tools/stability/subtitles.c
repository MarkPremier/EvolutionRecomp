/* The subtitles' text and picture (src/subtitles.c), in the wheel's letters. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "weapon_wheel_under_test.inc"
#undef GAP
#include "subtitles_under_test.inc"

static uint32_t atlas[WHEEL_ATLAS_WIDTH * WHEEL_ATLAS_HEIGHT], letters[WHEEL_PLAIN_WIDTH * WHEEL_PLAIN_HEIGHT];
static float vertices[(SUBTITLE_VERTICES + 6) * WHEEL_FLOATS];
static uint8_t fnt[FNT_CORNERS + FNT_GLYPHS * 16];

/* As wide as the game's plain letters are, 12 to 15 pixels of 18 lines. */
static void make_font(void)
{
    int c;
    for (c = 0; c < FNT_GLYPHS; c++) {
        float size[2] = {c >= 'A' && c <= 'Z' ? 15.0f : c == 'i' || c == 'l' || c == '.' ? 7.0f : 12.0f, 18},
              corner[4] = {10 / 256.0f, 20 / 128.0f, 21 / 256.0f, 37 / 128.0f};
        memcpy(fnt + FNT_SIZES + c * 8, size, sizeof size);
        memcpy(fnt + FNT_CORNERS + c * 16, corner, sizeof corner);
    }
}

/* Every language's text; `cue` and `i` of all of them, one after another. */
static const Cue *cue_at(int i)
{
    int t;
    for (t = 0; t < TEXTS; i -= k_texts[t++].count) if (i < k_texts[t].count) return &k_texts[t].cues[i];
    return NULL;
}

/* The font has each letter: none goes without its accent, or as a space. */
static void letters_there(const char *text)
{
    size_t length = strlen(text), at = 0;
    while (at < length) {
        int first = (unsigned char)text[at], second = first < 128 ? 0 : (unsigned char)text[at + 1], letter;
        letter = next_letter(text, length, &at);
        if (first < 128) assert(first >= 32 && first < 127 && letter == first && !strchr("#@~", first));
        else assert((first == 0xC2 || first == 0xC3) && k_accented[((first & 31) << 6 | (second & 63)) - 0xA0] == letter);
    }
}

static void text(void)
{
    int t, i, count, story;
    for (t = 0; t < TEXTS; t++) {
        const Cue *cues = k_texts[t].cues;
        for (i = story = 0; i < k_texts[t].count; i++) {
            const Cue *cue = &cues[i];
            int first = !i || cue[-1].recording != cue->recording;
            assert(!i || cue[-1].recording < cue->recording || (!first && cue[-1].from < cue->from));
            assert(first || cue[-1].story == cue->story);
            assert(!first || first_cue(cue->recording, &count) == cue);    /* no other language has it too */
            assert(strlen(cue->speaker) + strlen(cue->text) + 3 < 256);
            letters_there(cue->speaker);
            letters_there(cue->text);
            assert(subtitles_wanted(cue->recording, 2) && subtitles_wanted(cue->recording, 1) == cue->story &&
                   !subtitles_wanted(cue->recording, 0));
            story += first && cue->story;
        }
        printf("PASS subtitles: language %d, %d lines of text in order, %d of the story's recordings\n", t, i, story);
    }
    assert(!subtitles_wanted(0, 2) && !subtitles_wanted(0xFFFFFFFFu, 2));
}

static void time_shown(void)
{
    SubtitleLine line;
    const Cue *cue = k_english;
    int count;
    uint32_t recording;
    while (cue[1].recording != cue->recording) cue++;           /* one in parts */
    recording = cue->recording;
    assert(first_cue(recording, &count) == cue && count > 1 && !first_cue(0, &count));
    assert(cue->from == 0 && *cue[1].text);
    assert(subtitles_line(recording, 0, 0, &line) && line.text == cue->text && line.shown == 1.0f);
    assert(subtitles_line(recording, cue[1].from - 1, 0, &line) && line.text == cue->text);
    assert(subtitles_line(recording, cue[1].from, 0, &line) && line.text == cue[1].text);
    assert(subtitles_line(recording, 60000, 0, &line) && line.shown == 1.0f);       /* for as long as it is said */
    assert(subtitles_line(recording, 60000, SHOWN_AFTER_MS - 1, &line) && line.shown < 1.0f);
    assert(!subtitles_line(recording, 60000, SHOWN_AFTER_MS, &line));
    assert(subtitles_line(recording, 500, 450, &line));                             /* a shout stays to be read */
    assert(!subtitles_line(recording, SHOWN_LEAST_MS, SHOWN_AFTER_MS + 1000, &line));
    assert(!subtitles_line(0, 0, 0, &line));
    puts("PASS subtitles: a line's parts follow its time, it stays to be read and then goes");
}

static void drawn(void)
{
    static const float shapes[] = {4.0f / 3, 16.0f / 9, 21.0f / 9, 0};
    SubtitleLine lines[5];
    int i, k, n, shape, low, most = 0, rows = 0, CUES = 0;
    Row row[ROWS];
    for (i = 0; i < TEXTS; i++) CUES += k_texts[i].count;
    for (i = 0; i < 5; i++) {
        lines[i].speaker = "Tal'Set";
        lines[i].text = "The Senate has decided to release the tethers and destroy the city before the army comes.";
        lines[i].shown = 1;
        lines[i].story = 1;
    }
    assert(!subtitles_build(lines, 1, 16.0f / 9, 0, vertices));          /* no font yet */
    make_font();
    assert(weapon_wheel_font(atlas, fnt, sizeof fnt));
    assert(subtitles_build(lines, 1, 16.0f / 9, 0, vertices) > 0);       /* the menus' letters will do */
    /* A letter two pixels wide in its black outline: clear, black, white. */
    for (i = 24; i < 34; i++) {
        letters[i * WHEEL_PLAIN_WIDTH + 12] = letters[i * WHEEL_PLAIN_WIDTH + 15] = 0xFF000000u;
        letters[i * WHEEL_PLAIN_WIDTH + 13] = letters[i * WHEEL_PLAIN_WIDTH + 14] = 0xFFF0C060u;
    }
    assert(!weapon_wheel_plain_font(atlas, letters, fnt, sizeof fnt - 1));
    assert(weapon_wheel_plain_font(atlas, letters, fnt, sizeof fnt));
    {
        const uint32_t *across = atlas + (WHEEL_PLAIN_TOP + 29 * WHEEL_PLAIN_SCALE) * WHEEL_ATLAS_WIDTH;
        assert(across[8 * WHEEL_PLAIN_SCALE] >> 24 == 0);
        assert(across[12 * WHEEL_PLAIN_SCALE + 1] >> 24 > 200 && (across[12 * WHEEL_PLAIN_SCALE + 1] & 255) < 60);
        assert(across[14 * WHEEL_PLAIN_SCALE] == 0xFFFFFFFFu);
    }
    for (shape = 0; shape < 4; shape++)
        for (low = 0; low < 2; low++)
            for (i = 0; i < CUES + 5; i++) {
                float aspect = shapes[shape] > 0 ? shapes[shape] : 4.0f / 3;
                const Cue *cue = cue_at(i);
                if (cue && !*cue->text) continue;              /* a silence */
                if (cue) {
                    char whole[256];
                    SubtitleLine one = {cue->speaker, cue->text, 1, 1};
                    n = subtitles_build(&one, 1, shapes[shape], low, vertices);
                    /* All of it is there: no row dropped. */
                    snprintf(whole, sizeof whole, "%s%s%s", one.speaker, *one.speaker ? ": " : "", one.text);
                    k = rows_at(whole, aspect * 0.86f > 1.15f ? 1.15f : aspect * 0.86f, row);
                    assert(k <= ROWS);
                    if (k > rows) rows = k;
                } else n = subtitles_build(lines, i - CUES + 1, shapes[shape], low, vertices);
                assert(n > 0 && n % 3 == 0 && n <= SUBTITLE_VERTICES);
                if (n > most) most = n;
                for (k = 0; k < n; k++) {
                    const float *v = vertices + k * WHEEL_FLOATS;
                    int f;
                    for (f = 0; f < WHEEL_FLOATS; f++) assert(isfinite(v[f]));
                    assert(fabsf(v[0]) < aspect / 2 && v[1] > -0.5f && v[1] < 0.5f);        /* inside the picture */
                    assert(low || v[1] < 0.36f);                                           /* above the health */
                    for (f = 2; f < WHEEL_FLOATS; f++) assert(v[f] >= 0 && v[f] <= 1);
                }
            }
    lines[0].text = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    subtitles_build(lines, 1, 4.0f / 3, 0, vertices);                    /* one long word: no hang */
    printf("PASS subtitles: every line whole in the picture, at most %d rows (%d vertices with several)\n", rows, most);
}

int main(void)
{
    text();
    time_shown();
    drawn();
    return 0;
}
