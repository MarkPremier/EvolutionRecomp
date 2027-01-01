/* Saves of the whole game as it stands (quick_save.c): each of the game's four
 * files has its own quick save and SAVE_ROWS - 1 more, chosen on the pause
 * menu's Save and Load pages (video_settings.c). Row 0 is the quick save. */
#ifndef TUROK_QUICK_SAVE_H
#define TUROK_QUICK_SAVE_H

#define SAVE_ROWS  11
#define SAVE_LABEL 44           /* characters of a row's two texts, with their end */
#define SAVE_VALUE 20
enum { SAVE_PAGE_NONE, SAVE_PAGE_SAVE, SAVE_PAGE_LOAD };

/* A page opened (or none any more): its file's saves are looked up. */
void quick_save_page(int page);
/* A row's texts; `focus` is the row in focus (-1: none). */
void quick_save_row(int row, int focus, char label[SAVE_LABEL], char value[SAVE_VALUE]);
/* A row chosen. 1: the menus are to be left, the save is made once in play. */
int quick_save_choose(int row);
/* New Game begun: the last one's quick save is not this one's. */
void quick_save_new_game(void);

#endif
