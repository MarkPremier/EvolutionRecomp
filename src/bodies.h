#ifndef BODIES_H
#define BODIES_H
#include <stdint.h>
/* Bodies that stay where they fell (Video Options, Keep bodies): the enemy is
 * removed as the game always did, its model is left behind (bodies.c). */
void bodies_update(void);       /* in place of sub_0013D000, the dead's update */
int bodies_hold_alpha(void);    /* 1 while the game's own fade is to be left out */
void bodies_returned(uint32_t actor);   /* the game brings it back: its model too */
void bodies_deleted(uint32_t actor);    /* the game deletes it */
void bodies_frame(uint32_t level, float seconds);   /* once a frame: twitches; the oldest beyond the limit fade */
void bodies_damage(void);       /* in place of sub_0015F0A0, a plain actor's TakeDamage */
void bodies_twitch_joint(void); /* in place of sub_00133B00, a twitching joint */
void bodies_reset(void);        /* the level is being left */
struct XboxState;
void bodies_state(struct XboxState *state);     /* a quick save's part (quick_save.c) */
#endif
