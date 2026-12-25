/* The level's floors, walls and ceilings, for the shadow map: the game's own
 * holds only the creatures, so their shadows fell through every surface below
 * them. Read from the game's memory whenever they change and handed to the
 * renderer (nv2a_gpu_set_shadow_level). */
#ifndef SHADOW_LEVEL_H
#define SHADOW_LEVEL_H
#include <stdint.h>

/* Once a frame, before it is drawn. level: sub_00104600's this. */
void shadow_level_frame(uint32_t level);
#endif
