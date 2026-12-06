/* rp_ja.h: rd-vanilla's calls into rp_ja.cpp (RD_PS2): the PS2 renderer
   under rd-vanilla's front end. */
#ifndef RP_JA_H
#define RP_JA_H

/* InitOpenGL: the screen (once) and glConfig */
void rp_ja_init(glconfig_t *config);
/* RB_DrawBuffer, RB_SwapBuffers: a frame */
void rp_ja_begin_frame(void);
void rp_ja_end_frame(void);
/* RE_LoadWorldMap: maps/<name>.pmap */
void rp_ja_load_world(const char *name);
/* RB_BeginDrawingView, RB_RenderDrawSurfList's end, RB_SetGL2D */
void rp_ja_view(void);
void rp_ja_view_end(void);
void rp_ja_2d(void);
/* R_CreateImage; GL_Bind */
void rp_ja_image(image_t *im, const byte *pic, int w, int h);
int rp_ja_image_size(const char *name, int *w, int *h);
void rp_ja_bind(image_t *im);
/* R_DrawElements */
void rp_ja_draw_elements(int n, const glIndex_t *idx);
/* set by ComputeColors: the stage's colour is a model's diffuse light, not
   computed (VU1 lights it); cleared by rp_ja_draw_elements */
extern int rp_ja_lit;
/* set by ComputeTexCoords: the stage's first texture coordinates are the
   model's own (TCGEN_TEXTURE, no tcMod); cleared by rp_ja_draw_elements */
extern int rp_ja_st_model;
void rp_ja_report(void);
/* RB_SurfaceGhoul, RB_SurfaceMesh: a model surface's triangles at tess's
   index first (its nverts vertices from vertex first); surface 0: a gore
   surface (not kept).
   RB_BeginSurface: a new batch (rp_ja_g2_n = 0). draw_mesh keeps each
   surface's pieces, their triangles and texture coordinates. */
void rp_ja_g2_surface(const void *surface, int first, int vertex, int n, int nverts);
extern int rp_ja_g2_n;

#endif
