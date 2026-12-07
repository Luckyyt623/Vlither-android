#ifdef ANDROID
#include "../android_glfw_shim.h"

#ifndef IM_COL32
#define IM_COL32(R,G,B,A) \
  (((ImU32)(A)<<24)|((ImU32)(B)<<16)|((ImU32)(G)<<8)|((ImU32)(R)<<0))
#endif
#endif
#include "ui_overlay.h"
#include "battledome.h"
#if 0 /* leaderboard font styles disabled */
#include "lb_font_styles.h"
#endif

#include "../arrow_styles.h"

#include <math.h>
#include <stdio.h>
#include "../user.h"
#include "user_settings.h"
#include "sbot.h"
#include "lifetime_stats.h"
#include "ntl_team.h"
#include "ntl_replay.h"
#ifdef ANDROID
#include "../android_jni.h"
#endif
#ifdef ANDROID
#include "../android_glfw_shim.h"
#endif


/* Leaderboard font styles: DISABLED (commented out with #if 0). Change to #if 1 to bring it back. */
#if 0
/* Converts ASCII letters/digits of `in` to the chosen Unicode text style (UTF-8). */
static void lb_style_text(const char* in, char* out, size_t cap, int style) {
  if (style <= 0 || style >= LB_FONT_STYLE_COUNT) {
    snprintf(out, cap, "%s", in);
    return;
  }
  size_t o = 0;
  for (const unsigned char* p = (const unsigned char*)in; *p && o + 5 < cap;
       ++p) {
    int idx = -1;
    if (*p >= 'A' && *p <= 'Z') idx = *p - 'A';
    else if (*p >= 'a' && *p <= 'z') idx = 26 + (*p - 'a');
    else if (*p >= '0' && *p <= '9') idx = 52 + (*p - '0');
    uint32_t cp = idx >= 0 ? LB_FONT_STYLE_MAP[style][idx] : 0;
    if (!cp) {
      out[o++] = (char)*p;
    } else if (cp < 0x800) {
      out[o++] = (char)(0xC0 | (cp >> 6));
      out[o++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out[o++] = (char)(0xE0 | (cp >> 12));
      out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[o++] = (char)(0x80 | (cp & 0x3F));
    } else {
      out[o++] = (char)(0xF0 | (cp >> 18));
      out[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
      out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[o++] = (char)(0x80 | (cp & 0x3F));
    }
  }
  out[o] = 0;
}
#endif

float g_leaderboard_left_x = 0.0f;
float g_leaderboard_bottom_y = 0.0f;

static void draw_world_center_marker(tenv* env, float half_width,
                                     float half_height) {
  game_data* gdata = &env->usr->gdata;
  if (gdata->curr_screen != PLAYING || gdata->conn != CONNECTED ||
      !isfinite(gdata->data.grd) || gdata->data.grd <= 0.0f ||
      !isfinite(gdata->data.gsc) || gdata->data.gsc <= 0.0f ||
      !isfinite(gdata->data.view_xx) || !isfinite(gdata->data.view_yy))
    return;

  float screen_x = half_width +
      (gdata->data.grd - gdata->data.view_xx) * gdata->data.gsc;
  float screen_y = half_height +
      (gdata->data.grd - gdata->data.view_yy) * gdata->data.gsc;
  float radius = 64.0f * gdata->data.gsc;
  if (radius < 6.0f) radius = 6.0f;
  float stroke = 16.0f * gdata->data.gsc;
  if (stroke < 2.0f) stroke = 2.0f;
  float bound = radius + stroke;

  if (screen_x + bound < 0.0f || screen_x - bound > half_width * 2.0f ||
      screen_y + bound < 0.0f || screen_y - bound > half_height * 2.0f)
    return;

  ImDrawList* draw = igGetWindowDrawList();
  ImVec2 center = {screen_x, screen_y};
  ImDrawList_AddCircleFilled(draw, center, radius,
                             IM_COL32(255, 24, 38, 28), 64);
  ImDrawList_AddCircle(draw, center, radius,
                       IM_COL32(255, 42, 52, 185), 64, stroke);
}

#define NTL_HIST_CAP 4608
#define NTL_HIST_WINDOW_MS 120000.0
#define NTL_HIST_MAX_BUCKETS 512

typedef struct {
  double t;
  float ping_v;
  float fps_v;
  uint8_t has_ping;
  uint8_t has_fps;
} ntl_hist_sample;

static ntl_hist_sample s_hist_buf[NTL_HIST_CAP];
static int s_hist_head = 0;
static int s_hist_count = 0;
static double s_hist_last_sample = 0.0;
static double s_hist_pause_off = 0.0;
static double s_hist_pause_start = 0.0;
static double s_hist_last_t = 0.0;
static float s_hist_ping_ema = 0.0f;
static float s_hist_ping_mad = 4.0f;
static float s_hist_fps_ema = 0.0f;

void ntl_histogram_record(double now_ms, bool force, float pong_ms,
                          bool has_pong, bool playing, bool connected,
                          float fps_val, float ping_val) {
  bool u = playing;
  bool h = playing || connected;
  if (!u && !h) {
    if (s_hist_pause_start == 0.0) {
      s_hist_pause_start = now_ms;
      s_hist_ping_ema = 0.0f;
      s_hist_fps_ema = 0.0f;
    }
    s_hist_last_t = s_hist_pause_start - s_hist_pause_off;
    return;
  }
  if (!force && (now_ms - s_hist_last_sample < 33.0)) return;
  s_hist_last_sample = now_ms;
  if (s_hist_pause_start > 0.0) {
    s_hist_pause_off += now_ms - s_hist_pause_start;
    s_hist_pause_start = 0.0;
  }
  double x_t = now_ms - s_hist_pause_off;
  s_hist_last_t = x_t;

  float o_ping = h ? (has_pong ? pong_ms : ping_val) : 0.0f;
  float a_fps = u ? fps_val : 0.0f;
  if (h && (!isfinite(o_ping) || o_ping < 0.0f)) o_ping = 0.0f;
  if (u && (!isfinite(a_fps) || a_fps < 0.0f)) a_fps = 0.0f;
  if (!h) s_hist_ping_ema = 0.0f;
  if (!u) s_hist_fps_ema = 0.0f;
  if (h && (!isfinite(s_hist_ping_ema) || s_hist_ping_ema <= 0.0f))
    s_hist_ping_ema = o_ping;
  if (!isfinite(s_hist_ping_mad) || s_hist_ping_mad < 1.0f)
    s_hist_ping_mad = 4.0f;
  if (u && (!isfinite(s_hist_fps_ema) || s_hist_fps_ema <= 0.0f))
    s_hist_fps_ema = a_fps;

  float v_ping = 0.0f;
  if (h) {
    float g = s_hist_ping_ema;
    float diff = o_ping - g;
    float adiff = fabsf(diff);
    s_hist_ping_mad = 0.95f * s_hist_ping_mad + 0.05f * adiff;
    float w = fmaxf(4.0f, fminf(14.0f, 1.7f * s_hist_ping_mad));
    float e = fmaxf(10.0f, 2.3f * w);
    bool spike_hi = o_ping > g + e;
    bool spike_lo = o_ping < g - e;
    s_hist_ping_ema += (adiff <= w ? 0.09f : 0.24f) * diff;
    v_ping = (spike_hi || spike_lo) ? o_ping : s_hist_ping_ema;
  }

  float f_fps = 0.0f;
  if (u) {
    float diff = a_fps - s_hist_fps_ema;
    float adiff = fabsf(diff);
    float j = 2.0f;
    float y = 2.0f;
    bool spike_hi = a_fps > s_hist_fps_ema + y;
    bool spike_lo = a_fps < s_hist_fps_ema - y;
    s_hist_fps_ema += (adiff <= j ? 0.08f : 0.22f) * diff;
    f_fps = (spike_hi || spike_lo) ? a_fps : s_hist_fps_ema;
  }

  int tail = (s_hist_head + s_hist_count) % NTL_HIST_CAP;
  s_hist_buf[tail].t = x_t;
  s_hist_buf[tail].ping_v = v_ping;
  s_hist_buf[tail].fps_v = f_fps;
  s_hist_buf[tail].has_ping = h ? 1 : 0;
  s_hist_buf[tail].has_fps = u ? 1 : 0;
  if (s_hist_count < NTL_HIST_CAP) {
    s_hist_count++;
  } else {
    s_hist_head = (s_hist_head + 1) % NTL_HIST_CAP;
  }

  while (s_hist_count > 0 &&
         (x_t - s_hist_buf[s_hist_head].t) > NTL_HIST_WINDOW_MS) {
    s_hist_head = (s_hist_head + 1) % NTL_HIST_CAP;
    s_hist_count--;
  }
}

static void draw_ntl_histogram(tenv* env) {
  if (!env || !env->usr || !env->ctx) return;
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;
  ImDrawList* dl = igGetWindowDrawList();
  if (!dl) return;

  double now_ms = gdata->data.ctm > 0.0 ? gdata->data.ctm
                                        : (glfwGetTime() * 1000.0);
  ntl_histogram_record(now_ms, false, 0.0f, false, (!gdata->closed && gdata->ws_opened && gdata->data.follow_view),
                       (!gdata->closed && gdata->ws_opened), (float)gdata->data.fps,
                       (float)gdata->data.ping);
  if (!user_histogram_enabled(usrs)) return;

  float sw = (float)env->ctx->size[0];
  float sh = (float)env->ctx->size[1];
  float ui_s = fminf(sw / 1280.0f, sh / 720.0f);
  if (ui_s < 0.65f) ui_s = 0.65f;
  if (ui_s > 1.45f) ui_s = 1.45f;
  float sc = ui_s * ((float)user_histogram_size_pct(usrs) / 100.0f);
  float box_w = 500.0f * sc;
  float box_h = 100.0f * sc;
  if (box_w > sw * 0.96f) {
    float k = (sw * 0.96f) / box_w;
    box_w *= k;
    box_h *= k;
    sc *= k;
  }
  if (box_h > sh * 0.45f) {
    float k = (sh * 0.45f) / box_h;
    box_w *= k;
    box_h *= k;
    sc *= k;
  }
  if (box_w < 120.0f || box_h < 40.0f) return;

  float bx = ((float)user_histogram_pos_x(usrs) / 100.0f) * fmaxf(0.0f, sw - box_w);
  float by = ((float)user_histogram_pos_y(usrs) / 100.0f) * fmaxf(0.0f, sh - box_h);

  float pad_l = 44.0f * sc;
  float pad_r = 44.0f * sc;
  float pad_t = 16.0f * sc;
  float pad_b = 20.0f * sc;
  float plot_w = box_w - pad_l - pad_r;
  float plot_h = box_h - pad_t - pad_b;
  if (plot_w < 40.0f || plot_h < 20.0f) return;

  int nb = (int)roundf(plot_w);
  if (nb < 64) nb = 64;
  if (nb > NTL_HIST_MAX_BUCKETS) nb = NTL_HIST_MAX_BUCKETS;

  static float ping_sum[NTL_HIST_MAX_BUCKETS];
  static int ping_cnt[NTL_HIST_MAX_BUCKETS];
  static float fps_sum[NTL_HIST_MAX_BUCKETS];
  static int fps_cnt[NTL_HIST_MAX_BUCKETS];
  static float ping_avg[NTL_HIST_MAX_BUCKETS];
  static float fps_avg[NTL_HIST_MAX_BUCKETS];
  static uint8_t ping_ok[NTL_HIST_MAX_BUCKETS];
  static uint8_t fps_ok[NTL_HIST_MAX_BUCKETS];

  for (int i = 0; i < nb; ++i) {
    ping_sum[i] = 0.0f;
    ping_cnt[i] = 0;
    fps_sum[i] = 0.0f;
    fps_cnt[i] = 0;
  }

  double ms_per_b = NTL_HIST_WINDOW_MS / (double)nb;
  double k_now = s_hist_last_t > 0.0 ? s_hist_last_t : now_ms;
  double c_base = floor(k_now / ms_per_b) - (double)nb + 1.0;

  for (int i = 0; i < s_hist_count; ++i) {
    const ntl_hist_sample* e = &s_hist_buf[(s_hist_head + i) % NTL_HIST_CAP];
    if (e->t > k_now) continue;
    int x = (int)(floor(e->t / ms_per_b) - c_base);
    if (x < 0 || x >= nb) continue;
    if (e->has_ping && isfinite(e->ping_v)) {
      ping_sum[x] += e->ping_v;
      ping_cnt[x]++;
    }
    if (e->has_fps && isfinite(e->fps_v)) {
      fps_sum[x] += e->fps_v;
      fps_cnt[x]++;
    }
  }

  for (int i = 0; i < nb; ++i) {
    if (ping_cnt[i] > 0) {
      ping_avg[i] = ping_sum[i] / (float)ping_cnt[i];
      ping_ok[i] = 1;
    } else {
      ping_ok[i] = 0;
    }
    if (fps_cnt[i] > 0) {
      fps_avg[i] = fps_sum[i] / (float)fps_cnt[i];
      fps_ok[i] = 1;
    } else {
      fps_ok[i] = 0;
    }
  }

  float p_min = 1e30f, p_max = -1e30f;
  float f_min = 1e30f, f_max = -1e30f;
  bool has_p = false, has_f = false;
  for (int i = 0; i < nb - 1; ++i) {
    if (ping_ok[i]) {
      if (ping_avg[i] < p_min) p_min = ping_avg[i];
      if (ping_avg[i] > p_max) p_max = ping_avg[i];
      has_p = true;
    }
    if (fps_ok[i]) {
      if (fps_avg[i] < f_min) f_min = fps_avg[i];
      if (fps_avg[i] > f_max) f_max = fps_avg[i];
      has_f = true;
    }
  }
  if (!has_p || !has_f) {
    for (int i = 0; i < nb; ++i) {
      if (ping_ok[i]) {
        if (ping_avg[i] < p_min) p_min = ping_avg[i];
        if (ping_avg[i] > p_max) p_max = ping_avg[i];
        has_p = true;
      }
      if (fps_ok[i]) {
        if (fps_avg[i] < f_min) f_min = fps_avg[i];
        if (fps_avg[i] > f_max) f_max = fps_avg[i];
        has_f = true;
      }
    }
  }

  if (!has_p) {
    p_min = 0.0f;
    p_max = 60.0f;
  } else {
    float span = fmaxf(1.0f, p_max - p_min);
    float pad_lo = fmaxf(1.0f, 0.08f * span);
    float pad_hi = fmaxf(8.0f, 0.45f * span);
    p_min = fmaxf(0.0f, p_min - pad_lo);
    p_max += pad_hi;
  }
  f_min = 0.0f;
  if (!has_f || !isfinite(f_max) || f_max <= f_min) f_max = 60.0f;
  float p_rng = fmaxf(0.001f, p_max - p_min);
  float f_rng = fmaxf(0.001f, f_max - f_min);

  ImU32 col_ping = IM_COL32(255, 77, 109, 255);
  ImU32 col_fps = IM_COL32(0, 229, 255, 255);
  ImU32 col_time = IM_COL32(255, 255, 255, 158);

  ImDrawList_AddRectFilled(dl, (ImVec2){bx, by}, (ImVec2){bx + box_w, by + box_h},
                           IM_COL32(0, 0, 0, 115), 4.0f * sc, 0);
  ImDrawList_AddRect(dl, (ImVec2){bx, by}, (ImVec2){bx + box_w, by + box_h},
                     IM_COL32(255, 255, 255, 36), 4.0f * sc, 0, 1.0f);
  ImDrawList_AddRect(dl, (ImVec2){bx + pad_l, by + pad_t},
                     (ImVec2){bx + pad_l + plot_w, by + pad_t + plot_h},
                     IM_COL32(255, 255, 255, 31), 0.0f, 0, 1.0f);

  ImFont* font = usr->imgui_data.mono_font[FONT_SIZE_SMALL];
  float fsize = fmaxf(8.5f, 10.0f * sc);
  igPushFont(font, fsize);

  for (int r = 0; r <= 4; ++r) {
    float a = (float)r / 4.0f;
    float qy = by + pad_t + roundf((1.0f - a) * plot_h);
    ImU32 gcol = (r == 0 || r == 4) ? IM_COL32(255, 255, 255, 36)
                                    : IM_COL32(255, 255, 255, 20);
    ImDrawList_AddLine(dl, (ImVec2){bx + pad_l, qy},
                       (ImVec2){bx + pad_l + plot_w, qy}, gcol, 1.0f);

    char p_lbl[16], f_lbl[16];
    snprintf(p_lbl, sizeof p_lbl, "%.0f", p_min + a * (p_max - p_min));
    snprintf(f_lbl, sizeof f_lbl, "%.0f", f_min + a * (f_max - f_min));
    ImVec2 psz, fsz;
    igCalcTextSize(&psz, p_lbl, NULL, false, -1.0f);
    igCalcTextSize(&fsz, f_lbl, NULL, false, -1.0f);
    ImDrawList_AddText_FontPtr(dl, font, fsize,
                               (ImVec2){bx + 4.0f * sc, qy - psz.y * 0.5f},
                               col_ping, p_lbl, NULL, 0.0f, NULL);
    ImDrawList_AddText_FontPtr(
        dl, font, fsize,
        (ImVec2){bx + box_w - 4.0f * sc - fsz.x, qy - fsz.y * 0.5f},
        col_fps, f_lbl, NULL, 0.0f, NULL);
  }

  for (int h = 0; h <= 4; ++h) {
    float u = (float)h / 4.0f;
    float hx = bx + pad_l + roundf(u * plot_w);
    ImDrawList_AddLine(dl, (ImVec2){hx, by + pad_t},
                       (ImVec2){hx, by + pad_t + plot_h},
                       IM_COL32(255, 255, 255, 15), 1.0f);
    int secs = (int)roundf((1.0f - u) * (float)(NTL_HIST_WINDOW_MS / 1000.0));
    char t_lbl[16];
    if (secs > 0)
      snprintf(t_lbl, sizeof t_lbl, "-%ds", secs);
    else
      snprintf(t_lbl, sizeof t_lbl, "now");
    ImVec2 tsz;
    igCalcTextSize(&tsz, t_lbl, NULL, false, -1.0f);
    ImDrawList_AddText_FontPtr(
        dl, font, fsize,
        (ImVec2){hx - tsz.x * 0.5f, by + box_h - 16.0f * sc},
        col_time, t_lbl, NULL, 0.0f, NULL);
  }

  float lw = fmaxf(1.5f, 2.0f * sc);
  float x_step = plot_w / (float)(nb > 1 ? nb - 1 : 1);

  bool prev_valid = false;
  ImVec2 prev_pt = {0, 0};
  for (int i = 0; i < nb; ++i) {
    if (ping_ok[i]) {
      float px = bx + pad_l + (float)i * x_step;
      float py = by + pad_t + (1.0f - (ping_avg[i] - p_min) / p_rng) * plot_h;
      ImVec2 cur = {px, py};
      if (prev_valid) ImDrawList_AddLine(dl, prev_pt, cur, col_ping, lw);
      prev_pt = cur;
      prev_valid = true;
    } else {
      prev_valid = false;
    }
  }

  prev_valid = false;
  for (int i = 0; i < nb; ++i) {
    if (fps_ok[i]) {
      float px = bx + pad_l + (float)i * x_step;
      float py = by + pad_t + (1.0f - (fps_avg[i] - f_min) / f_rng) * plot_h;
      ImVec2 cur = {px, py};
      if (prev_valid) ImDrawList_AddLine(dl, prev_pt, cur, col_fps, lw);
      prev_pt = cur;
      prev_valid = true;
    } else {
      prev_valid = false;
    }
  }

  ImDrawList_AddText_FontPtr(dl, font, fsize,
                             (ImVec2){bx + pad_l + 4.0f * sc, by + 3.0f * sc},
                             col_ping, "PING", NULL, 0.0f, NULL);
  ImVec2 fps_hdr_sz;
  igCalcTextSize(&fps_hdr_sz, "FPS", NULL, false, -1.0f);
  ImDrawList_AddText_FontPtr(
      dl, font, fsize,
      (ImVec2){bx + pad_l + plot_w - 4.0f * sc - fps_hdr_sz.x, by + 3.0f * sc},
      col_fps, "FPS", NULL, 0.0f, NULL);

  igPopFont();
}

static void draw_ntl_minimap_quad(ImDrawList* dl, float cx, float cy, float r,
                                  float a0, float a1, ImU32 col) {
  const int segs = 24;
  ImVec2 pts[26];
  pts[0] = (ImVec2){cx, cy};
  float step = (a1 - a0) / (float)segs;
  for (int i = 0; i <= segs; ++i) {
    float a = a0 + step * (float)i;
    pts[i + 1] = (ImVec2){cx + cosf(a) * r, cy + sinf(a) * r};
  }
  ImDrawList_AddConvexPolyFilled(dl, pts, segs + 2, col);
}

static void draw_ntl_minimap(tenv* env, float x, float y, float size) {
  if (!env || !env->usr || size <= 0.0f) return;
  game_data* gdata = &env->usr->gdata;
  ImDrawList* dl = igGetWindowDrawList();
  if (!dl) return;

  float cx = x + size * 0.5f;
  float cy = y + size * 0.5f;
  float r = size * 0.45f;
  const float half_pi = 1.57079632679f;

  ImU32 col_light = IM_COL32(116, 130, 146, 178);
  ImU32 col_dark = IM_COL32(68, 82, 98, 178);
  ImU32 col_line = IM_COL32(20, 26, 34, 195);

  draw_ntl_minimap_quad(dl, cx, cy, r, 0.0f, half_pi, col_light);
  draw_ntl_minimap_quad(dl, cx, cy, r, half_pi, half_pi * 2.0f, col_dark);
  draw_ntl_minimap_quad(dl, cx, cy, r, half_pi * 2.0f, half_pi * 3.0f, col_light);
  draw_ntl_minimap_quad(dl, cx, cy, r, half_pi * 3.0f, half_pi * 4.0f, col_dark);

  ImDrawList_AddLine(dl, (ImVec2){cx - r, cy}, (ImVec2){cx + r, cy}, col_line, 1.2f);
  ImDrawList_AddLine(dl, (ImVec2){cx, cy - r}, (ImVec2){cx, cy + r}, col_line, 1.2f);
  ImDrawList_AddCircle(dl, (ImVec2){cx, cy}, r, IM_COL32(18, 22, 28, 210), 64, 1.5f);

  int mmsz = gdata->data.mmsz;
  if (mmsz > 0 && mmsz <= MAX_MINIMAP_SIZE) {
    float ox = cx - r;
    float oy = cy - r;
    float cell = (2.0f * r) / (float)mmsz;
    ImU32 data_col = IM_COL32(215, 224, 232, 200);
    for (int row = 0; row < mmsz; ++row) {
      const uint8_t* row_ptr = gdata->data.mm_data + row * MAX_MINIMAP_SIZE;
      int col = 0;
      while (col < mmsz) {
        if (!row_ptr[col]) {
          ++col;
          continue;
        }
        int start = col;
        while (col < mmsz && row_ptr[col]) ++col;
        float x0 = ox + (float)start * cell;
        float x1 = ox + (float)col * cell;
        float y0 = oy + (float)row * cell;
        float y1 = y0 + cell;
        ImDrawList_AddRectFilled(dl, (ImVec2){x0, y0}, (ImVec2){x1, y1},
                                 data_col, 0.0f, 0);
      }
    }
  }
}

static void draw_clock_minimap(tenv* env, float x, float y, float size) {
  if (!env || !env->usr || size <= 0.0f) return;
  tuser_data* usr = env->usr;
  ImDrawList* dl = igGetWindowDrawList();
  if (!dl) return;

  float cx = x + size * 0.5f;
  float cy = y + size * 0.5f;
  float radius = size * 0.475f;
  ImU32 ring = IM_COL32(255, 255, 255, 145);
  ImU32 cross = IM_COL32(255, 255, 255, 105);
  ImVec2 center = {cx, cy};

  ImDrawList_AddCircle(dl, center, radius, ring, 64,
                       fmaxf(1.0f, size * 0.006f));
  ImDrawList_AddLine(dl, (ImVec2){cx - radius, cy},
                     (ImVec2){cx + radius, cy}, cross,
                     fmaxf(1.0f, size * 0.004f));
  ImDrawList_AddLine(dl, (ImVec2){cx, cy - radius},
                     (ImVec2){cx, cy + radius}, cross,
                     fmaxf(1.0f, size * 0.004f));

  igPushFont(usr->imgui_data.mono_font_bold[FONT_SIZE_REGULAR],
             usr->imgui_data.mono_font_bold[FONT_SIZE_REGULAR]->LegacySize);
  const char* labels[4] = {"12", "3", "6", "9"};
  ImVec2 positions[4];
  ImVec2 ts[4];
  for (int i = 0; i < 4; ++i)
    igCalcTextSize(&ts[i], labels[i], NULL, false, -1.0f);
  float inset = fmaxf(4.0f, size * 0.025f);
  positions[0] = (ImVec2){cx - ts[0].x * 0.5f, y + inset};
  positions[1] = (ImVec2){x + size - ts[1].x - inset,
                           cy - ts[1].y * 0.5f};
  positions[2] = (ImVec2){cx - ts[2].x * 0.5f,
                           y + size - ts[2].y - inset};
  positions[3] = (ImVec2){x + inset, cy - ts[3].y * 0.5f};
  ImU32 outline = IM_COL32(0, 0, 0, 225);
  ImU32 number = IM_COL32(245, 235, 80, 245);
  for (int i = 0; i < 4; ++i) {
    for (int ox = -1; ox <= 1; ++ox)
      for (int oy = -1; oy <= 1; ++oy)
        if (ox || oy)
          ImDrawList_AddText_Vec2(
              dl, (ImVec2){positions[i].x + ox, positions[i].y + oy},
              outline, labels[i], NULL);
    ImDrawList_AddText_Vec2(dl, positions[i], number, labels[i], NULL);
  }
  igPopFont();
}

void ui_overlay(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;
#ifdef ANDROID
  const bool mouse_controls_active = usrs->external_input_mode == 1;
#else
  const bool mouse_controls_active = false;
#endif

  float mww2 = ctx->size[0] / 2.0f;
  float mhh2 = ctx->size[1] / 2.0f;

  draw_world_center_marker(env, mww2, mhh2);

  int snakes_len = tdarray_length(gdata->data.snakes);
  if (snakes_len) {
    snake* me = gdata->data.snakes + (snakes_len - 1);

    if (gdata->data.snake_id == me->id) {
      float a = me->alive_amt * (1 - me->dead_amt);
      int sct = me->sct + me->rsc;
      float hx = me->xx + me->fx;
      float hy = me->yy + me->fy;
      gdata->data.score = (int)floorf((gdata->data.fpsls[sct] +
                                       me->fam / gdata->data.fmlts[sct] - 1) *
                                          15 -
                                      5) /
                          1;
      if (!gdata->preview_active)
        lifetime_stats_note_length(gdata->data.score);

      if (usrs->hotkeys[HOTKEY_ASSIST].active) {

#ifdef ANDROID
        float laser_tx;
        float laser_ty;
        if (usrs->external_input_mode == 1 && env->wnd->hw_mouse_present) {
          laser_tx = env->wnd->hw_mouse_x;
          laser_ty = env->wnd->hw_mouse_y;
        } else {
          laser_tx = gdata->touch_ctrl.tp_cursor_x;
          laser_ty = gdata->touch_ctrl.tp_cursor_y;
        }

        if (laser_tx == 0.0f && laser_ty == 0.0f) {
          laser_tx = mww2 - gdata->data.look_ahead_sx;
          laser_ty = mhh2 - gdata->data.look_ahead_sy;
        }
        bool joystick_laser = !usrs->ctrl_mode_trackpad &&
                              !(usrs->external_input_mode == 1 &&
                                env->wnd->hw_mouse_present);
        if (joystick_laser) {
          float ang = gdata->touch_ctrl.joy_has_direction
                          ? gdata->touch_ctrl.joy_angle
                          : me->ehang;
          float sx = mww2 + (hx - gdata->data.view_xx) * gdata->data.gsc;
          float sy = mhh2 + (hy - gdata->data.view_yy) * gdata->data.gsc;
          float sw_ = (float)ctx->size[0], sh_ = (float)ctx->size[1];
          float ddx = cosf(ang), ddy = sinf(ang);
          float tx_ = ddx > 1e-4f ? (sw_ - sx) / ddx
                                  : (ddx < -1e-4f ? (0.0f - sx) / ddx : 1e9f);
          float ty_ = ddy > 1e-4f ? (sh_ - sy) / ddy
                                  : (ddy < -1e-4f ? (0.0f - sy) / ddy : 1e9f);
          float len = fminf(fminf(tx_, ty_),
                            (user_laser_len_pct(usrs) / 100.0f) * fminf(sw_, sh_));
          if (len < 0.0f) len = 0.0f;
          laser_tx = sx + ddx * len;
          laser_ty = sy + ddy * len;
        }
#else
        float laser_tx = env->ms->pos[0];
        float laser_ty = env->ms->pos[1];
#endif
        ImDrawList_AddLine(
            igGetWindowDrawList(),
            (ImVec2){mww2 + (hx - gdata->data.view_xx) * gdata->data.gsc,
                     mhh2 + (hy - gdata->data.view_yy) * gdata->data.gsc},
            (ImVec2){laser_tx, laser_ty},
            igColorConvertFloat4ToU32(
                (ImVec4){usrs->laser_color[0], usrs->laser_color[1],
                         usrs->laser_color[2], usrs->laser_color[3] * a}),
            usrs->laser_thickness);
#ifdef ANDROID
        if (!usrs->ctrl_mode_trackpad &&
            !(usrs->external_input_mode == 1 && env->wnd->hw_mouse_present))
          ImDrawList_AddCircleFilled(
              igGetWindowDrawList(), (ImVec2){laser_tx, laser_ty},
              fmaxf(3.0f, usrs->laser_thickness * 1.6f),
              igColorConvertFloat4ToU32(
                  (ImVec4){usrs->laser_color[0], usrs->laser_color[1],
                           usrs->laser_color[2], usrs->laser_color[3] * a}),
              16);
#endif
      }
    }
  }

  usr->r->global.minimap_opacity = 0;
  bool hud_on = usrs->hotkeys[HOTKEY_HUD].active;
  /* During a kill screenshot the on-screen buttons (joystick, boost, zoom bar,
     key buttons) are hidden too; only the arrow stays visible. */
  bool cap_hide_controls = false;
#ifdef ANDROID
  {
    int hud_override = android_jni_capture_hud_override();
    if (hud_override == 1) hud_on = false;
    else if (hud_override == 2) hud_on = true;
    cap_hide_controls = hud_override != 0;
  }
#endif
  if (ntl_replay_hide_info(env)) {
    hud_on = false;
  }
  if (hud_on && !usrs->ntl_stealth_mode) {
    ImGuiStyle* style = igGetStyle();
    float frame_height = igGetFrameHeight();

    igPushFont(usr->imgui_data.mono_font[usrs->stats_font_size],
               usr->imgui_data.mono_font[usrs->stats_font_size]->LegacySize);
    float line_height = igGetCursorPosY();
    ImVec2 icon_sz;
    igCalcTextSize(&icon_sz, "\ue971", NULL, false, -1);
    ImVec2 char_sz;
    igCalcTextSize(&char_sz, "-", NULL, false, -1);
    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue971");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, usrs->nickname);
    line_height = igGetCursorPosY() - line_height;

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ueaec");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, usrs->server_address);

    float ping_norm =
        (gdata->data.ping_follow - GOOD_PING) / (BAD_PING - GOOD_PING);
    float lag_norm = (gdata->data.lag_mult - 0.2f) / (1 - 0.2f);
    vec3 ping_col;
    glm_vec3_lerp((vec3){0.5f, 1, 0.5f}, (vec3){1, 0.5f, 0.5f}, ping_norm,
                  ping_col);
    vec3 ic_col;
    glm_vec3_lerp((vec3){1, 0.5f, 0.5f}, (vec3){1, 1, 1}, lag_norm, ic_col);

    igTextColored(
        (ImVec4){ic_col[0], ic_col[1], ic_col[2], glm_lerp(0.8, 0.3, lag_norm)},
        "\ue91b");
    igSameLine(0, -1);
    igTextColored(
        (ImVec4){ping_col[0], ping_col[1], ping_col[2], 0.6 * lag_norm},
        "%d(%d) ms", gdata->data.ping, gdata->data.ping_peak);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue99c");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, "%d FPS", gdata->data.fps);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue952");
    igSameLine(0, -1);

    int tot_sec = (int)gdata->data.play_etm;
    int hours = tot_sec / 3600;
    int minutes = (tot_sec % 3600) / 60;
    int seconds = tot_sec % 60;

    igTextColored((ImVec4){1, 1, 1, 0.7}, "%02d:%02d:%02d", hours, minutes,
                  seconds);
    igText("");

    float px = (((gdata->data.view_xx - gdata->data.grd) * 2) /
                ((gdata->data.flux_grd) * 2));
    float py = (((gdata->data.view_yy - gdata->data.grd) * 2) /
                ((gdata->data.flux_grd) * 2));
    int pang = (int)roundf(glm_deg(atan2f(-py, px)));
    if (pang < 0) pang += 360;
    int dst = (int)roundf(sqrtf(px * px + py * py) * 100.0f);

    igSetCursorPosY(ctx->size[1] - (line_height * 3) - style->WindowPadding.y);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ueaeb");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", gdata->data.kills);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue9d9");
    igSameLine(0, -1);

    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", gdata->data.rank);

    igSameLine(0, 0);
    igTextColored((ImVec4){1, 1, 1, 0.5}, " / %d", gdata->data.slither_count);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue99e");
    igSameLine(0, -1);
    igPushFont(
        usr->imgui_data.mono_font_bold[usrs->stats_font_size],
        usr->imgui_data.mono_font_bold[usrs->stats_font_size]->LegacySize);
    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", gdata->data.score);
    igPopFont();

    igPopFont();

    if (gdata->data.gotlb) {
      igPushFont(usr->imgui_data.mono_font[usrs->lb_font_size],
                 usr->imgui_data.mono_font[usrs->lb_font_size]->LegacySize);
      ImVec2 psize;
      igCalcTextSize(&psize, "10.", NULL, false, -1);

      ImVec2 nksize;
      char tmp[MAX_NICKNAME_LEN + 1] = {0};
      memset(tmp, (int)'a', MAX_NICKNAME_LEN);
      igCalcTextSize(&nksize, tmp, NULL, false, -1);
      nksize.x *= 1.25f;
#if 0 /* leaderboard font styles disabled */
      nksize.x *= (LB_FONT_STYLE(usrs) && LB_FONT_ON_NAMES(usrs)) ? 1.7f : 1.25f;
#endif

      ImVec2 scsize;
      igCalcTextSize(&scsize, "999999", NULL, false, -1);
      igPopFont();

      float tb_width =
          psize.x + nksize.x + scsize.x + (style->CellPadding.x * 2 * 3);
      float table_x = ctx->size[0] - tb_width - style->WindowPadding.x;
      igSetCursorPosY(style->WindowPadding.y);
      igPushFont(usr->imgui_data.mono_font_bold[usrs->lb_font_size],
                 usr->imgui_data.mono_font_bold[usrs->lb_font_size]->LegacySize);
      const char* lb_title = usrs->leaderboard_title[0]
                                 ? usrs->leaderboard_title
                                 : "Vlither Leaderboard";
#if 0 /* leaderboard font styles disabled */
      char lb_title_buf[200];
      lb_style_text(usrs->leaderboard_title[0] ? usrs->leaderboard_title
                                               : "Vlither Leaderboard",
                    lb_title_buf, sizeof lb_title_buf, LB_FONT_STYLE(usrs));
      lb_title = lb_title_buf;
#endif
      ImVec2 lb_title_size;
      igCalcTextSize(&lb_title_size, lb_title, NULL, false, -1.0f);
      igSetCursorPosX(table_x + (tb_width - lb_title_size.x) * 0.5f);
      ImVec4 title_color =
          (ImVec4){usrs->leaderboard_title_color[0],
                   usrs->leaderboard_title_color[1],
                   usrs->leaderboard_title_color[2],
                   usrs->leaderboard_title_color[3]};
      igTextColored(title_color, "%s", lb_title);
      igPopFont();
      igSetCursorPosX(table_x);

      if (igBeginTable("leaderboard_table", 3, ImGuiTableFlags_NoHostExtendX,
                       (ImVec2){}, 0)) {
        igTableSetupColumn("##position", ImGuiTableColumnFlags_WidthFixed,
                           psize.x, 0);
        igTableSetupColumn("##nickname", ImGuiTableColumnFlags_WidthFixed,
                           nksize.x, 0);
        igTableSetupColumn("##score", ImGuiTableColumnFlags_WidthFixed,
                           scsize.x, 0);

        for (int row = 0; row < NUM_LEADERBOARD_ENTRIES; row++) {
          bool is_my_snake = gdata->data.lb_pos == (row + 1);
          int team_status = ntl_team_leaderboard_status(
              gdata->data.lb.entries[row].nickname, usrs->server_address);
          bool is_team_snake = team_status > 0;
          vec3s* scolor = gdata->cg_colors + gdata->data.lb.entries[row].cv;
          vec3 tcolor;
          glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, 0.4f, tcolor);
          ImVec4 itcolor = {tcolor[0], tcolor[1], tcolor[2], 1};
          if (usrs->ntl_leaderboard_style == 1) {
            float t = (float)row / (float)(NUM_LEADERBOARD_ENTRIES - 1);
            itcolor.x = 1.00f + (0.25f - 1.00f) * t;
            itcolor.y = 0.82f + (0.90f - 0.82f) * t;
            itcolor.z = 0.20f + (1.00f - 0.20f) * t;
          } else if (usrs->ntl_leaderboard_style == 2) {
            itcolor = (ImVec4){usrs->ntl_leaderboard_color[0],
                               usrs->ntl_leaderboard_color[1],
                               usrs->ntl_leaderboard_color[2],
                               usrs->ntl_leaderboard_color[3]};
          }
          if (is_my_snake || is_team_snake) {
            igPushFont(
                usr->imgui_data.mono_font_bold[usrs->lb_font_size],
                usr->imgui_data.mono_font_bold[usrs->lb_font_size]->LegacySize);
          } else {
            igPushFont(
                usr->imgui_data.mono_font[usrs->lb_font_size],
                usr->imgui_data.mono_font[usrs->lb_font_size]->LegacySize);
            itcolor.w = 0.6f;
          }

          igTableNextRow(ImGuiTableRowFlags_None, 0);
          igTableSetColumnIndex(0);
          igTextColored((ImVec4){1, 1, 1, itcolor.w}, "%2d.", row + 1);
          igTableSetColumnIndex(1);
          const char* lb_name = gdata->data.lb.entries[row].nickname;
#if 0 /* leaderboard font styles disabled */
          char lb_name_buf[200];
          if (LB_FONT_STYLE(usrs) && LB_FONT_ON_NAMES(usrs)) {
            lb_style_text(lb_name, lb_name_buf, sizeof lb_name_buf,
                          LB_FONT_STYLE(usrs));
            lb_name = lb_name_buf;
          }
#endif
          igTextColored(itcolor, "%s", lb_name);
          igTableSetColumnIndex(2);
          igTextColored(itcolor, "%d", gdata->data.lb.entries[row].score);

          igPopFont();
        }
        igEndTable();
        ImVec2 lb_end;
        igGetCursorScreenPos(&lb_end);
        g_leaderboard_left_x = table_x;
        g_leaderboard_bottom_y = lb_end.y;
      }
    }

    float mm_max = fminf((float)ctx->size[0], (float)ctx->size[1]) * 0.46f;
    float mm_min = fminf(72.0f, mm_max);
    float mm_size = fminf((float)usrs->minimap_size, mm_max);
    if (mm_size < mm_min) mm_size = mm_min;
    if (usrs->ntl_dynamic_minimap && gdata->data.grd > 1.0f) {
      float arena_scale = gdata->data.flux_grd / gdata->data.grd;
      arena_scale = fmaxf(0.72f, fminf(arena_scale, 1.0f));
      mm_size = fmaxf(mm_min, mm_size * (0.78f + arena_scale * 0.22f));
    }

    float mm_x;
    float mm_y;
    if (usrs->minimap_pos_custom) {
      mm_x = usrs->minimap_rel_x * ctx->size[0] - mm_size * 0.5f;
      mm_y = usrs->minimap_rel_y * ctx->size[1] - mm_size * 0.5f;
      float max_x = ctx->size[0] - mm_size - style->WindowPadding.x;
      float max_y = ctx->size[1] - mm_size - style->WindowPadding.y;
      mm_x = fmaxf(style->WindowPadding.x, fminf(mm_x, max_x));
      mm_y = fmaxf(style->WindowPadding.y, fminf(mm_y, max_y));
    } else {
      mm_x = ctx->size[0] - mm_size - style->WindowPadding.x;
      mm_y = ctx->size[1] - mm_size - style->WindowPadding.y - line_height;
    }

#ifdef ANDROID
    static int s_minimap_edit_action = 0;
    static float s_minimap_drag_dx = 0.0f, s_minimap_drag_dy = 0.0f;
    static float s_minimap_fixed_x = 0.0f, s_minimap_fixed_y = 0.0f;
    static bool s_minimap_was_editing = false;

    if (usrs->minimap_drag_enabled) {
      float hit_pad = fmaxf(10.0f, mm_size * 0.05f);
      android_ui_capture_rect(mm_x - hit_pad, mm_y - hit_pad,
                              mm_x + mm_size + hit_pad,
                              mm_y + mm_size + hit_pad);

      touch_state* ui = &env->wnd->ui_touch;
      float handle = fmaxf(22.0f, mm_size * 0.12f);
      if (ui->just_down && ui->x >= mm_x - hit_pad &&
          ui->x <= mm_x + mm_size + hit_pad &&
          ui->y >= mm_y - hit_pad && ui->y <= mm_y + mm_size + hit_pad) {
        bool resize_hit = ui->x >= mm_x + mm_size - handle &&
                          ui->y >= mm_y + mm_size - handle;
        s_minimap_edit_action = resize_hit ? 2 : 1;
        s_minimap_was_editing = true;
        s_minimap_drag_dx = ui->x - mm_x;
        s_minimap_drag_dy = ui->y - mm_y;
        s_minimap_fixed_x = mm_x;
        s_minimap_fixed_y = mm_y;

      }

      if (s_minimap_edit_action != 0 && ui->down) {
        if (s_minimap_edit_action == 1) {
          float nx = ui->x - s_minimap_drag_dx;
          float ny = ui->y - s_minimap_drag_dy;
          nx = fmaxf(style->WindowPadding.x,
                     fminf(nx, ctx->size[0] - mm_size - style->WindowPadding.x));
          ny = fmaxf(style->WindowPadding.y,
                     fminf(ny, ctx->size[1] - mm_size - style->WindowPadding.y));
          usrs->minimap_pos_custom = true;
          usrs->minimap_rel_x = (nx + mm_size * 0.5f) / ctx->size[0];
          usrs->minimap_rel_y = (ny + mm_size * 0.5f) / ctx->size[1];
          mm_x = nx; mm_y = ny;
        } else {
          float desired = fmaxf(ui->x - s_minimap_fixed_x,
                                ui->y - s_minimap_fixed_y);
          float cap_x = ctx->size[0] - s_minimap_fixed_x - style->WindowPadding.x;
          float cap_y = ctx->size[1] - s_minimap_fixed_y - style->WindowPadding.y;
          float cap = fminf(cap_x, cap_y);
          cap = fminf(cap,
                      fminf((float)ctx->size[0], (float)ctx->size[1]) * 0.46f);
          desired = fmaxf(72.0f, fminf(desired, cap));
          usrs->minimap_size = (int)roundf(desired);
          mm_size = desired;
          usrs->minimap_pos_custom = true;
          usrs->minimap_rel_x = (s_minimap_fixed_x + mm_size * 0.5f) / ctx->size[0];
          usrs->minimap_rel_y = (s_minimap_fixed_y + mm_size * 0.5f) / ctx->size[1];
          mm_x = s_minimap_fixed_x; mm_y = s_minimap_fixed_y;
        }
      } else if (s_minimap_edit_action != 0 && !ui->down) {
        s_minimap_edit_action = 0;
        if (s_minimap_was_editing) save_user_settings(usrs);
        s_minimap_was_editing = false;
      }

      ImDrawList* edit_dl = igGetForegroundDrawList_ViewportPtr(igGetMainViewport());
      ImU32 edit_col = IM_COL32(255, 255, 255, 130);
      ImDrawList_AddRect(edit_dl, (ImVec2){mm_x, mm_y},
                         (ImVec2){mm_x + mm_size, mm_y + mm_size},
                         edit_col, 4.0f, 0, 1.5f);
      ImDrawList_AddRectFilled(edit_dl,
          (ImVec2){mm_x + mm_size - handle * 0.65f,
                   mm_y + mm_size - handle * 0.65f},
          (ImVec2){mm_x + mm_size, mm_y + mm_size},
          IM_COL32(255,255,255,70), 3.0f, 0);
    } else if (s_minimap_edit_action != 0) {
      s_minimap_edit_action = 0;
      s_minimap_was_editing = false;
    }
#endif

    usr->r->global.minimap_circ[0] = mm_x;
    usr->r->global.minimap_circ[1] = mm_y;
    usr->r->global.minimap_circ[2] = mm_size;
    usr->r->global.minimap_opacity = 0;

    draw_ntl_minimap(env, mm_x, mm_y, mm_size);
    draw_ntl_histogram(env);
    if (usrs->minimap_clock)
      draw_clock_minimap(env, mm_x, mm_y, mm_size);
    ntl_team_draw_minimap(env, mm_x, mm_y, mm_size);

    int edge_remaining = GLM_MAX(0, 100 - dst);
    if (usrs->ntl_border_indicator) {
      ImVec4 edge_color = edge_remaining <= 12
                              ? (ImVec4){1.0f, 0.18f, 0.18f, 0.95f}
                              : edge_remaining <= 28
                                    ? (ImVec4){1.0f, 0.72f, 0.16f, 0.90f}
                                    : (ImVec4){0.30f, 1.0f, 0.52f, 0.78f};
      ImDrawList_AddCircle(igGetWindowDrawList(),
                           (ImVec2){mm_x + mm_size * 0.5f,
                                    mm_y + mm_size * 0.5f},
                           mm_size * 0.485f,
                           igColorConvertFloat4ToU32(edge_color), 64, 2.0f);
    }

    igPushFont(usr->imgui_data.mono_font[usrs->stats_font_size],
               usr->imgui_data.mono_font[usrs->stats_font_size]->LegacySize);
    ImVec2 lctxtsz;
    igCalcTextSize(&lctxtsz, "--360° 100% EDGE 100%", NULL, false, -1);

    float label_x = mm_x + mm_size * 0.5f - lctxtsz.x * 0.5f;
    float label_y = mm_y + mm_size + 2.0f;
    if (label_y + line_height > ctx->size[1] - style->WindowPadding.y)
      label_y = mm_y - line_height;
    label_x = fmaxf(style->WindowPadding.x,
                    fminf(label_x, ctx->size[0] - lctxtsz.x - style->WindowPadding.x));
    label_y = fmaxf(style->WindowPadding.y, label_y);
    igSetCursorPosX(label_x);
    igSetCursorPosY(label_y);

    igTextColored((ImVec4){1, 1, 1, 0.3f}, "\ue947");
    igSameLine(0, -1);
    if (usrs->ntl_border_indicator)
      igTextColored(edge_remaining <= 12
                        ? (ImVec4){1.0f, 0.28f, 0.28f, 0.95f}
                        : edge_remaining <= 28
                              ? (ImVec4){1.0f, 0.78f, 0.22f, 0.92f}
                              : (ImVec4){0.45f, 1.0f, 0.62f, 0.84f},
                    "%d° %d%%  EDGE %d%%", pang, dst, edge_remaining);
    else
      igTextColored((ImVec4){1, 1, 1, 0.7f}, "%d° %d%%", pang, dst);
    igPopFont();
  }

#ifdef ANDROID

  { extern bool g_overlay_drawn_this_frame; g_overlay_drawn_this_frame = true; }

  extern bool g_ctrl_swap_sides;
  g_ctrl_swap_sides = usrs->ctrl_swap_sides;

  if (gdata->data.follow_view || gdata->curr_screen == CONTROLS || ntl_replay_active()) {
    bool panel_preview = (gdata->curr_screen == CONTROLS);
    ImDrawList* dl  = (gdata->preview_active || panel_preview)
                          ? igGetBackgroundDrawList(igGetMainViewport())
                          : igGetForegroundDrawList_ViewportPtr(igGetMainViewport());
    float sw        = (float)ctx->size[0];
    float sh        = (float)ctx->size[1];
    float margin    = sw * 0.025f;
    float short_edge = sw < sh ? sw : sh;
    bool  is_portrait = sh > sw;

    bool  boost_on  = gdata->data.wmd;
    bool  swapped   = usrs->ctrl_swap_sides;

    extern float g_zslider_left, g_zslider_top, g_zslider_right, g_zslider_bottom;
    extern float g_zslider_half_h;
    extern float g_zoom_sensitivity;
    g_zoom_sensitivity = usrs->zoom_sensitivity;

    float br, bcx, bcy;
    if (usrs->boost_pos_custom) {
        br  = short_edge * usrs->boost_rel_size;
        bcx = sw * usrs->boost_rel_x;
        bcy = sh * usrs->boost_rel_y;
    } else {
        br  = short_edge * 0.125f;
        bcx = swapped ? (br + margin) : (sw - br - margin);
        bcy = sh - br - margin;
    }

    float jr, jcx, jcy;
    if (usrs->joy_pos_custom) {
        jr  = short_edge * usrs->joy_rel_size * 0.47f;
        jcx = sw * usrs->joy_rel_x;
        jcy = sh * usrs->joy_rel_y;
    } else {
        jr  = short_edge * 0.082f;
        jcx = swapped ? (sw - jr - margin) : (jr + margin);
        jcy = sh - jr - margin;
    }

    { extern float g_boost_cx,g_boost_cy,g_boost_r,g_joy_cx,g_joy_cy,g_joy_r;
      extern bool  g_is_trackpad_mode, g_panel_open;
      extern bool  g_joystick_uses_side, g_joystick_left_side;
      g_boost_cx = bcx; g_boost_cy = bcy;
      g_boost_r  = (mouse_controls_active || is_portrait) ? 0.0f : br;
      g_joy_cx   = jcx; g_joy_cy   = jcy; g_joy_r   = jr;
      g_is_trackpad_mode = usrs->ctrl_mode_trackpad;
      g_joystick_uses_side = !usrs->ctrl_mode_trackpad && !mouse_controls_active;
      g_joystick_left_side = jcx < sw * 0.5f;
      (void)g_panel_open;  }

    if (!usrs->ctrl_mode_trackpad) {
      bool  joy_on = gdata->touch_ctrl.joy_tracking;

      float jo = cap_hide_controls ? 0.0f : usrs->joy_opacity;
      ImDrawList_AddCircleFilled(dl, (ImVec2){jcx, jcy + jr * 0.06f}, jr * 0.77f,
                               IM_COL32(0, 0, 0, (int)(64 * jo)), 64);
      ImDrawList_AddCircleFilled(dl, (ImVec2){jcx, jcy}, jr * 0.77f,
                               IM_COL32(128, 128, 128, (int)(89 * jo)), 64);
      if (usrs->hotkeys[HOTKEY_ASSIST].active && !cap_hide_controls) {
        float la = usrs->laser_color[3] < 0.6f ? 0.6f : usrs->laser_color[3];
        ImDrawList_AddCircle(
            dl, (ImVec2){jcx, jcy}, jr * 0.77f,
            igColorConvertFloat4ToU32((ImVec4){usrs->laser_color[0],
                                               usrs->laser_color[1],
                                               usrs->laser_color[2], la}),
            64, fmaxf(2.0f, jr * 0.05f));
      }

      float thumb_r = jr * 0.408f;
      float thumb_offset = jr * 0.408f;
      float jtx = jcx, jty = jcy;
      if (gdata->touch_ctrl.joy_has_direction) {
        jtx += cosf(gdata->touch_ctrl.joy_angle) * thumb_offset;
        jty += sinf(gdata->touch_ctrl.joy_angle) * thumb_offset;
      }
      ImDrawList_AddCircleFilled(dl, (ImVec2){jtx, jty + thumb_r * 0.09f}, thumb_r,
                               IM_COL32(0, 0, 0, (int)(64 * jo)), 48);
      ImDrawList_AddCircleFilled(dl, (ImVec2){jtx, jty}, thumb_r,
                               IM_COL32(255, 255, 255, (int)(89 * jo)), 48);

    } else {

      if (!mouse_controls_active && gdata->touch_ctrl.tp_tracking &&
          gdata->touch_ctrl.tp_visible &&
          (!usrs->hotkeys[HOTKEY_BOT].active || ntl_replay_active()) &&
          !usrs->arrow_invisible) {
        float acx = gdata->touch_ctrl.tp_cursor_x;
        float acy = gdata->touch_ctrl.tp_cursor_y;

        float dir_angle = atan2f(sh * 0.5f - acy, sw * 0.5f - acx);
        float rot  = dir_angle;
        float cs   = cosf(rot);
        float sn_v = sinf(rot);

        float arrow_zoom_scale = 1.0f;
        if (usrs->arrow_sync_with_zoom) {
          arrow_zoom_scale = gdata->data.gsc / 1.5f;
          if (!isfinite(arrow_zoom_scale)) arrow_zoom_scale = 1.0f;
          if (arrow_zoom_scale < 0.45f) arrow_zoom_scale = 0.45f;
          if (arrow_zoom_scale > 2.25f) arrow_zoom_scale = 2.25f;
        }
        int arrow_style = usrs->arrow_style;
        if (arrow_style < 0 || arrow_style >= ARROW_STYLE_COUNT)
          arrow_style = 0;
        bool use_custom_arrow = usrs->custom_arrow_enabled && usr->r &&
                                usr->r->custom_arrow_ds &&
                                usr->r->custom_arrow_tex;
        VkDescriptorSet arrow_ds = usr->r
            ? (use_custom_arrow ? usr->r->custom_arrow_ds
                                : usr->r->arrow_atlas_ds)
            : VK_NULL_HANDLE;
        float aspect = use_custom_arrow
            ? (float)usr->r->custom_arrow_tex->size[0] /
                  fmaxf(1.0f, (float)usr->r->custom_arrow_tex->size[1])
            : arrow_style_aspect(arrow_style);
        float arrow_u0, arrow_v0, arrow_u1, arrow_v1;
        if (use_custom_arrow) {
          arrow_u0 = arrow_v0 = 0.0f;
          arrow_u1 = arrow_v1 = 1.0f;
        } else {
          arrow_style_uv_bounds(arrow_style, &arrow_u0, &arrow_v0,
                                &arrow_u1, &arrow_v1);
        }
        float ah = sh * 0.085f * usrs->arrow_size * arrow_zoom_scale;
        float aw = ah * aspect;

        #define ARPT(px, py) \
          (ImVec2){ acx + (px)*cs - (py)*sn_v, \
                    acy + (px)*sn_v + (py)*cs }

        if (arrow_ds) {
          ImTextureRef arrow_ref = {NULL, (ImTextureID)arrow_ds};
          ImDrawList_AddImageQuad(
              dl, arrow_ref,
              ARPT(-0.5f * aw, -0.5f * ah),
              ARPT( 0.5f * aw, -0.5f * ah),
              ARPT( 0.5f * aw,  0.5f * ah),
              ARPT(-0.5f * aw,  0.5f * ah),
              (ImVec2){arrow_u0, arrow_v0},
              (ImVec2){arrow_u1, arrow_v0},
              (ImVec2){arrow_u1, arrow_v1},
              (ImVec2){arrow_u0, arrow_v1},
              IM_COL32(255, 255, 255, 255));
        } else {
          ImDrawList_AddTriangleFilled(
              dl, ARPT(-0.5f * aw, 0),
              ARPT(0.35f * aw, -0.5f * ah),
              ARPT(0.35f * aw, 0.5f * ah),
              IM_COL32(212, 53, 62, 255));
        }

        #undef ARPT
      }
    }

    if (!mouse_controls_active && !is_portrait && (!cap_hide_controls || ntl_replay_active())) {
      static float s_boost_a = 0.78f;
      float vfr3 = gdata->data.vfr > 0.0f ? gdata->data.vfr : 1.0f;
      if (boost_on) { s_boost_a += vfr3 * 0.035f; if (s_boost_a > 1.00f) s_boost_a = 1.00f; }
      else          { s_boost_a -= vfr3 * 0.035f; if (s_boost_a < 0.78f) s_boost_a = 0.78f; }

      float eff_a = s_boost_a * usrs->boost_opacity;
      float img_half = br * (boost_on ? 1.02f : 1.00f);
      ImVec2 p0 = { bcx - img_half, bcy - img_half };
      ImVec2 p1 = { bcx + img_half, bcy + img_half };

      if (usr->r && usr->r->boost_button_ds) {
        ImTextureRef tex = (ImTextureRef){ NULL, (ImTextureID)usr->r->boost_button_ds };
        ImDrawList_AddImage(dl, tex, p0, p1, (ImVec2){0,0}, (ImVec2){1,1},
          IM_COL32(255, 255, 255, (int)(eff_a * 255.0f)));
      } else {
        ImU32 fill_c = IM_COL32(170, 170, 170, (int)(eff_a * 180.0f));
        ImU32 icon_c = IM_COL32(255, 255, 255, (int)(eff_a * 255.0f));
        ImDrawList_AddCircleFilled(dl, (ImVec2){bcx,bcy}, br, fill_c, 48);
        ImVec2 a = { bcx,        bcy - br * 0.34f };
        ImVec2 b = { bcx - br*0.44f, bcy + br * 0.18f };
        ImVec2 c = { bcx + br*0.44f, bcy + br * 0.18f };
        ImDrawList_AddTriangleFilled(dl, a, b, c, icon_c);
      }
    }

  }

  if (gdata->data.follow_view || gdata->curr_screen == CONTROLS || ntl_replay_active()) {

    extern float g_zslider_left, g_zslider_top, g_zslider_right, g_zslider_bottom;
    extern float g_zslider_half_h;
    extern bool  g_zslider_horizontal;

    float sw2 = (float)ctx->size[0];
    float sh2 = (float)ctx->size[1];

    float zs_half_h = sh2 * usrs->zslider_rel_h;
    float zs_half_w = sh2 * 0.022f * usrs->zslider_thickness;
    float zs_cx     = sw2 * usrs->zslider_rel_x;
    float zs_cy     = sh2 * usrs->zslider_rel_y;

    g_zslider_horizontal = usrs->zslider_horizontal;

    bool preview_controls = (gdata->curr_screen == CONTROLS);
    if (mouse_controls_active || (usrs->zslider_hidden && !preview_controls && !ntl_replay_active())) {

      g_zslider_left = g_zslider_right = g_zslider_top = g_zslider_bottom = 0;
      g_zslider_half_h = 1;
      env->wnd->touch.zslider_ptr_id = -1;
      env->wnd->touch.zslider_offset = 0.0f;
    } else {
      ImDrawList* zdl = (gdata->preview_active || preview_controls)
                              ? igGetBackgroundDrawList(igGetMainViewport())
                              : igGetForegroundDrawList_ViewportPtr(igGetMainViewport());
      float zopa = (cap_hide_controls && !ntl_replay_active()) ? 0.0f : usrs->zslider_opacity;
      ImU32 track_col = IM_COL32(255, 255, 255, (int)(50  * zopa));
      ImU32 track_brd = IM_COL32(255, 255, 255, (int)(90  * zopa));
      ImU32 thumb_col = IM_COL32(255, 255, 255, (int)(180 * zopa));
      ImU32 thumb_brd = IM_COL32(255, 255, 255, (int)(230 * zopa));

      static float s_thumb_vis_offset = 0.0f;
      float target_offset = env->wnd->touch.zslider_offset;
      s_thumb_vis_offset += (target_offset - s_thumb_vis_offset) * 0.25f;
      bool  touching = (env->wnd->touch.zslider_ptr_id != -1);

      if (touching && target_offset != 0.0f) {
        float half = zs_half_h > 1.0f ? zs_half_h : 1.0f;
        float norm = target_offset / half;
        if (norm >  1.0f) norm =  1.0f;
        if (norm < -1.0f) norm = -1.0f;

        gdata->data.ms_zoom *= expf(norm * 4.0f
                                    * usrs->zoom_sensitivity
                                    * usrs->zoom_step);
        ntl_replay_on_manual_zoom();
        if (gdata->data.ms_zoom > MAX_ZOOM_IN)  gdata->data.ms_zoom = MAX_ZOOM_IN;
        if (gdata->data.ms_zoom < MAX_ZOOM_OUT) gdata->data.ms_zoom = MAX_ZOOM_OUT;
      }

      ImU32 t_fill = touching ? IM_COL32(180,220,255,(int)(220*zopa))
                               : IM_COL32(255,255,255,(int)(160*zopa));

      if (usrs->zslider_horizontal) {

        float half_l = zs_half_h;
        float half_t = zs_half_w;

        g_zslider_left   = zs_cx - half_l * 1.5f;
        g_zslider_right  = zs_cx + half_l * 1.5f;
        g_zslider_top    = zs_cy - half_t * 1.5f;
        g_zslider_bottom = zs_cy + half_t * 1.5f;
        g_zslider_half_h = half_l;

        ImDrawList_AddRectFilled(zdl,
          (ImVec2){zs_cx - half_l, zs_cy - half_t * 0.18f},
          (ImVec2){zs_cx + half_l, zs_cy + half_t * 0.18f},
          track_col, half_t * 0.18f, 0);

        float lbl_sz = half_t * 1.1f;
        ImVec2 lbl_m_sz; igCalcTextSize(&lbl_m_sz, "-", NULL, false, -1.0f);
        ImVec2 lbl_p_sz; igCalcTextSize(&lbl_p_sz, "+", NULL, false, -1.0f);
        float  lbl_sc = lbl_sz / igGetFontSize();
        ImDrawList_AddText_FontPtr(zdl, igGetFont(), lbl_sz,
          (ImVec2){zs_cx - half_l - lbl_m_sz.x * lbl_sc - 4,
                   zs_cy - lbl_sz * 0.5f},
          IM_COL32(255,255,255,(int)(120*zopa)), "-", NULL, 0, NULL);
        ImDrawList_AddText_FontPtr(zdl, igGetFont(), lbl_sz,
          (ImVec2){zs_cx + half_l + 4, zs_cy - lbl_sz * 0.5f},
          IM_COL32(255,255,255,(int)(120*zopa)), "+", NULL, 0, NULL);

        float thumb_x = zs_cx + s_thumb_vis_offset;
        float thumb_hw = half_t * 1.4f * usrs->zslider_thumb_scale;
        float thumb_hh = half_t * 1.1f * usrs->zslider_thumb_scale;
        ImDrawList_AddRectFilled(zdl,
          (ImVec2){thumb_x - thumb_hw, zs_cy - thumb_hh},
          (ImVec2){thumb_x + thumb_hw, zs_cy + thumb_hh},
          t_fill, thumb_hw * 0.5f, 0);
        ImDrawList_AddRect(zdl,
          (ImVec2){thumb_x - thumb_hw, zs_cy - thumb_hh},
          (ImVec2){thumb_x + thumb_hw, zs_cy + thumb_hh},
          thumb_brd, thumb_hw * 0.5f, 0, 1.8f);

      } else {

        g_zslider_half_h = zs_half_h;
        g_zslider_left   = zs_cx - zs_half_w * 1.5f;
        g_zslider_right  = zs_cx + zs_half_w * 1.5f;
        g_zslider_top    = zs_cy - zs_half_h;
        g_zslider_bottom = zs_cy + zs_half_h;

        ImDrawList_AddRectFilled(zdl,
          (ImVec2){zs_cx - zs_half_w * 0.18f, zs_cy - zs_half_h},
          (ImVec2){zs_cx + zs_half_w * 0.18f, zs_cy + zs_half_h},
          track_col, zs_half_w * 0.18f, 0);

        float lbl_sz = zs_half_w * 1.1f;
        ImVec2 lbl_in_sz;  igCalcTextSize(&lbl_in_sz,  "+", NULL, false, -1.0f);
        ImVec2 lbl_out_sz; igCalcTextSize(&lbl_out_sz, "-", NULL, false, -1.0f);
        float lbl_sc = lbl_sz / igGetFontSize();
        ImDrawList_AddText_FontPtr(zdl, igGetFont(), lbl_sz,
          (ImVec2){zs_cx - lbl_in_sz.x  * lbl_sc * 0.5f, zs_cy + zs_half_h + 4},
          IM_COL32(255,255,255,(int)(120*zopa)), "+", NULL, 0, NULL);
        ImDrawList_AddText_FontPtr(zdl, igGetFont(), lbl_sz,
          (ImVec2){zs_cx - lbl_out_sz.x * lbl_sc * 0.5f, zs_cy - zs_half_h - lbl_sz - 4},
          IM_COL32(255,255,255,(int)(120*zopa)), "-", NULL, 0, NULL);

        float thumb_y = zs_cy + s_thumb_vis_offset;
        float thumb_h = zs_half_w * 1.4f * usrs->zslider_thumb_scale;
        float thumb_w = zs_half_w * 1.1f * usrs->zslider_thumb_scale;
        ImDrawList_AddRectFilled(zdl,
          (ImVec2){zs_cx - thumb_w, thumb_y - thumb_h},
          (ImVec2){zs_cx + thumb_w, thumb_y + thumb_h},
          t_fill, thumb_w * 0.5f, 0);
        ImDrawList_AddRect(zdl,
          (ImVec2){zs_cx - thumb_w, thumb_y - thumb_h},
          (ImVec2){zs_cx + thumb_w, thumb_y + thumb_h},
          thumb_brd, thumb_w * 0.5f, 0, 1.8f);
      }
    }
  }

  const bool vis_shadow = !usrs->hotkeys[HOTKEY_BOT].active;
  if ((!vis_shadow && usrs->bot_vis) || (vis_shadow && usrs->vis_manual)) {
    extern sbot_dbg g_bot_dbg;
    if (g_bot_dbg.active) {
#define VE(e) (usrs->vis_el[(e)])
      ImDrawList* bdl = igGetWindowDrawList();
      float gsc = gdata->data.gsc;
      float vx  = gdata->data.view_xx;
      float vy  = gdata->data.view_yy;
      double T  = igGetTime();
#define W2SX(wx) (mww2 + ((wx) - vx) * gsc)
#define W2SY(wy) (mhh2 + ((wy) - vy) * gsc)
#define PULSE(base, spd) ((float)((base) * (0.5 + 0.5 * sin(T * (spd)))))

      float shx = W2SX(g_bot_dbg.bx);
      float shy = W2SY(g_bot_dbg.by);

      if (VE(VIS_EL_PREY_FILL))
      for (int _i = 0; _i < g_bot_dbg.coll_n; _i++) {
        if (g_bot_dbg.coll_type[_i] != 1) continue;
        float cx = W2SX(g_bot_dbg.coll_x[_i]);
        float cy = W2SY(g_bot_dbg.coll_y[_i]);
        float cr = (g_bot_dbg.coll_r[_i] * 0.5f) * gsc;
        if (cr < 3.0f) cr = 3.0f;
        ImDrawList_AddCircleFilled(bdl, (ImVec2){cx, cy}, cr,
          IM_COL32(50, 120, 255, 128), 16);
      }

      if (VE(VIS_EL_THREAT_LINES))
      for (int _i = 0; _i < g_bot_dbg.coll_n; _i++) {
        float cx  = W2SX(g_bot_dbg.coll_x[_i]);
        float cy  = W2SY(g_bot_dbg.coll_y[_i]);
        float d   = sqrtf(g_bot_dbg.coll_d2[_i]);
        float rad = g_bot_dbg.brad;
        ImU32 col;
        if (d < rad * 5.0f) {
          col = IM_COL32(255, 60,  0, 200);
          float hr = g_bot_dbg.coll_r[_i] * gsc * 3.0f;
          ImDrawList_AddCircleFilled(bdl,(ImVec2){cx,cy},hr,  IM_COL32(255,0,0,30),20);
          ImDrawList_AddCircleFilled(bdl,(ImVec2){cx,cy},hr*.6f,IM_COL32(255,80,0,50),16);
          ImDrawList_AddCircleFilled(bdl,(ImVec2){cx,cy},hr*.3f,IM_COL32(255,165,0,70),12);
        } else if (d < rad * 15.0f) {
          col = IM_COL32(255, 220, 0, 180);
          float hr = g_bot_dbg.coll_r[_i] * gsc * 2.0f;
          ImDrawList_AddCircleFilled(bdl,(ImVec2){cx,cy},hr,  IM_COL32(255,165,0,25),16);
          ImDrawList_AddCircleFilled(bdl,(ImVec2){cx,cy},hr*.5f,IM_COL32(255,220,0,40),12);
        } else {
          col = IM_COL32(50, 220, 80, 140);
        }
        ImDrawList_AddLine(bdl, (ImVec2){shx, shy}, (ImVec2){cx, cy}, col, 1.5f);
      }

      if (VE(VIS_EL_COLLIDERS))
      for (int _i = 0; _i < g_bot_dbg.coll_n; _i++) {
        float cx = W2SX(g_bot_dbg.coll_x[_i]);
        float cy = W2SY(g_bot_dbg.coll_y[_i]);
        float cr = g_bot_dbg.coll_r[_i] * gsc;
        if (cr < 3.0f) cr = 3.0f;
        if (g_bot_dbg.coll_type[_i] == 0) {
          ImDrawList_AddCircle(bdl, (ImVec2){cx, cy}, cr,
            IM_COL32(255, 50, 50, 220), 24, 2.0f);
        } else if (g_bot_dbg.coll_type[_i] == 2) {
          ImDrawList_AddCircle(bdl, (ImVec2){cx, cy}, cr,
            IM_COL32(255, 220, 0, 200), 16, 1.5f);
        }
      }

      if (VE(VIS_EL_HEAD_CIRCLE)) {
      float hcx = W2SX(g_bot_dbg.head_cx);
      float hcy = W2SY(g_bot_dbg.head_cy);
      float hcr = g_bot_dbg.head_cr * gsc;
      ImDrawList_AddCircle(bdl, (ImVec2){hcx, hcy}, hcr,
        IM_COL32(255, 230, 0, (int)(PULSE(200.0f, 2.0f))), 32, 1.5f);
      }

      if (VE(VIS_EL_ENCIRCLE_ZONE)) {
      float er1 = g_bot_dbg.encircle_r1 * gsc;
      float er2 = g_bot_dbg.encircle_r2 * gsc;
      if (g_bot_dbg.encircle_state == 1) {
        ImDrawList_AddCircleFilled(bdl, (ImVec2){shx, shy}, er1,
          IM_COL32(255, 50, 50, (int)(PULSE(60.0f, 3.0f))), 48);
        ImDrawList_AddCircle(bdl, (ImVec2){shx, shy}, er1,
          IM_COL32(255, 50, 50, (int)(PULSE(200.0f, 3.0f))), 48, 2.0f);
      } else if (g_bot_dbg.encircle_state == 2) {
        ImDrawList_AddCircleFilled(bdl, (ImVec2){shx, shy}, er2,
          IM_COL32(255, 180, 0, (int)(PULSE(50.0f, 2.0f))), 48);
        ImDrawList_AddCircle(bdl, (ImVec2){shx, shy}, er2,
          IM_COL32(255, 180, 0, (int)(PULSE(180.0f, 2.0f))), 48, 2.0f);
      } else {
        ImDrawList_AddCircle(bdl, (ImVec2){shx, shy}, er1,
          IM_COL32(80, 180, 255, (int)(PULSE(120.0f, 1.0f))), 48, 1.5f);
      }

      }

      if (g_bot_dbg.avoid_active && VE(VIS_EL_AVOID_VECTORS)) {
        float fwdx = W2SX(g_bot_dbg.avoid_fwd_x);
        float fwdy = W2SY(g_bot_dbg.avoid_fwd_y);
        float aix  = W2SX(g_bot_dbg.avoid_ix);
        float aiy  = W2SY(g_bot_dbg.avoid_iy);
        ImDrawList_AddLine(bdl, (ImVec2){shx, shy}, (ImVec2){fwdx, fwdy},
          IM_COL32(255, 140, 0, 220), 2.0f);
        ImDrawList_AddLine(bdl, (ImVec2){shx, shy}, (ImVec2){aix, aiy},
          IM_COL32(255, 40, 40, 220), 2.0f);
        ImDrawList_AddCircleFilled(bdl, (ImVec2){aix, aiy}, 6.0f,
          IM_COL32(255, 40, 40, 255), 12);
      }

      if (g_bot_dbg.has_food && VE(VIS_EL_FOOD_TARGET)) {
        float fx  = W2SX(g_bot_dbg.food_x);
        float fy  = W2SY(g_bot_dbg.food_y);
        float fcs = 12.0f;
        ImDrawList_AddLine(bdl,(ImVec2){shx,shy},(ImVec2){fx,fy},
          IM_COL32(50,220,80,80),1.0f);
        ImDrawList_AddCircleFilled(bdl,(ImVec2){fx,fy},5.0f,
          IM_COL32(50,255,100,230),12);
        ImDrawList_AddLine(bdl,(ImVec2){fx-fcs,fy},(ImVec2){fx+fcs,fy},
          IM_COL32(50,255,100,230),1.8f);
        ImDrawList_AddLine(bdl,(ImVec2){fx,fy-fcs},(ImVec2){fx,fy+fcs},
          IM_COL32(50,255,100,230),1.8f);
      }

      if (VE(VIS_EL_GOAL_MARKER)) {
      float gx  = W2SX(g_bot_dbg.goal_x);
      float gy  = W2SY(g_bot_dbg.goal_y);
      float gcs = 14.0f;
      ImDrawList_AddLine(bdl,(ImVec2){shx,shy},(ImVec2){gx,gy},
        IM_COL32(255,80,255,160),1.5f);
      ImDrawList_AddLine(bdl,(ImVec2){gx-gcs,gy},(ImVec2){gx+gcs,gy},
        IM_COL32(255,80,255,255),2.0f);
      ImDrawList_AddLine(bdl,(ImVec2){gx,gy-gcs},(ImVec2){gx,gy+gcs},
        IM_COL32(255,80,255,255),2.0f);
      ImDrawList_AddCircle(bdl,(ImVec2){gx,gy},6.0f,
        IM_COL32(255,80,255,255),12,2.0f);
      }

      if (VE(VIS_EL_STATUS_BADGE)) {
      const char* stage_lbl = vis_shadow
          ? (g_bot_dbg.stage == 2 ? "VIEW: COIL"
           : g_bot_dbg.stage == 1 ? "VIEW: ENCIRCLE"
           :                        "VIEW: DANGER")
          : (g_bot_dbg.stage == 2 ? "BOT: COIL"
           : g_bot_dbg.stage == 1 ? "BOT: ENCIRCLE"
           :                        "BOT: AVOID");
      ImU32 stage_col = g_bot_dbg.stage == 2 ? IM_COL32(255,160, 40,255)
                      : g_bot_dbg.stage == 1 ? IM_COL32(255, 80, 80,255)
                      :                        IM_COL32( 80,200,255,255);
      float badge_x = mww2 * 0.06f;
      float badge_y = mhh2 * 0.08f;
      ImDrawList_AddRectFilled(bdl,
        (ImVec2){badge_x - 6, badge_y - 4},
        (ImVec2){badge_x + 170, badge_y + 46},
        IM_COL32(0,0,0,160), 4.0f, 0);
      ImDrawList_AddText_FontPtr(bdl, NULL, 18.0f,
        (ImVec2){badge_x, badge_y}, stage_col, stage_lbl, NULL, 0, NULL);
      if (!vis_shadow) {
      const char* accel_lbl = g_bot_dbg.accel ? "  BOOST" : "  coast";
      ImU32 accel_col = g_bot_dbg.accel ? IM_COL32(255,220,50,255)
                                         : IM_COL32(160,160,160,180);
      ImDrawList_AddText_FontPtr(bdl, NULL, 16.0f,
        (ImVec2){badge_x, badge_y + 24}, accel_col, accel_lbl, NULL, 0, NULL);
      }
      }

#undef VE
#undef PULSE
#undef W2SX
#undef W2SY
    }
  }
#endif
}
