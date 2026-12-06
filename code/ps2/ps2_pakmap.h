#ifndef PS2_PAKMAP_H
#define PS2_PAKMAP_H

/* A pk3 of stored files mapped into VM, its files read where they lie
   (ps2_pakmap.c). The pages are read-only: a store into one ends the game. */

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_pak;
/* path: the host path (fs_basepath's base/<file>); NULL: no such file */
struct ps2_pak *ps2_pak_map(const char *path);
/* the stored files it has */
unsigned ps2_pak_count(const struct ps2_pak *p);
/* name's bytes (*len their count), or NULL */
const void *ps2_pak_find(const struct ps2_pak *p, const char *name, int *len);
/* a is in its pages */
int ps2_pak_owns(const struct ps2_pak *p, const void *a);
/* ps2raw.pk3 (code/ps2/tools/mkps2raw.py: the animations and the music, each
   file at a multiple of 16 bytes) under fs_basepath's base/, mapped at the
   first call; NULL: not there */
struct ps2_pak *ps2_pak_raw(const char *fs_basepath);

#ifdef __cplusplus
}
#endif

#endif
