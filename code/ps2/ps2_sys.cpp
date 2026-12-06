/*
ps2_sys.cpp: the PS2's part of the system layer (what shared/sdl does on the
PC): the renderer and the game as linked-in modules, the window on libgl
(libs/libgl), the pad, the sound through maxsdk's PCM stream, and main with
the PS2's arguments. shared/sys/sys_main.cpp (its main is ps2_ja_main here),
sys_unix.cpp and con_passive.cpp do the rest.

The game's data is in PS2_DIR on the file server (base/assets0.pk3 ...):
the binary's directory, so fs_basepath.
*/

#include "client/client.h"
#include "client/snd_local.h"
#include "rd-common/tr_types.h"
#include "sys/sys_local.h"
#include "sys/sys_public.h"

extern "C" {
#include <mx/pad.h>
#include <mx/snd.h>
#include <mx/vm.h>
#include <GL/gl.h>
#ifndef JA_REN_PS2
#include <mxgl.h>
#endif
void mx_exit( int status ) __attribute__( ( noreturn ) );
int mx_printf( const char *fmt, ... );
}

#include "runcfg.h"

/* ---- the modules ------------------------------------------------------------- */

/* the Makefile's module objects: their entries, renamed */
extern "C" void *rd_GetRefAPI( int apiVersion, void *rimp );
extern "C" void *game_GetGameAPI( void *import );
extern "C" void game_dllEntry( intptr_t ( *syscall )( intptr_t, ... ) );
extern "C" intptr_t game_vmMain( int command, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t,
                                 intptr_t, intptr_t, intptr_t );

#define MOD_RENDERER ( (void *)1 )
#define MOD_GAME ( (void *)2 )

/* the engine's file name of a module (rdsp-vanilla_r5900.so, jagame_r5900.so,
   with or without a directory) to the one linked in */
void *ps2_LoadLibrary( const char *name ) {
	const char *base = strrchr( name, '/' );
	base = base ? base + 1 : name;
	if ( !Q_strncmp( base, "rdsp-vanilla_", 13 ) )
		return MOD_RENDERER;
	if ( !Q_strncmp( base, "jagame", 6 ) )
		return MOD_GAME;
	return NULL;
}

void *ps2_LoadFunction( void *handle, const char *name ) {
	if ( handle == MOD_RENDERER && !strcmp( name, "GetRefAPI" ) )
		return (void *)rd_GetRefAPI;
	if ( handle == MOD_GAME ) {
		if ( !strcmp( name, "GetGameAPI" ) )
			return (void *)game_GetGameAPI;
		if ( !strcmp( name, "dllEntry" ) )
			return (void *)game_dllEntry;
		if ( !strcmp( name, "vmMain" ) )
			return (void *)game_vmMain;
	}
	return NULL;
}

/* ---- odds and ends --------------------------------------------------------------- */

extern "C" unsigned getuid( void ) { return 0; }

/* no keyboard: the characters are Latin-1 as they are */
uint8_t ConvertUTF32ToExpectedCharset( uint32_t utf32 ) {
	return utf32 < 256 ? (uint8_t)utf32 : '?';
}

/* ---- the window: libgl ------------------------------------------------------------ */

#ifdef JA_REN_PS2
/* the screen is the renderer's (rd-ps2, rp_ja.cpp): it sets glConfig */
extern "C" int rp_screenshot( const char *path );
window_t WIN_Init( const windowDesc_t *desc, glconfig_t *glConfig ) {
	Cvar_Get( "r_availableModes", "", CVAR_ROM );
	IN_Init( NULL );
	window_t window = {};
	window.api = desc->api;
	return window;
}
#define PS2_FRAME_END()
#define PS2_SCREENSHOT( p ) rp_screenshot( p )
#else
#define PS2_FRAME_END() ( mxgl_end_frame(), mxgl_frame_done() )
#define PS2_SCREENSHOT( p ) mxgl_screenshot( p )
window_t WIN_Init( const windowDesc_t *desc, glconfig_t *glConfig ) {
	Cvar_Get( "r_availableModes", "", CVAR_ROM );
	mxgl_init();
	/* the system's TV mode (MXGL_SD: under MXOS the shell's video.mode) */
	mxgl_set_mode( MXGL_SD );
	int w, h;
	mxgl_screen( &w, &h );
	glConfig->vidWidth = w;
	glConfig->vidHeight = h;
	glConfig->colorBits = 32;
	glConfig->depthBits = 24;
	glConfig->stencilBits = 0;
	glConfig->isFullscreen = qtrue;
	glConfig->stereoEnabled = qfalse;
	glConfig->displayFrequency = mxgl_hz();
	glConfig->deviceSupportsGamma = qfalse;
	Com_Printf( "ps2: %s, %d x %d\n", mxgl_mode_name(), w, h );
	IN_Init( NULL );
	window_t window = {};
	window.api = desc->api;
	return window;
}
#endif

/* What the frames take of the VM: every 50 frames the page faults and the
   swap file's traffic since the last report; frames 200-250, the pages
   touched (TLB refills, at least one a frame for each page in use) by MiB:
   the working set. */
static void PS2_VmReport( int frames ) {
	static struct mx_vm_stats last;
	struct mx_vm_stats s;
	mx_vm_stats( &s );
	mx_printf( "ps2: vm %d free, faults %u, in %u, out %u, drops %u, zero %u, file %u, refills %u, swap %u ms, file %u ms, lock %u ms\n",
		s.free_frames, s.faults - last.faults, s.swap_ins - last.swap_ins, s.swap_outs - last.swap_outs,
		s.drops - last.drops, s.zero_fills - last.zero_fills, s.file_ins - last.file_ins,
		s.refills - last.refills, ( s.us_swap_in + s.us_swap_out - last.us_swap_in - last.us_swap_out ) / 1000, ( s.us_file_in - last.us_file_in ) / 1000, ( s.us_lock - last.us_lock ) / 1000 );
	last = s;
	static struct mx_vm_hot hot[256];
	if ( frames == 250 ) {
		mx_vm_refill_hist( hot, 256 );
	} else if ( frames == 300 ) {
		/* pages (32 KiB) touched by MiB */
		static u32 mib[4096];
		u32 pages = 0, n;
		memset( mib, 0, sizeof( mib ) );
		while ( ( n = mx_vm_refill_hist( hot, 256 ) ) > 0 && n <= 256 ) {
			for ( u32 i = 0; i < n; i++ ) {
				mib[( hot[i].va >> 20 ) & 4095]++;
				pages++;
			}
			if ( n < 256 )
				break;
		}
		mx_printf( "ps2: working set frames 250-300: %u pages, %u KiB\n", pages, pages * ( MX_VM_PAGE >> 10 ) );
		for ( u32 m = 0; m < 4096; m++ )
			if ( mib[m] )
				mx_printf( "ps2:   %08x %2u\n", m << 20, mib[m] );
	}
}

/* A level is loaded (CL_InitCGame). What the load wrote and the game does
   not touch again is still in memory, and each page the game brings in later
   pushes one of those out: a write to the swap file while it plays. They are
   written now, where a wait does not show, and stay in memory: when eviction
   takes them they are dropped (mx_vm_clean, as quake3's renderer). */
void PS2_LevelLoaded( void ) {
	if ( !mx_vm_active() )
		return;
	int t0 = Sys_Milliseconds();
	int n = mx_vm_clean();
	Com_Printf( "ps2: the level's written pages to the swap file: %d pages in %d ms\n", n, Sys_Milliseconds() - t0 );
}

void WIN_Present( window_t *window ) {
	static int frames, t0;
	PS2_FRAME_END();
	frames++;
	if ( frames % 50 == 0 ) {
		int t = Sys_Milliseconds();
		if ( t0 )
			mx_printf( "ps2: frame %d, %.1f fps\n", frames, 50000.0f / ( t - t0 ) );
		t0 = t;
		PS2_VmReport( frames );
	}
	if ( PS2_FRAMES > 0 && frames == PS2_FRAMES ) {
		int r = strcmp( PS2_SHOT, "none" ) ? PS2_SCREENSHOT( PS2_SHOT ) : 0;
		mx_printf( "ps2: frame %d, picture %s (%d)\n", frames, PS2_SHOT, r );
		mx_exit( 0 );
	}
}

void WIN_SetGamma( glconfig_t *glConfig, byte red[256], byte green[256], byte blue[256] ) {}
void WIN_Shutdown( void ) { IN_Shutdown(); }

#ifdef JA_REN_PS2
void *WIN_GL_GetProcAddress( const char *proc ) { return NULL; }
qboolean WIN_GL_ExtensionSupported( const char *extension ) { return qfalse; }
#else
/* libgl has no glCopyTexImage2D (tr_backend.cpp's screen copies): the
   texture's storage, then the copy */
extern "C" void APIENTRY glCopyTexImage2D( GLenum target, GLint level, GLenum internalformat, GLint x,
                                           GLint y, GLsizei width, GLsizei height, GLint border ) {
	glTexImage2D( target, level, internalformat, width, height, border, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	glCopyTexSubImage2D( target, level, 0, 0, x, y, width, height );
}

void *WIN_GL_GetProcAddress( const char *proc ) { return (void *)mxglGetProcAddress( proc ); }

qboolean WIN_GL_ExtensionSupported( const char *extension ) {
	const char *all = (const char *)glGetString( GL_EXTENSIONS );
	size_t n = strlen( extension );
	for ( const char *p = all; p && ( p = strstr( p, extension ) ); p += n ) {
		if ( ( p == all || p[-1] == ' ' ) && ( p[n] == ' ' || p[n] == 0 ) )
			return qtrue;
	}
	return qfalse;
}
#endif

/* ---- the pad ------------------------------------------------------------------------ */

/* in the menus the pad is the keyboard's arrows, enter and escape; in the game
   its buttons are the joystick keys (bound by the PS2's default config) and
   its sticks the axes: left the move (AXIS_SIDE, AXIS_FORWARD), right the
   view (AXIS_YAW, AXIS_PITCH; cl_input.cpp CL_JoystickMove) */
cvar_t *in_joystick;
static int pad_ok;

static const struct {
	u32 bit;
	int key;
	int menu; /* the key in the menus and the console; 0: the same */
} pad_keys[] = {
	{ MX_PAD_UP, A_CURSOR_UP },       { MX_PAD_DOWN, A_CURSOR_DOWN },
	{ MX_PAD_LEFT, A_CURSOR_LEFT },   { MX_PAD_RIGHT, A_CURSOR_RIGHT },
	{ MX_PAD_CROSS, A_JOY1, A_ENTER },  { MX_PAD_CIRCLE, A_JOY2, A_ESCAPE },
	{ MX_PAD_SQUARE, A_JOY3 },        { MX_PAD_TRIANGLE, A_JOY4 },
	{ MX_PAD_R1, A_JOY5 },            { MX_PAD_R2, A_JOY6 },
	{ MX_PAD_L1, A_JOY7 },            { MX_PAD_L2, A_JOY8 },
	{ MX_PAD_START, A_ESCAPE },       { MX_PAD_SELECT, A_JOY9 },
};

void IN_Init( void *windowData ) {
	in_joystick = Cvar_Get( "in_joystick", "1", CVAR_ARCHIVE | CVAR_LATCH );
	if ( !pad_ok ) {
		pad_ok = mx_pad_init() >= 0;
		/* the pad's buttons in the game, after the configs (JOY1 .. JOY9:
		   pad_keys); the d-pad is the arrows (default.cfg: the move) */
		Cbuf_AddText( "bind JOY1 +moveup; bind JOY2 +movedown; bind JOY3 +use; "
		              "bind JOY4 +useforce; bind JOY5 +attack; bind JOY6 +altattack; "
		              "bind JOY7 forcenext; bind JOY8 weapnext; bind JOY9 datapad\n" );
	}
	Com_Printf( "ps2: pad %s\n", pad_ok ? "ready" : "not there" );
}

void IN_Frame( void ) {
	if ( !pad_ok )
		return;
	static u32 last;
	static int down[ARRAY_LEN( pad_keys )]; /* the key each button pressed: released the same */
	u32 held = mx_pad_buttons( 0 );
	int t = Sys_Milliseconds();
	int menu = ( Key_GetCatcher() & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) ) != 0;
	for ( unsigned i = 0; i < ARRAY_LEN( pad_keys ); i++ ) {
		u32 b = pad_keys[i].bit;
		if ( !( ( held ^ last ) & b ) )
			continue;
		if ( held & b )
			down[i] = menu && pad_keys[i].menu ? pad_keys[i].menu : pad_keys[i].key;
		Sys_QueEvent( t, SE_KEY, down[i], ( held & b ) != 0, 0, NULL );
	}
	last = held;
	/* the sticks: -127 .. 127 past a round dead zone (j_deadzone of the
	   reach), the move's circle stretched to the square (the game's speed is
	   its largest component) */
	u8 st[4];
	static int axis[4];
	if ( !mx_pad_sticks( 0, st ) )
		return;
	static cvar_t *dz;
	if ( !dz )
		dz = Cvar_Get( "j_deadzone", "0.22", CVAR_ARCHIVE );
	/* st: right x, y, left x, y */
	static const int map[4] = { AXIS_YAW, AXIS_PITCH, AXIS_SIDE, AXIS_FORWARD };
	float f[4];
	for ( int k = 0; k < 4; k++ ) {
		f[k] = ( (int)st[k] - 128 ) / 127.0f;
		f[k] = f[k] < -1 ? -1 : f[k] > 1 ? 1 : f[k];
	}
	for ( int s = 0; s < 2; s++ ) {
		float *x = &f[2 * s], *y = &f[2 * s + 1];
		float m = sqrtf( *x * *x + *y * *y ), d = dz->value;
		float r = m <= d || m <= 0 ? 0 : ( m - d ) / ( 1 - d );
		if ( r > 1 )
			r = 1;
		float a = fabsf( *x ) > fabsf( *y ) ? fabsf( *x ) : fabsf( *y );
		float n = s == 1 ? a : m;
		*x = n > 0 ? *x * r / n : 0;
		*y = n > 0 ? *y * r / n : 0;
	}
	f[3] = -f[3]; /* the left stick up: forward */
	for ( int k = 0; k < 4; k++ ) {
		int v = (int)( f[k] * 127 );
		if ( v != axis[k] ) {
			axis[k] = v;
			Sys_QueEvent( t, SE_JOYSTICK_AXIS, map[k], v, 0, NULL );
		}
	}
}

void IN_Shutdown( void ) {}
void IN_Restart( void ) { IN_Init( NULL ); }

/* ---- the sound: the engine's mixer into maxsdk's PCM stream ------------------------ */

/* snd_dma.cpp's mixer paints a ring here, 16-bit stereo at s_khz (22 kHz);
   SNDDMA_Submit sends what it painted since the last call, as far as the
   stream has room; SNDDMA_GetDMAPos reports what has been sent as played */
#define FRAMES 8192 /* the ring: a power of two */
static short ring[FRAMES * 2] __attribute__( ( aligned( 64 ) ) );
static int sent;    /* frames sent to the stream, as s_paintedtime counts them */
static int painted; /* frames the mixer has painted into the ring */

qboolean SNDDMA_Init( int khz ) {
	int rate = khz == 44 ? 44100 : khz == 11 ? 11025 : 22050;
	if ( mx_snd_init() < 0 || mx_snd_stream_format( rate, 16, 2 ) < 0 ) {
		Com_Printf( "SNDDMA_Init: no sound module\n" );
		return qfalse;
	}
	dma.channels = 2;
	dma.samplebits = 16;
	dma.speed = rate;
	dma.samples = FRAMES * 2;
	dma.submission_chunk = 1;
	dma.buffer = (byte *)ring;
	sent = painted = 0;
	Com_Printf( "ps2: sound %d Hz 16-bit stereo through mxsnd\n", rate );
	return qtrue;
}

/* sends ring[sent .. painted) as far as the stream has room */
static void send( void ) {
	int n = painted - sent;
	if ( n <= 0 )
		return;
	int room = (int)( mx_snd_stream_room() / 4 );
	if ( n > room )
		n = room;
	while ( n > 0 ) {
		int at = sent & ( FRAMES - 1 );
		int k = FRAMES - at < n ? FRAMES - at : n;
		int took = (int)( mx_snd_stream_queue( ring + at * 2, (u32)k * 4 ) / 4 );
		sent += took;
		n -= took;
		if ( took < k )
			break;
	}
}

int SNDDMA_GetDMAPos( void ) {
	send();
	return ( sent * 2 ) & ( FRAMES * 2 - 1 );
}

void SNDDMA_BeginPainting( void ) {}

void SNDDMA_Submit( void ) {
	if ( s_paintedtime < sent ) /* snd_dma.cpp chopped its counters */
		sent = s_paintedtime;
	painted = s_paintedtime;
	send();
}

void SNDDMA_Shutdown( void ) { mx_snd_stream_stop(); }

/* ---- main ------------------------------------------------------------------------------ */

/* maxsdk's virtual memory (<mx/vm.h>): the engine's code, data and heap paged
   to the system's swap file; libgl's arenas and textures pinned */
extern "C" const struct mx_vm_config mx_vm_config = { "", 256u << 20 };

int ps2_ja_main( int argc, char **argv ); /* sys_main.cpp's main */

static const char *const ps2_args[] = {
	"+set", "in_joystick", "1",
	"+set", "s_khz", "22",
	"+set", "com_maxfps", "60",
};

int main( int argc, char **argv ) {
	static char *args[128];
	int n = 0;
	/* the binary's directory: the base path */
	args[n++] = (char *)PS2_DIR "/jasp";
	for ( unsigned i = 0; i < ARRAY_LEN( ps2_args ); i++ )
		args[n++] = (char *)ps2_args[i];
	/* the build's arguments (ARGS), then the run's */
	static char buildArgs[] = PS2_ARGS;
	for ( char *p = strtok( buildArgs, " " ); p && n < 120; p = strtok( NULL, " " ) )
		args[n++] = p;
	for ( int i = 1; i < argc && n < 127; i++ )
		args[n++] = argv[i];
	args[n] = NULL;
	mx_printf( "OpenJK (Jedi Academy SP) on maxsdk: virtual memory %s\n", mx_vm_active() ? "on" : "off" );
	return ps2_ja_main( n, args );
}

