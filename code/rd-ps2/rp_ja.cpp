/* rp_ja.cpp: rd-vanilla drawn by the PS2 renderer (RD_PS2, the Makefile's
   REN=ps2). rd-vanilla stays the renderer's front end: it loads the models,
   the shaders and the skins, runs Ghoul2, builds and sorts the scene and
   computes each stage's colours and texture coordinates on the EE. What it
   would hand OpenGL becomes draws of rd-ps2 (quake3's renderer_ps2: rp_*.c),
   and the world is drawn from the map's .pmap (rp_world.c), not from
   rd-vanilla's surfaces.

   - The screen: the system's video mode by beam racing (<mx/hires.h>), as
     quake3's rp_main.c sets it up; the game draws in vid_w x 1080.
   - The GL that rd-vanilla calls is this file's: it keeps what a draw needs
     (the arrays, the colour, the bound images, GL_State's bits from glState)
     and R_DrawElements (tr_shade.cpp) hands the triangles over: in 3D as
     polygons in world coordinates (rp_poly), in 2D as pictures (rp_pic).
   - The images: rd-vanilla's image_t keeps its rp_image, found by name in
     the file of images (ps2tex.bin, quake3's ps2conv tex). */

#include "../rd-vanilla/tr_local.h"

extern "C" {
#include <mx/frame.h>
#include <mx/hires.h>
#include <mx/mem.h>
#include <mx/mx.h>
#include <mx/screen.h>
#include <mx/vm.h>

#include "rp_bin.h"
#include "rp_list.h"
#include "rp_poly.h"
#include "rp_sky.h"
#include "rp_tex.h"
#include "rp_world.h"
#include "vu/q3vu.h"

u32 rp_image_luma(struct rp_image *im, int twice);
}

#include "rp_ja.h"

/* ---- the screen ----------------------------------------------------------------- */

/* beam racing's records: four frames, and four of each strip */
static u8 rec[4 * 64 * 1024] MX_FAST_BSS MX_ALIGNED(64);
static u8 srec[4 * 4 * 32 * 1024] MX_FAST_BSS MX_ALIGNED(64);

extern "C" {
extern u32 rp_full_w; /* rp_gl.c: outside the module, rp_*.c read it */
}
static u32 vid_w = 1920, pic_h = 540;
static struct mx_screen scr;
static int screen_on, in_frame;
static float xs, ys;   /* the game's pixels (vid_w x 1080) to the picture's */
static float xs2, ys2; /* 2D's (RB_SetGL2D's 640 x 480) to the picture's */

/* the system's mode (MXOS's video.mode) and the picture beam racing draws
   in it (quake3's rp_main.c screen_choose) */
static void screen_choose(void) {
	struct mx_screen_conf conf;
	static struct mx_screen fill[64];
	mx_screen_conf(&conf);
	u32 mode = conf.mode;
	const char *name = mx_screen_name(mode);
	u32 most = name[0] == '1' && name[1] == '0' ? 1920 : !strncmp(name, "720", 3) ? 1280 : 720;
	int n = mx_screen_fills(&conf, mode, fill, 64), got = 0;
	if (n > 64)
		n = 64;
	for (int i = 0; i < n && !got; i++) {
		const struct mx_screen *f = &fill[i];
		int interlaced = strchr(name, 'i') != 0;
		if (f->magv != 1 || f->w > most || (interlaced && !f->ffmd))
			continue;
		scr = *f, got = 1;
	}
	if (!got)
		ri.Error(ERR_FATAL, "ps2: no picture for %s", name);
	rp_full_w = scr.w, pic_h = scr.h;
	vid_w = ((u32)scr.aspect * 1080 / 1000 + 1) & ~1u;
}

/* the data's directory on the file server: fs_basepath's without its '/' */
static void data_path(char *out, int size, const char *file) {
	const char *base = ri.Cvar_VariableString("fs_basepath");
	while (*base == '/')
		base++;
	Com_sprintf(out, size, "%s%sbase/%s", base, *base ? "/" : "", file);
}

void rp_ja_init(glconfig_t *config) {
	if (!screen_on) {
		screen_choose();
		/* strips of 128 lines (a field of 540: four passes, the last 156),
		   the Z in the next strip, a frame shown from the next strip */
		mx_hires_strip_lines(pic_h == 540 ? 128 : 0);
		mx_hires_merge_last(1);
		mx_hires_own_z(0);
		mx_hires_skip_late(1);
		mx_hires_ahead(1);
		mx_hires_swap_strips(1);
		mx_hires_widths(0);
		mx_hires_margin(8);
		struct mx_screen_conf conf;
		struct mx_video_mode vm;
		mx_screen_conf(&conf);
		mx_screen_video(&conf, &scr, &vm);
		if (mx_hires_init(&vm, rp_full_w, pic_h, MX_GS_PSM_CT16S, rec, sizeof rec, (void *)0x70002000, 0x2000) < 0)
			ri.Error(ERR_FATAL, "ps2: no %s, or its buffer does not fit", mx_screen_name(scr.mode));
		u32 sbytes = mx_hires_strip_records(srec, sizeof srec);
		rp_tex_init();
		rp_tex_room(100);
		rp_tex_max(128);
		rp_list_init(2048 * 1024);
		char path[MAX_OSPATH];
		data_path(path, sizeof path, "ps2tex.bin");
		if (rp_bin_open(&rp_bin_tex, path, 1) < 0)
			ri.Error(ERR_FATAL, "ps2: no %s (quake3's ps2conv tex makes it)", path);
		ri.Printf(PRINT_ALL, "ps2: renderer: %s, %u x %u, the game's %u x 1080, %u strips of %u lines (%u KB); %u images\n",
		          mx_screen_name(scr.mode), mx_gs.w, mx_gs.h, vid_w, mx_hires_passes(), mx_hires_strip_height(),
		          sbytes / 1024, rp_bin_tex.count);
		screen_on = 1;
	}
	config->vidWidth = (int)vid_w;
	config->vidHeight = 1080;
	config->colorBits = 16;
	config->depthBits = 16;
	config->stencilBits = 0;
	config->maxTextureSize = 256;
	config->maxActiveTextures = 1;
	config->textureCompression = TC_NONE;
	config->textureEnvAddAvailable = qfalse;
	config->isFullscreen = qtrue;
	config->displayFrequency = mx_gs.hz;
	config->renderer_string = "PS2 GS + VU1 (rd-ps2)";
	config->vendor_string = "maxsdk";
	config->version_string = "1.1";
	config->extensions_string = "";
	xs = (float)mx_gs.w / (float)vid_w, ys = (float)mx_gs.h / 1080.0f;
	xs2 = (float)mx_gs.w / 640.0f, ys2 = (float)mx_gs.h / 480.0f;
}

/* ---- frames ---------------------------------------------------------------------- */

static u32 g2used, g2count;
static void g2_clear(void);
static unsigned st_nostate, st_tris, st_pics, st_skipped2d, st_meshes, st_mesh_tris;
static struct rp_world_stats world_st;
static const struct rp_cam cam_none = {{0, 0, 0}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 90, 60};
static int mode2d; /* the pictures' state is set (2D), not the polygons' */
static int world_views; /* the frame's views of the world so far */
static struct { struct rp_image *box[6]; float cloud; } sky_sh;
static int sky_shader(void);
static u32 last_key, last_key2; /* the draw state set last (state_key) */

void rp_ja_begin_frame(void) {
	if (!screen_on || in_frame)
		return;
	mx_frame_begin_n();
	in_frame = 1;
	world_views = 0;
	rp_debug = (unsigned)ri.Cvar_VariableIntegerValue("r_ps2debug");
	rp_tex_frame();
	mx_hires_clear(0, 0, 0);
	rp_list_begin();
	rp_view_set(&cam_none);
	mode2d = 1, last_key = last_key2 = ~0u;
}

static unsigned st_frames, st_views, st_worlds, st_2d, st_drawn;
void rp_ja_end_frame(void) {
	if (!in_frame)
		return;
	if (++st_frames % 25 == 0) {
		ri.Printf(PRINT_ALL, "ps2: renderer: 50 frames: %u views (%u world, cluster %d, %u chunks drawn), %u 2D, %u triangles, %u pictures, %u without state, %u 2D not quads; %u meshes, %u of their triangles\n",
		          st_views, st_worlds, (int)world_st.cluster, st_drawn, st_2d, st_tris, st_pics, st_nostate, st_skipped2d, st_meshes, st_mesh_tris);
		st_meshes = st_mesh_tris = 0;
		st_views = st_worlds = st_2d = st_drawn = st_tris = st_pics = st_nostate = st_skipped2d = 0;
	}
	rp_poly_flush();
	rp_list_end();
	mx_frame_end();
	in_frame = 0;
}

/* ---- the world ------------------------------------------------------------------ */

static const void *world_map;
static u32 world_size;
static int world_ok, world_view;

/* nothing a frame in flight reads may go */
static void frames_flush(void) {
	if (!screen_on || in_frame)
		return;
	mx_frame_begin_n();
	mx_hires_clear(0, 0, 0);
	u32 f = mx_frame_number();
	mx_frame_end();
	u32 t0 = mx_count();
	while (mx_frame_done() < f && mx_count() - t0 < MX_EE_HZ)
		mx_sleep_us(2000);
}

void rp_ja_load_world(const char *name) {
	if (world_map) {
		frames_flush();
		rp_world_free();
		mx_vm_unmap_file(world_map);
	}
	world_map = NULL, world_ok = 0;
	g2_clear();
	char base[MAX_QPATH + 8], path[MAX_OSPATH];
	COM_StripExtension(name, base, sizeof base);
	Q_strcat(base, sizeof base, ".pmap");
	data_path(path, sizeof path, base);
	world_map = mx_vm_map_file(path, &world_size);
	if (!world_map) {
		ri.Printf(PRINT_WARNING, "ps2: renderer: no %s (code/ps2/tools/ps2map.py makes it): the world is not drawn\n", path);
		return;
	}
	if (rp_world_load(world_map, world_size) < 0) {
		ri.Printf(PRINT_WARNING, "ps2: renderer: %s is not a map of this version (or no memory for it)\n", path);
		mx_vm_unmap_file(world_map);
		world_map = NULL;
		return;
	}
	world_ok = 1;
	frames_flush();
	rp_tex_fine_use(rp_world_fine());
	ri.Printf(PRINT_ALL, "ps2: renderer: world %s, %u KB\n", path, world_size / 1024);
}

/* RB_BeginDrawingView: the view of backEnd.viewParms; with the world, its
   surfaces that write depth */
void rp_ja_view(void) {
	if (!in_frame)
		return;
	rp_poly_flush();
	const viewParms_t *vp = &backEnd.viewParms;
	struct rp_cam cam;
	VectorCopy(vp->ori.origin, cam.org);
	memcpy(cam.axis, vp->ori.axis, sizeof cam.axis);
	cam.fov_x = vp->fovX, cam.fov_y = vp->fovY;
	/* GL's viewport is from the bottom */
	float y = (float)(glConfig.vidHeight - (vp->viewportY + vp->viewportHeight));
	rp_view_rect(&cam, (float)vp->viewportX * xs, y * ys, (float)vp->viewportWidth * xs, (float)vp->viewportHeight * ys);
	rp_tex_full = (backEnd.refdef.rdflags & RDF_NOWORLDMODEL) != 0;
	mode2d = 0, last_key = last_key2 = ~0u;
	world_view = world_ok && !(backEnd.refdef.rdflags & RDF_NOWORLDMODEL);
	st_views++;
	if (world_view) {
		/* a view after the sky portal's: on the portal's picture, with a depth
		   of its own (rd-vanilla clears the depth buffer for each view) */
		if (world_views++)
			rp_zclear((float)vp->viewportX * xs, y * ys, (float)(vp->viewportX + vp->viewportWidth) * xs,
			          (y + (float)vp->viewportHeight) * ys);
		st_worlds++;
		rp_world_areas(backEnd.refdef.areamask);
		rp_world_cull(&world_st);
		st_drawn += world_st.drawn;
		rp_world_add(0);
	} else
		rp_zclear((float)vp->viewportX * xs, y * ys, (float)(vp->viewportX + vp->viewportWidth) * xs,
		          (y + (float)vp->viewportHeight) * ys);
}

/* RB_RenderDrawSurfList's end: the world's blended surfaces */
void rp_ja_view_end(void) {
	if (!in_frame || !world_view)
		return;
	rp_poly_flush();
	/* the sky where the view sees the map's sky surfaces; the main view of a
	   map with a sky portal shows the portal's picture there instead */
	extern int skyboxportal;
	if (!skyboxportal || (backEnd.refdef.rdflags & RDF_SKYBOXPORTAL)) {
		u32 strips = rp_world_sky();
		if (strips && sky_shader())
			rp_sky_draw(sky_sh.box, sky_sh.cloud, strips);
	}
	rp_world_add(1);
	world_view = 0;
	last_key = last_key2 = ~0u;
}

/* RB_SetGL2D: the pictures over the whole screen */
void rp_ja_2d(void) {
	if (!in_frame)
		return;
	rp_poly_flush();
	rp_view_set(&cam_none);
	rp_tex_full = 0;
	st_2d++;
	mode2d = 1, last_key = last_key2 = ~0u;
}

/* ---- images ---------------------------------------------------------------------- */

/* the file of images' name: lower case, no extension, '/' */
static void bin_name(const char *name, char *n, int size) {
	Q_strncpyz(n, name, size);
	char *dot = strrchr(n, '.');
	if (dot && dot > strrchr(n, '/'))
		*dot = 0;
	Q_strlwr(n);
	for (char *p = n; *p; p++)
		if (*p == '\\')
			*p = '/';
}

static struct rp_image *image_of(image_t *im) {
	if (!im)
		return NULL;
	if (im->rp == (void *)1)
		return NULL;
	if (!im->rp) {
		char n[MAX_QPATH];
		bin_name(im->imgName, n, sizeof n);
		struct rp_image *r = rp_image_find(n);
		if (!r)
			r = rp_image_bin(n, NULL);
		im->rp = r ? (void *)r : (void *)1;
		if (!r)
			ri.Printf(PRINT_DEVELOPER, "ps2: renderer: no image %s\n", n);
	}
	return im->rp == (void *)1 ? NULL : (struct rp_image *)im->rp;
}

/* the map's sky (skyParms): its far box as rp_sky.c draws it; the cloud
   layers are not drawn (no stages) */
static const void *sky_for;
static int sky_shader(void) {
	if (sky_for == tr.world)
		return sky_sh.box[0] || sky_sh.box[4];
	sky_for = tr.world;
	memset(&sky_sh, 0, sizeof sky_sh);
	/* the map's sky shaders (their surfaces are not drawn, so not loaded
	   with them) */
	for (int i = 0; tr.world && i < tr.world->numShaders; i++) {
		if (!(tr.world->shaders[i].surfaceFlags & SURF_SKY))
			continue;
		const shader_t *sh = R_FindShader(tr.world->shaders[i].shader, lightmapsNone, stylesDefault, qtrue);
		if (!sh || !sh->sky || !(sh->sky->outerbox[0] || sh->sky->outerbox[4]))
			continue;
		for (int k = 0; k < 6; k++)
			sky_sh.box[k] = image_of(sh->sky->outerbox[k]);
		sky_sh.cloud = sh->sky->cloudHeight;
		break;
	}
	return sky_shader();
}

/* R_FindImageFile: an image of the file of images, its size there */
int rp_ja_image_size(const char *name, int *w, int *h) {
	char n[MAX_QPATH];
	bin_name(name, n, sizeof n);
	const struct rp_bin *in;
	const struct rp_bin_entry *e = rp_bin_find(&rp_bin_tex, n, &in);
	if (!e)
		return 0;
	*w = e->w, *h = e->h;
	return 1;
}

/* the CLUT's order in GS memory (CSM1): of each 32, 8-15 and 16-23 swapped */
static inline u32 clut_at(u32 i) { return (i & 0x18) == 8 ? i + 8 : (i & 0x18) == 16 ? i - 8 : i; }

/* R_CreateImage: without pixels, the file of images' (found by its name when
   it is first drawn); with them (the engine's own: *white, *dlight, ...) an
   image of 8 bits made of them, 128 texels at most; lightmaps not (the
   world's are the .pmap's) */
void rp_ja_image(image_t *im, const byte *pic, int w, int h) {
	im->rp = NULL;
	if (!pic)
		return;
	if (im->imgName[0] == '$') {
		im->rp = (void *)1;
		return;
	}
	int step_x = 1, step_y = 1;
	while (w / step_x > 128)
		step_x *= 2;
	while (h / step_y > 128)
		step_y *= 2;
	int tw = w / step_x, th = h / step_y;
	if (tw < 8)
		tw = 8;
	if (th < 8)
		th = 8;
	/* the colours: each its own while there are 256 at most; else 16 greys
	   by 16 alphas */
	static u32 pal[256];
	static u8 idx[128 * 128];
	int np = 0, grey = 0, alpha = 0;
	for (int y = 0; y < th; y++)
		for (int x = 0; x < tw; x++) {
			const byte *c = pic + 4 * ((y * step_y % h) * w + x * step_x % w);
			u32 rgba = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)((c[3] + 1) >> 1) << 24;
			alpha |= c[3] != 255;
			if (grey)
				continue;
			int k = 0;
			while (k < np && pal[k] != rgba)
				k++;
			if (k == np) {
				if (np == 256) {
					grey = 1;
					continue;
				}
				pal[np++] = rgba;
			}
			idx[y * tw + x] = (u8)k;
		}
	if (grey) {
		for (int k = 0; k < 256; k++) {
			u32 l = (u32)(k >> 4) * 17, a = (u32)(k & 15) * 17;
			pal[k] = l | l << 8 | l << 16 | ((a + 1) >> 1) << 24;
		}
		for (int y = 0; y < th; y++)
			for (int x = 0; x < tw; x++) {
				const byte *c = pic + 4 * ((y * step_y % h) * w + x * step_x % w);
				u32 l = (77u * c[0] + 150u * c[1] + 29u * c[2]) >> 8;
				idx[y * tw + x] = (u8)((l >> 4) << 4 | c[3] >> 4);
			}
	}
	char n[MAX_QPATH];
	bin_name(im->imgName, n, sizeof n);
	struct rp_image *r = rp_image_alloc(n, MX_GS_PSM_T8, (u32)tw, (u32)th, 1, alpha);
	if (!r) {
		im->rp = (void *)1;
		ri.Printf(PRINT_WARNING, "ps2: renderer: no room for image %s\n", n);
		return;
	}
	memcpy(r->m.level[0], idx, (size_t)tw * th);
	u32 *clut = (u32 *)r->m.clut;
	for (int k = 0; k < 256; k++)
		clut[clut_at((u32)k)] = k < np || grey ? pal[k] : 0;
	rp_image_ready(r);
	im->rp = r;
}

/* ---- the GL rd-vanilla calls -------------------------------------------------------- */

static image_t *bound[2];
static int tmu;
void rp_ja_bind(image_t *im) { bound[glState.currenttmu ? 1 : 0] = im; }

static const float *va_xyz;
static int va_xyz_stride = 16;
static const float *va_st;
static int va_st_stride = 8;
static const u8 *va_rgba;
static int va_rgba_on, va_st_on;
static u8 cur_rgba[4] = {255, 255, 255, 255};

/* the state of a draw from GL_State's bits and the bound image; 0: nothing
   to draw with */
static int state_of(u32 bits, image_t *img, struct rp_state *s) {
	memset(s, 0, sizeof *s);
	struct rp_image *im = image_of(img);
	const struct mx_tex *x = im ? rp_image_place(im) : NULL;
	if (!x)
		return 0;
	s->tex = *x, s->tex_ok = 1, s->tcc = im->alpha;
	u32 sb = bits & GLS_SRCBLEND_BITS, db = bits & GLS_DSTBLEND_BITS;
	int luma = 0;
	/* the picture keeps no alpha: DST_ALPHA is 1 */
	if (sb == GLS_SRCBLEND_DST_ALPHA)
		sb = GLS_SRCBLEND_ONE;
	if (db == GLS_DSTBLEND_DST_ALPHA)
		db = GLS_DSTBLEND_ONE;
	if (!sb && !db)
		s->blend = RP_BLEND_NONE;
	else if (sb == GLS_SRCBLEND_ONE && db == GLS_DSTBLEND_ZERO)
		s->blend = RP_BLEND_NONE;
	else if (sb == GLS_SRCBLEND_SRC_ALPHA && db == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA)
		s->blend = RP_BLEND_ALPHA;
	else if (sb == GLS_SRCBLEND_SRC_ALPHA && db == GLS_DSTBLEND_ONE)
		s->blend = RP_BLEND_ADD_ALPHA;
	else if (sb == GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA && db == GLS_DSTBLEND_SRC_ALPHA)
		s->blend = RP_BLEND_INVALPHA;
	else if ((sb == GLS_SRCBLEND_DST_COLOR && db == GLS_DSTBLEND_ZERO) ||
	         (sb == GLS_SRCBLEND_ZERO && db == GLS_DSTBLEND_SRC_COLOR))
		s->blend = RP_BLEND_FILTER, luma = 1;
	else if (sb == GLS_SRCBLEND_DST_COLOR && db == GLS_DSTBLEND_SRC_COLOR)
		s->blend = RP_BLEND_FILTER, luma = 2;
	else if (sb == GLS_SRCBLEND_ZERO && db == GLS_DSTBLEND_ONE_MINUS_SRC_COLOR)
		s->blend = RP_BLEND_INVFILTER, luma = 1;
	else if (sb == GLS_SRCBLEND_ZERO && db == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA)
		s->blend = RP_BLEND_INVFILTER;
	else if (db == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA || db == GLS_DSTBLEND_SRC_ALPHA)
		s->blend = RP_BLEND_ALPHA;
	else if (sb == GLS_SRCBLEND_DST_COLOR && db == GLS_DSTBLEND_ONE)
		s->blend = RP_BLEND_BRIGHTEN, luma = 1;
	else
		s->blend = RP_BLEND_ADD;
	if (luma) {
		u32 cbp = rp_image_luma(im, luma == 2);
		if (cbp)
			s->tex.cbp = cbp, s->tcc = 1;
	}
	switch (bits & GLS_ATEST_BITS) {
	case GLS_ATEST_GT_0: s->alpha = RP_ALPHA_GT0; break;
	case GLS_ATEST_LT_80: s->alpha = RP_ALPHA_LT128; break;
	case GLS_ATEST_GE_80:
	case GLS_ATEST_GE_C0: s->alpha = RP_ALPHA_GE128; break;
	default: s->alpha = RP_ALPHA_NONE; break;
	}
	s->z = (bits & GLS_DEPTHTEST_DISABLE) ? RP_Z_NONE : (bits & GLS_DEPTHMASK_TRUE) ? RP_Z_WRITE : RP_Z_TEST;
	s->clamp = img->wrapClampMode != GL_REPEAT;
	s->nomip = !img->mipmap;
	s->texels = 1.0f;
	return 1;
}

static inline u8 half(u8 c) { return (u8)((c + 1) >> 1); }

static void vert_rgba(int i, u8 *out) {
	const u8 *c = va_rgba_on && va_rgba ? va_rgba + 4 * i : cur_rgba;
	out[0] = half(c[0]), out[1] = half(c[1]), out[2] = half(c[2]), out[3] = half(c[3]);
}

static inline const float *vxyz(int i) { return (const float *)((const u8 *)va_xyz + i * va_xyz_stride); }
static inline const float *vst(int i) { return (const float *)((const u8 *)va_st + i * va_st_stride); }


/* 2D: the quads of RB_StretchPic (and the fonts'), as pictures */
static void draw_2d(int n, const glIndex_t *idx) {
	static struct rp_state s;
	u32 key = (u32)(uintptr_t)bound[0] ^ glState.glStateBits * 2654435761u;
	if (key != last_key || !mode2d) {
		if (!state_of(glState.glStateBits, bound[0], &s)) {
			st_nostate++;
			last_key = ~0u;
			return;
		}
		s.nomip = 1;
		rp_pic_state(&s);
		mode2d = 1, last_key = key;
	}
	for (int k = 0; k + 6 <= n; k += 6) {
		/* the quad's corners: the least x + y and the most */
		int lo = idx[k], hi = idx[k];
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
		for (int j = 0; j < 6; j++) {
			const float *p = vxyz(idx[k + j]);
			x0 = p[0] < x0 ? p[0] : x0, y0 = p[1] < y0 ? p[1] : y0;
			x1 = p[0] > x1 ? p[0] : x1, y1 = p[1] > y1 ? p[1] : y1;
			const float *pl = vxyz(lo), *ph = vxyz(hi);
			if (p[0] + p[1] < pl[0] + pl[1])
				lo = idx[k + j];
			if (p[0] + p[1] > ph[0] + ph[1])
				hi = idx[k + j];
		}
		u8 c[4];
		vert_rgba(lo, c);
		float s1 = 0, t1 = 0, s2 = 1, t2 = 1;
		if (va_st) {
			s1 = vst(lo)[0], t1 = vst(lo)[1], s2 = vst(hi)[0], t2 = vst(hi)[1];
		}
		rp_pic(x0 * xs2, y0 * ys2, (x1 - x0) * xs2, (y1 - y0) * ys2, s1, t1, s2, t2,
		       (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24);
		st_pics++;
	}
	if (n % 6)
		st_skipped2d++;
}

/* 3D: triangles in world coordinates (backEnd.ori: the entity's place) */
static void draw_3d(int n, const glIndex_t *idx) {
	struct rp_state s;
	u32 key = (u32)(uintptr_t)bound[0] ^ glState.glStateBits * 2654435761u;
	if (key != last_key || mode2d) {
		if (!state_of(glState.glStateBits, bound[0], &s)) {
			st_nostate++;
			last_key = ~0u;
			return;
		}
		rp_poly_state(&s);
		mode2d = 0, last_key = key;
	}
	const orientationr_t *o = &backEnd.ori;
	for (int k = 0; k + 3 <= n; k += 3) {
		struct rp_vert v[3];
		for (int j = 0; j < 3; j++) {
			int i = idx[k + j];
			const float *p = vxyz(i);
			for (int a = 0; a < 3; a++)
				v[j].xyz[a] = o->origin[a] + p[0] * o->axis[0][a] + p[1] * o->axis[1][a] + p[2] * o->axis[2][a];
			if (va_st && va_st_on)
				v[j].st[0] = vst(i)[0], v[j].st[1] = vst(i)[1];
			else
				v[j].st[0] = v[j].st[1] = 0;
			vert_rgba(i, v[j].rgba);
		}
		rp_poly(v, 3);
		st_tris++;
	}
}


/* 3D, a mesh (a model's surface: rd-vanilla has skinned it on the EE, its
   vertices in the entity's space, backEnd.ori): pieces for VU1's model
   program (rp_model.c's: 28 vertices and 32 triangles at most), made in
   the frame's memory: positions as 16 bits around the mesh's middle, its
   normals, texture coordinates and the triangles. The colour: the
   entity's light (rd-vanilla's R_SetupEntityLighting) when the vertices'
   colours differ, else the one colour. 0: not drawn this way. */
/* Ghoul2 surfaces of the batch (RB_SurfaceGhoul, rp_ja_g2_surface) */
#define G2_SEGS 64
static struct { const void *surf; int first, vertex, n, nvert; } g2seg[G2_SEGS];
int rp_ja_g2_n;
void rp_ja_g2_surface(const void *surface, int first, int vertex, int n, int nverts) {
	if (rp_ja_g2_n < G2_SEGS)
		g2seg[rp_ja_g2_n].surf = surface, g2seg[rp_ja_g2_n].first = first,
		g2seg[rp_ja_g2_n].vertex = vertex, g2seg[rp_ja_g2_n].n = n, g2seg[rp_ja_g2_n].nvert = nverts;
	rp_ja_g2_n++;
}

/* A surface's pieces, made at its first draw and kept (in VM): each piece's
   vertices (the surface's), its triangles as VU1 reads them (Q3VU_M_IDX's
   quadwords) and its texture coordinates (Q3VU_M_VERT's, the model's own). */
struct g2piece { u16 nv, nt, v0; u16 qw; u32 idx_at, st_at; };
struct g2entry { const void *surf; int ntri, nvert; u16 np; u32 at; };
#define G2_HASH 2048
#define G2_ARENA (1536 * 1024)
static struct g2entry g2hash[G2_HASH];
static u8 *g2arena;
static void g2_clear(void) {
	memset(g2hash, 0, sizeof g2hash);
	g2used = g2count = 0;
}
static void *g2_alloc(u32 bytes) {
	bytes = (bytes + 15) & ~15u;
	if (g2used + bytes > G2_ARENA)
		return 0;
	void *p = g2arena + g2used;
	g2used += bytes;
	return p;
}
static const struct g2entry *g2_entry(const void *surf, int nvert, const glIndex_t *idx, int n, int base) {
	u32 h = ((u32)(uintptr_t)surf >> 4) * 2654435761u >> 21;
	for (u32 k = 0; k < G2_HASH; k++) {
		struct g2entry *e = &g2hash[(h + k) & (G2_HASH - 1)];
		if (e->surf == surf && e->ntri == n / 3 && e->nvert == nvert)
			return e;
		if (e->surf)
			continue;
		if (g2count >= G2_HASH * 3 / 4)
			return 0;
		/* made now: the pieces as draw_mesh makes them */
		if (!g2arena && !(g2arena = (u8 *)malloc(G2_ARENA)))
			return 0;
		int ntris = n / 3;
		static s16 lmap[SHADER_MAX_VERTEXES];
		static struct g2piece tp[SHADER_MAX_INDEXES / 3];
		static u16 tv[SHADER_MAX_INDEXES];
		if (nvert > SHADER_MAX_VERTEXES)
			return 0;
		memset(lmap, 0xFF, nvert * sizeof lmap[0]);
		int np = 0, nv = 0, nt = 0, v0 = 0, t_first = 0;
		for (int t = 0; t <= ntris; t++) {
			int fresh = 0;
			if (t < ntris)
				for (int c = 0; c < 3; c++) {
					int v = idx[3 * t + c] - base;
					if (v < 0 || v >= nvert)
						return 0;
					fresh += lmap[v] < 0 && (c < 1 || v != idx[3 * t] - base) && (c < 2 || v != idx[3 * t + 1] - base);
				}
			if (t == ntris || nv + fresh > Q3VU_M_VERTS || nt == Q3VU_M_TRIS) {
				if (nt) {
					tp[np].nv = (u16)nv, tp[np].nt = (u16)nt, tp[np].v0 = (u16)v0, tp[np].idx_at = (u32)t_first;
					for (int c = 0; c < nv; c++)
						lmap[tv[v0 + c]] = -1;
					np++;
					v0 += nv;
				}
				if (t == ntris)
					break;
				nv = nt = 0, t_first = t;
			}
			for (int c = 0; c < 3; c++) {
				int v = idx[3 * t + c] - base;
				if (lmap[v] < 0)
					lmap[v] = (s16)nv, tv[v0 + nv++] = (u16)v;
			}
			nt++;
		}
		/* the pieces, their vertices, then each piece's triangles and texture
		   coordinates, ready for the packet */
		u32 bytes = np * sizeof(struct g2piece) + v0 * 2 + 15;
		for (int i = 0; i < np; i++)
			bytes += 16 * ((4 * (1 + tp[i].nt) + 15) / 16 + (tp[i].nv * 6 + 15) / 16);
		u8 *m = (u8 *)g2_alloc(bytes);
		if (!m) {
			g2_clear(); /* full: all of them again, from the next draw */
			return 0;
		}
		struct g2piece *pcs = (struct g2piece *)m;
		u16 *vl = (u16 *)(pcs + np);
		memcpy(vl, tv, v0 * 2);
		u8 *q = (u8 *)(((uintptr_t)(vl + v0) + 15) & ~(uintptr_t)15);
		for (int i = 0; i < np; i++) {
			struct g2piece *pi = &pcs[i];
			*pi = tp[i];
			/* the triangles */
			int t_first2 = (int)tp[i].idx_at, ntp = tp[i].nt, nvp = tp[i].nv;
			for (int c = 0; c < nvp; c++)
				lmap[vl[pi->v0 + c]] = (s16)c;
			u32 idx_qw = (4 * (1 + ntp) + 15) / 16, st_qw = (nvp * 6 + 15) / 16;
			memset(q, 0, idx_qw * 16);
			q[0] = (u8)ntp;
			for (int t = 0; t < ntp; t++)
				for (int c = 0; c < 3; c++)
					q[4 + 4 * t + c] = (u8)(lmap[idx[3 * (t_first2 + t) + c] - base] * 4);
			pi->idx_at = (u32)(q - g2arena);
			q += idx_qw * 16;
			/* the texture coordinates: the model's (tess.texCoords' layer 0) */
			s16 *d = (s16 *)q;
			memset(d, 0, st_qw * 16);
			for (int c = 0; c < nvp; c++) {
				const float *sp = tess.texCoords[base + vl[pi->v0 + c]][0];
				float a = sp[0] * 4096.0f, b = sp[1] * 4096.0f;
				d[3 * c] = (s16)(a > 32767 ? 32767 : a < -32767 ? -32767 : a);
				d[3 * c + 1] = (s16)(b > 32767 ? 32767 : b < -32767 ? -32767 : b);
				d[3 * c + 2] = 4096;
			}
			pi->st_at = (u32)(q - g2arena);
			q += st_qw * 16;
			for (int c = 0; c < nvp; c++)
				lmap[vl[pi->v0 + c]] = -1;
			pi->qw = (u16)(6 + 2 * st_qw + (nvp * 3 + 15) / 16 + idx_qw);
		}
		e->surf = surf, e->ntri = ntris, e->nvert = nvert, e->np = (u16)np, e->at = (u32)(m - g2arena);
		g2count++;
		return e;
	}
	return 0;
}

typedef float v4f __attribute__((vector_size(16), aligned(16)));
typedef int v4i __attribute__((vector_size(16), aligned(16)));
typedef short v8s __attribute__((vector_size(16), aligned(16)));
typedef signed char v16c __attribute__((vector_size(16), aligned(16)));
typedef short v4s __attribute__((vector_size(8), aligned(8)));
typedef signed char v4c __attribute__((vector_size(4), aligned(4)));

static inline void qw_copy(void *dst, const void *src, u32 nq) {
	const u128 *s = (const u128 *)src;
	u128 *d = (u128 *)dst;
	for (u32 k = 0; k < nq; k++)
		d[k] = s[k];
}

/* a piece's normals and positions (tess's vertices base + vv[]), after its
   texture coordinates, and the rest of its packet; w: in cached memory, wd:
   where it goes in the frame's memory. Returns w's end. */
static u64 *piece_tail(u64 *w, const u64 *pbuf, u64 *wd, const u16 *vv, int base, int nvp, int ntp,
                       const float *mid, float inv, const u8 *idx_src, const u8 *pe_src) {
	u32 nrm_qw = (nvp * 3 + 15) / 16, pos_qw = (nvp * 6 + 15) / 16, idx_qw = (4 * (1 + ntp) + 15) / 16;
	w = mx_e_cnt(w, nrm_qw, mx_vif_nop(), mx_vif_unpack(MX_UNPACK_V3_8, Q3VU_M_VERT + 1, nvp, MX_UNPACK_FLG));
	s8 *nb = (s8 *)w;
	memset(nb, 0, nrm_qw * 16);
	/* on VU0: 4 bytes a vertex, 3 apart (the next one's overwrites the 4th),
	   the last one's 4th set back to 0 (VIF's NOPs) */
	const v4f k127 = {127.0f, 127.0f, 127.0f, 0.0f};
	for (int k = 0; k < nvp; k++) {
		v4i q = __builtin_convertvector(*(const v4f *)tess.normal[base + vv[k]] * k127, v4i);
		v8s h = __builtin_shufflevector((v8s)q, (v8s)q, 0, 2, 4, 6, 0, 2, 4, 6);
		v4c b = __builtin_shufflevector((v16c)h, (v16c)h, 0, 2, 4, 6);
		__builtin_memcpy(nb + 3 * k, &b, 4);
	}
	nb[3 * nvp] = 0;
	w += nrm_qw * 2;
	w = mx_e_cnt(w, pos_qw, mx_vif_nop(), mx_vif_unpack(MX_UNPACK_V3_16, Q3VU_M_VERT + 2, nvp, MX_UNPACK_FLG));
	s16 *pp = (s16 *)w;
	memset(pp, 0, pos_qw * 16);
	if (va_xyz_stride == 16 && !((uintptr_t)va_xyz & 15)) {
		/* on VU0: 4 halfwords a vertex, as the normals */
		const v4f m = {mid[0], mid[1], mid[2], 0.0f}, iv = {inv, inv, inv, 0.0f};
		const v4f *xyz = (const v4f *)va_xyz;
		for (int k = 0; k < nvp; k++) {
			v4i q = __builtin_convertvector((xyz[base + vv[k]] - m) * iv, v4i);
			v4s h = __builtin_shufflevector((v8s)q, (v8s)q, 0, 2, 4, 6);
			__builtin_memcpy(pp + 3 * k, &h, 8);
		}
		pp[3 * nvp] = 0;
	} else
		for (int k = 0; k < nvp; k++) {
			const float *p = vxyz(base + vv[k]);
			pp[3 * k] = (s16)((p[0] - mid[0]) * inv), pp[3 * k + 1] = (s16)((p[1] - mid[1]) * inv),
			pp[3 * k + 2] = (s16)((p[2] - mid[2]) * inv);
		}
	w += pos_qw * 2;
	/* the frame before (backlerp 0): the same positions, by reference */
	w = mx_e_ref(w, wd + ((u64 *)pp - pbuf), pos_qw, mx_vif_nop(), mx_vif_unpack(MX_UNPACK_V3_16, Q3VU_M_VERT + 3, nvp, MX_UNPACK_FLG));
	/* the triangles as bytes (the corners' offsets, 4 a vertex: below 128),
	   zero-extended to the words VU1 reads */
	w = mx_e_cnt(w, idx_qw, mx_vif_stcycl(1, 1), mx_vif_unpack(MX_UNPACK_V4_8, Q3VU_M_IDX, 1 + ntp, MX_UNPACK_FLG | MX_UNPACK_USN));
	if (idx_src)
		qw_copy(w, idx_src, idx_qw);
	else {
		u8 *e = (u8 *)w;
		memset(e, 0, idx_qw * 16);
		e[0] = (u8)ntp;
		memcpy(e + 4, pe_src, ntp * 4);
	}
	w += idx_qw * 2;
	return mx_e_cnt(w, 0, mx_vif_itop(nvp), mx_vif_mscnt());
}

static int draw_mesh(int n, const glIndex_t *idx) {
	static s16 map[SHADER_MAX_VERTEXES];
	const trRefEntity_t *ent = backEnd.currentEntity;
	if (!ent || ent == &tr.worldEntity || (n < 24 && !rp_ja_lit) || !va_st || !va_st_on)
		return 0;
	/* the vertices it uses (a run of tess's), their bounds and colours */
	int v_lo = SHADER_MAX_VERTEXES, v_hi = -1;
	for (int k = 0; k < n; k++) {
		int i = idx[k];
		v_lo = i < v_lo ? i : v_lo, v_hi = i > v_hi ? i : v_hi;
	}
	if (v_hi >= SHADER_MAX_VERTEXES)
		return 0;
	float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
	for (int i = v_lo; i <= v_hi; i++) {
		const float *p = vxyz(i);
		for (int a = 0; a < 3; a++)
			lo[a] = p[a] < lo[a] ? p[a] : lo[a], hi[a] = p[a] > hi[a] ? p[a] : hi[a];
	}
	int uniform = !rp_ja_lit;
	u8 c0[4];
	vert_rgba(idx[0], c0);
	if (uniform && va_rgba_on && va_rgba) {
		const u32 *c = (const u32 *)va_rgba, w0 = c[idx[0]];
		for (int i = v_lo; i <= v_hi && uniform; i++)
			uniform = c[i] == w0;
	}
	const orientationr_t *o = &backEnd.ori;
	float mid[3], ext = 0, org[3];
	for (int a = 0; a < 3; a++) {
		mid[a] = 0.5f * (lo[a] + hi[a]);
		float e = 0.5f * (hi[a] - lo[a]);
		ext = e > ext ? e : ext;
	}
	for (int a = 0; a < 3; a++)
		org[a] = o->origin[a] + mid[0] * o->axis[0][a] + mid[1] * o->axis[1][a] + mid[2] * o->axis[2][a];
	float scale = ext > 0 ? ext / 32000.0f : 1.0f, inv = 1.0f / scale;
	/* the frustum, the guard band, the strips: its box in the world */
	const struct rp_view *vw = &rp_view;
	float pt[8][3], r = 0;
	for (int k = 0; k < 8; k++) {
		float l[3];
		for (int a = 0; a < 3; a++)
			l[a] = k >> a & 1 ? hi[a] : lo[a];
		for (int a = 0; a < 3; a++)
			pt[k][a] = o->origin[a] + l[0] * o->axis[0][a] + l[1] * o->axis[1][a] + l[2] * o->axis[2][a];
	}
	r = 1.7321f * ext;
	int cut = 0;
	for (int p = 0; p < 5; p++) {
		float d = vw->fr[p].n[0] * org[0] + vw->fr[p].n[1] * org[1] + vw->fr[p].n[2] * org[2] - vw->fr[p].d;
		if (d < -r * vw->fr_len[p])
			return 1;
		float g = vw->gb[p].n[0] * org[0] + vw->gb[p].n[1] * org[1] + vw->gb[p].n[2] * org[2] - vw->gb[p].d;
		cut |= g < r * vw->gb_len[p];
	}
	u32 mask = rp_strip_points(pt, 8);
	if (!mask)
		return 1;
	/* the state */
	struct rp_state st;
	if (!state_of(glState.glStateBits, bound[0], &st)) {
		st_nostate++;
		return 1;
	}
	st.prog = RP_PROG_MODEL, st.texels = 2.0f;
	const shader_t *sh = tess.shader;
	float det = o->axis[0][0] * (o->axis[1][1] * o->axis[2][2] - o->axis[1][2] * o->axis[2][1]) -
	            o->axis[0][1] * (o->axis[1][0] * o->axis[2][2] - o->axis[1][2] * o->axis[2][0]) +
	            o->axis[0][2] * (o->axis[1][0] * o->axis[2][1] - o->axis[1][1] * o->axis[2][0]);
	int flip = (det < 0) ^ (backEnd.viewParms.isMirror ? 1 : 0);
	if (sh->cullType == CT_TWO_SIDED)
		st.cull = RP_CULL_NONE;
	else
		st.cull = (flip ^ (sh->cullType == CT_BACK_SIDED)) ? RP_CULL_POS : RP_CULL_NEG;
	float (*u)[4] = st.model;
	memset(u, 0, sizeof st.model);
	if (uniform) {
		for (int a = 0; a < 4; a++)
			u[1][a] = (float)c0[a];
	} else {
		/* the GS's units: 0x80 the texture's own colour (the engine's 255) */
		for (int a = 0; a < 3; a++) {
			float am = ent->ambientLight[a] * 0.5f;
			u[1][a] = am > 127.0f ? 127.0f : am;
			float dl = ent->directedLight[a] * 0.5f * (1.0f / 127.0f);
			u[2][a] = dl * ent->lightDir[0], u[3][a] = dl * ent->lightDir[1], u[4][a] = dl * ent->lightDir[2];
		}
		u[1][3] = (float)c0[3];
	}
	for (int a = 0; a < 4; a++)
		u[5][a] = 255.0f;
	const void *matrix = rp_matrix(scale, org, o->axis);
	if (!matrix || rp_run(matrix, &st) < 0)
		return 1;
	/* the pieces: first their vertices and triangles, then all of them in
	   one stretch of the frame's memory */
	static u64 pbuf[2 * 64] MX_ALIGNED(64);
	/* a batch of Ghoul2 surfaces: their kept pieces */
	int g2ok = idx == tess.indexes && rp_ja_g2_n > 0 && rp_ja_g2_n <= G2_SEGS;
	for (int g = 0, at = 0; g2ok && g < rp_ja_g2_n; g++) {
		g2ok = g2seg[g].surf && g2seg[g].first == at;
		at += g2seg[g].n;
		if (g == rp_ja_g2_n - 1)
			g2ok = g2ok && at == n;
	}
	if (g2ok) {
		const struct g2entry *ge[G2_SEGS];
		u32 qw = 1, npieces = 0;
		for (int g = 0; g < rp_ja_g2_n && g2ok; g++) {
			ge[g] = g2_entry(g2seg[g].surf, g2seg[g].nvert, idx + g2seg[g].first, g2seg[g].n, g2seg[g].vertex);
			if (!ge[g])
				g2ok = 0;
			else {
				const struct g2piece *pcs = (const struct g2piece *)(g2arena + ge[g]->at);
				for (int i = 0; i < ge[g]->np; i++)
					qw += pcs[i].qw;
				npieces += ge[g]->np;
			}
		}
		if (g2ok) {
			/* the model's texture coordinates, or the stage's own */
			int st_kept = rp_ja_st_model && va_st == tess.svars.texcoords[0][0] && va_st_stride == 8;
			u64 *ch0 = rp_dyn(qw);
			if (!ch0)
				return 1;
			u64 *wd = ch0;
			for (int g = 0; g < rp_ja_g2_n; g++) {
				const struct g2piece *pcs = (const struct g2piece *)(g2arena + ge[g]->at);
				const u16 *vl = (const u16 *)(pcs + ge[g]->np);
				int base = g2seg[g].vertex;
				for (int i = 0; i < ge[g]->np; i++) {
					int nvp = pcs[i].nv, ntp = pcs[i].nt;
					const u16 *vv = vl + pcs[i].v0;
					u32 st_qw = (nvp * 6 + 15) / 16;
					u64 *w = mx_e_cnt(pbuf, st_qw, mx_vif_stcycl(4, 1), mx_vif_unpack(MX_UNPACK_V3_16, Q3VU_M_VERT, nvp, MX_UNPACK_FLG));
					if (st_kept)
						qw_copy(w, g2arena + pcs[i].st_at, st_qw);
					else {
						s16 *d = (s16 *)w;
						memset(d, 0, st_qw * 16);
						for (int k = 0; k < nvp; k++) {
							const float *sp = vst(base + vv[k]);
							float a = sp[0] * 4096.0f, b = sp[1] * 4096.0f;
							d[3 * k] = (s16)(a > 32767 ? 32767 : a < -32767 ? -32767 : a);
							d[3 * k + 1] = (s16)(b > 32767 ? 32767 : b < -32767 ? -32767 : b);
							d[3 * k + 2] = 4096;
						}
					}
					w += st_qw * 2;
					w = piece_tail(w, pbuf, wd, vv, base, nvp, ntp, mid, inv, g2arena + pcs[i].idx_at, 0);
					qw_copy(wd, pbuf, (u32)(w - pbuf) / 2);
					wd += w - pbuf;
				}
			}
			rp_dyn_end(mx_e_ret(wd, 0, 0, 0));
			rp_draw(ch0, mask, cut, (u32)n, npieces);
			st_meshes++, st_mesh_tris += (unsigned)(n / 3);
			last_key = ~0u;
			return 1;
		}
	}
	static struct { u16 nv, nt, v0, t0; } pc[SHADER_MAX_INDEXES / 3];
	static u16 pv[SHADER_MAX_INDEXES];
	static u8 pe[SHADER_MAX_INDEXES / 3][4];
	memset(map + v_lo, 0xFF, (v_hi - v_lo + 1) * sizeof map[0]);
	int ntris = n / 3, np = 0, nv = 0, nt = 0, v0 = 0;
	u32 qw = 1;
	for (int t = 0; t <= ntris; t++) {
		int fresh = 0;
		if (t < ntris)
			for (int k = 0; k < 3; k++) {
				int v = idx[3 * t + k];
				fresh += map[v] < 0 && (k < 1 || v != idx[3 * t]) && (k < 2 || v != idx[3 * t + 1]);
			}
		if (t == ntris || nv + fresh > Q3VU_M_VERTS || nt == Q3VU_M_TRIS) {
			if (nt) {
				pc[np].nv = (u16)nv, pc[np].nt = (u16)nt, pc[np].v0 = (u16)v0, pc[np].t0 = (u16)(t - nt);
				qw += 6 + 2 * ((nv * 6 + 15) / 16) + (nv * 3 + 15) / 16 + (4 * (1 + nt) + 15) / 16;
				for (int k = 0; k < nv; k++)
					map[pv[v0 + k]] = -1;
				np++;
				v0 += nv;
			}
			if (t == ntris)
				break;
			nv = nt = 0;
		}
		for (int k = 0; k < 3; k++) {
			int v = idx[3 * t + k];
			if (map[v] < 0)
				map[v] = (s16)nv, pv[v0 + nv++] = (u16)v;
			pe[t][k] = (u8)(map[v] * 4);
		}
		pe[t][3] = 0;
		nt++;
	}
	if (!np)
		return 1;
	u64 *ch0 = rp_dyn(qw);
	if (!ch0)
		return 1;
	/* each piece built in cached memory, then copied by quadwords: the frame's
	   memory is uncached (UCAB), where every byte or halfword store is a
	   transfer of its own */
	u64 *wd = ch0;
	for (int i = 0; i < np; i++) {
		u64 *w = pbuf;
		int nvp = pc[i].nv, ntp = pc[i].nt;
		const u16 *vv = pv + pc[i].v0;
		u32 st_qw = (nvp * 6 + 15) / 16;
		w = mx_e_cnt(w, st_qw, mx_vif_stcycl(4, 1), mx_vif_unpack(MX_UNPACK_V3_16, Q3VU_M_VERT, nvp, MX_UNPACK_FLG));
		s16 *d = (s16 *)w;
		memset(d, 0, st_qw * 16); /* the rest of a quadword: VIF's NOPs */
		for (int k = 0; k < nvp; k++) {
			const float *sp = vst(vv[k]);
			float a = sp[0] * 4096.0f, b = sp[1] * 4096.0f;
			d[3 * k] = (s16)(a > 32767 ? 32767 : a < -32767 ? -32767 : a);
			d[3 * k + 1] = (s16)(b > 32767 ? 32767 : b < -32767 ? -32767 : b);
			d[3 * k + 2] = 4096;
		}
		w += st_qw * 2;
		w = piece_tail(w, pbuf, wd, vv, 0, nvp, ntp, mid, inv, 0, pe[pc[i].t0]);
		qw_copy(wd, pbuf, (u32)(w - pbuf) / 2);
		wd += w - pbuf;
	}
	rp_dyn_end(mx_e_ret(wd, 0, 0, 0));
	rp_draw(ch0, mask, cut, (u32)n, (u32)np);
	st_meshes++, st_mesh_tris += (unsigned)ntris;
	last_key = ~0u;
	return 1;
}

int rp_ja_lit, rp_ja_st_model;
void rp_ja_draw_elements(int n, const glIndex_t *idx) {
	if (!in_frame || !va_xyz || n < 3) {
		rp_ja_lit = rp_ja_st_model = 0;
		return;
	}
	if (backEnd.projection2D)
		draw_2d(n, idx);
	else if (!draw_mesh(n, idx))
		draw_3d(n, idx);
	rp_ja_lit = rp_ja_st_model = 0;
}

/* r_speeds-like counts, once a second at most (developer 1) */
void rp_ja_report(void) {
	ri.Printf(PRINT_DEVELOPER, "ps2: renderer: %u triangles, %u pictures, %u without state, %u 2D not quads\n", st_tris,
	          st_pics, st_nostate, st_skipped2d);
	st_tris = st_pics = st_nostate = st_skipped2d = 0;
}

/* ---- GL: what rd-vanilla calls (the rest: rp_gl.c, nothing) ---------------------------- */

extern "C" {
void APIENTRY glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p) {
	va_xyz = (const float *)p, va_xyz_stride = stride ? stride : size * 4;
}
void APIENTRY glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p) {
	if (tmu == 0)
		va_st = (const float *)p, va_st_stride = stride ? stride : size * 4;
}
void APIENTRY glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p) { va_rgba = (const u8 *)p; }
void APIENTRY glEnableClientState(GLenum a) {
	if (a == GL_COLOR_ARRAY)
		va_rgba_on = 1;
	else if (a == GL_TEXTURE_COORD_ARRAY && tmu == 0)
		va_st_on = 1;
}
void APIENTRY glDisableClientState(GLenum a) {
	if (a == GL_COLOR_ARRAY)
		va_rgba_on = 0;
	else if (a == GL_TEXTURE_COORD_ARRAY && tmu == 0)
		va_st_on = 0;
}
static u8 c8(float f) { return (u8)(f <= 0 ? 0 : f >= 1 ? 255 : f * 255.0f); }
void APIENTRY glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
	cur_rgba[0] = c8(r), cur_rgba[1] = c8(g), cur_rgba[2] = c8(b), cur_rgba[3] = c8(a);
}
void APIENTRY glColor3f(GLfloat r, GLfloat g, GLfloat b) { glColor4f(r, g, b, 1); }
void APIENTRY glColor4fv(const GLfloat *v) { glColor4f(v[0], v[1], v[2], v[3]); }
void APIENTRY glColor3fv(const GLfloat *v) { glColor4f(v[0], v[1], v[2], 1); }
void APIENTRY glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) {
	cur_rgba[0] = r, cur_rgba[1] = g, cur_rgba[2] = b, cur_rgba[3] = a;
}
void APIENTRY glColor4ubv(const GLubyte *v) { glColor4ub(v[0], v[1], v[2], v[3]); }
void APIENTRY glActiveTextureARB(GLenum t) { tmu = t == GL_TEXTURE1_ARB; }
void APIENTRY glClientActiveTextureARB(GLenum t) { tmu = t == GL_TEXTURE1_ARB; }
}

