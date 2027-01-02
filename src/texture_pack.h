#ifndef TEXTURE_PACK_H
#define TEXTURE_PACK_H

#include <stddef.h>
#include <stdint.h>

/* The game's textures out to PNG files, and the player's own back in their
 * place (issue #61; see texture_pack.c). `folder`: where texture_export and
 * textures are, turok_settings.ini's. */

/* Every texture of the disc in `game_dir` written; with `lightmaps`, the
 * levels' baked light too. A line of how it went into `result`; 0: failed. */
int texture_pack_export(const char *game_dir, const char *folder, int lightmaps, char *result, size_t size);

/* The files of <folder>/textures used, or (on 0) none; looked for afresh each
 * time, in the background. */
void texture_pack_use(const char *game_dir, const char *folder, int on);

/* Textures the game's settings draw a changed copy of (a smaller crosshair, a
 * scope for the wide screen): `own` is given the picture of the player's file
 * for each, its alpha as it will be drawn, or NULL where there is none (or
 * none that can be read here), each time the files are looked for and when
 * they are turned off. It is malloc'ed, and own's to free. Called from the
 * search's thread. `hashes` must last. */
typedef void (*TexturePackOwn)(uint64_t hash, uint32_t *pixels, uint32_t width, uint32_t height);
void texture_pack_watch(const uint64_t *hashes, uint32_t count, TexturePackOwn own);

#endif
