#include "redraw.h"

#include "../user.h"
#include "ntl_team.h"
#include "ntl_tags.h"
#include "vlither_tags.h"
#include "local_tags.h"
#include "live_feed.h"
#include "special_skins.h"

extern bool g_ntl_skin_peek_active;

static inline vec4s redraw_orb_cell_uv(int cg_id, int seg) {
  int c = (cg_id < 0 || cg_id > 40) ? 40 : cg_id;
  int shade;
  if (c == 36) {
    shade = seg % 7;
  } else {
    shade = seg % 14;
    if (shade >= 7) shade = 13 - shade;
  }
  return (vec4s){{shade / 7.0f, c / 41.0f, 1.0f / 7.0f, 1.0f / 41.0f}};
}

#define REDRAW_RGB_SHAPE_SCALE 2.0f

static inline vec3s redraw_rgb_col(const snake* o, int j) {
  const rgb_seg* sg = &o->rgb_data[j % o->rgb_len];
  return (vec3s){{sg->r / 255.0f, sg->g / 255.0f, sg->b / 255.0f}};
}

static inline void redraw_push_rgb_seg(tuser_data* usr, const snake* o, int j,
                                       float fix, float fiy, float lsz,
                                       float alpha, float ang) {
  game_data* gdata = &usr->gdata;
  const rgb_seg* sg = &o->rgb_data[j % o->rgb_len];
  float gsc = gdata->data.gsc;
  if (sg->shape == RGB_SEG_PALETTE) {
    bp_renderer_push(usr->r->bpr,
                     &(bp_instance){{fix - gsc * lsz, fiy - gsc * lsz,
                                     gsc * 2 * lsz, ang},
                                    gdata->cg_uvs[sg->r],
                                    {1, 1, 1, alpha}});
    return;
  }
  vec3s c = redraw_rgb_col(o, j);
  if (usr->r->seg_atlas && sg->shape < RGB_SKIN_SHAPES) {
    float half = gsc * lsz * REDRAW_RGB_SHAPE_SCALE;
    vec4s uv = {{(sg->shape % 3) / 3.0f, (sg->shape / 3) / 2.0f, 1.0f / 3.0f,
                 1.0f / 2.0f}};
    bp_renderer_push(usr->r->bpr,
                     &(bp_instance){{fix - half, fiy - half, 2 * half, ang},
                                    uv,
                                    {c.r, c.g, c.b, alpha},
                                    {0, 3.0f}});
  } else {
    bp_renderer_push(usr->r->bpr,
                     &(bp_instance){{fix - gsc * lsz, fiy - gsc * lsz,
                                     gsc * 2 * lsz, ang},
                                    gdata->cg_uvs[BLANK_UV],
                                    {c.r, c.g, c.b, alpha}});
  }
}

static inline vec3s redraw_boost_color(const game_data* gdata, const snake* o,
                                       int j, bool flat_single) {
  if (o->cusk && o->rgbsk && o->rgb_len > 0) {
    vec3s c = redraw_rgb_col(o, flat_single ? 0 : j);
    float t1 = (c.r + c.g + c.b) / 3.0f;
    if (t1 <= (24.0f / 255.0f)) {
      c.r = c.g = c.b = 90.0f / 255.0f;
    } else {
      float t2 = (120.0f / 255.0f) / t1;
      c.r = fminf(1.0f, c.r * t2);
      c.g = fminf(1.0f, c.g * t2);
      c.b = fminf(1.0f, c.b * t2);
    }
    return c;
  }
  if (o->cusk && o->cusk_len > 0) {
    int cg_id = o->cusk_data[flat_single ? 0 : (j % o->cusk_len)];
    return gdata->cg_glow_colors[cg_id];
  }
  int default_skin_len = gdata->default_skins[o->cv][0];
  int cg_id = gdata->default_skins[o->cv][1 + (flat_single ? 0 : (j % default_skin_len))];
  return gdata->cg_glow_colors[cg_id];
}

static bool redraw_snake_is_teammate(const snake *o,
                                     const user_settings *usrs) {
  if (!o || !usrs) return false;
  if (vlither_chat_is_snake_player(o->id, usrs->server_address)) return true;
  if (ntl_team_is_snake_teammate(o->ntl_id, usrs->server_address)) return true;
  return ntl_team_leaderboard_status(o->nk, usrs->server_address) > 0;
}

void lerp_minimap_float(float* dst, const uint8_t* src, int mmsz, float alpha) {
  int stride = MAX_MINIMAP_SIZE;

  for (int y = 0; y < mmsz; y++) {
    for (int x = 0; x < mmsz; x++) {
      int i = y * stride + x;
      float target = (float)src[i];
      dst[i] += alpha * (target - dst[i]);
    }
  }
}

void minimap_float_to_u8(const float* src, uint8_t* dst, int mmsz) {
  int stride = MAX_MINIMAP_SIZE;

  for (int y = 0; y < mmsz; y++) {
    for (int x = 0; x < mmsz; x++) {
      int i = y * stride + x;
      float v = src[i];
      dst[i] = (uint8_t)(v + 0.5f);
    }
  }
}

int arp(snake* o, int q, float xx, float yy) {
  if (q < tdarray_length(o->gptz)) {
    int gpo_i = q;
    o->gptz[gpo_i].xx = xx;
    o->gptz[gpo_i].yy = yy;
    return gpo_i;
  } else {
    gpt gpo = {.xx = xx, .yy = yy};
    tdarray_push(&o->gptz, &gpo);
    int gptz_len = tdarray_length(o->gptz);
    return gptz_len - 1;
  }
}

#define SKINLESS_RUN 1024
#define SKINLESS_DENSE 8192
#define SKINLESS_CAP_SEGMENTS 12
static ImVec2 skinless_pts[SKINLESS_DENSE];

static void skinless_push(ImVec2 p, int* m) {
  if (*m > 0) {
    float dx = p.x - skinless_pts[*m - 1].x;
    float dy = p.y - skinless_pts[*m - 1].y;
    if (dx * dx + dy * dy < 0.0001f) return;
  }
  if (*m < SKINLESS_DENSE) skinless_pts[(*m)++] = p;
}

static int skinless_pieces(float len, float step) {
  int k = (int)ceilf(len / step);
  if (k < 1) k = 1;
  if (k > 24) k = 24;
  return k;
}

static int skinless_sample(const ImVec2* pts, int n, float step) {
  int m = 0;
  int i;
  int s;
  int k;
  ImVec2 from = pts[0];
  skinless_push(from, &m);
  for (i = 1; i < n - 1; ++i) {
    ImVec2 c = pts[i];
    ImVec2 to = {(pts[i].x + pts[i + 1].x) * 0.5f,
                 (pts[i].y + pts[i + 1].y) * 0.5f};
    k = skinless_pieces(hypotf(c.x - from.x, c.y - from.y) +
                            hypotf(to.x - c.x, to.y - c.y),
                        step);
    for (s = 1; s <= k; ++s) {
      float t = (float)s / (float)k;
      float u = 1.0f - t;
      ImVec2 q = {u * u * from.x + 2.0f * u * t * c.x + t * t * to.x,
                  u * u * from.y + 2.0f * u * t * c.y + t * t * to.y};
      skinless_push(q, &m);
    }
    from = to;
  }
  if (n >= 2) {
    ImVec2 to = pts[n - 1];
    k = skinless_pieces(hypotf(to.x - from.x, to.y - from.y), step);
    for (s = 1; s <= k; ++s) {
      float t = (float)s / (float)k;
      ImVec2 q = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t};
      skinless_push(q, &m);
    }
  }
  return m;
}

static ImVec2 skinless_unit(float x, float y) {
  float len = sqrtf(x * x + y * y);
  ImVec2 out = {0.0f, 0.0f};
  if (len > 0.000001f) {
    out.x = x / len;
    out.y = y / len;
  }
  return out;
}

static void skinless_cap(ImDrawList* draw, ImVec2 uv, ImVec2 end, ImVec2 nrm,
                         ImVec2 out, float r, ImU32 col, ImU32 clear) {
  const int k = SKINLESS_CAP_SEGMENTS;
  int i;
  ImDrawIdx base;
  ImDrawList_PrimReserve(draw, 9 * k, 1 + 2 * (k + 1));
  base = (ImDrawIdx)draw->_VtxCurrentIdx;
  ImDrawList_PrimWriteVtx(draw, end, uv, col);
  for (i = 0; i <= k; ++i) {
    float a = (float)PI * (float)i / (float)k;
    float dx = nrm.x * cosf(a) + out.x * sinf(a);
    float dy = nrm.y * cosf(a) + out.y * sinf(a);
    ImDrawList_PrimWriteVtx(draw, (ImVec2){end.x + dx * r, end.y + dy * r}, uv,
                            col);
    ImDrawList_PrimWriteVtx(
        draw, (ImVec2){end.x + dx * (r + 1.0f), end.y + dy * (r + 1.0f)}, uv,
        clear);
  }
  for (i = 0; i < k; ++i) {
    ImDrawIdx rim = (ImDrawIdx)(base + 1 + 2 * i);
    ImDrawIdx next = (ImDrawIdx)(rim + 2);
    ImDrawList_PrimWriteIdx(draw, base);
    ImDrawList_PrimWriteIdx(draw, rim);
    ImDrawList_PrimWriteIdx(draw, next);
    ImDrawList_PrimWriteIdx(draw, rim);
    ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(rim + 1));
    ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(next + 1));
    ImDrawList_PrimWriteIdx(draw, rim);
    ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(next + 1));
    ImDrawList_PrimWriteIdx(draw, next);
  }
}

static void draw_skinless_run(ImDrawList* draw, ImVec2* buf, int n, ImU32 col,
                              float width, int cap_start, int cap_end) {
  float r = width * 0.5f;
  ImU32 clear = col & 0x00FFFFFFu;
  ImVec2 uv;
  ImVec2 first_n = {0.0f, 0.0f};
  ImVec2 first_t = {0.0f, 0.0f};
  ImVec2 last_n = {0.0f, 0.0f};
  ImVec2 last_t = {0.0f, 0.0f};
  int m;
  int j;
  ImDrawIdx base;
  if (n < 1 || width <= 0.0f) return;
  if (n == 1) {
    if (cap_start || cap_end) ImDrawList_AddCircleFilled(draw, buf[0], r, col, 24);
    return;
  }
  {
    float length = 0.0f;
    float step;
    for (j = 1; j < n; ++j)
      length += hypotf(buf[j].x - buf[j - 1].x, buf[j].y - buf[j - 1].y);
    step = fmaxf(3.0f, r * 0.35f);
    step = fmaxf(step, length / (float)(SKINLESS_DENSE - 2 * n - 64));
    m = skinless_sample(buf, n, step);
  }
  if (m < 2) {
    if (cap_start || cap_end) ImDrawList_AddCircleFilled(draw, buf[0], r, col, 24);
    return;
  }
  igGetFontTexUvWhitePixel(&uv);

  ImDrawList_PrimReserve(draw, 18 * (m - 1), 4 * m);
  base = (ImDrawIdx)draw->_VtxCurrentIdx;
  for (j = 0; j < m; ++j) {
    ImVec2 p = skinless_pts[j];
    ImVec2 a = j > 0 ? skinless_unit(p.x - skinless_pts[j - 1].x,
                                     p.y - skinless_pts[j - 1].y)
                     : skinless_unit(skinless_pts[1].x - p.x,
                                     skinless_pts[1].y - p.y);
    ImVec2 b = j < m - 1 ? skinless_unit(skinless_pts[j + 1].x - p.x,
                                         skinless_pts[j + 1].y - p.y)
                         : a;
    ImVec2 t = skinless_unit(a.x + b.x, a.y + b.y);
    ImVec2 nrm;
    float off_l = r;
    float off_r = r;
    float fade_l = 1.0f;
    float fade_r = 1.0f;
    if (t.x == 0.0f && t.y == 0.0f) t = b;
    nrm = (ImVec2){-t.y, t.x};
    if (j > 0 && j < m - 1) {
      float cross = a.x * b.y - a.y * b.x;
      float dot = a.x * b.x + a.y * b.y;
      float turn = fabsf(atan2f(cross, dot));
      if (turn > 0.0001f) {
        float la = hypotf(p.x - skinless_pts[j - 1].x, p.y - skinless_pts[j - 1].y);
        float lb = hypotf(skinless_pts[j + 1].x - p.x, skinless_pts[j + 1].y - p.y);
        float bend = 0.5f * (la + lb) / turn;
        if (bend < r) {
          if (cross > 0.0f) {
            off_l = bend;
            fade_l = 0.0f;
          } else {
            off_r = bend;
            fade_r = 0.0f;
          }
        }
      }
    }
    if (j == 0) {
      first_n = nrm;
      first_t = t;
    }
    if (j == m - 1) {
      last_n = nrm;
      last_t = t;
    }
    ImDrawList_PrimWriteVtx(draw, (ImVec2){p.x + nrm.x * (off_l + fade_l),
                                           p.y + nrm.y * (off_l + fade_l)},
                            uv, clear);
    ImDrawList_PrimWriteVtx(draw, (ImVec2){p.x + nrm.x * off_l, p.y + nrm.y * off_l},
                            uv, col);
    ImDrawList_PrimWriteVtx(draw, (ImVec2){p.x - nrm.x * off_r, p.y - nrm.y * off_r},
                            uv, col);
    ImDrawList_PrimWriteVtx(draw, (ImVec2){p.x - nrm.x * (off_r + fade_r),
                                           p.y - nrm.y * (off_r + fade_r)},
                            uv, clear);
  }
  for (j = 0; j < m - 1; ++j) {
    ImDrawIdx s = (ImDrawIdx)(base + 4 * j);
    ImDrawIdx e = (ImDrawIdx)(s + 4);
    int q;
    for (q = 0; q < 3; ++q) {
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(s + q));
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(s + q + 1));
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(e + q + 1));
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(s + q));
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(e + q + 1));
      ImDrawList_PrimWriteIdx(draw, (ImDrawIdx)(e + q));
    }
  }
  if (cap_start)
    skinless_cap(draw, uv, skinless_pts[0], first_n,
                 (ImVec2){-first_t.x, -first_t.y}, r, col, clear);
  if (cap_end)
    skinless_cap(draw, uv, skinless_pts[m - 1], last_n, last_t, r, col, clear);
}

static void vl_skinless_strip(game_data* gdata, int bp, float cx, float cy,
                              float lsz, float red, float green, float blue,
                              float alpha, bool boosting, bool glow) {
  ImDrawList* draw = igGetWindowDrawList();
  ImVec2 buf[SKINLESS_RUN];
  int n = 0;
  int i;
  int continued = 0;
  float width = 2.0f * lsz * gdata->data.gsc;
  ImU32 main_col = igColorConvertFloat4ToU32(
      (ImVec4){red, green, blue, 0.8f * alpha});
  ImU32 glow_col = igColorConvertFloat4ToU32(
      (ImVec4){red, green, blue, 0.22f * alpha});
  for (i = 0; i <= bp; ++i) {
    int live = i < bp && gdata->data.pbu[i] >= 1;
    if (live && n < SKINLESS_RUN) {
      buf[n].x = cx + (gdata->data.pbx[i] - gdata->data.view_xx) * gdata->data.gsc;
      buf[n].y = cy + (gdata->data.pby[i] - gdata->data.view_yy) * gdata->data.gsc;
      n += 1;
      if (n < SKINLESS_RUN) continue;
    }
    if (n >= 1) {
      int cap_start = !continued;
      int cap_end = !live;
      if (boosting && glow)
        draw_skinless_run(draw, buf, n, glow_col, width * 1.08f, cap_start,
                          cap_end);
      draw_skinless_run(draw, buf, n, main_col, width, cap_start, cap_end);
    }
    if (live) {
      buf[0] = buf[n > 0 ? n - 1 : 0];
      n = 1;
      continued = 1;
    } else {
      n = 0;
      continued = 0;
    }
  }
}

static void vl_skinless_center_line(game_data* gdata, int bp, float cx,
                                    float cy, float shade, float alpha,
                                    float thickness) {
  ImDrawList* draw = igGetWindowDrawList();
  ImVec2 buf[SKINLESS_RUN];
  ImU32 col = igColorConvertFloat4ToU32((ImVec4){shade, shade, shade, alpha});
  int n = 0;
  int i;
  for (i = 0; i < bp; ++i) {
    buf[n].x = cx + (gdata->data.pbx[i] - gdata->data.view_xx) * gdata->data.gsc;
    buf[n].y = cy + (gdata->data.pby[i] - gdata->data.view_yy) * gdata->data.gsc;
    n += 1;
    if (n == SKINLESS_RUN || i == bp - 1) {
      if (n >= 2)
        ImDrawList_AddPolyline(draw, buf, n, col, ImDrawFlags_None, thickness);
      buf[0] = buf[n - 1];
      n = 1;
    }
  }
}

static void format_compact_score(int score, char* out, size_t cap) {
  if (score < 0) score = 0;
  if (score < 1000) {
    snprintf(out, cap, "%d", score);
    return;
  }
  static const char* const suffixes[] = {"k", "M", "B"};
  double val = (double)score / 1000.0;
  int idx = 0;
  while (val >= 999.95 && idx < 2) {
    val /= 1000.0;
    ++idx;
  }
  double rounded = floor(val * 10.0 + 0.5) / 10.0;
  int whole = (int)rounded;
  if (fabs(rounded - (double)whole) < 0.05) {
    snprintf(out, cap, "%d%s", whole, suffixes[idx]);
  } else {
    snprintf(out, cap, "%.1f%s", rounded, suffixes[idx]);
  }
}

void redraw(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;

  float lvx = gdata->data.view_xx;
  float lvy = gdata->data.view_xx;

  float mww2 = ctx->size[0] / 2.0f;
  float mhh2 = ctx->size[1] / 2.0f;

  float mwwp50 = ctx->size[0] + 50;
  float mhhp50 = ctx->size[1] + 50;

  int mode_index = usrs->hotkeys[HOTKEY_ASSIST].active ? 1 : 0;
  gameplay_mode* mode = usrs->modes + mode_index;
  bool shadow_thin = usrs->performance_mode;
  bool render_shadows = mode->show_shadows || usrs->performance_mode;
  float shadow_k = usrs->snake_shadow_strength[mode_index];
  if (usrs->performance_mode && shadow_k < 0.6f) shadow_k = 0.6f;
  bool web_high_gfx = usrs->mode_graphics_preset[mode_index] == 4 &&
                      !usrs->performance_mode &&
                      !usrs->ultra_low_graphics;
  bool render_food_glow = (usrs->food_glow[mode_index] || web_high_gfx) &&
                          !usrs->performance_mode &&
                          !usrs->ultra_low_graphics;

  if (!gdata->data.dead) {
    if (gdata->data.fvtg > 0) {
      gdata->data.fvtg--;
      gdata->data.fvx = gdata->data.fvxs[gdata->data.fvpos];
      gdata->data.fvy = gdata->data.fvys[gdata->data.fvpos];
      gdata->data.fvxs[gdata->data.fvpos] = 0;
      gdata->data.fvys[gdata->data.fvpos] = 0;
      gdata->data.fvpos++;
      if (gdata->data.fvpos >= GD_VFC) gdata->data.fvpos = 0;
    }

    if (gdata->data.follow_view) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      snake* me = gdata->data.snakes + (snakes_len - 1);
      gdata->data.view_xx = me->xx + me->fx + gdata->data.fvx;
      gdata->data.view_yy = me->yy + me->fy + gdata->data.fvy;
      if (user_look_ahead(usrs)) {
        gdata->data.view_xx += gdata->data.look_ahead_sx / gdata->data.gsc;
        gdata->data.view_yy += gdata->data.look_ahead_sy / gdata->data.gsc;
      }
    }

    gdata->data.bpx1 = gdata->data.view_xx - (mww2 / gdata->data.gsc + 84);
    gdata->data.bpy1 = gdata->data.view_yy - (mhh2 / gdata->data.gsc + 84);
    gdata->data.bpx2 = gdata->data.view_xx + (mww2 / gdata->data.gsc + 84);
    gdata->data.bpy2 = gdata->data.view_yy + (mhh2 / gdata->data.gsc + 84);
    gdata->data.fpx1 = gdata->data.view_xx - (mww2 / gdata->data.gsc + 24);
    gdata->data.fpy1 = gdata->data.view_yy - (mhh2 / gdata->data.gsc + 24);
    gdata->data.fpx2 = gdata->data.view_xx + (mww2 / gdata->data.gsc + 24);
    gdata->data.fpy2 = gdata->data.view_yy + (mhh2 / gdata->data.gsc + 24);
  }

  int foods_len = tdarray_length(gdata->data.foods);
  int preys_len = tdarray_length(gdata->data.preys);
  bool clean_lines = user_clean_lines(usrs);
  bool clean_text = user_clean_text(usrs);
  bool hide_text = clean_text && live_feed_has_text();
  bool clean_dots = (clean_lines || hide_text) && live_feed_active();
  if (mode->uniform_food_color) {
    for (int i = foods_len - 1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;

      if (usrs->hotkeys[HOTKEY_BIG_FOOD].active && fo->sz < 10) continue;
      if (clean_dots) {
        int dk = live_feed_dot_kind(fo->xx, fo->yy);
        if ((dk == LIVE_DOT_SHAPE && clean_lines) ||
            (dk == LIVE_DOT_TEXT && hide_text))
          continue;
      }

      if (fo->rx >= gdata->data.fpx1 && fo->ry >= gdata->data.fpy1 &&
          fo->rx <= gdata->data.fpx2 && fo->ry <= gdata->data.fpy2) {
        float origin_scale = fo->origin == FOOD_ORIGIN_DEATH
                                  ? usrs->death_food_scale[mode_index]
                              : fo->origin == FOOD_ORIGIN_BOOST
                                  ? usrs->boost_food_scale[mode_index]
                                  : usrs->normal_food_scale[mode_index];
        float d = gdata->fsz[fo->cv2] * gdata->data.gsc * fo->rad *
                  mode->food_scale * origin_scale;
        vec3s c = {mode->food_color[0], mode->food_color[1],
                   mode->food_color[2]};

        float fx =
            mww2 + gdata->data.gsc * (fo->rx - gdata->data.view_xx) - d * 0.5;
        float fy =
            mhh2 + gdata->data.gsc * (fo->ry - gdata->data.view_yy) - d * 0.5;

        if (render_food_glow) {
          float gd = d * 1.85f;
          fd_renderer_push(usr->r->fdr,
                           &(fd_instance){{fx - (gd - d) * 0.5f,
                                           fy - (gd - d) * 0.5f, gd},
                                          (vec4s){c.r, c.g, c.b,
                                                  fo->fr * 0.20f},
                                          1.0f});
        }
        fd_renderer_push(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, fo->fr},
                                        (web_high_gfx || mode->food_flicker)
                                            ? (.5f + .5f * cosf(fo->gfr / 13.0f))
                                            : 0.0f});
      }
    }
  } else {
    for (int i = foods_len - 1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;

      if (usrs->hotkeys[HOTKEY_BIG_FOOD].active && fo->sz < 10) continue;
      if (clean_dots) {
        int dk = live_feed_dot_kind(fo->xx, fo->yy);
        if ((dk == LIVE_DOT_SHAPE && clean_lines) ||
            (dk == LIVE_DOT_TEXT && hide_text))
          continue;
      }

      if (fo->rx >= gdata->data.fpx1 && fo->ry >= gdata->data.fpy1 &&
          fo->rx <= gdata->data.fpx2 && fo->ry <= gdata->data.fpy2) {
        float origin_scale = fo->origin == FOOD_ORIGIN_DEATH
                                  ? usrs->death_food_scale[mode_index]
                              : fo->origin == FOOD_ORIGIN_BOOST
                                  ? usrs->boost_food_scale[mode_index]
                                  : usrs->normal_food_scale[mode_index];
        float d = gdata->fsz[fo->cv2] * gdata->data.gsc * fo->rad *
                  mode->food_scale * origin_scale;
        vec3s c = gdata->cg_colors[fo->cv];

        float fx =
            mww2 + gdata->data.gsc * (fo->rx - gdata->data.view_xx) - d * 0.5;
        float fy =
            mhh2 + gdata->data.gsc * (fo->ry - gdata->data.view_yy) - d * 0.5;

        if (render_food_glow) {
          float gd = d * 1.85f;
          fd_renderer_push(usr->r->fdr,
                           &(fd_instance){{fx - (gd - d) * 0.5f,
                                           fy - (gd - d) * 0.5f, gd},
                                          (vec4s){c.r, c.g, c.b,
                                                  fo->fr * 0.20f},
                                          1.0f});
        }
        fd_renderer_push(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, fo->fr},
                                        (web_high_gfx || mode->food_flicker)
                                            ? (.5f + .5f * cosf(fo->gfr / 13.0f))
                                            : 0.0f});
      }
    }
  }

  for (int i = preys_len - 1; i >= 0; i--) {
    prey* pr = gdata->data.preys + i;
    float tx = pr->xx + pr->fx;
    float ty = pr->yy + pr->fy;
    float px = mww2 + gdata->data.gsc * (tx - gdata->data.view_xx);
    float py = mhh2 + gdata->data.gsc * (ty - gdata->data.view_yy);
    if (px >= -50 && py >= -50 && px <= mwwp50 && py <= mhhp50) {
      if (pr->eaten) {
        snake* o = get_snake(gdata, pr->ebid);
        float k = powf(pr->eaten_fr, 2);
        tx += (o->xx + o->fx + cosf(o->ang + o->fa) * (43 - k * 24) * (1 - k) -
               tx) *
              k;
        ty += (o->yy + o->fy + sinf(o->ang + o->fa) * (43 - k * 24) * (1 - k) -
               ty) *
              k;
        px = mww2 + gdata->data.gsc * (tx - gdata->data.view_xx);
        py = mhh2 + gdata->data.gsc * (ty - gdata->data.view_yy);
      }

      float d = gdata->psz[pr->cv2] * gdata->data.gsc * pr->rad;
      vec3s c = gdata->cg_colors[pr->cv];
      float fx = px - d * 0.5f;
      float fy = py - d * 0.5f;

      fd_renderer_push_p(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, pr->fr * 0.75f},
                                        .5 + .5 * cosf(pr->gfr / 13)});
    }
  }

  int snakes_len = tdarray_length(gdata->data.snakes);
  if (clean_dots) {
    int my_id = (!gdata->data.dead && snakes_len > 0)
                    ? gdata->data.snakes[snakes_len - 1].id
                    : -1;
    live_feed_draw(env, gdata->data.view_xx, gdata->data.view_yy,
                   gdata->data.gsc, mww2, mhh2, my_id, clean_lines,
                   hide_text);
  }
  for (int i = snakes_len - 1; i >= 0; i--) {
    snake* o = gdata->data.snakes + i;
    int iiv = false;

    int pts_len = tdarray_length(o->pts);
    for (int j = pts_len - 1; j >= 0; j--) {
      body_part* po = o->pts + j;
      float px = po->xx + po->fx;
      float py = po->yy + po->fy;

      if (px >= gdata->data.bpx1 && py >= gdata->data.bpy1 &&
          px <= gdata->data.bpx2 && py <= gdata->data.bpy2) {
        iiv = true;
        break;
      }
    }
    if (o->iiv != iiv) {
      o->iiv = iiv;
      if (iiv) o->ehang = o->wehang = o->ang;
    }
  }

  igPushFont(
      usr->imgui_data.mono_font[usrs->snake_names_font_size],
      usr->imgui_data.mono_font[usrs->snake_names_font_size]->LegacySize);
  for (int i = snakes_len - 1; i >= 0; i--) {
    snake* o = gdata->data.snakes + i;
    int sct = o->sct + o->rsc;

    if (o->iiv) {
      float hx = o->xx + o->fx;
      float hy = o->yy + o->fy;
      float px = hx;
      float py = hy;
      float a = o->alive_amt * (1 - o->dead_amt);

      if (usrs->hotkeys[HOTKEY_SHOW_NAMES].active) {
        int score = (int)floorf((gdata->data.fpsls[sct] +
                                 o->fam / gdata->data.fmlts[sct] - 1) *
                                    15 -
                                5) /
                    1;
        score = GLM_MAX(score, 0);
        /* Buffers are sized for the longest possible text, and snprintf is
           used so a huge score (1M+) can never overflow them. */
        char nk_label_buff[MAX_NICKNAME_LEN + 1 + 24] = {0};
        char score_rep_str[24] = {0};
        const bool nicks_plus = usrs->mode_nicks_plus[mode_index];
        char compact_score[16];
        format_compact_score(score, compact_score, sizeof compact_score);
        snprintf(score_rep_str, sizeof score_rep_str,
                 nicks_plus ? " @%s" : " %s", compact_score);
        snprintf(nk_label_buff, sizeof nk_label_buff, "%s%s", o->nk,
                 score_rep_str);

        if (o->id != gdata->data.snake_id || usrs->show_own_nickname_ingame) {
          float ntx = o->xx + o->fx;
          float nty = o->yy + o->fy;

          bool vlither_teammate =
              vlither_chat_is_snake_player(o->id, usrs->server_address);
          bool ntl_teammate = !vlither_teammate &&
              ntl_team_is_snake_teammate(o->ntl_id, usrs->server_address);
          int team_status = ntl_team_leaderboard_status(
              o->nk, usrs->server_address);
          bool sos_teammate = team_status == 3;
          if (team_status == 2) vlither_teammate = true;
          if (team_status == 1) ntl_teammate = true;
          bool team_teammate = vlither_teammate || ntl_teammate || sos_teammate;
          if (team_teammate)
            igPushFont(usr->imgui_data.mono_font_bold[FONT_SIZE_LARGE],
                       usr->imgui_data.mono_font_bold[FONT_SIZE_LARGE]->LegacySize);

          ImVec2 tsize;
          ImVec2 nsize;
          igCalcTextSize(&nsize, o->nk, NULL, false, -1);
          igCalcTextSize(&tsize, nk_label_buff, NULL, false, -1);

          ntx = mww2 + (ntx - gdata->data.view_xx) * gdata->data.gsc;
          nty = mhh2 + (nty - gdata->data.view_yy) * gdata->data.gsc;

          vec3s* scolor =
              gdata->cg_colors +
              (o->cusk ? o->cusk_data[0] : gdata->default_skins[o->cv][1]);

          vec3 ncolor;
          glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, mode->player_names_outline ? 0.7f : 0.6f, ncolor);
          vec3 lcolor;
          glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, mode->player_names_outline ? 0.8f : 0.7f, lcolor);

          if (sos_teammate) {
            ncolor[0] = 1.00f;
            ncolor[1] = 0.08f;
            ncolor[2] = 0.10f;
          } else if (vlither_teammate) {
            ncolor[0] = 1.00f;
            ncolor[1] = 0.82f;
            ncolor[2] = 0.10f;
          } else if (ntl_teammate) {
            ncolor[0] = 0.20f;
            ncolor[1] = 1.00f;
            ncolor[2] = 0.35f;
          }

          ntx = ntx - (usrs->snake_scores ? tsize.x : nsize.x) * 0.5f;
          if (usrs->mode_names_on_top[mode_index])
            nty = nty - tsize.y - 19 - 8 * o->sc * gdata->data.gsc;
          else
            nty = nty + 32 + 11 * o->sc * gdata->data.gsc;

          bool strong_name_outline = mode->player_names_outline || team_teammate;
          int name_outline_radius = team_teammate && !usrs->performance_mode
                                        ? 2 : 1;
          if (strong_name_outline) {
            for (int x = -name_outline_radius; x <= name_outline_radius; x++) {
              for (int y = -name_outline_radius; y <= name_outline_radius; y++) {
                if (x == 0 && y == 0) continue;
                ImDrawList_AddText_Vec2(
                    igGetWindowDrawList(), (ImVec2){ntx + x, nty + y},
                    igColorConvertFloat4ToU32((ImVec4){0, 0, 0, a}), o->nk,
                    NULL);
              }
            }

            if (usrs->snake_scores) {
              for (int x = -name_outline_radius; x <= name_outline_radius; x++) {
                for (int y = -name_outline_radius; y <= name_outline_radius; y++) {
                  ImDrawList_AddText_Vec2(
                      igGetWindowDrawList(),
                      (ImVec2){ntx + nsize.x + x, nty + y},
                      igColorConvertFloat4ToU32((ImVec4){0, 0, 0, a}),
                      score_rep_str, NULL);
                }
              }
            }
          }

          ImDrawList_AddText_Vec2(
              igGetWindowDrawList(), (ImVec2){ntx, nty},
              igColorConvertFloat4ToU32(
                  (ImVec4){ncolor[0], ncolor[1], ncolor[2],
                           team_teammate ? a : (mode->player_names_outline ? a : 0.5f * a)}),
              o->nk, NULL);

          if (usrs->snake_scores) {
            if (!team_teammate)
              igPushFont(
                  usr->imgui_data.mono_font_bold[usrs->snake_names_font_size],
                  usr->imgui_data.mono_font_bold[usrs->snake_names_font_size]
                      ->LegacySize);
            ImDrawList_AddText_Vec2(
                igGetWindowDrawList(), (ImVec2){ntx + nsize.x, nty},
                igColorConvertFloat4ToU32(
                    (ImVec4){lcolor[0], lcolor[1], lcolor[2],
                             strong_name_outline ? a : 0.7f * a}),
                score_rep_str, NULL);
            if (!team_teammate) igPopFont();
          }
          if (team_teammate) igPopFont();
        }
      }

      if (sct >= 2) {
        float fang = o->ehang;
        float ssc = o->sc;
        float lsz = 29 * ssc;
        float rl = o->cfl;
        int pts_len = tdarray_length(o->pts);
        int po_i = pts_len - 1;

        lsz *= .5;
        float ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0, ax1 = 0, ay1 = 0, ax2 = 0,
              ay2 = 0, cx2 = 0, cy2 = 0, pax1 = 0, pay1 = 0;
        int bp = 0;
        px = hx;
        py = hy;
        ax2 = px;
        ay2 = py;
        float ax = px;
        float ay = py;
        bp = 0;
        float px2 = 0, py2 = 0;
        float px3 = 0, py3 = 0;
        int po2_i = 0, po3_i = 0;
        int lpo_i = 0;
        float d = 0, d2 = 0;
        float dx = 0, dy = 0;
        float d3 = 0;
        float tx = 0, ty = 0;
        float ox = 0, oy = 0;
        float rx = 0, ry = 0;
        tx = 0;
        ty = 0;
        float j = 0, k = 0, l = 0, m = 0;
        float j2 = 0;
        float k2 = 0;
        float irl = 0;
        float wk = 0;
        float wwk = 0;
        float nkr = 0;
        float msl = o->msl;
        bool is_local_snake = o->id == gdata->data.snake_id;
        bool is_team_snake = !is_local_snake &&
                             redraw_snake_is_teammate(o, usrs);
        int snake_render_mode = mode->render_mode;
        if (user_split_rm_enabled(usrs, mode_index)) {
          snake_render_mode = is_local_snake
                                  ? user_split_rm_self(usrs, mode_index)
                                  : user_split_rm_enemy(usrs, mode_index);
        } else if (usrs->mode_high_visibility_skins[mode_index] ||
                   usrs->mode_skinless_peek[mode_index]) {
          if (usrs->mode_skinless_peek[mode_index] &&
              g_ntl_skin_peek_active)
            snake_render_mode = 0;
          else if ((is_local_snake && usrs->mode_own_true_skin[mode_index]) ||
                   (is_team_snake && usrs->mode_team_true_skin[mode_index]))
            snake_render_mode = 0;
          else
            snake_render_mode = 1;
        }
        float eff_qsm = mode->qsm;
        if ((snake_render_mode == 1 || snake_render_mode == 2 ||
             (web_high_gfx && snake_render_mode == 0)) &&
            eff_qsm > 1.0f)
          eff_qsm = 1.0f;
        bool orb_tex_ok = usr->r && usr->r->orb_atlas;

        bool low_graphics = usrs->performance_mode ||
                            usrs->ultra_low_graphics ||
                            usrs->mode_graphics_preset[mode_index] == 1 ||
                            usrs->mode_graphics_preset[mode_index] == 2 ||
                            snake_render_mode != 0;
        int dfs_idx = (1 - o->cusk) * (1 + (o->cv % NUM_DEFAULT_SKINS));
        default_skin_data* dfs = gdata->dfs + dfs_idx;
        bool use_special = !low_graphics && !o->cusk;
        bool drez = use_special && dfs->drez;
        float swell = use_special ? dfs->swell : 0.0f;

        float mct = 6 / (eff_qsm * o->sep / 6.0f);
        if (drez) mct *= 2.0f;

        float omct = mct;
        float rmct = 1 / mct;
        float sep = msl / mct;
        int ll = 0;
        po_i = pts_len - 1;
        px = o->pts[po_i].xx + o->pts[po_i].fx;
        py = o->pts[po_i].yy + o->pts[po_i].fy;
        d = sqrtf(powf(hx - px, 2) + powf(hy - py, 2));
        dx = (hx - px) / d;
        dy = (hy - py) / d;
        nkr = d / msl;
        int gpt_i, lgpt_i;
        int gpt2_i, lgpt2_i;
        int gpo_i;
        int q = 0;
        po3_i = pts_len - 2;
        po2_i = pts_len - 1;
        px = hx;
        py = hy;
        px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
        py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;

        if (po3_i >= 0) {
          px3 = o->pts[po3_i].xx + o->pts[po3_i].fx;
          py3 = o->pts[po3_i].yy + o->pts[po3_i].fy;
        }
        if (d > msl) {
          px = px2 + dx * msl;
          py = py2 + dy * msl;
        }
        ax1 = px + (px2 - px) * .5;
        ay1 = py + (py2 - py) * .5;
        if (nkr < 1) {
          ax1 += (px - ax1) * (1 - nkr);
          ay1 += (py - ay1) * (1 - nkr);
        }
        ax2 = px3 + (px2 - px3) * .5;
        ay2 = py3 + (py2 - py3) * .5;
        d2 = sqrtf(powf(hx - ax1, 2) + powf(hy - ay1, 2));
        k = sep;
        m = 1;
        gpt_i = arp(o, q, hx, hy);
        q++;
        o->gptz[gpt_i].d = 0;
        lgpt_i = gpt_i;
        wk++;
        while (k < d2) {
          tx = hx - m * dx * sep;
          ty = hy - m * dy * sep;
          gpt_i = arp(o, q, tx, ty);
          q++;
          d = sep;
          o->gptz[gpt_i].d = d;
          lgpt_i = gpt_i;
          wk++;
          if (ll == 1) {
            ll = 2;
            break;
          }
          rl -= rmct;
          if (rl <= 0) {
            ll = 1;
            m += (rmct + rl) / rmct;
            k += sep * (rmct + rl) / rmct;
          } else {
            m++;
            k += sep;
          }
        }
        irl = (k - d2) / msl;
        if (ll <= 1) {
          if (rl >= -1E-4 && rl <= 0) rl = 0;
          if (rl >= 0 || ll == 1) {
            if (nkr < 1) {
              px2 += (ax2 - px2) * .5 * (1 - nkr);
              py2 += (ay2 - py2) * .5 * (1 - nkr);
            }
            m = .5 + nkr - d2 / msl;
            while (irl >= 0 && irl < m) {
              k = irl / m;
              ix1 = ax1 + (px2 - ax1) * k;
              iy1 = ay1 + (py2 - ay1) * k;
              ix2 = px2 + (ax2 - px2) * k;
              iy2 = py2 + (ay2 - py2) * k;
              rx = ix1 + (ix2 - ix1) * k;
              ry = iy1 + (iy2 - iy1) * k;
              gpt_i = arp(o, q, rx, ry);
              q++;
              d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                        powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
              o->gptz[gpt_i].d = d;
              lgpt_i = gpt_i;
              wk++;
              if (ll == 1) {
                ll = 2;
                break;
              }
              rl -= rmct;
              if (rl <= 0) {
                ll = 1;
                irl += rmct + rl;
                rl = 0;
              } else
                irl += rmct;
            }
            irl -= m;
          }
          if (rl >= -1E-4 && rl <= 0) rl = 0;
        }
        int lj = tdarray_length(o->pts);
        pts_len = tdarray_length(o->pts);
        bool wsirl = false;
        if (ll <= 1) {
          wsirl = false;
          if (rl >= 0 || ll == 1) {
            float rmr = 0;
            po_i = lj - 1;
            for (j = pts_len - 1; j >= 2; j--) {
              lj = j;
              lpo_i = po_i;
              po3_i = (int)(j - 2);
              po2_i = (int)(j - 1);
              po_i = (int)j;
              px = o->pts[po_i].xx + o->pts[po_i].fx;
              py = o->pts[po_i].yy + o->pts[po_i].fy;
              px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
              py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;
              px3 = o->pts[po3_i].xx + o->pts[po3_i].fx;
              py3 = o->pts[po3_i].yy + o->pts[po3_i].fy;
              ax1 = px + (px2 - px) * .5;
              ay1 = py + (py2 - py) * .5;
              ax2 = px2 + (px3 - px2) * .5;
              ay2 = py2 + (py3 - py2) * .5;
              m = o->pts[po_i].ltn + o->pts[po_i].fltn;
              wwk = omct * 2 + 2;
              if (o->pts[po_i].smu != o->pts[lpo_i].smu ||
                  o->pts[po_i].fsmu != o->pts[lpo_i].fsmu) {
                irl *= (o->pts[lpo_i].smu + o->pts[lpo_i].fsmu) /
                       (o->pts[po_i].smu + o->pts[po_i].fsmu);
                mct = omct * (o->pts[po_i].smu + o->pts[po_i].fsmu);
                rmct = 1 / mct;
                sep = msl / mct;
              }
              rl -= rmr * rmct;
              while (irl < m) {
                k = irl / m;
                ix1 = ax1 + (px2 - ax1) * k;
                iy1 = ay1 + (py2 - ay1) * k;
                ix2 = px2 + (ax2 - px2) * k;
                iy2 = py2 + (ay2 - py2) * k;
                rx = ix1 + (ix2 - ix1) * k;
                ry = iy1 + (iy2 - iy1) * k;
                gpt_i = arp(o, q, rx, ry);
                q++;
                if (wk <= wwk) {
                  d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                            powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
                  o->gptz[gpt_i].d = d;
                  lgpt_i = gpt_i;
                  wk++;
                }
                if (ll == 1) {
                  ll = 2;
                  j = -9999;
                  break;
                }
                rl -= rmct;
                if (rl <= 0) {
                  ll = 1;
                  irl += rmct + rl;
                } else
                  irl += rmct;
              }
              irl -= m;
              rmr = irl / rmct;
              rl += irl;
              wsirl = true;
            }
          }
          if (wsirl) rl -= irl;
        }
        if (ll <= 1) {
          if (rl >= -1E-4 && rl <= 0) rl = 0;
          if (rl >= 0 || ll == 1) {
            po_i = (int)(lj - 1);
            po2_i = (int)(lj - 2);
            if (po_i >= 0) {
              px = o->pts[po_i].xx + o->pts[po_i].fx;
              py = o->pts[po_i].yy + o->pts[po_i].fy;
            }
            px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
            py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;
            while (rl >= 0 || ll == 1) {
              rx = px2 - (px - px2) * (irl - .5);
              ry = py2 - (py - py2) * (irl - .5);
              gpt_i = arp(o, q, rx, ry);
              q++;
              if (wk <= wwk) {
                d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                          powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
                o->gptz[gpt_i].d = d;
                lgpt_i = gpt_i;
                wk++;
              }
              if (ll == 1) {
                ll = 2;
                j = -9999;
                break;
              }
              rl -= rmct;
              if (rl <= 0) {
                ll = 1;
                irl += rmct + rl;
              } else
                irl += rmct;
              if (rl >= -1E-4 && rl <= 0) rl = 0;
            }
          }
        }
        k = wk - 1;
        int gptz_len = tdarray_length(o->gptz);
        if (k >= gptz_len) k = gptz_len;

        if (k >= 3) {
          d3 = 0;
          for (j = 0; j < k - 1; j++) {
            gpt_i = j;
            d3 += o->gptz[gpt_i].d;
          }
          lgpt_i = 0;
          lgpt2_i = 0;
          m = d3 / (k - 2);
          j = 1;
          j2 = 1;
          float v = m;
          for (j = 0; j < k; j++) {
            o->gptz[(int)j].ox = o->gptz[(int)j].xx;
            o->gptz[(int)j].oy = o->gptz[(int)j].yy;
          }
          for (j = 1; j < k; j++) {
            gpt_i = j;
            while (true) {
              gpt2_i = j2;
              if (v < o->gptz[gpt2_i].d) {
                o->gptz[gpt_i].xx = o->gptz[lgpt2_i].ox +
                                    (o->gptz[gpt2_i].ox - o->gptz[lgpt2_i].ox) *
                                        v / o->gptz[gpt2_i].d;
                o->gptz[gpt_i].yy = o->gptz[lgpt2_i].oy +
                                    (o->gptz[gpt2_i].oy - o->gptz[lgpt2_i].oy) *
                                        v / o->gptz[gpt2_i].d;
                o->gptz[gpt_i].xx +=
                    (o->gptz[gpt_i].ox - o->gptz[gpt_i].xx) * powf(j / k, 2);
                o->gptz[gpt_i].yy +=
                    (o->gptz[gpt_i].oy - o->gptz[gpt_i].yy) * powf(j / k, 2);
                v += m;
                break;
              } else {
                v -= o->gptz[gpt2_i].d;
                lgpt2_i = gpt2_i;
                j2++;
                if (j2 >= k) {
                  j = k + 1;
                  break;
                }
              }
            }
            lgpt_i = gpt_i;
          }
        }

        float lpx = 0, lpy = 0;
        int rezc = 0;
        for (j = 0; j < q; j++) {
          px = o->gptz[(int)j].xx;
          py = o->gptz[(int)j].yy;
          gdata->data.pbx[bp] = px;
          gdata->data.pby[bp] = py;
          gdata->data.pba[bp] = 0;
          gdata->data.pbu[bp] = 0;
          if (drez) {
            rezc--;
            if (rezc <= 0) rezc = 3;
          }

          if (px >= gdata->data.bpx1 && py >= gdata->data.bpy1 &&
              px <= gdata->data.bpx2 && py <= gdata->data.bpy2)
            gdata->data.pbu[bp] = (drez && rezc != 3) ? 1 : 2;

          if (bp >= 1) {
            tx = px - lpx;
            ty = py - lpy;
            gdata->data.pba[bp] = atan2f(ty, tx);
          }
          lpx = px;
          lpy = py;
          bp++;
        }

        if (q >= 2) {
          gdata->data.pba[0] = gdata->data.pba[1];
          o->wehang = gdata->data.pba[1] + PI;
        } else
          o->wehang = o->ang;

        float shsz = gdata->data.gsc * lsz * 1.5f;
        float a_lin = a;
        a *= a;

        float om = 0;
        float mr = 0;
        float skin_alpha = mode->transparent_skin
                               ? usrs->transparent_skin_opacity[mode_index]
                               : 1.0f;
        if (o->id == gdata->data.snake_id && usrs->own_skin_invisible)
          skin_alpha = 0.0f;

        if (snake_render_mode == 0) {
          float shadow_strength =
              0.25f * shadow_k * skin_alpha;

          if (render_shadows) {

            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - shsz, fiy - shsz, 2 * shsz,
                                    gdata->data.pba[(int)j]},
                                   gdata->SHADOW_UV,
                                   {0, 0, 0, shadow_strength * a}});
              }
            }
          }

          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - shsz, fiy - shsz, 2 * shsz,
                                        gdata->data.pba[(int)j]},
                                       gdata->SHADOW_UV,
                                       {0, 0, 0, shadow_strength * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                if (o->rgbsk) {
                  redraw_push_rgb_seg(usr, o, (int)j, fix, fiy, lsz,
                                      a * skin_alpha, gdata->data.pba[(int)j]);
                  continue;
                }
                int cg_id = o->cusk_data[(int)j % o->cusk_len];

                bp_renderer_push(usr->r->bpr,
                                 &(bp_instance){{fix - (gdata->data.gsc * lsz),
                                                 fiy - (gdata->data.gsc * lsz),
                                                 gdata->data.gsc * 2 * lsz,
                                                 gdata->data.pba[(int)j]},
                                                gdata->cg_uvs[cg_id],
                                                {1, 1, 1, a * skin_alpha}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    float k_shsz = (k < 4 && swell > 0.0f)
                                       ? shsz * (1.0f + (4.0f - k) * swell)
                                       : shsz;
                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - k_shsz, fiy - k_shsz, 2 * k_shsz,
                                        gdata->data.pba[(int)j]},
                                       gdata->SHADOW_UV,
                                       {0, 0, 0, shadow_strength * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id =
                    gdata
                        ->default_skins[o->cv][1 + ((int)j % default_skin_len)];
                float se = gdata->worm_effect[(int)j % WORM_EFFECT_LEN];
                float seg_lsz = (j < 4 && swell > 0.0f)
                                    ? lsz * (1.0f + (4.0f - j) * swell)
                                    : lsz;

                bp_renderer_push(usr->r->bpr,
                                 &(bp_instance){{fix - (gdata->data.gsc * seg_lsz),
                                                 fiy - (gdata->data.gsc * seg_lsz),
                                                 gdata->data.gsc * 2 * seg_lsz,
                                                 gdata->data.pba[(int)j]},
                                                gdata->cg_uvs[cg_id],
                                                {se, se, se, a * skin_alpha}});
                if (use_special && dfs->fdhc >= 0 && j < dfs->fdl) {
                  float fdam = 1.0f - j / (float)dfs->fdl;
                  float tsz = (1.0f + 0.05f * fdam) * seg_lsz;
                  bp_renderer_push(
                      usr->r->bpr,
                      &(bp_instance){{fix - (gdata->data.gsc * tsz),
                                      fiy - (gdata->data.gsc * tsz),
                                      gdata->data.gsc * 2 * tsz,
                                      gdata->data.pba[(int)j]},
                                     gdata->cg_uvs[dfs->fdhc],
                                     {1.0f, 1.0f, 1.0f, a * fdam * skin_alpha}});
                }
                if (use_special && dfs->fdtc >= 0 && j > bp - dfs->fdl) {
                  float fdam = 1.0f - (bp - j) / (float)dfs->fdl;
                  float tsz = (1.0f + 0.05f * fdam) * seg_lsz;
                  bp_renderer_push(
                      usr->r->bpr,
                      &(bp_instance){{fix - (gdata->data.gsc * tsz),
                                      fiy - (gdata->data.gsc * tsz),
                                      gdata->data.gsc * 2 * tsz,
                                      gdata->data.pba[(int)j]},
                                     gdata->cg_uvs[dfs->fdtc],
                                     {1.0f, 1.0f, 1.0f, a * fdam * skin_alpha}});
                }
              }
          }
        } else if (snake_render_mode == 1) {
          float skinless_a = skin_alpha;
          if (render_shadows) {

            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                    fiy - (lsz * gdata->data.gsc + 1),
                                    (lsz * gdata->data.gsc + 1) * 2,
                                    gdata->data.pba[(int)j]},
                                   gdata->cg_uvs[BLANK_UV],
                                   {0, 0, 0, a * a * skin_alpha *
                                                  shadow_k}});
              }
            }
          }

          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a * skin_alpha *
                                                      shadow_k}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int cg_id = o->cusk_data[(int)j % o->cusk_len];
                vec3s* cg_col = gdata->cg_colors + cg_id;
                vec3s rgb_col_tmp;
                if (o->rgbsk) {
                  rgb_col_tmp = redraw_rgb_col(o, (int)j);
                  cg_col = &rgb_col_tmp;
                }

                if (orb_tex_ok) {
                  bp_renderer_push(
                      usr->r->bpr,
                      &(bp_instance){
                          .circle = {fix - (gdata->data.gsc * lsz),
                                     fiy - (gdata->data.gsc * lsz),
                                     gdata->data.gsc * 2 * lsz,
                                     gdata->data.pba[(int)j]},
                          .uv_rect = redraw_orb_cell_uv(cg_id, (int)j),
                          .color = {1, 1, 1, a * skinless_a},
                          .shape = {0, 2}});
                } else
                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){
                        {fix - (gdata->data.gsc * lsz),
                         fiy - (gdata->data.gsc * lsz),
                         gdata->data.gsc * 2 * lsz, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a * skinless_a}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a * skin_alpha *
                                                      shadow_k}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id =
                    gdata
                        ->default_skins[o->cv][1 + ((int)j % default_skin_len)];
                vec3s* cg_col = gdata->cg_colors + cg_id;

                if (orb_tex_ok) {
                  bp_renderer_push(
                      usr->r->bpr,
                      &(bp_instance){
                          .circle = {fix - (gdata->data.gsc * lsz),
                                     fiy - (gdata->data.gsc * lsz),
                                     gdata->data.gsc * 2 * lsz,
                                     gdata->data.pba[(int)j]},
                          .uv_rect = redraw_orb_cell_uv(cg_id, (int)j),
                          .color = {1, 1, 1, a * skinless_a},
                          .shape = {0, 2}});
                } else
                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){
                        {fix - (gdata->data.gsc * lsz),
                         fiy - (gdata->data.gsc * lsz),
                         gdata->data.gsc * 2 * lsz, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a * skinless_a}});
              }
          }
        } else if (snake_render_mode == 2) {
          float skinless_a = skin_alpha;
          if (render_shadows) {

            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                    fiy - (lsz * gdata->data.gsc + 1),
                                    (lsz * gdata->data.gsc + 1) * 2,
                                    gdata->data.pba[(int)j]},
                                   gdata->cg_uvs[BLANK_UV],
                                   {0, 0, 0, a * a * skin_alpha *
                                                  shadow_k}});
              }
            }
          }

          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a * skin_alpha *
                                                      shadow_k}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int cg_id = o->cusk_data[0];
                vec3s* cg_col = gdata->cg_colors + cg_id;
                vec3s rgb_col_tmp;
                if (o->rgbsk) {
                  rgb_col_tmp = redraw_rgb_col(o, 0);
                  cg_col = &rgb_col_tmp;
                }

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){
                        {fix - (gdata->data.gsc * lsz),
                         fiy - (gdata->data.gsc * lsz),
                         gdata->data.gsc * 2 * lsz, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a * a * skinless_a}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && render_shadows &&
                    (!shadow_thin || (((int)j) & 1) == 0)) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id = gdata->default_skins[o->cv][1];
                vec3s* cg_col = gdata->cg_colors + cg_id;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){
                        {fix - (gdata->data.gsc * lsz),
                         fiy - (gdata->data.gsc * lsz),
                         gdata->data.gsc * 2 * lsz, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a * skinless_a}});
              }
          }
        } else if (snake_render_mode == 3) {
          int sk_cg = o->cusk && o->cusk_len > 0
                          ? o->cusk_data[0]
                          : gdata->default_skins[o->cv][1];
          vec3s* cg_col = gdata->cg_colors + sk_cg;
          vl_skinless_strip(gdata, (int)bp, mww2, mhh2, lsz, cg_col->r,
                            cg_col->g, cg_col->b,
                            a * skin_alpha *
                                (user_skinless_opacity_pct(usrs, mode_index) /
                                 100.0f),
                            o->tsp > o->fsp, mode->show_boost);
        }

        bool is_local_line = o->id == gdata->data.snake_id;
        bool draw_center_line =
            (is_local_line && mode->center_line) ||
            (!is_local_line && usrs->center_line_others[mode_index]);
        if (draw_center_line && skin_alpha > 0.001f && bp >= 2) {
          int line_cg = o->cusk && o->cusk_len > 0
                            ? o->cusk_data[0]
                            : gdata->default_skins[o->cv][1];
          vec3s line_base = gdata->cg_colors[line_cg];
          float luminance = line_base.r * 0.2126f + line_base.g * 0.7152f +
                            line_base.b * 0.0722f;
          float line_rgb = luminance > 0.82f ? 0.0f : 1.0f;
          const float line_thickness = 2.0f;
          if (snake_render_mode == 3)
            vl_skinless_center_line(gdata, (int)bp, mww2, mhh2, line_rgb, a,
                                    line_thickness);
          else
          for (j = 1; j < bp; j++) {
            float x1 = ((gdata->data.pbx[(int)j - 1] - gdata->data.view_xx) *
                        gdata->data.gsc) +
                       mww2;
            float y1 = ((gdata->data.pby[(int)j - 1] - gdata->data.view_yy) *
                        gdata->data.gsc) +
                       mhh2;
            float x2 = ((gdata->data.pbx[(int)j] - gdata->data.view_xx) *
                        gdata->data.gsc) +
                       mww2;
            float y2 = ((gdata->data.pby[(int)j] - gdata->data.view_yy) *
                        gdata->data.gsc) +
                       mhh2;

            const float line_margin = 8.0f;
            bool p1_visible = x1 >= -line_margin && y1 >= -line_margin &&
                              x1 <= ctx->size[0] + line_margin &&
                              y1 <= ctx->size[1] + line_margin;
            bool p2_visible = x2 >= -line_margin && y2 >= -line_margin &&
                              x2 <= ctx->size[0] + line_margin &&
                              y2 <= ctx->size[1] + line_margin;
            if (!p1_visible && !p2_visible) continue;

            float dx_line = x2 - x1;
            float dy_line = y2 - y1;
            float segment_length = sqrtf(dx_line * dx_line + dy_line * dy_line);
            if (segment_length <= 0.01f) continue;

            float capsule_length = segment_length + line_thickness;
            float center_x = (x1 + x2) * 0.5f;
            float center_y = (y1 + y2) * 0.5f;
            float line_angle = atan2f(dy_line, dx_line);

            bp_renderer_push(
                usr->r->bpr,
                &(bp_instance){
                    {center_x - capsule_length * 0.5f,
                     center_y - line_thickness * 0.5f, capsule_length,
                     line_angle},
                    gdata->cg_uvs[BLANK_UV],
                    {line_rgb, line_rgb, line_rgb,

                     ((snake_render_mode == 3 || mode->transparent_skin)
                          ? 1.0f
                          : 0.85f) * a},
                    {line_thickness, 1}});
          }
        }

        if (mode->death_effect && o->dead) {
          if (snake_render_mode == 3) {
            float falf = (0.5f + 0.5f * fabsf(sinf(5.0f * PI * o->dead_amt))) *
                         sinf(PI * o->dead_amt);
            ImDrawList* dl = igGetWindowDrawList();
            ImVec2 dbuf[SKINLESS_RUN];
            int dn = 0;
            int dcont = 0;
            float dwidth = 2.0f * lsz * gdata->data.gsc;
            ImU32 dcol = igColorConvertFloat4ToU32(
                (ImVec4){1.0f, 0.8f, 0.6f, falf});
            for (int di = 0; di <= bp; ++di) {
              int live = di < bp && gdata->data.pbu[di] >= 1;
              if (live && dn < SKINLESS_RUN) {
                dbuf[dn].x = mww2 + (gdata->data.pbx[di] - gdata->data.view_xx) *
                                        gdata->data.gsc;
                dbuf[dn].y = mhh2 + (gdata->data.pby[di] - gdata->data.view_yy) *
                                        gdata->data.gsc;
                dn += 1;
                if (dn < SKINLESS_RUN) continue;
              }
              if (dn >= 1)
                draw_skinless_run(dl, dbuf, dn, dcol, dwidth, !dcont, !live);
              if (live) {
                dbuf[0] = dbuf[dn > 0 ? dn - 1 : 0];
                dn = 1;
                dcont = 1;
              } else {
                dn = 0;
                dcont = 0;
              }
            }
          } else {
            float falf = (0.15f + 0.15f * fabsf(sinf(5.0f * PI * o->dead_amt))) *
                         sinf(PI * o->dead_amt);
            float dsz = gdata->data.gsc * lsz;
            bool first_d = true;
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] == 2) {
                ox = tx;
                oy = ty;
                tx = gdata->data.pbx[(int)j];
                ty = gdata->data.pby[(int)j];
                if (first_d) {
                  d2 = 1.0f;
                  first_d = false;
                } else {
                  d2 = fabsf(tx - ox) + fabsf(ty - oy);
                  d2 /= 6.0f;
                  if (d2 > 1.0f) d2 = 1.0f;
                }
                float tsz = (j < 4 && swell > 0.0f)
                                ? dsz * (1.0f + (4.0f - j) * swell)
                                : dsz;
                float draw_r = tsz * 1.45f;
                float alpha =
                    2.5f * d2 * falf *
                    (0.6f + 0.4f * cosf(j / 4.0f - 15.0f * o->dead_amt));
                float fix =
                    ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;
                bst_renderer_push(
                    usr->r->bsta,
                    &(bst_instance){{fix - draw_r, fiy - draw_r, draw_r * 2.0f},
                                    {1.0f, 0.6f, 0.4f, alpha}});
              }
          }
        }

        if (mode->show_boost && !usrs->ultra_low_graphics && o->tsp > o->fsp) {
          m = a_lin *
              fmaxf(0.0f, fminf(1.0f, (o->tsp - o->ssp) / (o->msp - o->ssp)));
          om = m * 0.37f;
          mr = powf(m, 0.5f);
          float dj = drez ? 12.0f : 4.0f;
          bool flat_single = (snake_render_mode == 2);

          float glsz = mode->boost_type == 0
                           ? 1.5f * gdata->data.gsc * lsz *
                                 (1.0f + (62.0f / 32.0f - 1.0f) * mr)
                           : (2.0f + mr) * gdata->data.gsc * lsz;
          float strength = mode->boost_type == 0
                               ? mode->boost_strength
                               : (1.0f + mode->boost_strength);
          bool first_b = true;
          for (j = bp - 1; j >= 0; j--)
            if (gdata->data.pbu[(int)j] == 2) {
              ox = tx;
              oy = ty;
              tx = gdata->data.pbx[(int)j];
              ty = gdata->data.pby[(int)j];
              if (first_b) {
                d2 = 1.0f;
                first_b = false;
              } else {
                d2 = fabsf(tx - ox) + fabsf(ty - oy);
                d2 /= 6.0f;
                if (d2 > 1.0f) d2 = 1.0f;
              }
              float tsz = (j < 4 && swell > 0.0f)
                              ? glsz * (1.0f + (4.0f - j) * swell)
                              : glsz;
              float draw_r = tsz * 1.25f;
              float fix = (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
              float fiy = (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;
              float hq_boost = web_high_gfx ? 1.18f : 1.0f;
              float alpha = strength * hq_boost * 2.5f * d2 * a * mr * 0.38f *
                            (0.6f + 0.4f * cosf(j / dj - 1.15f * o->sfr));
              vec3s shc = redraw_boost_color(gdata, o, (int)j, flat_single);
              bst_renderer_push(
                  usr->r->bstb,
                  &(bst_instance){{fix - draw_r, fiy - draw_r, 2.0f * draw_r},
                                  {shc.r, shc.g, shc.b, alpha}});
            }

          if (mode->boost_type == 0) {
            float over_glsz = lsz * 2.0f * gdata->data.gsc;
            bool first_a = true;
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] == 2) {
                ox = tx;
                oy = ty;
                tx = gdata->data.pbx[(int)j];
                ty = gdata->data.pby[(int)j];
                if (first_a) {
                  d2 = 1.0f;
                  first_a = false;
                } else {
                  d2 = fabsf(tx - ox) + fabsf(ty - oy);
                  d2 /= 6.0f;
                  if (d2 > 1.0f) d2 = 1.0f;
                }
                float tsz = (j < 4 && swell > 0.0f)
                                ? over_glsz * (1.0f + (4.0f - j) * swell)
                                : over_glsz;
                float draw_r = tsz * 1.25f;
                float fix = (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                float fiy = (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;
                float hq_boost = web_high_gfx ? 1.18f : 1.0f;
                float alpha = mode->boost_strength * hq_boost * 2.5f * d2 * a *
                              om * (0.5f + 0.5f * cosf(j / dj - o->sfr));
                vec3s shc = redraw_boost_color(gdata, o, (int)j, flat_single);
                bst_renderer_push(
                    usr->r->bsta,
                    &(bst_instance){{fix - draw_r, fiy - draw_r, 2.0f * draw_r},
                                    {shc.r, shc.g, shc.b, alpha}});
              }
          }
        }

        if (use_special) {
          const ss_antenna_def* adef =
              ss_antenna_for_cv(o->cv % NUM_DEFAULT_SKINS);
          if (adef) {
            ss_antenna_frame(env, usr, o, adef, hx, hy, a, mww2, mhh2);
          } else {
            o->antenna_shown = false;
          }
        }

        float ed = (use_special ? dfs->ed : 6.0f) * ssc;
        float esp = (use_special ? dfs->esp : 6.0f) * ssc;
        float er = use_special ? dfs->er : 6.0f;
        float pr = use_special ? dfs->pr : (o->cusk ? 3.5f : dfs->pr);
        float iris_r = er * ssc * gdata->data.gsc;
        float pupil_r = pr * ssc * gdata->data.gsc;
        float ea = mode->death_effect
                       ? o->alive_amt * o->alive_amt * sqrtf(1.0f - o->dead_amt)
                       : a;
        float shx = mww2 + (hx - gdata->data.view_xx) * gdata->data.gsc;
        float shy = mhh2 + (hy - gdata->data.view_yy) * gdata->data.gsc;

        if (use_special && dfs->one_eye) {
          ss_draw_one_eye(usr, shx, shy, fang, ssc, gdata->data.gsc, o->rex,
                          o->rey, ea);
        } else {
          if (use_special && dfs->slg) {
            ss_draw_slg_stalks(env, usr, shx, shy, fang, ssc, gdata->data.gsc, ea);
          }
          if (!(use_special && dfs->eac)) {
            float ex = cosf(fang) * ed + cosf(fang - PI / 2) * (esp + .5);
            float ey = sinf(fang) * ed + sinf(fang - PI / 2) * (esp + .5);

            float eye_x[4], eye_y[4];
            eye_x[0] = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
            eye_y[0] = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

            ex = cosf(fang) * ed + cosf(fang + PI / 2) * (esp + .5);
            ey = sinf(fang) * ed + sinf(fang + PI / 2) * (esp + .5);
            eye_x[1] = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
            eye_y[1] = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

            ex = cosf(fang) * (ed + .5) + o->rex * ssc +
                 cosf(fang - PI / 2) * esp;
            ey = sinf(fang) * (ed + .5) + o->rey * ssc +
                 sinf(fang - PI / 2) * esp;
            eye_x[2] = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
            eye_y[2] = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

            ex = cosf(fang) * (ed + .5) + o->rex * ssc +
                 cosf(fang + PI / 2) * esp;
            ey = sinf(fang) * (ed + .5) + o->rey * ssc +
                 sinf(fang + PI / 2) * esp;
            eye_x[3] = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
            eye_y[3] = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

            float eye_a = ea * dfs->eca;
            if (snake_render_mode == 3) {
              ImDrawList* eye_dl = igGetWindowDrawList();
              for (int ei = 0; ei < 4; ei++) {
                float er_px = ei < 2 ? iris_r : pupil_r;
                ImVec4 ec4 = ei < 2
                    ? (ImVec4){dfs->ec.r, dfs->ec.g, dfs->ec.b, eye_a}
                    : (ImVec4){dfs->ppc.r, dfs->ppc.g, dfs->ppc.b, ea};
                ImDrawList_AddCircleFilled(eye_dl, (ImVec2){eye_x[ei], eye_y[ei]},
                                           er_px, igColorConvertFloat4ToU32(ec4),
                                           24);
              }
            } else {
              if (use_special && dfs->eo > 0.0f) {
                float out_r = iris_r + dfs->eo * 0.5f * gdata->data.gsc;
                for (int ei = 0; ei < 2; ei++) {
                  ss_push_circle(usr, eye_x[ei], eye_y[ei], out_r,
                                 (vec4s){0.0f, 0.0f, 0.0f, eye_a});
                }
              }
              for (int ei = 0; ei < 4; ei++) {
                float er_px = ei < 2 ? iris_r : pupil_r;
                vec3s ecol = ei < 2 ? dfs->ec : dfs->ppc;
                float calpha = ei < 2 ? eye_a : ea;
                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{eye_x[ei] - er_px, eye_y[ei] - er_px,
                                    er_px * 2, 0},
                                   gdata->cg_uvs[BLANK_UV],
                                   {ecol.r, ecol.g, ecol.b, calpha}});
              }
            }
          }
          if (use_special && dfs->jyt) {
            ss_draw_jyt_face(env, usr, shx, shy, fang, ssc, gdata->data.gsc, o->rex,
                             o->rey, ea);
          }
        }

        float ex = 0, ey = 0;
        bool hide_own_cosmetic = usrs->ntl_stealth_mode &&
                                 o->id == gdata->data.snake_id;
        bool hide_enemy_cosmetic =
                                    usrs->mode_hide_enemy_cosmetics[mode_index] &&
                                    o->id != gdata->data.snake_id &&
                                    !redraw_snake_is_teammate(o, usrs);
        if (mode->show_accessories && !hide_own_cosmetic &&
            !hide_enemy_cosmetic && o->accessory < NUM_ACCESSORIES) {
          accessory_data* acc = gdata->accessories + o->accessory;
          ex = acc->of * cosf(fang) * ed;
          ey = acc->of * sinf(fang) * ed;
          m = lsz * gdata->data.gsc * acc->sc;
          float acx = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
          float acy = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {acx - m, acy - m, m * 2, fang}, acc->uv, {1, 1, 1, ea}});
        }

      }
    }
  }

  igPopFont();

  ntl_tags_begin_frame();
  int tag_snakes_len = tdarray_length(gdata->data.snakes);
  if (usrs->show_tags && !MODE_TAGS_OFF(usrs, mode_index)) {
    for (int i = tag_snakes_len - 1; i >= 0; --i) {
      snake* tagged = &gdata->data.snakes[i];
      if (!tagged->iiv) continue;
      if ((usrs->ntl_stealth_mode &&
           tagged->id == gdata->data.snake_id) ||
          (usrs->mode_hide_enemy_tags[mode_index] &&
           tagged->id != gdata->data.snake_id &&
           !redraw_snake_is_teammate(tagged, usrs)))
        continue;
      float tag_alpha = tagged->alive_amt * (1.0f - tagged->dead_amt);
      if (usrs->show_ntl_tags && tagged->ntl_tag_id >= 0)
        ntl_tags_draw(env, tagged, tag_alpha, mww2, mhh2);
      if (usrs->show_vlither_tags && tagged->vlither_tag_id >= 0)
        vlither_tags_draw(env, tagged, tag_alpha, mww2, mhh2);
    }
  }
  if (local_tags_has_active()) {
    for (int i = tag_snakes_len - 1; i >= 0; --i) {
      snake* tagged = &gdata->data.snakes[i];
      if (!tagged->iiv || tagged->id != gdata->data.snake_id) continue;
      float tag_alpha = tagged->alive_amt * (1.0f - tagged->dead_amt);
      local_tags_draw(env, tagged, tag_alpha, mww2, mhh2);
      break;
    }
  }

  usr->r->global.view[0] = gdata->data.view_xx;
  usr->r->global.view[1] = gdata->data.view_yy;
  usr->r->global.zoom = gdata->data.gsc;
  usr->r->global.grd = gdata->data.grd;
  usr->r->global.bd_radius = gdata->data.flux_grd;
  renderer_set_background_variant(
      usr->r, env->ctx,
      usrs->background_style == 17 ? 23 : usrs->background_style);
  usr->r->global.bd_color[0] = usrs->bd_color[0];
  usr->r->global.bd_color[1] = usrs->bd_color[1];
  usr->r->global.bd_color[2] = usrs->bd_color[2];
  usr->r->global.bg_scale = mode->bg_scale;
  usr->r->global.bg_blur = 0.0f;
  usr->r->global.bg_color[0] = 1.0f;
  usr->r->global.bg_color[1] = 1.0f;
  usr->r->global.bg_color[2] = 1.0f;
  usr->r->global.bg_opacity = 1;
  usr->r->global.bd_opacity = 0.8f;
  usr->r->global.minimap_data_size = gdata->data.mmsz;

  if (mode->show_crosshair) {
    snake *me = get_snake(gdata, gdata->data.snake_id);
    if (me && me->iiv && !me->dead) {
      float head_alpha = me->alive_amt * (1.0f - me->dead_amt);
      if (head_alpha > 0.01f) {
        float forehead_offset = 15.5f * me->sc;
        float dot_wx = me->xx + me->fx + cosf(me->ehang) * forehead_offset;
        float dot_wy = me->yy + me->fy + sinf(me->ehang) * forehead_offset;
        float head_x = mww2 + (dot_wx - gdata->data.view_xx) *
                                  gdata->data.gsc;
        float head_y = mhh2 + (dot_wy - gdata->data.view_yy) *
                                  gdata->data.gsc;
        float head_dot_radius_px =
            GLM_MAX(1.5f, GLM_MIN(2.2f * me->sc * gdata->data.gsc, 9.0f));
        ImDrawList_AddCircleFilled(
            igGetWindowDrawList(), (ImVec2){head_x, head_y}, head_dot_radius_px,
            igColorConvertFloat4ToU32(
                (ImVec4){usrs->head_dot_color[0], usrs->head_dot_color[1],
                         usrs->head_dot_color[2], head_alpha}),
            16);
      }
    }
  }

  usr->r->global.bg_color[0] = usr->r->global.bg_color[1] =
      usr->r->global.bg_color[2] = mode->show_background;
  usr->r->fdr->pipeline_idx = (mode->food_type >= 0 && mode->food_type <= 2) ? mode->food_type : 0;

  lerp_minimap_float(gdata->data.mm_data_follow, gdata->data.mm_data,
                     gdata->data.mmsz, 0.05f * gdata->data.vfr);

  minimap_float_to_u8(gdata->data.mm_data_follow, usr->r->mmr->minimap,
                      gdata->data.mmsz);

  gdata->data.frames++;

  if (gdata->data.fps_etm >= 1000) {
    gdata->data.fps = gdata->data.frames;
    gdata->data.frames = 0;
    gdata->data.fps_ltm = gdata->data.ctm;
  }

  gdata->data.ping_follow = glm_lerp(
      gdata->data.ping_follow,
      GLM_MAX(GOOD_PING, GLM_MIN((float)gdata->data.ping, BAD_PING)),
      0.1f * gdata->data.vfr);
}
