/* ps2_posix.c: the POSIX calls under picolibc's stdio and libc++'s
   filesystem, on the IOP file server (<mx/sif.h>).

   The paths are Unix ones: "/" is the directory of the ELF, so "/base/assets0.pk3"
   is "base/assets0.pk3" there; a relative path is taken from the
   current directory (chdir, "/" at the start). Descriptors 0, 1 and 2 are
   the console (maxsdk's glue: mx_glue_write); the files are 3 and up.

   The server has no stat: a path is a directory if it opens as one, else
   a file if it opens (its size by lseek). It has no rename: a copy. */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <limits.h>
#include <unistd.h>
#include <utime.h>

#include <mx/sif.h>
#include <mx/vm.h>
#include <mx/mx.h>

ssize_t mx_glue_write(int fd, const void *buf, size_t n);
void mx_glue_exit(int status) __attribute__((noreturn));

/* the end of the program (exit, after its handlers) */
void _exit(int status) { mx_glue_exit(status); }

#define FIO_RDWR 0x0003
#define FIO_APPEND 0x0100
#define NFILES 32
#define FD0 3

/* ---- paths ------------------------------------------------------------------- */

static char cwd[PATH_MAX] = "/";

/* path (absolute or relative) as an absolute one with "." and ".." gone,
   in out (PATH_MAX); returns out */
static char *normalize(const char *path, char *out) {
  char tmp[PATH_MAX * 2];
  if (path[0] == '/')
    snprintf(tmp, sizeof tmp, "%s", path);
  else
    snprintf(tmp, sizeof tmp, "%s/%s", cwd, path);
  char *o = out;
  *o++ = '/';
  for (char *p = tmp; *p;) {
    while (*p == '/')
      p++;
    char *e = p;
    while (*e && *e != '/')
      e++;
    size_t n = (size_t)(e - p);
    if (n == 0 || (n == 1 && p[0] == '.')) {
    } else if (n == 2 && p[0] == '.' && p[1] == '.') {
      if (o > out + 1) {
        o--;
        while (o > out + 1 && o[-1] != '/')
          o--;
      }
    } else if (o + n + 1 < out + PATH_MAX) {
      memcpy(o, p, n);
      o += n;
      *o++ = '/';
    }
    p = e;
  }
  if (o > out + 1)
    o--;
  *o = 0;
  return out;
}

/* the file server's name of path: the absolute path without its first '/',
   so in the directory of the ELF */
static const char *host_path(const char *path, char *out) {
  char abs[PATH_MAX];
  normalize(path, abs);
  snprintf(out, PATH_MAX + 8, "%s", abs + 1);
  return out;
}

char *getcwd(char *buf, size_t size) {
  size_t n = strlen(cwd) + 1;
  if (!buf) {
    buf = malloc(size > n ? size : n);
    if (!buf)
      return NULL;
    size = size > n ? size : n;
  }
  if (size < n) {
    errno = ERANGE;
    return NULL;
  }
  memcpy(buf, cwd, n);
  return buf;
}

int chdir(const char *path) {
  struct stat st;
  if (stat(path, &st) < 0)
    return -1;
  if (!S_ISDIR(st.st_mode)) {
    errno = ENOTDIR;
    return -1;
  }
  char abs[PATH_MAX];
  normalize(path, abs);
  strcpy(cwd, abs);
  return 0;
}

char *realpath(const char *path, char *resolved) {
  struct stat st;
  if (stat(path, &st) < 0)
    return NULL;
  if (!resolved && !(resolved = malloc(PATH_MAX)))
    return NULL;
  return normalize(path, resolved);
}

/* ---- files ------------------------------------------------------------------- */

static struct {
  int used, fio;
} files[NFILES];

static int fio_of(int fd) {
  int i = fd - FD0;
  if (i < 0 || i >= NFILES || !files[i].used) {
    errno = EBADF;
    return -1;
  }
  return files[i].fio;
}

int open(const char *path, int flags, ...) {
  char hp[PATH_MAX + 8];
  int f;
  switch (flags & O_ACCMODE) {
  case O_WRONLY: f = MX_FIO_WRONLY; break;
  case O_RDWR: f = FIO_RDWR; break;
  default: f = MX_FIO_RDONLY; break;
  }
  if (flags & O_CREAT)
    f |= MX_FIO_CREAT;
  if (flags & O_TRUNC)
    f |= MX_FIO_TRUNC;
  if (flags & O_APPEND)
    f |= FIO_APPEND;
  int i;
  for (i = 0; i < NFILES && files[i].used; i++)
    ;
  if (i == NFILES) {
    errno = EMFILE;
    return -1;
  }
  int fio = mx_fio_open(host_path(path, hp), f);
  if (fio < 0) {
    errno = ENOENT;
    return -1;
  }
  files[i].used = 1, files[i].fio = fio;
  return FD0 + i;
}

int close(int fd) {
  int fio = fio_of(fd);
  if (fio < 0)
    return -1;
  files[fd - FD0].used = 0;
  mx_fio_close(fio);
  return 0;
}

ssize_t read(int fd, void *buf, size_t n) {
  if (fd < FD0) {
    errno = EBADF;
    return -1;
  }
  int fio = fio_of(fd);
  if (fio < 0)
    return -1;
  int r = mx_fio_read(fio, buf, (u32)n);
  if (r < 0) {
    errno = EIO;
    return -1;
  }
  return r;
}

ssize_t write(int fd, const void *buf, size_t n) {
  if (fd == 1 || fd == 2)
    return mx_glue_write(fd, buf, n);
  int fio = fio_of(fd);
  if (fio < 0)
    return -1;
  /* mx_fio_write: 0 when all n bytes were written */
  if (mx_fio_write(fio, buf, (u32)n) < 0) {
    errno = EIO;
    return -1;
  }
  return (ssize_t)n;
}

off_t lseek(int fd, off_t off, int whence) {
  int fio = fio_of(fd);
  if (fio < 0)
    return -1;
  int r = mx_fio_lseek(fio, (s32)off, whence);
  if (r < 0) {
    errno = EINVAL;
    return -1;
  }
  return r;
}

static void fill_stat(struct stat *st, int dir, long size) {
  memset(st, 0, sizeof *st);
  st->st_mode = dir ? S_IFDIR | 0755 : S_IFREG | 0644;
  st->st_nlink = 1;
  st->st_size = size;
  st->st_blksize = 2048;
  st->st_blocks = (size + 511) / 512;
}

int fstat(int fd, struct stat *st) {
  if (fd >= 0 && fd < FD0) {
    fill_stat(st, 0, 0);
    st->st_mode = S_IFCHR | 0666;
    return 0;
  }
  int fio = fio_of(fd);
  if (fio < 0)
    return -1;
  int cur = mx_fio_lseek(fio, 0, MX_FIO_SEEK_CUR);
  int size = mx_fio_lseek(fio, 0, MX_FIO_SEEK_END);
  mx_fio_lseek(fio, cur, MX_FIO_SEEK_SET);
  fill_stat(st, 0, size);
  return 0;
}

int stat(const char *path, struct stat *st) {
  char hp[PATH_MAX + 8];
  host_path(path, hp);
  /* a directory first: PCSX2's host: opens directories as files too */
  int d = mx_fio_dopen(hp);
  if (d >= 0) {
    mx_fio_dclose(d);
    fill_stat(st, 1, 0);
    return 0;
  }
  int fio = mx_fio_open(hp, MX_FIO_RDONLY);
  if (fio >= 0) {
    int size = mx_fio_lseek(fio, 0, MX_FIO_SEEK_END);
    mx_fio_close(fio);
    fill_stat(st, 0, size);
    return 0;
  }
  errno = ENOENT;
  return -1;
}

int lstat(const char *path, struct stat *st) { return stat(path, st); }

int access(const char *path, int mode) {
  struct stat st;
  return stat(path, &st);
}

int isatty(int fd) { return fd >= 0 && fd < FD0; }

/* mkdir, remove and rmdir: done when the path is (not) there after (PCSX2
   answers a remove with an error but removes the file) */
static int exists(const char *path, int dir) {
  struct stat st;
  return stat(path, &st) == 0 && (dir < 0 || S_ISDIR(st.st_mode) == dir);
}

int mkdir(const char *path, mode_t mode) {
  char hp[PATH_MAX + 8];
  if (exists(path, -1)) {
    errno = EEXIST;
    return -1;
  }
  mx_fio_mkdir(host_path(path, hp), (int)mode);
  if (!exists(path, 1)) {
    errno = EACCES;
    return -1;
  }
  return 0;
}
int unlink(const char *path) {
  char hp[PATH_MAX + 8];
  if (!exists(path, 0)) {
    errno = ENOENT;
    return -1;
  }
  mx_fio_remove(host_path(path, hp));
  if (exists(path, 0)) {
    errno = EACCES;
    return -1;
  }
  return 0;
}
int rmdir(const char *path) {
  char hp[PATH_MAX + 8];
  mx_fio_rmdir(host_path(path, hp));
  if (exists(path, 1)) {
    errno = ENOTEMPTY;
    return -1;
  }
  return 0;
}
int remove(const char *path) { return exists(path, 1) ? rmdir(path) : unlink(path); }
/* the server has no rename: a copy, then the old one removed */
int rename(const char *from, const char *to) {
  if (exists(to, 0))
    unlink(to);
  int in = open(from, O_RDONLY), out = in < 0 ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC);
  if (in < 0 || out < 0) {
    if (in >= 0)
      close(in);
    errno = ENOENT;
    return -1;
  }
  static char buf[8192];
  ssize_t n;
  while ((n = read(in, buf, sizeof buf)) > 0)
    write(out, buf, (size_t)n);
  close(in);
  close(out);
  return unlink(from);
}
int chmod(const char *path, mode_t mode) { return 0; }
int fchmod(int fd, mode_t mode) { return 0; }
int utime(const char *path, const struct utimbuf *t) { return 0; }
int ftruncate(int fd, off_t len) {
  errno = EROFS;
  return -1;
}
int truncate(const char *path, off_t len) {
  errno = EROFS;
  return -1;
}
int statvfs(const char *path, struct statvfs *buf) {
  errno = ENOSYS;
  return -1;
}
int fstatvfs(int fd, struct statvfs *buf) {
  errno = ENOSYS;
  return -1;
}

/* ---- directories ----------------------------------------------------------- */

struct ps2_dir {
  int fio;
  struct dirent ent;
};

DIR *opendir(const char *path) {
  char hp[PATH_MAX + 8];
  int d = mx_fio_dopen(host_path(path, hp));
  if (d < 0) {
    errno = ENOENT;
    return NULL;
  }
  DIR *dir = calloc(1, sizeof *dir);
  if (!dir) {
    mx_fio_dclose(d);
    errno = ENOMEM;
    return NULL;
  }
  dir->fio = d;
  return dir;
}

struct dirent *readdir(DIR *dir) {
  u32 size;
  if (mx_fio_dread(dir->fio, dir->ent.d_name, sizeof dir->ent.d_name, &size) <= 0)
    return NULL;
  dir->ent.d_ino = 1;
  dir->ent.d_type = DT_UNKNOWN;
  return &dir->ent;
}

int closedir(DIR *dir) {
  mx_fio_dclose(dir->fio);
  free(dir);
  return 0;
}

/* ---- time and the process ----------------------------------------------------- */

int clock_gettime(clockid_t id, struct timespec *tp) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  tp->tv_sec = tv.tv_sec;
  tp->tv_nsec = tv.tv_usec * 1000;
  return 0;
}

int usleep(useconds_t us) {
  struct timeval a, b;
  gettimeofday(&a, NULL);
  do
    gettimeofday(&b, NULL);
  while ((b.tv_sec - a.tv_sec) * 1000000ll + (b.tv_usec - a.tv_usec) < (long long)us);
  return 0;
}

unsigned sleep(unsigned s) {
  usleep(s * 1000000u);
  return 0;
}

pid_t getpid(void) { return 1; }

int gethostname(char *name, size_t len) {
  snprintf(name, len, "ps2");
  return 0;
}

/* ---- glob: a pattern in the last part of the path only --------------------- */

#include <fnmatch.h>
#include <glob.h>

int glob(const char *pattern, int flags, int (*err)(const char *, int), glob_t *g) {
  char dir[PATH_MAX];
  const char *slash = strrchr(pattern, '/');
  const char *pat = slash ? slash + 1 : pattern;
  if (slash) {
    size_t n = (size_t)(slash - pattern);
    memcpy(dir, pattern, n);
    dir[n] = 0;
    if (!n)
      strcpy(dir, "/");
  } else {
    strcpy(dir, ".");
  }
  if (!(flags & GLOB_APPEND)) {
    g->gl_pathc = 0;
    g->gl_pathv = NULL;
  }
  int found = 0;
  DIR *d = opendir(dir);
  if (d) {
    struct dirent *e;
    while ((e = readdir(d))) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
        continue;
      if (fnmatch(pat, e->d_name, 0))
        continue;
      char **v = realloc(g->gl_pathv, (size_t)(g->gl_pathc + 2) * sizeof *v);
      if (!v) {
        closedir(d);
        return GLOB_NOSPACE;
      }
      g->gl_pathv = v;
      size_t n = (slash ? (size_t)(slash - pattern) + 1 : 0) + strlen(e->d_name) + 1;
      char *s = malloc(n);
      if (!s) {
        closedir(d);
        return GLOB_NOSPACE;
      }
      snprintf(s, n, "%.*s%s", slash ? (int)(slash - pattern) + 1 : 0, pattern, e->d_name);
      v[g->gl_pathc++] = s;
      v[g->gl_pathc] = NULL;
      found++;
    }
    closedir(d);
  }
  g->gl_matchc = found;
  return found ? 0 : GLOB_NOMATCH;
}

void globfree(glob_t *g) {
  for (int i = 0; i < g->gl_pathc; i++)
    free(g->gl_pathv[i]);
  free(g->gl_pathv);
  g->gl_pathv = NULL;
  g->gl_pathc = 0;
}

/* ---- the process: one, no users, no signals ----------------------------------- */

#include <pwd.h>
#include <signal.h>
#include <sys/select.h>

pid_t fork(void) {
  errno = ENOSYS;
  return -1;
}
pid_t setsid(void) {
  errno = ENOSYS;
  return -1;
}
uid_t geteuid(void) { return 0; }
struct passwd *getpwuid(uid_t uid) { return NULL; }
int kill(pid_t pid, int sig) {
  errno = ESRCH;
  return -1;
}
int sigaction(int sig, const struct sigaction *act, struct sigaction *old) { return 0; }
void sync(void) {}

/* select without descriptors: a sleep (lnxapp.cpp's Sleep) */
int select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv) {
  if (tv)
    usleep((useconds_t)(tv->tv_sec * 1000000 + tv->tv_usec));
  return 0;
}

/* ---- mapped files ------------------------------------------------------------ */

/* a file mapped into VM (maxsdk's mx_vm_map_file: its pages read when first
   touched, given up without a write), by its Unix path; 0 when it is not
   there */
const void *ps2_map_file(const char *path, unsigned *size) {
  char hp[PATH_MAX + 8];
  u32 n = 0;
  const void *p = mx_vm_map_file(host_path(path, hp), &n);
  if (size)
    *size = n;
  return p;
}

/* malloc's large blocks (64 KiB and more: files read whole, inflate and
   image buffers, models, sounds) come from a heap of pages of their own in
   the VM region (ld --wrap=malloc,free,realloc,calloc). A freed block's
   whole pages are dropped (no write to the swap file): a level's load reads
   and frees hundreds of megabytes, and in malloc's VM those pages stayed as
   the load wrote them and were written out one by one. It also keeps them
   out of malloc's VM (128 MiB at most). */
#include <mx/mem.h>
#include <mx/cpu.h>
#include <mx/mx.h>

#define PS2_BIG (64u << 10)
#define PS2_BIG_VM (256u << 20)
#define PS2_HDR 16

void *__real_malloc(size_t n);
void __real_free(void *p);
void *__real_realloc(void *p, size_t n);
void *__real_calloc(size_t a, size_t b);
size_t malloc_usable_size(void *p);

static struct mx_heap *big_heap;
static int big_failed;
static uintptr_t big_lo = ~(uintptr_t)0, big_hi;

static int big_owns(const void *p) {
	uintptr_t a = (uintptr_t)p;
	return a >= big_lo && a < big_hi;
}

static void *big_alloc(size_t n) {
	if (!big_heap && !big_failed) {
		big_heap = mx_heap_create("ja.big", MX_MEM_PAGED, PS2_BIG_VM);
		big_failed = !big_heap;
	}
	if (!big_heap || n > PS2_BIG_VM)
		return 0;
	/* page aligned, so that a freed block drops all its pages */
	u8 *p = mx_heap_alloc(big_heap, (u32)n + PS2_HDR, MX_VM_PAGE);
	if (!p)
		return 0;
	*(size_t *)p = n;
	uintptr_t a = (uintptr_t)p;
	if (a < big_lo)
		big_lo = a;
	if (a + n + PS2_HDR > big_hi)
		big_hi = a + n + PS2_HDR;
	return p + PS2_HDR;
}

/* only the game's own (code in VM): libgl's and maxsdk's (in core) stay in
   malloc's heap */
#define PS2_GAME_CALLER() ((uintptr_t)__builtin_return_address(0) >= 0x08000000u)

void *__wrap_malloc(size_t n) {
	if (n >= PS2_BIG && PS2_GAME_CALLER()) {
		void *p = big_alloc(n);
		if (p)
			return p;
	}
	return __real_malloc(n);
}

void __wrap_free(void *p) {
	if (big_owns(p))
		mx_heap_free(big_heap, (u8 *)p - PS2_HDR);
	else
		__real_free(p);
}

void *__wrap_calloc(size_t a, size_t b) {
	size_t n = a * b;
	if (b && n / b != a)
		return 0;
	if (n >= PS2_BIG && PS2_GAME_CALLER()) {
		/* fresh pages of the heap read as zero only the first time: clear */
		void *p = big_alloc(n);
		if (p)
			return memset(p, 0, n);
	}
	return __real_calloc(a, b);
}

void *__wrap_realloc(void *p, size_t n) {
	if (!p)
		return __wrap_malloc(n);
	if (!n) {
		__wrap_free(p);
		return 0;
	}
	size_t old;
	if (big_owns(p))
		old = *(size_t *)((u8 *)p - PS2_HDR);
	else if (n >= PS2_BIG && PS2_GAME_CALLER())
		old = malloc_usable_size(p);
	else
		return __real_realloc(p, n);
	if (n <= old && (n >= PS2_BIG || !big_owns(p)))
		return p;
	void *q = __wrap_malloc(n);
	if (!q)
		return 0;
	memcpy(q, p, old < n ? old : n);
	__wrap_free(p);
	return q;
}

/* The zone's small blocks (z_memman_pc.cpp: up to PS2_ZSMALL bytes with its
   header and tail), by tag, in pages of their own: in malloc's heap the
   small blocks a level keeps using (ICARUS, G_ALLOC, image_t, ...) were
   spread over a hundred pages among those it loaded and no longer reads,
   and a frame touched them all. Each tag takes pages (32 KiB) of a heap of
   pages and cuts them into blocks by size class (16 bytes); a freed block
   goes to its class's list. */
#define PS2_ZSMALL 4096u
#define PS2_ZTAGS 64
#define PS2_ZCLASSES (PS2_ZSMALL / 16)
#define PS2_ZVM (64u << 20)

static struct mx_heap *zs_heap;
static int zs_failed;
static uintptr_t zs_lo = ~(uintptr_t)0, zs_hi;
static u8 *zs_cur[PS2_ZTAGS];
static u32 zs_left[PS2_ZTAGS];
static void *zs_free[PS2_ZTAGS][PS2_ZCLASSES];

void *ps2_zalloc(unsigned bytes, int tag, int zero) {
	if (bytes > PS2_ZSMALL || tag < 0 || tag >= PS2_ZTAGS)
		return 0;
	u32 c = (bytes + 15) / 16 - 1, n = (c + 1) * 16;
	void *p = zs_free[tag][c];
	if (p) {
		zs_free[tag][c] = *(void **)p;
	} else {
		if (zs_left[tag] < n) {
			if (!zs_heap && !zs_failed) {
				zs_heap = mx_heap_create("ja.small", MX_MEM_PAGED, PS2_ZVM);
				zs_failed = !zs_heap;
			}
			u8 *pg = zs_heap ? mx_heap_alloc(zs_heap, MX_VM_PAGE, MX_VM_PAGE) : 0;
			if (!pg)
				return 0;
			/* the rest of the last page: blocks of its size class's lists */
			while (zs_left[tag] >= 16) {
				u32 rc = zs_left[tag] / 16 - 1;
				if (rc >= PS2_ZCLASSES)
					rc = PS2_ZCLASSES - 1;
				*(void **)zs_cur[tag] = zs_free[tag][rc];
				zs_free[tag][rc] = zs_cur[tag];
				zs_cur[tag] += (rc + 1) * 16;
				zs_left[tag] -= (rc + 1) * 16;
			}
			zs_cur[tag] = pg;
			zs_left[tag] = MX_VM_PAGE;
			if ((uintptr_t)pg < zs_lo)
				zs_lo = (uintptr_t)pg;
			if ((uintptr_t)pg + MX_VM_PAGE > zs_hi)
				zs_hi = (uintptr_t)pg + MX_VM_PAGE;
		}
		p = zs_cur[tag];
		zs_cur[tag] += n;
		zs_left[tag] -= n;
	}
	if (zero)
		memset(p, 0, n);
	return p;
}

/* The zone's larger blocks of the sounds (TAG_SND_*, above PS2_ZSMALL; from
   64 KiB malloc's ja.big has them anyway): a heap of pages of their own. The
   sounds are loaded and freed while the game plays (voices, s_soundpoolmegs),
   and in malloc's heap their holes took the small objects the game makes
   then (ICARUS' lists): each malloc and free wrote headers in pages of cold
   samples, which went to the swap file and came back. This heap keeps its
   bookkeeping apart, and drops the whole pages a free leaves. */
#define PS2_SNDVM (32u << 20)
static struct mx_heap *snd_heap;
static int snd_failed;
static uintptr_t snd_lo = ~(uintptr_t)0, snd_hi;

void *ps2_zalloc_snd(unsigned bytes, int zero) {
	if (bytes <= PS2_ZSMALL)
		return 0;
	if (!snd_heap && !snd_failed) {
		snd_heap = mx_heap_create("ja.snd", MX_MEM_PAGED, PS2_SNDVM);
		snd_failed = !snd_heap;
	}
	/* 32 KiB and more page aligned: its free drops its pages */
	u8 *p = snd_heap ? mx_heap_alloc(snd_heap, bytes, bytes >= MX_VM_PAGE ? MX_VM_PAGE : 16) : 0;
	if (!p)
		return 0;
	uintptr_t a = (uintptr_t)p;
	if (a < snd_lo)
		snd_lo = a;
	if (a + bytes > snd_hi)
		snd_hi = a + bytes;
	if (zero)
		memset(p, 0, bytes);
	return p;
}

/* 1 if p was the zone's small block (bytes as allocated, tag its tag) */
int ps2_zfree(void *p, unsigned bytes, int tag) {
	uintptr_t a = (uintptr_t)p;
	if (a >= snd_lo && a < snd_hi) {
		mx_heap_free(snd_heap, p);
		return 1;
	}
	if (a < zs_lo || a >= zs_hi)
		return 0;
	u32 c = (bytes + 15) / 16 - 1;
	*(void **)p = zs_free[tag][c];
	zs_free[tag][c] = p;
	return 1;
}
