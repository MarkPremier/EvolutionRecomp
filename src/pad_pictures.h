#ifndef PAD_PICTURES_H
#define PAD_PICTURES_H
#include <stdint.h>

/* Pictures of today's controllers and their buttons for Control Setup and
 * the menus' prompts (issue #63; see pad_pictures.c). */
enum { PAD_XBOX, PAD_PLAYSTATION, PAD_NINTENDO,
       PAD_NINTENDO_LABELS,         /* its A answers as A (SDL), not the bottom button */
       PAD_KINDS };
enum { PAD_PICTURE_DPAD_LR, PAD_PICTURE_DPAD_UD, PAD_PICTURE_LSTICK_LR, PAD_PICTURE_LSTICK_PRESS,
       PAD_PICTURE_LSTICK_UD, PAD_PICTURE_LTRIGGER, PAD_PICTURE_RSTICK_LR, PAD_PICTURE_RSTICK_PRESS,
       PAD_PICTURE_RSTICK_UD, PAD_PICTURE_RTRIGGER, PAD_PICTURE_A, PAD_PICTURE_B, PAD_PICTURE_BLACK,
       PAD_PICTURE_WHITE, PAD_PICTURE_X, PAD_PICTURE_Y, PAD_PICTURE_PAD, PAD_PICTURE_PAD_SMALL,
       PAD_PICTURES };

/* The disc's texture each stands in for, by the hash the renderer knows it by. */
extern const uint64_t k_pad_picture_hashes[PAD_PICTURES];

/* The picture as B8G8R8A8, *size square, with all its *levels mip levels, each
 * after the one before; the caller frees it. NULL: no memory. */
uint32_t *pad_picture(int kind, int picture, uint32_t *size, uint32_t *levels);

#endif
