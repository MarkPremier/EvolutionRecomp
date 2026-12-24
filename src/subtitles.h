#ifndef SUBTITLES_H
#define SUBTITLES_H

#include <stdint.h>

/* Subtitles (issue #39): the text of a recording, and the triangles that show
 * it, in the weapon wheel's letters. No guest memory, no renderer:
 * recomp_manual.c says what is being said, the toolkit's overlay draws. */

#define SUBTITLE_LINES 3                /* at once; the newest */
#define SUBTITLE_VERTICES 8192

typedef struct SubtitleLine {
    const char *speaker, *text;         /* the speaker's empty: not shown */
    float shown;                        /* it fades, 0 to 1 */
    int story;
} SubtitleLine;

/* Whether a recording has text, and that is asked for: 1 the story's lines,
 * 2 all. */
int subtitles_wanted(uint32_t recording, int wanted);

/* What a recording shows `age` milliseconds after its first word, `quiet`
 * since it last was heard. 0: nothing any more. */
int subtitles_line(uint32_t recording, uint32_t age, uint32_t quiet, SubtitleLine *line);

/* The lines' vertices, at most SUBTITLE_VERTICES of WHEEL_FLOATS, into `out`,
 * the newest (the last) at the bottom; how many. `aspect` is the picture's
 * width over its height; `low` puts them at its very bottom (a cutscene's
 * black bar), else they are above the game's own displays. */
int subtitles_build(const SubtitleLine *lines, int count, float aspect, int low, float *out);

#endif
