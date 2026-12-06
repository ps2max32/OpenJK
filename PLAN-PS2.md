# Jedi Academy on the PS2: plan

Goal: 60 fps in the TV's mode with beam racing (the depth buffer within the
strip, twice the room for textures), as quake3 does it: a renderer made for
the PS2 (rd-ps2), from quake3's renderer_ps2.

## State

- The engine, rd-vanilla on libgl and the game run on maxsdk (code/ps2). The
  menu, the loading screens and t1_sour are drawn correctly on the PS2.
- With rd-vanilla t1_sour runs at 1.5-3 fps: the frames touch about 28 MB of
  memory in 50 frames (VM pages with TLB refills, ps2_sys.cpp's report), and
  about 22 MB of frames are left to page in, so it swaps all the time.
  - The world (hunk, rd-vanilla's surfaces and their vertices): 7.6 MB;
    collision (BSP): 1.9 MB; the code: 3.3 MB; bss: 6.8 MB (g_entities
    1.2 MB, s_channels 1.2 MB: 32 channels of 75 KB, each MP3 decode
    buffer in the struct); sound: 2.3 MB; Ghoul2 models (GLM): 1.4 MB.
  - Done: the zone's small blocks by tag in pages of their own
    (ps2_posix.c ps2_zalloc: ~80 pages fewer); the variables a frame
    touches linked together (code/ps2/hot-data.txt, tools/hotdata.py).
  - libgl drops draws every frame (its arena full: 30 to 8000 a frame).
- rd-ps2's world (code/rd-ps2, quake3's rp_*.c: everything but rp_main.c
  is the engine's own business): t1_sour as a .pmap (code/ps2/tools/ps2map.py
  reads JA's RBSP: the first lightmap, style 0) with ps2tex.bin
  (quake3's ps2conv tex), drawn by code/ps2/tools/jaview (quake3's q3view)
  on the PS2 in 1080i beam racing: 60 fps without a late field over 360
  cameras at three places of t1_sour; the heaviest field's passes 10.3 ms,
  the EE 3.2 ms a frame. (Quake III's 3.5 texture repeats a triangle made
  four times the triangles; JA's large floors: ST_MAX 10.)

## Steps

1. rd-ps2 as JA's renderer. First form (`make REN=ps2`, built in
   build/games/jediacademy-ps2): rd-vanilla stays the front end (models,
   Ghoul2, shaders, the scene, each stage's colours and texture coordinates)
   and its OpenGL is caught: code/rd-ps2/rp_ja.cpp takes R_DrawElements'
   triangles as rp_poly polygons (3D) or rp_pic pictures (2D), the world
   comes from the .pmap (rp_world), images from ps2tex.bin by name (the
   engine's own, *white and the like, made as 8-bit images), the rest of GL
   is nothing (rp_gl.c). The hooks in rd-vanilla are under RD_PS2.
   Later form (refexport_t, code/rd-common/tr_public.h): the
   frame, the screen and beam racing from quake3's rp_main.c; the world from
   the .pmap; the pictures (menus, HUD, fonts) as GS sprites; rd-vanilla's
   Ghoul2 code (G2API, bones, animation) kept for the game, its drawing
   replaced. Without rd-vanilla and libgl the world's memory is the .pmap
   (mapped, its chunks locked) instead of the hunk's surfaces.
2. The shaders: rp_shader.c with JA's scripts (more keywords than Quake
   III's); sky; fog; light styles (lightmaps 1-3 are left out now).
3. Ghoul2 models (GLM) skinned on VU1, as rp_model.c does MD3.
4. Effects (FX system), marks, sprites: rp_poly.c.
5. Memory without rd-vanilla: g_entities, s_channels (the decode buffers
   out of the channels), sound; until a level runs without swap traffic.
6. Measure play (PERF=, mxperf.py) and keep 60.
