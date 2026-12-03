/* SPDX-License-Identifier: MIT */
/* Shared geometry of the collision functions (docs/specs/build-collision.md
 * sections 3 and 4): sprite extents, the box and intersection primitives. */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

/* Tile size and offsets; a tile number outside the bound tables is an
 * undefined tile (all zero). */
static void tile_metrics(int32_t picnum, int32_t *sx, int32_t *sy, int32_t *tx, int32_t *ty)
{
 if (picnum < 0 || picnum >= numtiles) { *sx = *sy = *tx = *ty = 0; return; }
 *sx = tilesiz[picnum].x; *sy = tilesiz[picnum].y;
 *tx = picanm[picnum].xofs; *ty = picanm[picnum].yofs;
}

void world_sprite_zrange(const spritetype *p, int32_t *ztop, int32_t *zbot)
{
 int32_t sx, sy, tx, ty, height, bottom;
 tile_metrics(p->picnum, &sx, &sy, &tx, &ty);
 height = w_shl(w_mul(sy, p->yrepeat), 2);
 bottom = w_sub(w_add(p->z, (p->cstat & CSTAT_SPRITE_YCENTER) ? height >> 1 : 0), w_shl(w_mul(ty, p->yrepeat), 2));
 *zbot = bottom; *ztop = w_sub(bottom, height);
}

void world_wallsprite_ends(const spritetype *p, vec2_t *e1, vec2_t *e2)
{
 int32_t sx, sy, tx, ty, offset, ux, uy, k;
 tile_metrics(p->picnum, &sx, &sy, &tx, &ty);
 offset = tx + p->xoffset;
 if (p->cstat & CSTAT_SPRITE_XFLIP) offset = -offset;
 ux = w_mul(sintable[p->ang & 2047], p->xrepeat);
 uy = w_mul(sintable[(p->ang + 1536) & 2047], p->xrepeat);
 k = (sx >> 1) + offset;
 e1->x = w_sub(p->x, mulscale16(ux, k)); e1->y = w_sub(p->y, mulscale16(uy, k));
 e2->x = w_add(e1->x, mulscale16(ux, sx)); e2->y = w_add(e1->y, mulscale16(uy, sx));
}

void world_floorsprite_corners(const spritetype *p, vec2_t q[4])
{
 int32_t sx, sy, tx, ty, c, s, ax, ay, cx, cy, rx, ry, ex, ey;
 tile_metrics(p->picnum, &sx, &sy, &tx, &ty);
 c = sintable[(p->ang + 512) & 2047]; s = sintable[p->ang & 2047];
 ax = tx + p->xoffset; if (p->cstat & CSTAT_SPRITE_XFLIP) ax = -ax;
 ay = ty + p->yoffset; if (p->cstat & CSTAT_SPRITE_YFLIP) ay = -ay;
 cx = w_mul((sx >> 1) + ax, p->xrepeat); cy = w_mul((sy >> 1) + ay, p->yrepeat);
 rx = w_mul(sx, p->xrepeat); ry = w_mul(sy, p->yrepeat);
 q[0].x = w_add(p->x, dmulscale16(s, cx, c, cy)); q[0].y = w_add(p->y, dmulscale16(s, cy, -c, cx));
 q[1].x = w_sub(q[0].x, mulscale16(s, rx)); q[1].y = w_add(q[0].y, mulscale16(c, rx));
 ex = w_neg(mulscale16(c, ry)); ey = w_neg(mulscale16(s, ry));
 q[2].x = w_add(q[1].x, ex); q[2].y = w_add(q[1].y, ey);
 q[3].x = w_add(q[0].x, ex); q[3].y = w_add(q[0].y, ey);
}

int world_quad(const vec2_t v[4])
{
 int result = 0, i;
 for (i = 0; i < 4; ++i) {
  const vec2_t *a = &v[i], *b = &v[(i + 1) & 3];
  if (!w_differ(a->y, b->y)) continue;
  if (w_differ(a->x, b->x)) result ^= (w_mul(a->x, b->y) < w_mul(b->x, a->y)) != (a->y < b->y);
  else result ^= a->x >= 0;
 }
 return result;
}

int world_face_test(int32_t ox, int32_t oy, int32_t oz, int32_t vx, int32_t vy, int32_t vz,
 const spritetype *p, int32_t bx, int32_t by, int32_t e, vec3_t *out)
{
 int32_t topt, bot, nz, ztop, zbot, topu, fx, fy, width, nx, ny, sx, sy, tx, ty;
 int32_t px = w_sub(p->x, ox), py = w_sub(p->y, oy);
 topt = w_add(w_mul(vx, px), w_mul(vy, py));
 if (topt <= 0) return 0;
 bot = w_add(w_mul(vx, vx), w_mul(vy, vy));
 if (bot == 0) return 0;
 nz = w_add(oz, scale(vz, topt, bot));
 world_sprite_zrange(p, &ztop, &zbot);
 if (nz < ztop || nz > zbot) return 0;
 topu = w_sub(w_mul(vx, py), w_mul(vy, px));
 fx = scale(vx, topu, bot); fy = scale(vy, topu, bot);
 tile_metrics(p->picnum, &sx, &sy, &tx, &ty);
 width = w_mul(sx, p->xrepeat);
 if (w_add(w_mul(fx, fx), w_mul(fy, fy)) > mulscale7(width, width)) return 0;
 nx = w_add(ox, scale(vx, topt, bot)); ny = w_add(oy, scale(vy, topt, bot));
 if (w_add(w_add(w_abs(w_sub(nx, ox)), w_abs(w_sub(ny, oy))), e) > w_add(w_abs(w_sub(bx, ox)), w_abs(w_sub(by, oy)))) return 0;
 out->x = nx; out->y = ny; out->z = nz;
 return 1;
}

int world_curb(int32_t s, int32_t n, int32_t tx, int32_t ty, int32_t z, int32_t flordist, int32_t ceildist)
{
 int32_t f1, f2, c1, c2;
 /* getzsofslope gives getceilzofslope and getflorzofslope at once. */
 getzsofslope((int16_t)s, tx, ty, &c1, &f1);
 getzsofslope((int16_t)n, tx, ty, &c2, &f2);
 if (f2 < w_sub(f1, 256) && !(sector[n].floorstat & CSTAT_SECTOR_PARALLAX) && z >= w_sub(f2, w_sub(flordist, 1))) return 1;
 if (c2 > w_add(c1, 256) && !(sector[n].ceilingstat & CSTAT_SECTOR_PARALLAX) && z <= w_add(c2, w_sub(ceildist, 1))) return 1;
 return 0;
}

int32_t clipinsideboxline(int32_t x, int32_t y, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t walldist)
{
 int32_t r = w_shl(walldist, 1), dx, dy, a, b;
 x1 = w_sub(w_add(x1, walldist), x); x2 = w_sub(w_add(x2, walldist), x);
 if ((x1 < 0 && x2 < 0) || (x1 >= r && x2 >= r)) return 0;
 y1 = w_sub(w_add(y1, walldist), y); y2 = w_sub(w_add(y2, walldist), y);
 if ((y1 < 0 && y2 < 0) || (y1 >= r && y2 >= r)) return 0;
 dx = w_sub(x2, x1); dy = w_sub(y2, y1);
 if (w_mul(dx, w_sub(walldist, y1)) >= w_mul(dy, w_sub(walldist, x1))) {
  a = w_mul(dx, dx > 0 ? w_neg(y1) : w_sub(r, y1));
  b = w_mul(dy, dy > 0 ? w_sub(r, x1) : w_neg(x1));
  return a < b;
 }
 a = w_mul(dx, dx > 0 ? w_sub(r, y1) : w_neg(y1));
 b = w_mul(dy, dy > 0 ? w_neg(x1) : w_sub(r, x1));
 return a >= b ? 2 : 0;
}

int32_t clipinsidebox(vec2_t xy, int32_t wallnum, int32_t walldist)
{
 const walltype *w, *p2;
 if (!world_wall_ok(wallnum)) { build_domain_fault("clipinsidebox"); return 0; }
 w = &wall[wallnum]; p2 = &wall[w->point2];
 return clipinsideboxline(xy.x, xy.y, w->x, w->y, p2->x, p2->y, walldist);
}

int world_rintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz, int32_t *topu_bot)
{
 int32_t x34 = w_sub(x3, x4), y34 = w_sub(y3, y4), x31 = w_sub(x3, x1), y31 = w_sub(y3, y1);
 int32_t bot = w_sub(w_mul(vx, y34), w_mul(vy, x34)), topt, topu, t;
 if (bot == 0) return 0;
 topt = w_sub(w_mul(x31, y34), w_mul(y31, x34));
 topu = w_sub(w_mul(vx, y31), w_mul(vy, x31));
 if (bot > 0) { if (topt < 0 || topu < 0 || topu >= bot) return 0; }
 else if (topt > 0 || topu > 0 || topu <= bot) return 0;
 t = divscale16(topt, bot);
 *intx = w_add(x1, mulscale16(vx, t));
 *inty = w_add(y1, mulscale16(vy, t));
 *intz = w_add(z1, mulscale16(vz, t));
 topu_bot[0] = topu; topu_bot[1] = bot;
 return 1;
}

int32_t rintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz)
{
 int32_t q[2];
 if (!world_rintersect(x1, y1, z1, vx, vy, vz, x3, y3, x4, y4, intx, inty, intz, q)) return -1;
 return divscale16(q[0], q[1]);
}

int32_t rayintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz)
{
 int32_t q[2];
 return world_rintersect(x1, y1, z1, vx, vy, vz, x3, y3, x4, y4, intx, inty, intz, q);
}

int32_t lintersect(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz)
{
 int32_t rx = w_sub(x2, x1), ry = w_sub(y2, y1), lx = w_sub(x4, x3), ly = w_sub(y4, y3);
 int32_t qx = w_sub(x3, x1), qy = w_sub(y3, y1);
 int32_t den = w_sub(w_mul(rx, ly), w_mul(ry, lx)), nu, nt, t;
 if (den == 0) return 0;
 nu = w_sub(w_mul(qx, ry), w_mul(qy, rx));
 nt = w_sub(w_mul(qx, ly), w_mul(qy, lx));
 if (w_differ(nt, den) || w_differ(nu, den)) return 0;
 if (w_abs(nt) > w_abs(den) || w_abs(nu) > w_abs(den)) return 0;
 t = divscale24(nt, den);
 *intx = w_add(x1, mulscale24(rx, t));
 *inty = w_add(y1, mulscale24(ry, t));
 *intz = w_add(z1, mulscale24(w_sub(z2, z1), t));
 return 1;
}
