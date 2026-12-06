/* SDL.h for the PS2 port: what shared/sys/sys_main.cpp asks of SDL 2 (its
   end, version message, clipboard, error box); the system layer is code/ps2,
   not SDL */
#ifndef PS2_SDL_H
#define PS2_SDL_H
#include <stdlib.h>
#define SDL_MAJOR_VERSION 2
#define SDL_MINOR_VERSION 0
#define SDL_PATCHLEVEL 0
#define SDL_VERSIONNUM(X, Y, Z) ((X)*1000 + (Y)*100 + (Z))
#define SDL_VERSION_ATLEAST(X, Y, Z) (SDL_VERSIONNUM(2, 0, 0) >= SDL_VERSIONNUM(X, Y, Z))
#define SDL_INIT_TIMER 0x01
#define SDL_INIT_VIDEO 0x20
#define SDL_INIT_JOYSTICK 0x200
#define SDL_INIT_GAMECONTROLLER 0x2000
#define SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS "SDL_VIDEO_MINIMIZE_ON_FOCUS_LOSS"
typedef struct { unsigned char major, minor, patch; } SDL_version;
static inline int SDL_Init(unsigned flags) { (void)flags; return 0; }
static inline void SDL_Quit(void) {}
static inline const char *SDL_GetError(void) { return ""; }
static inline int SDL_SetHint(const char *n, const char *v) { (void)n; (void)v; return 1; }
static inline const char *SDL_getenv(const char *n) { return getenv(n); }
static inline int SDL_setenv(const char *n, const char *v, int o) { (void)n; (void)v; (void)o; return 0; }
static inline void SDL_GetVersion(SDL_version *v) { v->major = 2; v->minor = 0; v->patch = 0; }
static inline const char *SDL_GetCurrentVideoDriver(void) { return "ps2"; }
#define SDL_VERSION(v) ((v)->major = SDL_MAJOR_VERSION, (v)->minor = SDL_MINOR_VERSION, \
                        (v)->patch = SDL_PATCHLEVEL)
#define SDL_MESSAGEBOX_ERROR 0x10
static inline int SDL_HasClipboardText(void) { return 0; }
static inline char *SDL_GetClipboardText(void) { return 0; }
static inline void SDL_free(void *p) { free(p); }
static inline int SDL_ShowSimpleMessageBox(unsigned f, const char *t, const char *m, void *w)
{ (void)f; (void)t; (void)m; (void)w; return -1; }
#endif
