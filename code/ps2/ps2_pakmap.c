/* A pk3 of stored (not packed) files mapped into VM (maxsdk's
   mx_vm_map_file): its files are used where they lie in the mapped pages,
   not read into memory. Those pages are read when first touched and, never
   written, dropped when memory is needed (no swap file). For data the game
   only reads: ps2snd.pk3's sounds (snd_ps2.cpp), ps2raw.pk3's animations
   (rd-vanilla's tr_model.cpp) and music (snd_dma.cpp). The files are found
   by name through a table of the central directory's names by hash (open
   addressing); a name is compared with the local header's, case and
   slashes as the game's file system takes them. */

#include "ps2_pakmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <mx/vm.h>

struct ps2_pak {
	const unsigned char *map;
	unsigned size, n, mask;
	struct ent {
		unsigned hash, at, bytes;
	} *tab;
};

static int fold(int c) { return c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? c + 32 : c; }

static unsigned hash(const char *s, int n) {
	unsigned h = 2166136261u;
	for (int i = 0; i < n; i++)
		h = (h ^ (unsigned)fold((unsigned char)s[i])) * 16777619u;
	return h ? h : 1;
}

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned rd32(const unsigned char *p) { return rd16(p) | rd16(p + 2) << 16; }

struct ps2_pak *ps2_pak_map(const char *path) {
	u32 size = 0;
	const unsigned char *m = mx_vm_map_file(path, &size);
	if (!m)
		return NULL;
	/* the end of the central directory: in the last 64 KiB + 22 bytes */
	const unsigned char *e = NULL;
	for (u32 i = size >= 22 ? size - 22 : 0; size >= 22 && i + 65557 >= size; i--) {
		if (rd32(m + i) == 0x06054b50u) {
			e = m + i;
			break;
		}
		if (!i)
			break;
	}
	struct ps2_pak *p = e ? calloc(1, sizeof *p) : NULL;
	unsigned count = e ? rd16(e + 10) : 0, cd = e ? rd32(e + 16) : 0, cap = 1;
	while (cap < count * 2)
		cap <<= 1;
	if (p)
		p->tab = calloc(cap, sizeof *p->tab);
	if (!p || !p->tab || cd >= size) {
		if (p)
			free(p->tab);
		free(p);
		mx_vm_unmap_file(m);
		return NULL;
	}
	p->map = m, p->size = size, p->mask = cap - 1;
	const unsigned char *c = m + cd;
	for (unsigned i = 0; i < count && c + 46 <= m + size && rd32(c) == 0x02014b50u; i++) {
		unsigned nlen = rd16(c + 28), xlen = rd16(c + 30), clen = rd16(c + 32);
		if (rd16(c + 10) == 0 && rd32(c + 20) == rd32(c + 24)) { /* stored */
			unsigned h = hash((const char *)c + 46, (int)nlen), k = h & p->mask;
			while (p->tab[k].hash)
				k = (k + 1) & p->mask;
			p->tab[k].hash = h, p->tab[k].at = rd32(c + 42), p->tab[k].bytes = rd32(c + 20);
			p->n++;
		}
		c += 46 + nlen + xlen + clen;
	}
	return p;
}

unsigned ps2_pak_count(const struct ps2_pak *p) { return p ? p->n : 0; }

const void *ps2_pak_find(const struct ps2_pak *p, const char *name, int *len) {
	if (!p)
		return NULL;
	int n = (int)strlen(name);
	unsigned h = hash(name, n);
	for (unsigned k = h & p->mask; p->tab[k].hash; k = (k + 1) & p->mask) {
		if (p->tab[k].hash != h)
			continue;
		const unsigned char *l = p->map + p->tab[k].at;
		if (p->tab[k].at + 30 > p->size || rd32(l) != 0x04034b50u || (int)rd16(l + 26) != n)
			continue;
		int same = 1;
		for (int i = 0; i < n && same; i++)
			same = fold(l[30 + i]) == fold((unsigned char)name[i]);
		if (!same)
			continue;
		unsigned at = p->tab[k].at + 30 + (unsigned)n + rd16(l + 28);
		if (at + p->tab[k].bytes > p->size)
			return NULL;
		*len = (int)p->tab[k].bytes;
		return p->map + at;
	}
	return NULL;
}

int ps2_pak_owns(const struct ps2_pak *p, const void *a) {
	return p && (const unsigned char *)a >= p->map && (const unsigned char *)a < p->map + p->size;
}

struct ps2_pak *ps2_pak_raw(const char *base) {
	static struct ps2_pak *raw;
	static int tried;
	if (!tried) {
		char path[512];
		tried = 1;
		while (*base == '/')
			base++;
		snprintf(path, sizeof path, "%s%sbase/ps2raw.pk3", base, *base ? "/" : "");
		raw = ps2_pak_map(path);
		printf("ps2: ps2raw.pk3 %s: %u files\n", raw ? "mapped" : "not there", ps2_pak_count(raw));
	}
	return raw;
}
