#ifndef SPECIAL_SKINS_H
#define SPECIAL_SKINS_H

#include <math.h>
#include <stdlib.h>

#include "../user.h"
#include "ntl_tags.h"

static inline void ss_push_circle(tuser_data* usr, float cx, float cy, float r,
                                  vec4s col) {
  if (r <= 0.1f || col.a <= 0.002f) return;
  bp_renderer_push(usr->r->bpr,
                   &(bp_instance){{cx - r, cy - r, r * 2.0f, 0.0f},
                                  usr->gdata.cg_uvs[BLANK_UV],
                                  col,
                                  {0.0f, 0.0f}});
}

static inline void ss_push_capsule(tuser_data* usr, float x1, float y1,
                                   float x2, float y2, float thickness,
                                   vec4s col) {
  if (thickness <= 0.1f || col.a <= 0.002f) return;
  float dx = x2 - x1;
  float dy = y2 - y1;
  float len = sqrtf(dx * dx + dy * dy);
  if (len <= 0.01f) {
    ss_push_circle(usr, x1, y1, thickness * 0.5f, col);
    return;
  }
  float cap_len = len + thickness;
  float cx = (x1 + x2) * 0.5f;
  float cy = (y1 + y2) * 0.5f;
  float ang = atan2f(dy, dx);
  bp_renderer_push(
      usr->r->bpr,
      &(bp_instance){{cx - cap_len * 0.5f, cy - thickness * 0.5f, cap_len, ang},
                     usr->gdata.cg_uvs[BLANK_UV],
                     col,
                     {thickness, 1.0f}});
}

/* The JS client draws the one-eye skin from two procedurally shaded sprites
 * (jsebi 64px eyeball, jsepi 48px pupil). They are smooth radial gradients, so
 * they are reproduced here with many thin concentric discs painted from the
 * outside in, using the exact same colour formulas as the JS pixel loops.   */
#define SS_EYE_RINGS 26
#define SS_PUPIL_RINGS 14

static inline float ss_clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

/* u = distance from the rim, normalised to the radius (0 = rim, 1 = centre) */
static inline vec3s ss_eyeball_color(float u) {
  float v = u * 1.06f - 0.06f;
  if (v < 0.0f) {
    v = 0.0f;
  } else {
    v = powf(v, 0.35f);
    v *= 1.35f;
  }
  v += (1.0f - v) * 0.25f;
  return (vec3s){ss_clampf(72.0f * v, 0.0f, 255.0f) / 255.0f,
                 ss_clampf(255.0f * v, 0.0f, 255.0f) / 255.0f,
                 ss_clampf(116.0f * v, 0.0f, 255.0f) / 255.0f};
}

static inline vec3s ss_pupil_color(float u) {
  if (u > 0.5f) return (vec3s){0.0f, 0.0f, 0.0f};
  float v = (1.0f - u / 0.5f) * 0.8f;
  return (vec3s){(28.0f + (87.0f - 28.0f) * v) / 255.0f,
                 (83.0f + (168.0f - 83.0f) * v) / 255.0f,
                 (128.0f + (238.0f - 128.0f) * v) / 255.0f};
}

static inline void ss_draw_one_eye(tuser_data* usr, float hx, float hy,
                                   float fang, float ssc, float gsc, float rex,
                                   float rey, float ea) {
  float ed = 3.0f * ssc;
  float ix = hx + cosf(fang) * ed * gsc;
  float iy = hy + sinf(fang) * ed * gsc;
  float ir = 14.5f * ssc * gsc;

  for (int k = 0; k < SS_EYE_RINGS; k++) {
    float u = ((float)k + 0.5f) / (float)SS_EYE_RINGS;
    float r = ir * (1.0f - (float)k / (float)SS_EYE_RINGS);
    vec3s c = ss_eyeball_color(u);
    ss_push_circle(usr, ix, iy, r, (vec4s){c.r, c.g, c.b, ea});
  }

  float px = hx + (cosf(fang) * (ed + 0.15f) + rex * ssc) * gsc;
  float py = hy + (sinf(fang) * (ed + 0.15f) + rey * ssc) * gsc;
  float pr = 7.0f * ssc * gsc;

  /* gradient band between the rim and half radius, black core inside it */
  for (int k = 0; k < SS_PUPIL_RINGS; k++) {
    float u = 0.5f * ((float)k + 0.5f) / (float)SS_PUPIL_RINGS;
    float r = pr * (1.0f - 0.5f * (float)k / (float)SS_PUPIL_RINGS);
    vec3s c = ss_pupil_color(u);
    ss_push_circle(usr, px, py, r, (vec4s){c.r, c.g, c.b, ea});
  }
  ss_push_circle(usr, px, py, pr * 0.5f, (vec4s){0.0f, 0.0f, 0.0f, ea});
}

static inline void ss_draw_slg_stalks(tenv* env, tuser_data* usr, float hx,
                                      float hy, float fang, float ssc,
                                      float gsc, float ea) {
  float ca = cosf(fang);
  float sa = sinf(fang);

  /* Exact art (sest5.png) when it is shipped in app/res/textures. */
  if (env) {
    float im = ssc * gsc * 0.25f;
    bool ok = true;
    for (int side = -1; side <= 1 && ok; side += 2) {
      float bx = hx + (ca * 13.0f * ssc +
                       cosf(fang + side * PI * 0.5f) * (6.0f * ssc + 0.5f)) *
                          gsc;
      float by = hy + (sa * 13.0f * ssc +
                       sinf(fang + side * PI * 0.5f) * (6.0f * ssc + 0.5f)) *
                          gsc;
      ok = ntl_tags_draw_skin_image(env, NTL_SKIN_IMG_SEST, bx, by,
                                    fang + side * 0.4f, -28.0f * im,
                                    -44.0f * im, 105.0f * im, 88.0f * im, ea);
    }
    if (ok) return;
  }
  float lx = cosf(fang - PI * 0.5f);
  float ly = sinf(fang - PI * 0.5f);
  float rx = cosf(fang + PI * 0.5f);
  float ry = sinf(fang + PI * 0.5f);

  float bx1 = hx + (ca * 11.0f + lx * 6.5f) * ssc * gsc;
  float by1 = hy + (sa * 11.0f + ly * 6.5f) * ssc * gsc;
  float ex1 = hx + (ca * 34.0f + lx * 14.5f) * ssc * gsc;
  float ey1 = hy + (sa * 34.0f + ly * 14.5f) * ssc * gsc;

  float bx2 = hx + (ca * 11.0f + rx * 6.5f) * ssc * gsc;
  float by2 = hy + (sa * 11.0f + ry * 6.5f) * ssc * gsc;
  float ex2 = hx + (ca * 34.0f + rx * 14.5f) * ssc * gsc;
  float ey2 = hy + (sa * 34.0f + ry * 14.5f) * ssc * gsc;

  float outer_w = 7.2f * ssc * gsc;
  float inner_w = 4.6f * ssc * gsc;
  vec4s blk = {0.0f, 0.0f, 0.0f, ea};
  vec4s red = {0.85f, 0.27f, 0.27f, ea};

  ss_push_capsule(usr, bx1, by1, ex1, ey1, outer_w, blk);
  ss_push_capsule(usr, bx2, by2, ex2, ey2, outer_w, blk);
  ss_push_capsule(usr, bx1, by1, ex1, ey1, inner_w, red);
  ss_push_capsule(usr, bx2, by2, ex2, ey2, inner_w, red);
}

static inline void ss_draw_jyt_face(tenv* env, tuser_data* usr, float hx,
                                    float hy, float fang, float ssc, float gsc,
                                    float rex, float rey, float ea) {
  float ca = cosf(fang);
  float sa = sinf(fang);
  float ed = -3.0f * ssc;
  float esp = 7.0f * ssc;
  float m = ssc * gsc * 0.25f;

  for (int side = -1; side <= 1; side += 2) {
    float cx = hx + (ca * (ed + 0.5f) + rex * ssc +
                     cosf(fang + side * PI * 0.5f) * esp) *
                        gsc;
    float cy = hy + (sa * (ed + 0.5f) + rey * ssc +
                     sinf(fang + side * PI * 0.5f) * esp) *
                        gsc;
    /* JS sprite ecmc: crescent from two quadratic curves in a 48x48 cell,
     * centred on (24,24). Outer curve (30,6)->(0,24)->(30,42), inner curve
     * (36,6)->(14,24)->(36,42). Sampled as a chain of capsules whose width
     * follows the gap between the two curves. */
    {
      const int N = 10;
      float prev_x = 0, prev_y = 0;
      for (int k = 0; k <= N; k++) {
        float t = (float)k / (float)N;
        float it = 1.0f - t;
        float xo = it * it * 30.0f + 2.0f * t * it * 0.0f + t * t * 30.0f;
        float xi = it * it * 36.0f + 2.0f * t * it * 14.0f + t * t * 36.0f;
        float yy = 6.0f + 36.0f * t;
        float lx = (xo + xi) * 0.5f - 24.0f;
        float ly = yy - 24.0f;
        float gap = xi - xo;
        float wx = cx + (lx * ca - ly * sa) * m;
        float wy = cy + (lx * sa + ly * ca) * m;
        if (k > 0) {
          ss_push_capsule(usr, prev_x, prev_y, wx, wy, gap * m,
                          (vec4s){0.0f, 0.0f, 0.0f, ea});
        }
        prev_x = wx;
        prev_y = wy;
      }
    }
  }

  float med = 5.0f * ssc;
  float mx = hx + (ca * (med + 0.5f) + rex * ssc) * gsc;
  float my = hy + (sa * (med + 0.5f) + rey * ssc) * gsc;
  float mm = ssc * gsc * 0.16f;

  /* Exact art (jmou3.png, 79x130) when it is shipped in app/res/textures. */
  if (env && ntl_tags_draw_skin_image(env, NTL_SKIN_IMG_JMOU, mx, my, fang,
                                      -40.0f * mm, -65.0f * mm, 79.0f * mm,
                                      130.0f * mm, ea))
    return;

  float smile_x[5] = {-10.0f, 4.0f, 12.0f, 4.0f, -10.0f};
  float smile_y[5] = {-46.0f, -25.0f, 0.0f, 25.0f, 46.0f};
  for (int k = 0; k < 4; k++) {
    float x1 = mx + (smile_x[k] * ca - smile_y[k] * sa) * mm;
    float y1 = my + (smile_x[k] * sa + smile_y[k] * ca) * mm;
    float x2 = mx + (smile_x[k + 1] * ca - smile_y[k + 1] * sa) * mm;
    float y2 = my + (smile_x[k + 1] * sa + smile_y[k + 1] * ca) * mm;
    ss_push_capsule(usr, x1, y1, x2, y2, 16.0f * mm,
                    (vec4s){0.12f, 0.03f, 0.05f, ea});
  }
  ss_push_circle(usr, mx + 2.0f * ca * mm, my + 2.0f * sa * mm, 24.0f * mm,
                 (vec4s){0.12f, 0.03f, 0.05f, ea});
  ss_push_circle(usr, mx + 8.0f * ca * mm, my + 8.0f * sa * mm, 16.0f * mm,
                 (vec4s){0.92f, 0.28f, 0.38f, ea});
  float t1x = mx + (-12.0f * ca - (-30.0f) * sa) * mm;
  float t1y = my + (-12.0f * sa + (-30.0f) * ca) * mm;
  float t2x = mx + (-12.0f * ca - (30.0f) * sa) * mm;
  float t2y = my + (-12.0f * sa + (30.0f) * ca) * mm;
  ss_push_capsule(usr, t1x, t1y, t2x, t2y, 10.0f * mm,
                  (vec4s){0.96f, 0.96f, 0.96f, ea});
}

/* ======================================================================
 * Antenna skins (ported from the slither.io JS client)
 *
 * JS: skins 24 25 37 39 42 45 46 47 48 49 59 62 trail a springy rope behind
 * the head with a bulb on its tip. Physics runs once per 60 Hz frame there, so
 * here it is stepped with an accumulator to stay frame-rate independent.
 * ====================================================================== */
#define SS_ANT_TICK_PER_VFR 0.48f /* vfr is in 8 ms units; JS runs at ~60 Hz */

enum { SS_BULB_ORB = 0, SS_BULB_AC = 1, SS_BULB_CD = 2 };

typedef struct ss_antenna_def {
  int cv;
  int jc;       /* number of rope points */
  bool wg;      /* extra bright core strokes */
  bool brot;    /* bulb follows rope direction */
  float atia;   /* inner stroke alpha */
  float c1[3];  /* outer stroke colour */
  float c2[3];  /* inner stroke colour */
  int bulb;
  float bx, by, bw, bh, bsc, blba;
  bool pad;     /* sprite canvas has the 21px shadow padding on each side */
  int ntl_id;   /* matching bulb sprite in the NTL tag atlas (ntl_tags.png) */
} ss_antenna_def;

#define SS_RGB(r, g, b) {(r) / 255.0f, (g) / 255.0f, (b) / 255.0f}

static const ss_antenna_def SS_ANTENNAS[] = {
    {24, 8, true, false, 0.35f, SS_RGB(0, 104, 140), SS_RGB(100, 200, 231),
     SS_BULB_AC, -10, -10, 20, 20, 1.0f, 0.75f, false, 14},
    {25, 9, false, true, 1.0f, SS_RGB(0, 0, 0), SS_RGB(86, 48, 215),
     SS_BULB_CD, -5, -10, 20, 20, 1.6f, 1.0f, false, 13},
    {37, 9, true, true, 0.5f, SS_RGB(48, 20, 0), SS_RGB(255, 104, 19),
     SS_BULB_ORB, -39, -63, 172, 113, 0.42f, 1.0f, true, 1},
    {39, 9, true, true, 0.43f, SS_RGB(29, 50, 69), SS_RGB(68, 212, 255),
     SS_BULB_ORB, -36, -100, 190, 188, 0.25f, 1.0f, true, 5},
    {42, 9, true, true, 0.5f, SS_RGB(0, 40, 40), SS_RGB(128, 208, 208),
     SS_BULB_ORB, -29, -74, 142, 149, 0.36f, 1.0f, true, 4},
    {45, 9, true, true, 0.5f, SS_RGB(192, 32, 32), SS_RGB(255, 64, 64),
     SS_BULB_ORB, -32.11f, -81, 143, 161, 0.33f, 1.0f, true, 0},
    {46, 9, true, true, 0.5f, SS_RGB(192, 32, 32), SS_RGB(255, 64, 64),
     SS_BULB_ORB, -31.78f, -70, 140, 140, 0.285f, 1.0f, true, 3},
    {47, 9, true, true, 0.5f, SS_RGB(48, 48, 255), SS_RGB(96, 96, 255),
     SS_BULB_ORB, -34.2f, -69, 162, 137, 0.33f, 1.0f, true, 7},
    {48, 9, true, true, 0.75f, SS_RGB(192, 32, 32), SS_RGB(255, 64, 64),
     SS_BULB_ORB, -31.45f, -71, 137, 142, 0.3f, 1.0f, true, 9},
    {49, 11, true, true, 0.7f, SS_RGB(100, 172, 207), SS_RGB(132, 220, 255),
     SS_BULB_ORB, -33.1f, -76, 152, 152, 0.3f, 1.0f, true, 10},
    {59, 11, true, true, 0.55f, SS_RGB(136, 104, 24), SS_RGB(255, 224, 64),
     SS_BULB_ORB, -41, -91, 142, 163, 0.3f, 1.0f, true, 6},
    {62, 9, true, true, 0.5f, SS_RGB(64, 34, 0), SS_RGB(255, 194, 15),
     SS_BULB_ORB, -29, -89, 173, 178, 0.25f, 1.0f, true, 8},
};

static inline const ss_antenna_def* ss_antenna_for_cv(int cv) {
  for (size_t i = 0; i < sizeof(SS_ANTENNAS) / sizeof(SS_ANTENNAS[0]); i++)
    if (SS_ANTENNAS[i].cv == cv) return &SS_ANTENNAS[i];
  return NULL;
}

static inline float ss_ant_rand(void) {
  return ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
}

static inline void ss_antenna_step(snake* o, const ss_antenna_def* d, float ax,
                                   float ay, float tx, float ty, float vfr) {
  int fj = d->jc - 1;
  float sc = o->sc;

  o->atx[0] = ax;
  o->aty[0] = ay;

  if (o->antenna_shown && fj >= 1) {
    float dx = o->atx[1] - ax, dy = o->aty[1] - ay;
    if (dx * dx + dy * dy > 100.0f * 100.0f * sc * sc) o->antenna_shown = false;
  }
  if (!o->antenna_shown) {
    o->antenna_shown = true;
    for (int j = 1; j <= fj; j++) {
      o->atx[j] = ax - tx * j * 4.0f * sc;
      o->aty[j] = ay - ty * j * 4.0f * sc;
      o->atvx[j] = 0.0f;
      o->atvy[j] = 0.0f;
    }
    o->at_acc = 1.0f;
  }

  o->at_acc += vfr * SS_ANT_TICK_PER_VFR;
  int steps = (int)o->at_acc;
  if (steps > 4) steps = 4;
  o->at_acc -= floorf(o->at_acc);

  for (int s = 0; s < steps; s++) {
    for (int j = 1; j <= fj; j++) {
      float xx = o->atx[j - 1] + ss_ant_rand();
      float yy = o->aty[j - 1] + ss_ant_rand();
      float dx = o->atx[j] - xx;
      float dy = o->aty[j] - yy;
      float ang = atan2f(dy, dx);
      xx += cosf(ang) * 4.0f * sc;
      yy += sinf(ang) * 4.0f * sc;
      o->atvx[j] += (xx - o->atx[j]) * 0.1f;
      o->atvy[j] += (yy - o->aty[j]) * 0.1f;
      o->atx[j] += o->atvx[j];
      o->aty[j] += o->atvy[j];
      o->atvx[j] *= 0.88f;
      o->atvy[j] *= 0.88f;

      dx = o->atx[j] - o->atx[j - 1];
      dy = o->aty[j] - o->aty[j - 1];
      float dist = sqrtf(dx * dx + dy * dy);
      if (dist > 4.0f * sc) {
        ang = atan2f(dy, dx);
        o->atx[j] = o->atx[j - 1] + cosf(ang) * 4.0f * sc;
        o->aty[j] = o->aty[j - 1] + sinf(ang) * 4.0f * sc;
      }
    }
  }
}

static inline void ss_ant_mix(const float* a, const float* b, float t,
                              float* out) {
  for (int i = 0; i < 3; i++) out[i] = a[i] + (b[i] - a[i]) * t;
}

/* thin helper: one capsule chain through pts [from..to] (inclusive, either
 * direction) in a single opaque colour */
static inline void ss_ant_chain(tuser_data* usr, const float* sx,
                                const float* sy, int from, int to, float w,
                                vec4s col) {
  int step = from > to ? -1 : 1;
  for (int j = from; j != to; j += step)
    ss_push_capsule(usr, sx[j], sy[j], sx[j + step], sy[j + step], w, col);
}

static inline void ss_ant_capsule_axis(tuser_data* usr, float cx, float cy,
                                       float ax, float ay, float L, float T,
                                       vec4s col) {
  float h = (L - T) * 0.5f;
  if (h < 0.0f) h = 0.0f;
  ss_push_capsule(usr, cx - ax * h, cy - ay * h, cx + ax * h, cy + ay * h, T,
                  col);
}

static inline void ss_antenna_bulb(tenv* env, tuser_data* usr,
                                   const ss_antenna_def* d, float tipx,
                                   float tipy, float ang, float m, float a) {
  float ca = cosf(ang), sa = sinf(ang);
  float ba = a * d->blba;

  /* Real artwork: the bulb sprites already live in NTL's tag atlas
   * (app/res/textures/ntl_tags.png). The JS canvases add 21px of shadow
   * padding around the PNG art, so skip it to get the sprite rect. */
  if (env && d->ntl_id >= 0) {
    float pad = d->pad ? 21.0f : 0.0f;
    float x0 = (d->bx + pad) * d->bsc * m;
    float y0 = (d->by + pad) * d->bsc * m;
    float w = (d->bw - 2.0f * pad) * d->bsc * m;
    float h = (d->bh - 2.0f * pad) * d->bsc * m;
    if (ntl_tags_draw_bulb(env, d->ntl_id, tipx, tipy, ang, x0, y0, w, h, ba))
      return;
  }

  if (d->bulb == SS_BULB_AC) {
    /* acbulb: radial gradient disc, 20px, centred on the tip */
    const int N = 12;
    float R = 10.0f * d->bsc * m;
    for (int k = 0; k < N; k++) {
      float s = 1.0f - ((float)k + 0.5f) / (float)N;
      float r = R * (1.0f - (float)k / (float)N);
      float c[3];
      if (s <= 0.5f) {
        const float c0[3] = {255 / 255.0f, 128 / 255.0f, 128 / 255.0f};
        const float c1[3] = {222 / 255.0f, 3 / 255.0f, 3 / 255.0f};
        ss_ant_mix(c0, c1, s / 0.5f, c);
      } else {
        const float c1[3] = {222 / 255.0f, 3 / 255.0f, 3 / 255.0f};
        const float c2[3] = {157 / 255.0f, 18 / 255.0f, 18 / 255.0f};
        ss_ant_mix(c1, c2, ss_clampf((s - 0.5f) / 0.46f, 0.0f, 1.0f), c);
      }
      float cx = tipx + (d->bx * d->bsc * m + R);
      float cy = tipy + (d->by * d->bsc * m + R);
      ss_push_circle(usr, cx, cy, r, (vec4s){c[0], c[1], c[2], ba});
    }
    return;
  }

  if (d->bulb == SS_BULB_CD) {
    /* cdbulb: blocky orange "C" with a black glow, 84px canvas drawn at 32px */
    float k = 32.0f / 84.0f;
    float ox = d->bx * d->bsc, oy = d->by * d->bsc;
    struct { float x0, y0, x1, y1; } rc[3] = {
        {13, 10, 42, 74}, {13, 10, 71, 32}, {13, 54, 71, 76}};
    for (int pass = 0; pass < 2; pass++) {
      float grow = pass == 0 ? 8.0f : 0.0f;
      vec4s col = pass == 0 ? (vec4s){0.0f, 0.0f, 0.0f, 0.35f * ba}
                            : (vec4s){1.0f, 0.337f, 0.035f, ba};
      for (int i = 0; i < 3; i++) {
        float x0 = rc[i].x0 - grow, y0 = rc[i].y0 - grow;
        float x1 = rc[i].x1 + grow, y1 = rc[i].y1 + grow;
        float w = x1 - x0, h = y1 - y0;
        float cxl = (ox + (x0 + w * 0.5f) * k) * m;
        float cyl = (oy + (y0 + h * 0.5f) * k) * m;
        float cx = tipx + cxl * ca - cyl * sa;
        float cy = tipy + cxl * sa + cyl * ca;
        if (w >= h)
          ss_ant_capsule_axis(usr, cx, cy, ca, sa, w * k * m, h * k * m, col);
        else
          ss_ant_capsule_axis(usr, cx, cy, -sa, ca, h * k * m, w * k * m, col);
      }
    }
    return;
  }

  /* The remaining bulbs are PNG artwork in the JS client (not available
   * offline), so they are drawn as a glowing orb of the right size, position
   * and colour. */
  float vw = (d->pad ? d->bw - 42.0f : d->bw) * d->bsc * m;
  float vh = (d->pad ? d->bh - 42.0f : d->bh) * d->bsc * m;
  float lcx = (d->bx + d->bw * 0.5f) * d->bsc * m;
  float lcy = (d->by + d->bh * 0.5f) * d->bsc * m;
  float cx = tipx + lcx * ca - lcy * sa;
  float cy = tipy + lcx * sa + lcy * ca;
  float L, T, ax, ay;
  if (vw >= vh) { L = vw; T = vh; ax = ca; ay = sa; }
  else          { L = vh; T = vw; ax = -sa; ay = ca; }

  ss_ant_capsule_axis(usr, cx, cy, ax, ay, L + T * 0.3f, T * 1.3f,
                      (vec4s){0.0f, 0.0f, 0.0f, 0.35f * ba});
  ss_ant_capsule_axis(usr, cx, cy, ax, ay, L, T,
                      (vec4s){d->c1[0], d->c1[1], d->c1[2], ba});
  ss_ant_capsule_axis(usr, cx, cy, ax, ay, L - T * 0.2f, T * 0.8f,
                      (vec4s){d->c2[0], d->c2[1], d->c2[2], ba});
  float hx = cx - ay * T * 0.18f, hy = cy + ax * T * 0.18f;
  ss_ant_capsule_axis(usr, hx, hy, ax, ay, L * 0.45f, T * 0.2f,
                      (vec4s){1.0f, 1.0f, 1.0f, 0.5f * ba});
}

/* Draw the rope + bulb from already-projected screen points. */
static inline void ss_antenna_draw(tenv* env, tuser_data* usr,
                                   const ss_antenna_def* d, const float* sx,
                                   const float* sy, float bulb_ang, float m,
                                   float a) {
  int fj = d->jc - 1;
  if (fj < 2) return;

  /* JS draws the inner stroke translucent over the opaque outer stroke, so the
   * visible result is an opaque mix. Pre-mixing it here avoids bead artefacts
   * where translucent capsules overlap. */
  float m1[3], m2[3], m3[3];
  ss_ant_mix(d->c1, d->c2, d->atia, m1);
  ss_ant_mix(m1, d->c2, d->atia, m2);
  ss_ant_mix(m2, d->c2, d->atia, m3);

  /* outer stroke: tip -> point 1 -> midpoint(1,0) */
  float mx = (sx[1] + sx[0]) * 0.5f, my = (sy[1] + sy[0]) * 0.5f;
  vec4s col1 = {d->c1[0], d->c1[1], d->c1[2], a};
  ss_ant_chain(usr, sx, sy, fj, 1, 5.0f * m, col1);
  ss_push_capsule(usr, sx[1], sy[1], mx, my, 5.0f * m, col1);

  /* inner strokes: tip -> point 0 */
  ss_ant_chain(usr, sx, sy, fj, 0, 4.0f * m,
               (vec4s){m1[0], m1[1], m1[2], a});
  if (d->wg) {
    ss_ant_chain(usr, sx, sy, fj, 0, 3.0f * m,
                 (vec4s){m2[0], m2[1], m2[2], a});
    ss_ant_chain(usr, sx, sy, fj, 0, 2.0f * m,
                 (vec4s){m3[0], m3[1], m3[2], a});
  }

  ss_antenna_bulb(env, usr, d, sx[fj], sy[fj], d->brot ? bulb_ang : 0.0f, m,
                  a);
}

/* In-game: update physics for this snake and draw its antenna. */
static inline void ss_antenna_frame(tenv* env, tuser_data* usr, snake* o,
                                    const ss_antenna_def* d, float hx,
                                    float hy, float a, float mww2,
                                    float mhh2) {
  game_data* gdata = &usr->gdata;
  float gsc = gdata->data.gsc;
  float tx = cosf(o->ang), ty = sinf(o->ang);
  float ax = hx - tx * 8.0f * o->sc;
  float ay = hy - ty * 8.0f * o->sc;

  float scrx = mww2 + (ax - gdata->data.view_xx) * gsc;
  float scry = mhh2 + (ay - gdata->data.view_yy) * gsc;
  if (scrx < -200.0f || scry < -200.0f || scrx > mww2 * 2.0f + 200.0f ||
      scry > mhh2 * 2.0f + 200.0f) {
    o->antenna_shown = false;
    return;
  }

  ss_antenna_step(o, d, ax, ay, tx, ty, gdata->data.vfr);

  float sx[SNAKE_ANT_MAX], sy[SNAKE_ANT_MAX];
  int fj = d->jc - 1;
  for (int j = 0; j <= fj; j++) {
    sx[j] = mww2 + (o->atx[j] - gdata->data.view_xx) * gsc;
    sy[j] = mhh2 + (o->aty[j] - gdata->data.view_yy) * gsc;
  }

  float target = atan2f(o->aty[fj] - o->aty[fj - 1], o->atx[fj] - o->atx[fj - 1]);
  if (d->brot) {
    float vang = target - o->atba;
    vang = fmodf(vang, 2.0f * (float)PI);
    if (vang < -(float)PI) vang += 2.0f * (float)PI;
    else if (vang > (float)PI) vang -= 2.0f * (float)PI;
    float ticks = gdata->data.vfr * SS_ANT_TICK_PER_VFR;
    float f = 1.0f - powf(0.85f, ticks);
    o->atba = fmodf(o->atba + vang * f, 2.0f * (float)PI);
  }

  ss_antenna_draw(env, usr, d, sx, sy, o->atba, o->sc * gsc, a);
}

/* Skin editor preview: stateless, gently waving rope. */
static inline void ss_antenna_preview(tuser_data* usr, int cv, float hx,
                                      float hy, float ang, float ssc,
                                      float gsc, float alpha, float phase) {
  const ss_antenna_def* d = ss_antenna_for_cv(cv);
  if (!d) return;
  float ca = cosf(ang), sa = sinf(ang);
  float m = ssc * gsc;
  float sx[SNAKE_ANT_MAX], sy[SNAKE_ANT_MAX];
  int fj = d->jc - 1;
  for (int j = 0; j <= fj; j++) {
    float back = (8.0f + j * 4.0f) * m;
    float side = sinf(phase * 1.3f - j * 0.7f) * (float)j * 0.9f * m;
    sx[j] = hx - ca * back - sa * side;
    sy[j] = hy - sa * back + ca * side;
  }
  float bang = atan2f(sy[fj] - sy[fj - 1], sx[fj] - sx[fj - 1]);
  ss_antenna_draw(NULL, usr, d, sx, sy, bang, m, alpha);
}

#endif
