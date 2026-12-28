#ifndef TEXTURE_PACK_H
#define TEXTURE_PACK_H

/* The game's textures out to PNG files, and the player's own back in their
 * place (issue #61; see texture_pack.c). `folder`: where texture_export and
 * textures are, turok_settings.ini's. */

/* Every texture of the disc in `game_dir` written; with `lightmaps`, the
 * levels' baked light too. A line of how it went into `result`; 0: failed. */
int texture_pack_export(const char *game_dir, const char *folder, int lightmaps, char *result, size_t size);

/* The files of <folder>/textures used, or (on 0) none; looked for afresh each
 * time, in the background. */
void texture_pack_use(const char *game_dir, const char *folder, int on);

#endif
