/* rp_sky.h: the map's sky (rp_sky.c). */

#ifndef RP_SKY_H
#define RP_SKY_H

#include "rp_tex.h"

/* The sky around the view set: its far box (skyParms' six images, rt bk lf
   ft up dn; none: 0; cloud: the clouds' height) as polygons without depth, in the strips of
   beam racing given (where the view sees the map's sky surfaces), to be
   drawn after the world's surfaces that write depth, behind them. */
void rp_sky_draw(struct rp_image *const box[6], float cloud, u32 strips);

#endif
