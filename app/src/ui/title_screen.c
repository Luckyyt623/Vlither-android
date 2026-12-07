#include "../game/battledome.h"
#include "title_screen.h"
#ifdef ANDROID
#include "../android_glfw_shim.h"
#include "../android_jni.h"
#endif

#include "../network/server.h"
#include "../network/net_log.h"
#include "../user.h"
#include "../game/vlither_tags.h"
#include "../game/ntl_replay.h"
#include "../game/snakey_rain.h"
#include "../game/lifetime_stats.h"
#include "../imgui_setup.h"
#include "ratings.h"
#include "leaderboard.h"
#include "../game/vlither_ratings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

bool g_sl_popup_open = false;

static int g_privacy_section = 0;

static long long event_now_ms(void) {
  return (long long)time(NULL) * 1000LL;
}

static const char* const HOMEPAGE_BACKGROUND_NAMES[] = {
    "Normal Vlither", "Alpine Valley", "Himalayan Dawn",
    "Cloudsea Sunrise", "Neon Bridge", "Galaxy", "Fuji Sunset",
    "Custom (Upload)",
};

static ImVec4 homepage_accent(int background) {
  static const ImVec4 accents[] = {
      {0.62f, 0.52f, 0.98f, 1.0f},
      {0.36f, 0.82f, 0.48f, 1.0f},
      {0.98f, 0.66f, 0.34f, 1.0f},
      {0.30f, 0.70f, 1.00f, 1.0f},
      {0.92f, 0.40f, 0.98f, 1.0f},
      {0.40f, 0.55f, 1.00f, 1.0f},
      {0.97f, 0.72f, 0.28f, 1.0f},
      {0.82f, 0.84f, 0.90f, 1.0f},
  };
  if (background < 0 || background > 7) background = 5;
  return accents[background];
}

static void push_homepage_theme(int background) {
  ImVec4 c = homepage_accent(background);
  igPushStyleColor_Vec4(ImGuiCol_FrameBg,      (ImVec4){0.05f, 0.05f, 0.055f, 0.92f});
  igPushStyleColor_Vec4(ImGuiCol_Button,       (ImVec4){0.04f, 0.04f, 0.045f, 0.82f});
  igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,(ImVec4){0.05f + c.x * 0.16f, 0.05f + c.y * 0.16f, 0.05f + c.z * 0.16f, 0.90f});
  igPushStyleColor_Vec4(ImGuiCol_ButtonActive, (ImVec4){0.07f + c.x * 0.30f, 0.07f + c.y * 0.30f, 0.07f + c.z * 0.30f, 0.95f});
  igPushStyleColor_Vec4(ImGuiCol_Border,       (ImVec4){1.0f, 1.0f, 1.0f, 0.12f});
  igPushStyleColor_Vec4(ImGuiCol_PopupBg,      (ImVec4){0.08f + c.x * 0.03f, 0.075f + c.y * 0.03f, 0.07f + c.z * 0.03f, 0.97f});
}

static void apply_homepage_background(tenv* env) {
  if (!env || !env->usr || !env->usr->r || !env->ctx) return;
  tuser_data* usr = env->usr;
  renderer* r = usr->r;
  int selected = usr->usrs.homepage_background;
  if (selected < 0 || selected > 7) selected = 5;

  r->global.bd_opacity = 0.0f;
  r->global.minimap_opacity = 0.0f;
  r->global.bg_blur = 0.0f;
  r->global.bg_color[0] = 1.0f;
  r->global.bg_color[1] = 1.0f;
  r->global.bg_color[2] = 1.0f;

  if (selected == 0) {
    renderer_set_background_variant(r, env->ctx, 0);
    r->global.bg_opacity = 0.0f;
    return;
  }

  int homepage_variant;
  float brightness;
  if (selected == 7) {
    homepage_variant = 23;
    brightness = 1.0f;
  } else {
    homepage_variant = 16 + selected;
    static const float scene_brightness[] = {
        1.00f, 0.68f, 0.74f, 0.76f, 0.76f, 0.88f, 0.72f};
    brightness = scene_brightness[selected];
  }
  renderer_set_background_variant(r, env->ctx, homepage_variant);
  if (r->bg_variant != homepage_variant || !r->active_bg_tex ||
      r->active_bg_tex->size[0] <= 0 || r->active_bg_tex->size[1] <= 0) {
    r->global.bg_opacity = 0.0f;
    return;
  }

  const float scale_x = (float)env->ctx->size[0] /
                        (float)r->active_bg_tex->size[0];
  const float scale_y = (float)env->ctx->size[1] /
                        (float)r->active_bg_tex->size[1];
  const float cover_scale = fmaxf(scale_x, scale_y);

  r->global.zoom = 1.0f;
  r->global.bg_scale = cover_scale;
  r->global.view[0] = r->active_bg_tex->size[0] * cover_scale * 0.5f;
  r->global.view[1] = r->active_bg_tex->size[1] * cover_scale * 0.5f;
  r->global.bg_blur = usr->usrs.ultra_low_graphics ? 0.0f : (usr->usrs.homepage_blur / 100.0f);
  r->global.bg_color[0] = brightness;
  r->global.bg_color[1] = brightness;
  r->global.bg_color[2] = brightness;
  r->global.bg_opacity = 1.0f;
}

static float homepage_px(float value) {
  return value * imgui_get_ui_scale();
}

static float homepage_min(float a, float b) { return a < b ? a : b; }
static float homepage_max(float a, float b) { return a > b ? a : b; }

static float g_hp_u = 1.0f;
static float g_ox = 0.0f, g_oy = 0.0f;
static bool  g_hp_portrait = false;
static float g_hp_w = 0.0f;
static ImVec4 g_acc = {0.97f, 0.72f, 0.28f, 1.0f};
static float g_tog_x[3], g_tog_y[3], g_tog_w_p;

static float hp_toggle_w(void) {
  return g_hp_portrait ? g_tog_w_p : 420.0f * g_hp_u;
}
static ImVec2 hp_toggle_cursor(int idx, float bw) {
  if (g_hp_portrait) return (ImVec2){g_tog_x[idx], g_tog_y[idx]};
  static const float ys[3] = {88.0f, 170.0f, 250.0f};
  return (ImVec2){g_hp_w - bw - 16.0f * g_hp_u, ys[idx] * g_hp_u};
}

static void hp_knob(bool on) {
  ImVec2 a, b;
  igGetItemRectMin(&a);
  igGetItemRectMax(&b);
  float h = b.y - a.y;
  float th = h * 0.62f, tw = th * 1.9f;
  float right = b.x - h * 0.28f;
  ImVec2 tmin = {right - tw, a.y + (h - th) * 0.5f};
  ImVec2 tmax = {right, tmin.y + th};
  ImDrawList* dl = igGetWindowDrawList();
  ImDrawList_AddRectFilled(dl, tmin, tmax,
      igColorConvertFloat4ToU32((ImVec4){0.20f, 0.18f, 0.15f, 0.95f}), th * 0.5f, 0);
  float kr = th * 0.5f - 3.0f * g_hp_u;
  ImVec2 kc = {on ? tmax.x - th * 0.5f : tmin.x + th * 0.5f, tmin.y + th * 0.5f};
  ImVec4 kcol = on ? g_acc : (ImVec4){0.72f, 0.66f, 0.60f, 1.0f};
  ImDrawList_AddCircleFilled(dl, kc, kr, igColorConvertFloat4ToU32(kcol), 24);
}

static void draw_homepage_background_picker(tenv* env, float frame_height) {
  tuser_data* usr = env->usr;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  int selected = usrs->homepage_background;
  if (selected < 0 || selected > 7) selected = 5;

  char button_label[80];
  snprintf(button_label, sizeof button_label,
           "Background: %s##homepage_background_button",
           HOMEPAGE_BACKGROUND_NAMES[selected]);
  ImVec2 label_size;
  igCalcTextSize(&label_size, button_label,
                 strstr(button_label, "##"), true, -1.0f);
  float button_w = homepage_max(hp_toggle_w(),
                                label_size.x + style->FramePadding.x * 2.0f + 90.0f * g_hp_u);
  button_w = homepage_min(button_w,
                          env->ctx->size[0] - homepage_px(32.0f));
    igSetCursorPos(hp_toggle_cursor(0, button_w));
  if (igButton(button_label, (ImVec2){button_w, 64.0f * g_hp_u}))
    igOpenPopup_Str("Homepage Background", 0);
  hp_knob(false);

  float popup_w = homepage_min(homepage_px(350.0f),
                               env->ctx->size[0] - homepage_px(24.0f));
  igSetNextWindowSize((ImVec2){popup_w, 0.0f}, ImGuiCond_Appearing);
  if (!igBeginPopup("Homepage Background", ImGuiWindowFlags_NoSavedSettings))
    return;

  igSeparatorText("Homepage Background");
  igTextWrapped("The selected scene is previewed live. Only one photo is kept in memory.");
  igSpacing();
  igSetNextItemWidth(-1.0f);
  if (igCombo_Str_arr("##homepage_scene", &usrs->homepage_background,
                      HOMEPAGE_BACKGROUND_NAMES, 8, 8))
    save_user_settings(usrs);

  igBeginDisabled(usrs->homepage_background == 0);
  igText("Background blur");
  igSetNextItemWidth(-1.0f);
  igSliderFloat("##homepage_blur", &usrs->homepage_blur, 0.0f, 100.0f,
                "%.0f%%", ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) save_user_settings(usrs);
  igEndDisabled();

  igSpacing();
  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  float half = (avail.x - style->ItemSpacing.x) * 0.5f;
  if (igButton("Normal Vlither", (ImVec2){half, 0.0f})) {
    usrs->homepage_background = 0;
    save_user_settings(usrs);
  }
  igSameLine(0, style->ItemSpacing.x);
  if (igButton("Default Galaxy", (ImVec2){half, 0.0f})) {
    usrs->homepage_background = 5;
    save_user_settings(usrs);
  }
#ifdef ANDROID
  igSpacing();
  if (igButton("Upload from gallery", (ImVec2){-1, 0.0f})) {
    if (android_jni_request_custom_background()) {
      usrs->homepage_background = 7;
      save_user_settings(usrs);
    }
  }
  igTextWrapped("Pick a photo or a GIF from your phone. GIFs animate; "
                "it's shared with the skin editor and the in-game "
                "\"Custom (Upload)\" background too.");
#endif
  igEndPopup();
}

static void draw_snakey_rain_homepage(tenv *env, float frame_height) {
  if (!env || !env->usr || !env->ctx) return;
  user_settings *us = &env->usr->usrs;
    const float button_w = hp_toggle_w();
  char label[96];
  snprintf(label, sizeof label, "Snakey Rain: %s##snakey_rain_home",
           us->snakey_rain_enabled ? "ON" : "OFF");
  igSetCursorPos(hp_toggle_cursor(1, button_w));
  if (igButton(label, (ImVec2){button_w, 64.0f * g_hp_u}))
    env->usr->gdata.curr_screen = SNAKEY_RAIN_PANEL;
  hp_knob(us->snakey_rain_enabled);
  return;

  float popup_w = homepage_min(homepage_px(390.0f),
                               env->ctx->size[0] - homepage_px(24.0f));
  igSetNextWindowSize((ImVec2){popup_w, 0.0f}, ImGuiCond_Appearing);
  static bool s_cred_ok = false;
  if (!igBeginPopup("Snakey Rain Settings", ImGuiWindowFlags_NoSavedSettings)) {
    s_cred_ok = false;
    return;
  }

  igSeparatorText("Snakey Rain");
  if (igCollapsingHeader_TreeNodeFlags("How to use", ImGuiTreeNodeFlags_DefaultOpen)) {
    igTextWrapped("1. Snakey Rain must be ON (enable it below).");
    igTextWrapped("2. Join inactive servers (where fewer people are playing).");
    igTextWrapped("3. Click the \"Bots\" button at the top.");
    igSpacing();
  }
  bool enabled = us->snakey_rain_enabled;
  if (igCheckbox("Enable Snakey Rain", &enabled)) {
    us->snakey_rain_enabled = enabled;
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igSpacing();

  const bool cred_default =
      strcmp(us->snakey_rain_username, "snakeyuser") == 0 ||
      strcmp(us->snakey_rain_password, "wormfood") == 0;
  const bool cred_locked = cred_default && !s_cred_ok;
  const ImGuiInputTextFlags cred_flags =
      cred_locked ? ImGuiInputTextFlags_ReadOnly : ImGuiInputTextFlags_None;

  igBeginDisabled(!us->snakey_rain_enabled);
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##snakey_username", "Snakey Rain username",
                      us->snakey_rain_username,
                      sizeof us->snakey_rain_username,
                      cred_flags, NULL, NULL);
  if (cred_locked && igIsItemClicked(0))
    igOpenPopup_Str("Snakey Rain ID notice", 0);
  if (igIsItemDeactivatedAfterEdit()) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##snakey_password", "Snakey Rain password",
                      us->snakey_rain_password,
                      sizeof us->snakey_rain_password,
                      ImGuiInputTextFlags_Password | cred_flags, NULL, NULL);
  if (cred_locked && igIsItemClicked(0))
    igOpenPopup_Str("Snakey Rain ID notice", 0);
  if (igIsItemDeactivatedAfterEdit()) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igText("Maximum bots");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##snakey_max_bots", &us->snakey_rain_max_bots, 1, 1000,
              "%d", ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igText("Bot in-game name (max 24)");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##snakey_bot_name", "Name shown on bots",
                      us->snakey_rain_bot_name,
                      sizeof us->snakey_rain_bot_name,
                      ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemDeactivatedAfterEdit()) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igText("Bot skin code");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##snakey_bot_skin", "Skin string (same as extension)",
                      us->snakey_rain_bot_skin,
                      sizeof us->snakey_rain_bot_skin,
                      ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemDeactivatedAfterEdit()) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }
  igEndDisabled();

  if (cred_locked && us->snakey_rain_enabled)
    igTextDisabled("Tap username or password to change them.");

  igSetNextWindowPos((ImVec2){env->ctx->size[0] * 0.5f, env->ctx->size[1] * 0.5f},
                     ImGuiCond_Appearing, (ImVec2){0.5f, 0.5f});
  if (igBeginPopupModal("Snakey Rain ID notice", NULL,
                        ImGuiWindowFlags_AlwaysAutoResize |
                            ImGuiWindowFlags_NoSavedSettings)) {
    igPushTextWrapPos(homepage_px(320.0f));
    igTextWrapped("Use real account id otherwise bot will not spawn.");
    igPopTextWrapPos();
    igSpacing();
    if (igButton("OK", (ImVec2){homepage_px(150.0f), 0.0f})) {
      s_cred_ok = true;
      igCloseCurrentPopup();
    }
    igSameLine(0.0f, -1.0f);
    if (igButton("Cancel", (ImVec2){homepage_px(150.0f), 0.0f}))
      igCloseCurrentPopup();
    igEndPopup();
  }

  igSpacing();
  igTextWrapped("Credentials, bot name/skin, and the selected game server are sent to snakeyrain.com when bots start.");
  if (snakey_rain_enabled_at_start()) {
    igTextColored((ImVec4){0.35f, 1.0f, 0.55f, 1.0f},
                  "Active now.");
  } else if (us->snakey_rain_enabled) {
    igTextColored((ImVec4){1.0f, 0.85f, 0.35f, 1.0f},
                  "Enabled — will connect when you play.");
  }

  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  if (igButton("Close", (ImVec2){avail.x, 0.0f})) igCloseCurrentPopup();
  igEndPopup();
}

static void event_format_local_time(long long timestamp_ms,
                                    char *out, size_t cap) {
  if (!out || cap == 0) return;
  out[0] = 0;
  if (timestamp_ms <= 0) {
    snprintf(out, cap, "Not set");
    return;
  }
  time_t seconds = (time_t)(timestamp_ms / 1000LL);
  struct tm local_value;
#ifdef _WIN32
  localtime_s(&local_value, &seconds);
#else
  localtime_r(&seconds, &local_value);
#endif
  if (!strftime(out, cap, "%a, %d %b %Y - %I:%M %p", &local_value))
    snprintf(out, cap, "Time unavailable");
}

static void event_format_countdown(long long remaining_ms,
                                   char *out, size_t cap) {
  if (!out || cap == 0) return;
  long long total = remaining_ms > 0 ? remaining_ms / 1000LL : 0;
  long long days = total / 86400LL;
  long long hours = (total % 86400LL) / 3600LL;
  long long minutes = (total % 3600LL) / 60LL;
  long long seconds = total % 60LL;
  if (days > 0)
    snprintf(out, cap, "%lldd %02lld:%02lld:%02lld",
             days, hours, minutes, seconds);
  else
    snprintf(out, cap, "%02lld:%02lld:%02lld", hours, minutes, seconds);
}

static void join_server_address(tenv *env, const char *server_ip) {
  if (!env || !env->usr) return;
  if (!server_ip || !server_ip[0]) return;
  tuser_data *usr = env->usr;
  strncpy(usr->usrs.server_address, server_ip, MAX_SERVER_IP_LEN);
  usr->usrs.server_address[MAX_SERVER_IP_LEN] = 0;
  save_user_settings(&usr->usrs);
  usr->gdata.preview_active = false;
  usr->gdata.restart_req = false;
  usr->gdata.suppress_reconnect = false;
  game_data_reset(env);
  usr->gdata.conn = CONNECTING;
  usr->gdata.curr_screen = PLAYING;
  glfwSetTime(0);
  server_connect(env);
}

static void join_event(tenv *env, int index) {
  join_server_address(env, vlither_event_server_at(index));
}

/* Joins the replay server for replay `ri` and starts the replay in game. */
static void start_replay(tenv *env, int ri, const char *fallback_server) {
  char server[MAX_SERVER_IP_LEN + 1];
  if (ntl_replay_begin(env, ri, fallback_server, server, sizeof server))
    join_server_address(env, server);
}

static void start_community_replay(tenv *env, int ci) {
  char server[MAX_SERVER_IP_LEN + 1];
  if (ntl_replay_begin_community(env, ci, server, sizeof server))
    join_server_address(env, server);
}

static bool event_find_link(const char *text, char *out, size_t cap) {
  const char *p = text ? strstr(text, "https://") : NULL;
  if (!p) return false;
  size_t n = 0;
  while (p[n] && p[n] != ' ' && p[n] != '\n' && p[n] != ')' &&
         p[n] != '>' && n + 1 < cap) {
    out[n] = p[n];
    ++n;
  }
  out[n] = 0;
  return n > 8;
}

static ImVec4 ntl_tier_color(const char *tier) {
  if (!strcmp(tier, "high")) return (ImVec4){1.0f, 0.84f, 0.22f, 1.0f};
  if (!strcmp(tier, "medium")) return (ImVec4){0.38f, 0.86f, 1.0f, 1.0f};
  return (ImVec4){0.78f, 0.80f, 0.84f, 1.0f};
}

static bool any_event_live(long long now_ms) {
  int vcount = vlither_event_count();
  for (int i = 0; i < vcount; ++i) {
    long long s = vlither_event_start_at_ms(i);
    long long r = vlither_event_remove_at_ms(i);
    if (s > 0 && now_ms >= s && (r <= 0 || now_ms < r)) return true;
  }
  int ncount = vlither_ntl_event_count();
  for (int i = 0; i < ncount; ++i) {
    long long s = vlither_ntl_event_start_at_ms(i);
    long long e = vlither_ntl_event_end_at_ms(i);
    if (s > 0 && s <= now_ms && (e <= 0 || now_ms < e)) return true;
  }
  return false;
}

static void draw_event_badge(const char *text, ImVec4 bg, ImVec4 fg) {
  ImGuiStyle *st = igGetStyle();
  ImVec2 tsz;
  igCalcTextSize(&tsz, text, NULL, false, -1.0f);
  ImVec2 p;
  igGetCursorScreenPos(&p);
  float pad_x = homepage_px(10.0f), pad_y = homepage_px(4.0f);
  ImVec2 p1 = {p.x + tsz.x + pad_x * 2.0f, p.y + tsz.y + pad_y * 2.0f};
  ImDrawList *dl = igGetWindowDrawList();
  ImDrawList_AddRectFilled(dl, p, p1, igColorConvertFloat4ToU32(bg),
                           homepage_px(8.0f), 0);
  ImDrawList_AddText_Vec2(dl, (ImVec2){p.x + pad_x, p.y + pad_y},
                          igColorConvertFloat4ToU32(fg), text, NULL);
  igDummy((ImVec2){p1.x - p.x, p1.y - p.y});
  (void)st;
}

static void ntl_event_card(tenv *env, int i, int state, long long now_ms) {
  igPushID_Int(i);
  const long long start_ms = vlither_ntl_event_start_at_ms(i);
  const long long end_ms = vlither_ntl_event_end_at_ms(i);
  char title[128], start_text[96], end_text[96], countdown[64], prize[96];
  char date_only[32] = "";
  event_format_local_time(start_ms, start_text, sizeof start_text);
  event_format_local_time(end_ms, end_text, sizeof end_text);
  if (start_ms > 0) {
    time_t sec = (time_t)(start_ms / 1000LL);
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &sec);
#else
    localtime_r(&sec, &lt);
#endif
    strftime(date_only, sizeof date_only, "%d %b", &lt);
  }
  int num = vlither_ntl_event_number_at(i);
  if (num >= 0)
    snprintf(title, sizeof title, "%s #%d",
             vlither_ntl_event_type_at(i), num);
  else
    snprintf(title, sizeof title, "%s", vlither_ntl_event_type_at(i));

  ImVec4 card_bg = state == 0 ? (ImVec4){0.06f, 0.14f, 0.11f, 0.94f}
                 : state == 1 ? (ImVec4){0.08f, 0.11f, 0.18f, 0.94f}
                              : (ImVec4){0.06f, 0.08f, 0.12f, 0.85f};
  ImVec4 card_bd = state == 0 ? (ImVec4){0.18f, 0.85f, 0.50f, 0.65f}
                 : state == 1 ? (ImVec4){0.92f, 0.72f, 0.24f, 0.45f}
                              : (ImVec4){0.26f, 0.34f, 0.48f, 0.30f};
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 14.0f);
  igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, state == 0 ? 1.5f : 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f, 12.0f});
  igPushStyleColor_Vec4(ImGuiCol_ChildBg, card_bg);
  igPushStyleColor_Vec4(ImGuiCol_Border, card_bd);

  char card_id[32];
  snprintf(card_id, sizeof card_id, "##ntl_ev_card_%d", i);
  if (igBeginChild_Str(card_id, (ImVec2){-1.0f, 0.0f},
                       ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                       ImGuiWindowFlags_None)) {
    if (state == 0) {
      draw_event_badge("LIVE NOW", (ImVec4){0.12f, 0.62f, 0.36f, 0.95f},
                       (ImVec4){1, 1, 1, 1});
    } else if (state == 1) {
      event_format_countdown(start_ms - now_ms, countdown, sizeof countdown);
      char up_txt[80];
      snprintf(up_txt, sizeof up_txt, "STARTS IN %s", countdown);
      draw_event_badge(up_txt, (ImVec4){0.62f, 0.44f, 0.10f, 0.95f},
                       (ImVec4){1.0f, 0.94f, 0.74f, 1.0f});
    } else {
      draw_event_badge("ENDED", (ImVec4){0.22f, 0.25f, 0.32f, 0.90f},
                       (ImVec4){0.78f, 0.82f, 0.88f, 1.0f});
    }
    if (vlither_ntl_event_prize_text_at(i, prize, sizeof prize)) {
      igSameLine(0, homepage_px(8.0f));
      const char *tier = vlither_ntl_event_tier_at(i);
      char pbuf[112];
      if (tier[0])
        snprintf(pbuf, sizeof pbuf, "PRIZE: %s (%s)", prize, tier);
      else
        snprintf(pbuf, sizeof pbuf, "PRIZE: %s", prize);
      draw_event_badge(pbuf, (ImVec4){0.14f, 0.22f, 0.34f, 0.95f},
                       ntl_tier_color(tier));
    }
    if (date_only[0]) {
      igSameLine(0, homepage_px(8.0f));
      draw_event_badge(date_only, (ImVec4){0.14f, 0.18f, 0.26f, 0.85f},
                       (ImVec4){0.75f, 0.84f, 0.96f, 1.0f});
    }

    igSpacing();
    igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s", title);

    igTextColored((ImVec4){0.68f, 0.78f, 0.92f, 1.0f}, "Start: %s", start_text);
    if (end_ms > 0) {
      long long mins = (end_ms - start_ms) / 60000LL;
      if (mins > 0)
        igTextDisabled("End: %s  (%lld min)", end_text, mins);
      else
        igTextDisabled("End: %s", end_text);
    }
    const char *server = vlither_ntl_event_server_at(i);
    if (server[0] || vlither_ntl_event_people_at(i) > 0) {
      if (server[0] && vlither_ntl_event_people_at(i) > 0)
        igTextColored((ImVec4){0.55f, 0.86f, 0.95f, 1.0f},
                      "Server: %s   |   Players: %d", server,
                      vlither_ntl_event_people_at(i));
      else if (server[0])
        igTextColored((ImVec4){0.55f, 0.86f, 0.95f, 1.0f},
                      "Server: %s", server);
      else
        igText("Players: %d", vlither_ntl_event_people_at(i));
    }

    const char *desc = vlither_ntl_event_description_at(i);
    if (desc[0]) {
      igSpacing();
      if (igCollapsingHeader_TreeNodeFlags("Details & Rules", 0)) {
        igPushTextWrapPos(0.0f);
        igTextWrapped("%s", desc);
        igPopTextWrapPos();
        char link[200];
        if (event_find_link(desc, link, sizeof link) &&
            igButton("Open registration link", (ImVec2){0, 0}))
          android_jni_open_url(link);
      }
    }
    if (server[0] && state != 2) {
      igSpacing();
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            state == 0
                                ? (ImVec4){0.14f, 0.65f, 0.38f, 0.95f}
                                : (ImVec4){0.18f, 0.44f, 0.78f, 0.95f});
      if (igButton(state == 0 ? "Join Event" : "Join early",
                   (ImVec2){homepage_px(170.0f), 0}))
        join_server_address(env, server);
      igPopStyleColor(1);
      igSameLine(0, homepage_px(8.0f));
      if (igButton("Copy server", (ImVec2){homepage_px(145.0f), 0}))
        igSetClipboardText(server);
    }
    if (state == 2) {
      int ri = ntl_replay_find_for_event(start_ms,
                                         vlither_ntl_event_game_at(i));
      if (ri >= 0) {
        igSpacing();
        igPushStyleColor_Vec4(ImGuiCol_Button,
                              (ImVec4){0.62f, 0.30f, 0.10f, 0.95f});
        if (igButton("Replay", (ImVec2){homepage_px(170.0f), 0}))
          start_replay(env, ri, server);
        igPopStyleColor(1);
        const char *win = ntl_replay_winner_at(ri);
        if (win[0]) {
          igSameLine(0, homepage_px(8.0f));
          igTextColored((ImVec4){1.0f, 0.84f, 0.42f, 1.0f}, "Winner: %s", win);
        }
      }
    }
  }
  igEndChild();
  igPopStyleColor(2);
  igPopStyleVar(3);
  igSpacing();
  igPopID();
}

static void ntl_replays_tab(tenv *env) {
  static int s_rp_subtab = 0;
  ntl_replay_community_ensure_loaded();
  ImGuiStyle *st = igGetStyle();
  ImVec2 rav;
  igGetContentRegionAvail(&rav);
  float sb_w = (rav.x - st->ItemSpacing.x) * 0.5f;
  if (s_rp_subtab == 0)
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.62f, 0.30f, 0.10f, 0.95f});
  if (igButton("Event Replays##rp_st0", (ImVec2){sb_w, 0})) s_rp_subtab = 0;
  if (s_rp_subtab == 0) igPopStyleColor(1);
  igSameLine(0, st->ItemSpacing.x);
  if (s_rp_subtab == 1)
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.18f, 0.48f, 0.72f, 0.95f});
  if (igButton("Community Replays##rp_st1", (ImVec2){sb_w, 0})) s_rp_subtab = 1;
  if (s_rp_subtab == 1) igPopStyleColor(1);
  igSeparator();
  if (s_rp_subtab == 0) {
      igTextWrapped("Watch finished events. Tapping Watch joins the replay server "
                    "and starts the replay for you only.");
      if (ntl_replay_count() <= 0) {
        igTextDisabled("%s", ntl_replay_status());
      } else {
        for (int i = 0; i < ntl_replay_count(); ++i) {
          igPushID_Int(100000 + i);
          long long t0 = ntl_replay_t0_ms_at(i);
          char when[64] = "";
          if (t0 > 0) {
            time_t sec = (time_t)(t0 / 1000LL);
            struct tm lt;
#ifdef _WIN32
            localtime_s(&lt, &sec);
#else
            localtime_r(&sec, &lt);
#endif
            strftime(when, sizeof when, "%d %b, %H:%M", &lt);
          }
          igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s",
                        ntl_replay_game_name_at(i));
          igSameLine(0, homepage_px(10.0f));
          igTextDisabled("%s  |  %s", when, ntl_replay_node_name_at(i));
          const char *win = ntl_replay_winner_at(i);
          int pl = ntl_replay_players_at(i);
          if (pl > 0 || win[0]) {
            igTextColored((ImVec4){0.55f, 0.86f, 0.95f, 1.0f}, "Players: %d", pl);
            if (win[0]) {
              igSameLine(0, homepage_px(10.0f));
              igTextColored((ImVec4){1.0f, 0.84f, 0.42f, 1.0f}, "Winner: %s", win);
            }
          }
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.62f, 0.30f, 0.10f, 0.95f});
          if (igButton("Watch", (ImVec2){homepage_px(150.0f), 0}))
            start_replay(env, i, NULL);
          igPopStyleColor(1);
          igSeparator();
          igPopID();
        }
      }
  } else {
      igTextWrapped("Clips saved by the community on NTL servers. Tapping Watch "
                    "plays the clip for you only.");
      if (ntl_replay_community_count() <= 0) {
        igTextDisabled("%s", ntl_replay_community_status());
      } else {
        for (int i = 0; i < ntl_replay_community_count(); ++i) {
          igPushID_Int(200000 + i);
          const char *title = ntl_replay_community_title_at(i);
          const char *name = ntl_replay_community_name_at(i);
          const char *node = ntl_replay_community_node_at(i);
          int dur_s = (ntl_replay_community_dur_ms_at(i) + 500) / 1000;
          int kills = ntl_replay_community_kills_at(i);
          int deaths = ntl_replay_community_deaths_at(i);
          bool has_me = ntl_replay_community_has_me_at(i);
          int slithers = ntl_replay_community_slithers_at(i);
          if (title[0]) {
            igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s", title);
            igTextDisabled("%s  |  %s%s%d s", name, node,
                           dur_s > 0 ? ", " : "", dur_s);
          } else {
            igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s", name);
            igSameLine(0, homepage_px(10.0f));
            igTextDisabled("%s%s%d s", node, dur_s > 0 ? ", " : "", dur_s);
          }
          if (kills >= 0) {
            char mline[128];
            if (has_me && slithers > 0)
              snprintf(mline, sizeof mline, "%d kill%s, %d death%s - %d slithers",
                       kills, kills == 1 ? "" : "s", deaths,
                       deaths == 1 ? "" : "s", slithers);
            else if (has_me)
              snprintf(mline, sizeof mline, "%d kill%s, %d death%s", kills,
                       kills == 1 ? "" : "s", deaths, deaths == 1 ? "" : "s");
            else if (slithers > 0)
              snprintf(mline, sizeof mline, "%d kill%s - %d slithers", kills,
                       kills == 1 ? "" : "s", slithers);
            else
              snprintf(mline, sizeof mline, "%d kill%s", kills,
                       kills == 1 ? "" : "s");
            igTextColored((ImVec4){0.55f, 0.86f, 0.95f, 1.0f}, "%s", mline);
          }
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.18f, 0.48f, 0.72f, 0.95f});
          if (igButton("Watch##comm", (ImVec2){homepage_px(150.0f), 0}))
            start_community_replay(env, i);
          igPopStyleColor(1);
          igSeparator();
          igPopID();
        }
      }
  }
}

static void ntl_events_section(tenv *env, long long now_ms) {
  static int s_ev_tab = 0;
  ntl_replay_ensure_loaded();
  igSpacing();
  igTextColored((ImVec4){0.45f, 0.88f, 0.70f, 1.0f}, "Events");
  const int total = vlither_ntl_event_count();
  if (total <= 0) {
    igTextWrapped("%s", vlither_ntl_events_status());
    /* No events loaded: replays are still watchable. */
    igSpacing();
    igTextColored((ImVec4){0.95f, 0.62f, 0.30f, 1.0f}, "Replays");
    ntl_replays_tab(env);
    return;
  }
  int live = 0, upcoming = 0, past = 0, players = 0, counted = 0;
  for (int i = 0; i < total; ++i) {
    long long s = vlither_ntl_event_start_at_ms(i);
    long long e = vlither_ntl_event_end_at_ms(i);
    if (s > now_ms) ++upcoming;
    else if (e <= 0 || now_ms < e) ++live;
    else ++past;
    if (vlither_ntl_event_people_at(i) > 0) {
      players += vlither_ntl_event_people_at(i);
      ++counted;
    }
  }
  char stat_buf[48];
  snprintf(stat_buf, sizeof stat_buf, "%d LIVE", live);
  draw_event_badge(stat_buf,
                   live > 0 ? (ImVec4){0.12f, 0.56f, 0.34f, 0.95f}
                            : (ImVec4){0.14f, 0.17f, 0.24f, 0.85f},
                   live > 0 ? (ImVec4){1, 1, 1, 1}
                            : (ImVec4){0.70f, 0.76f, 0.85f, 1.0f});
  igSameLine(0, homepage_px(8.0f));
  snprintf(stat_buf, sizeof stat_buf, "%d UPCOMING", upcoming);
  draw_event_badge(stat_buf,
                   upcoming > 0 ? (ImVec4){0.54f, 0.38f, 0.08f, 0.95f}
                                : (ImVec4){0.14f, 0.17f, 0.24f, 0.85f},
                   upcoming > 0 ? (ImVec4){1.0f, 0.92f, 0.68f, 1.0f}
                                : (ImVec4){0.70f, 0.76f, 0.85f, 1.0f});
  igSameLine(0, homepage_px(8.0f));
  snprintf(stat_buf, sizeof stat_buf, "%d PAST", past);
  draw_event_badge(stat_buf, (ImVec4){0.14f, 0.17f, 0.24f, 0.85f},
                   (ImVec4){0.75f, 0.80f, 0.88f, 1.0f});
  if (counted > 0) {
    igSameLine(0, homepage_px(8.0f));
    snprintf(stat_buf, sizeof stat_buf, "AVG %d PLAYERS", players / counted);
    draw_event_badge(stat_buf, (ImVec4){0.14f, 0.22f, 0.34f, 0.85f},
                     (ImVec4){0.62f, 0.86f, 1.0f, 1.0f});
  }
  igSpacing();

  {
    ImGuiStyle *st = igGetStyle();
    ImVec2 tav;
    igGetContentRegionAvail(&tav);
    float tb_w = (tav.x - st->ItemSpacing.x * 2.0f) / 3.0f;
    if (s_ev_tab == 0)
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.54f, 0.36f, 0.95f});
    if (igButton("Live & Upcoming##ev_t0", (ImVec2){tb_w, 0})) s_ev_tab = 0;
    if (s_ev_tab == 0) igPopStyleColor(1);
    igSameLine(0, st->ItemSpacing.x);
    if (s_ev_tab == 1)
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.22f, 0.36f, 0.58f, 0.95f});
    if (igButton("Past##ev_t1", (ImVec2){tb_w, 0})) s_ev_tab = 1;
    if (s_ev_tab == 1) igPopStyleColor(1);
    igSameLine(0, st->ItemSpacing.x);
    if (s_ev_tab == 2)
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.62f, 0.30f, 0.10f, 0.95f});
    if (igButton("Replays##ev_t2", (ImVec2){tb_w, 0})) s_ev_tab = 2;
    if (s_ev_tab == 2) igPopStyleColor(1);
    igSeparator();

    if (s_ev_tab == 0) {
      bool any = false;
      for (int i = 0; i < total; ++i) {
        long long s = vlither_ntl_event_start_at_ms(i);
        long long e = vlither_ntl_event_end_at_ms(i);
        if (s <= now_ms && e > 0 && now_ms >= e) continue;
        if (s <= now_ms) { ntl_event_card(env, i, 0, now_ms); any = true; }
      }
      for (int i = total - 1; i >= 0; --i) {
        if (vlither_ntl_event_start_at_ms(i) > now_ms) {
          ntl_event_card(env, i, 1, now_ms);
          any = true;
        }
      }
      if (!any) igTextDisabled("Nothing live or scheduled right now.");
    } else if (s_ev_tab == 1) {
      bool any = false;
      for (int i = 0; i < total; ++i) {
        long long s = vlither_ntl_event_start_at_ms(i);
        long long e = vlither_ntl_event_end_at_ms(i);
        if (s <= now_ms && e > 0 && now_ms >= e) {
          ntl_event_card(env, i, 2, now_ms);
          any = true;
        }
      }
      if (!any) igTextDisabled("No past events yet.");
    } else {
      ntl_replays_tab(env);
    }
  }
}

void ui_events_panel(tenv *env) {
  if (!env || !env->usr) return;
  tuser_data *usr = env->usr;
  tcontext *ctx = env->ctx;
  ImGuiStyle *style = igGetStyle();

  igPushFont(usr->imgui_data.regular_font[usr->usrs.ui_font_size],
             usr->imgui_data.regular_font[usr->usrs.ui_font_size]->LegacySize);

  float panel_w = ctx->size[0] * 0.88f;
  float panel_h = ctx->size[1] * 0.86f;
  if (panel_w > 1180.0f) panel_w = 1180.0f;
  if (panel_h > ctx->size[1] - 32.0f) panel_h = ctx->size[1] - 32.0f;
  if (panel_w < 320.0f) panel_w = ctx->size[0] - 20.0f;
  if (panel_h < 320.0f) panel_h = ctx->size[1] - 20.0f;
  float panel_x = (ctx->size[0] - panel_w) * 0.5f;
  float panel_y = (ctx->size[1] - panel_h) * 0.5f;

  igSetCursorPos((ImVec2){panel_x, panel_y});
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 18.0f);
  igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){18.0f, 16.0f});
  igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 8.0f);
  igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                        (ImVec4){0.04f, 0.06f, 0.11f, 0.90f});
  igPushStyleColor_Vec4(ImGuiCol_Border,
                        (ImVec4){0.24f, 0.48f, 0.88f, 0.45f});
  igPushStyleColor_Vec4(ImGuiCol_Separator,
                        (ImVec4){0.28f, 0.42f, 0.63f, 0.38f});

  if (igBeginChild_Str("events_panel_root", (ImVec2){panel_w, panel_h},
                       ImGuiChildFlags_Borders,
                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav)) {
    const long long now_ms = event_now_ms();
    igTextColored((ImVec4){0.50f, 0.78f, 1.0f, 1.0f}, "Events");
    if (any_event_live(now_ms)) {
      igSameLine(0, homepage_px(10.0f));
      draw_event_badge("EVENT LIVE", (ImVec4){0.12f, 0.62f, 0.36f, 0.95f},
                       (ImVec4){1, 1, 1, 1});
    }
    igTextDisabled("Times below use your device's local timezone.");
    ImVec2 nav_avail;
    igGetContentRegionAvail(&nav_avail);
    float nav_w = (nav_avail.x - style->ItemSpacing.x) * 0.5f;
    if (igButton("Back to homepage##events", (ImVec2){nav_w, 0})) {
      usr->gdata.curr_screen = TITLE_SCREEN;
      igEndChild();
      igPopStyleColor(3);
      igPopStyleVar(4);
      igPopFont();
      return;
    }
    igSameLine(0, style->ItemSpacing.x);
    if (igButton("Refresh events", (ImVec2){nav_w, 0})) {
      vlither_event_refresh();
      vlither_ntl_events_refresh();
      ntl_replay_refresh();
      ntl_replay_community_refresh();
    }
    {
      const char *err = ntl_replay_last_error();
      if (err && err[0])
        igTextColored((ImVec4){1.0f, 0.62f, 0.45f, 1.0f}, "Replay: %s", err);
    }
    igSeparator();

    igBeginChild_Str("##events_full_page_scroll", (ImVec2){0, 0},
                     ImGuiChildFlags_None,
                     ImGuiWindowFlags_AlwaysVerticalScrollbar);
    int count = vlither_event_count();
    if (count <= 0) {
      igTextWrapped("%s", vlither_event_status());
    }
    for (int i = 0; i < count; ++i) {
      igPushID_Int(i);
      const long long start_ms = vlither_event_start_at_ms(i);
      const long long end_ms = vlither_event_end_at_ms(i);
      const long long remove_ms = vlither_event_remove_at_ms(i);
      const bool live = start_ms > 0 && now_ms >= start_ms &&
                        (remove_ms <= 0 || now_ms < remove_ms);
      char start_text[96], end_text[96], countdown[64];
      event_format_local_time(start_ms, start_text, sizeof start_text);
      event_format_local_time(end_ms, end_text, sizeof end_text);

      igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 14.0f);
      igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, live ? 1.5f : 1.0f);
      igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f, 12.0f});
      igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                            live ? (ImVec4){0.06f, 0.14f, 0.11f, 0.94f}
                                 : (ImVec4){0.08f, 0.11f, 0.18f, 0.94f});
      igPushStyleColor_Vec4(ImGuiCol_Border,
                            live ? (ImVec4){0.18f, 0.85f, 0.50f, 0.65f}
                                 : (ImVec4){0.28f, 0.48f, 0.82f, 0.42f});
      char vcard_id[32];
      snprintf(vcard_id, sizeof vcard_id, "##vl_ev_card_%d", i);
      if (igBeginChild_Str(
              vcard_id, (ImVec2){-1.0f, 0.0f},
              ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
              ImGuiWindowFlags_None)) {
        if (live) {
          draw_event_badge("LIVE NOW", (ImVec4){0.12f, 0.62f, 0.36f, 0.95f},
                           (ImVec4){1, 1, 1, 1});
        } else if (start_ms > now_ms) {
          event_format_countdown(start_ms - now_ms, countdown,
                                 sizeof countdown);
          char up_txt[80];
          snprintf(up_txt, sizeof up_txt, "STARTS IN %s", countdown);
          draw_event_badge(up_txt, (ImVec4){0.62f, 0.44f, 0.10f, 0.95f},
                           (ImVec4){1.0f, 0.94f, 0.74f, 1.0f});
        }
        igSameLine(0, homepage_px(8.0f));
        draw_event_badge(vlither_event_country_at(i),
                         (ImVec4){0.14f, 0.22f, 0.34f, 0.95f},
                         (ImVec4){0.72f, 0.86f, 1.0f, 1.0f});

        igSpacing();
        igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s",
                      vlither_event_name_at(i));
        igTextColored((ImVec4){0.68f, 0.78f, 0.92f, 1.0f}, "Start: %s",
                      start_text);
        if (end_ms > 0) igTextDisabled("End: %s", end_text);
        igTextColored((ImVec4){0.98f, 0.84f, 0.32f, 1.0f}, "Prize: %s",
                      vlither_event_prize_at(i));
        igTextColored((ImVec4){0.55f, 0.86f, 0.95f, 1.0f}, "Server: %s",
                      vlither_event_server_at(i));
        igTextDisabled("%d player%s interested",
                       vlither_event_interested_count_at(i),
                       vlither_event_interested_count_at(i) == 1 ? "" : "s");
        igSpacing();
        igTextColored((ImVec4){0.72f, 0.80f, 0.94f, 1.0f}, "Rules");
        igPushTextWrapPos(0.0f);
        igTextWrapped("%s", vlither_event_rules_at(i));
        igPopTextWrapPos();
        igSpacing();

        bool interested = vlither_event_interested_at(i);
        if (interested)
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.12f, 0.58f, 0.38f, 0.95f});
        if (igButton(interested ? "Interested - ON" : "Interested",
                     (ImVec2){homepage_px(180.0f), 0}))
          vlither_event_set_interested(i, !interested);
        if (interested) igPopStyleColor(1);

        if (interested) {
          igSameLine(0, homepage_px(8.0f));
          if (igButton("Join Event", (ImVec2){homepage_px(180.0f), 0}))
            join_event(env, i);
        } else {
          igTextDisabled(
              "Turn on Interested to unlock one-tap joining and reminders.");
        }
      }
      igEndChild();
      igPopStyleColor(2);
      igPopStyleVar(3);
      igSpacing();
      igPopID();
    }
    ntl_events_section(env, now_ms);
    igEndChild();
  }
  igEndChild();
  igPopStyleColor(3);
  igPopStyleVar(4);
  igPopFont();
}

static void draw_privacy_policy_popup(tenv *env) {
  if (!env || !env->usr) return;
  tuser_data *usr = env->usr;
  ImGuiViewport *vp = igGetMainViewport();
  ImGuiStyle *style = igGetStyle();

  float popup_w = vp->WorkSize.x * 0.82f;
  float popup_h = vp->WorkSize.y * 0.78f;
  if (popup_w < homepage_px(330.0f))
    popup_w = vp->WorkSize.x - homepage_px(20.0f);
  if (popup_w > homepage_px(760.0f)) popup_w = homepage_px(760.0f);
  if (popup_h < homepage_px(360.0f))
    popup_h = vp->WorkSize.y - homepage_px(20.0f);
  if (popup_h > homepage_px(680.0f)) popup_h = homepage_px(680.0f);
  igSetNextWindowSize((ImVec2){popup_w, popup_h}, ImGuiCond_Appearing);

  if (!igBeginPopupModal("Privacy & Policy", NULL,
                         ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse))
    return;

  igPushFont(usr->imgui_data.regular_font[usr->usrs.ui_font_size],
             usr->imgui_data.regular_font[usr->usrs.ui_font_size]->LegacySize);

  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  float tab_w = avail.x;
  if (igButton("Vlither Tags", (ImVec2){tab_w, 0})) g_privacy_section = 0;
  if (igButton("About Vlither Android", (ImVec2){tab_w, 0})) g_privacy_section = 1;
  igSeparator();

  float close_h = igGetFrameHeight() + style->ItemSpacing.y * 2.0f;
  igBeginChild_Str("##privacy_policy_body", (ImVec2){0, -close_h},
                   ImGuiChildFlags_None,
                   ImGuiWindowFlags_AlwaysVerticalScrollbar);
  igPushTextWrapPos(0.0f);
  if (g_privacy_section == 0) {
    igTextColored((ImVec4){0.45f, 0.75f, 1.0f, 1.0f},
                  "Vlither Tags - Terms & Conditions");
    igSpacing();
    igBulletText("Each user receives one tag upload at no charge.");
    igBulletText("Each additional tag costs $25. This is a one-time fee for that tag and covers it for its lifetime while the service remains available.");
    igBulletText("Abuse of the free-upload allowance is not permitted. This includes creating fake or duplicate accounts to claim extra free tags. If abuse is confirmed, all associated tags will be deleted.");
    igBulletText("Submitting a tag confirms that you have read and accepted these terms.");
    igBulletText("If Vlither Android is discontinued or the service shuts down in the future, we are not responsible for the continued availability of tags or for previously paid tag fees.");
    igSpacing();
    igTextWrapped("Questions? Contact Lucky, a Staff member, or another authorized team member before submitting or purchasing a tag.");
#ifdef ANDROID
    igSpacing();
    if (igButton("Discord Support", (ImVec2){homepage_px(180.0f), 0}))
      android_jni_open_url("https://discord.gg/CJEeSScTJs");
#endif
  } else {
    igTextColored((ImVec4){0.45f, 0.75f, 1.0f, 1.0f},
                  "About Vlither Android");
    igSpacing();
    igTextWrapped(
        "Vlither Android is a highly optimized Android port of Vlither, which was originally designed for PC. Lucky ported Vlither to Android and added mobile-specific controls, interface improvements, and additional features.");
    igSpacing();
    igTextWrapped(
        "The Android build is designed to deliver smooth gameplay and target the highest stable frame rate supported by your device and its current performance limits.");
    igSpacing();
    igTextWrapped(
        "Vlither is an open-source mod. The Android project builds on that foundation while adapting the experience for phones, tablets, touch controls, and optional physical mouse and keyboard input.");
  }
  igPopTextWrapPos();
  igEndChild();

  igSeparator();
  if (igButton("Close", (ImVec2){-1, 0})) igCloseCurrentPopup();
  igPopFont();
  igEndPopup();
}

#ifdef ANDROID
#define SUPPORT_PAYPAL_HANDLE "@Vlitherandroid"
#define SUPPORT_PAYPAL_URL    "https://www.paypal.me/Vlitherandroid"
#define SUPPORT_UPI_ID        "luckyy623@ibl"
#define SUPPORT_UPI_URL       "upi://pay?pa=luckyy623@ibl&pn=Vlither%20Android&cu=INR"

static int    g_support_copied    = 0;
static double g_support_copied_at = 0.0;

static void support_row(const char *title, const char *note, const char *value,
                        int idx, const char *open_label, const char *open_url) {
  char label[64];
  igTextColored((ImVec4){0.45f, 0.75f, 1.0f, 1.0f}, "%s", title);
  if (note && note[0])
    igTextColored((ImVec4){0.62f, 0.62f, 0.68f, 1.0f}, "%s", note);
  igSpacing();
  igText("%s", value);
  igSpacing();

  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  ImGuiStyle *style = igGetStyle();
  float half = (avail.x - style->ItemSpacing.x) * 0.5f;

  bool just_copied = g_support_copied == idx &&
                     (igGetTime() - g_support_copied_at) < 2.0;
  snprintf(label, sizeof label, "%s##support_copy_%d",
           just_copied ? "Copied!" : "Copy", idx);
  if (igButton(label, (ImVec2){half, 0})) {
    android_jni_set_clipboard_text(value);
    g_support_copied    = idx;
    g_support_copied_at = igGetTime();
  }
  igSameLine(0.0f, -1.0f);
  snprintf(label, sizeof label, "%s##support_open_%d", open_label, idx);
  if (igButton(label, (ImVec2){half, 0})) android_jni_open_url(open_url);
}

static void draw_support_popup(tenv *env) {
  if (!env || !env->usr) return;
  tuser_data *usr = env->usr;
  ImGuiViewport *vp = igGetMainViewport();

  float popup_w = vp->WorkSize.x * 0.72f;
  if (popup_w < homepage_px(330.0f))
    popup_w = vp->WorkSize.x - homepage_px(20.0f);
  if (popup_w > homepage_px(640.0f)) popup_w = homepage_px(640.0f);
  igSetNextWindowSize((ImVec2){popup_w, 0.0f}, ImGuiCond_Appearing);

  if (!igBeginPopupModal("Support Vlither", NULL,
                         ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_AlwaysAutoResize))
    return;

  igPushFont(usr->imgui_data.regular_font[usr->usrs.ui_font_size],
             usr->imgui_data.regular_font[usr->usrs.ui_font_size]->LegacySize);

  igPushTextWrapPos(0.0f);
  igText("Made by Lucky. Vlither Android is free - if you enjoy it, you can "
         "support its development. Totally optional, and thank you!");
  igPopTextWrapPos();
  igSeparator();

  support_row("PayPal", "Worldwide", SUPPORT_PAYPAL_HANDLE, 1,
              "Open PayPal", SUPPORT_PAYPAL_URL);
  igSeparator();
  support_row("UPI", "India only", SUPPORT_UPI_ID, 2,
              "Open UPI app", SUPPORT_UPI_URL);
  igSeparator();

  if (igButton("Close", (ImVec2){-1, 0})) igCloseCurrentPopup();
  igPopFont();
  igEndPopup();
}

static double g_logs_saved_at = -10.0;

static void draw_logs_popup(tenv *env) {
  if (!env || !env->usr) return;
  tuser_data *usr = env->usr;
  user_settings *usrs = &usr->usrs;
  ImGuiViewport *vp = igGetMainViewport();

  float popup_w = vp->WorkSize.x * 0.80f;
  if (popup_w < homepage_px(330.0f))
    popup_w = vp->WorkSize.x - homepage_px(20.0f);
  if (popup_w > homepage_px(700.0f)) popup_w = homepage_px(700.0f);
  igSetNextWindowSize((ImVec2){popup_w, 0.0f}, ImGuiCond_Appearing);

  if (!igBeginPopupModal("Logs", NULL,
                         ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_AlwaysAutoResize))
    return;

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  igTextColored((ImVec4){1.0f, 0.82f, 0.30f, 1.0f}, "Logs");
  igPushTextWrapPos(0.0f);
  igTextDisabled("This is server joining logs. If you can't join a server, "
                 "just download the logs and share them with the developer "
                 "of the mod or any AI.");
  igTextDisabled("Logs are kept only while the game is open. They are "
                 "deleted when you restart the game.");
  igPopTextWrapPos();
  igSeparator();

  static char text[32768];
  size_t len = net_log_snapshot(text, sizeof text);
  int lines = net_log_count();
  igText("%d log lines", lines);

  float box_h = vp->WorkSize.y * 0.38f;
  if (box_h < homepage_px(140.0f)) box_h = homepage_px(140.0f);
  igBeginChild_Str("##server_join_logs", (ImVec2){-1, box_h},
                   ImGuiChildFlags_Borders,
                   ImGuiWindowFlags_HorizontalScrollbar);
  if (len == 0) {
    igTextDisabled("No server joining logs yet. Try joining a server first.");
  } else {
    igTextUnformatted(text, text + len);
  }
  igEndChild();

  bool just_saved = (igGetTime() - g_logs_saved_at) < 3.0;
  char dl_label[48];
  snprintf(dl_label, sizeof dl_label, "%s##logs_download",
           just_saved ? "Saving..." : "Download logs");
  ImVec2 logs_avail;
  igGetContentRegionAvail(&logs_avail);
  float half_w = (logs_avail.x - igGetStyle()->ItemSpacing.x) * 0.5f;
  if (igButton(dl_label, (ImVec2){half_w, 0}) && len > 0) {
#ifdef ANDROID
    android_jni_save_log_text(text);
#else
    {
      FILE *lf = fopen("Vlither_server_join_logs.txt", "w");
      if (lf) { fputs(text, lf); fclose(lf); }
    }
#endif
    g_logs_saved_at = igGetTime();
  }
  igSameLine(0, -1);
  if (igButton("Delete logs##logs_delete", (ImVec2){-1, 0}))
    net_log_clear();

  if (igButton("Close##logs_close", (ImVec2){-1, 0})) igCloseCurrentPopup();
  igPopFont();
  igEndPopup();
}

static double g_bd_uid_copied_at = -10.0;

static void draw_battledome_popup(tenv *env) {
  if (!env || !env->usr) return;
  tuser_data *usr = env->usr;
  user_settings *usrs = &usr->usrs;
  ImGuiViewport *vp = igGetMainViewport();

  float popup_w = vp->WorkSize.x * 0.72f;
  if (popup_w < homepage_px(330.0f))
    popup_w = vp->WorkSize.x - homepage_px(20.0f);
  if (popup_w > homepage_px(640.0f)) popup_w = homepage_px(640.0f);
  igSetNextWindowSize((ImVec2){popup_w, 0.0f}, ImGuiCond_Appearing);

  if (!igBeginPopupModal("Battledome", NULL,
                         ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_AlwaysAutoResize))
    return;

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  igTextColored((ImVec4){1.0f, 0.82f, 0.30f, 1.0f}, "Battledome");
  igPushTextWrapPos(0.0f);
  igTextDisabled("These options work on Battledome servers. Add a server IP "
                 "below to use the same rules on that server too.");
  igPopTextWrapPos();
  igSeparator();

  /* Player userid: exactly the id the "!id" chat command prints. */
  ensure_bd_client_id(usrs);
  igText("Your userid");
  igTextColored((ImVec4){1.0f, 0.82f, 0.30f, 1.0f}, "%s",
                usrs->bd_client_id);
  igPushTextWrapPos(0.0f);
  igTextDisabled("This is your userid for custom servers");
  igPopTextWrapPos();
  {
    bool just_copied = (igGetTime() - g_bd_uid_copied_at) < 2.0;
    char copy_label[40];
    snprintf(copy_label, sizeof copy_label, "%s##bd_copy_uid",
             just_copied ? "Copied!" : "Copy userid");
    if (igButton(copy_label, (ImVec2){-1, 0}) && usrs->bd_client_id[0]) {
#ifdef ANDROID
      android_jni_set_clipboard_text(usrs->bd_client_id);
#else
      igSetClipboardText(usrs->bd_client_id);
#endif
      g_bd_uid_copied_at = igGetTime();
    }
  }
  igSeparator();

  bool clean_lines = user_clean_lines(usrs);
  if (igCheckbox("Clean lines", &clean_lines)) {
    user_set_clean_lines(usrs, clean_lines);
    save_user_settings(usrs);
  }
  if (igIsItemHovered(0))
    igSetTooltip("Hides the food dots a Battledome server uses to draw rings, boxes and lines, and draws clean lines instead.");

  bool clean_text = user_clean_text(usrs);
  if (igCheckbox("Clean text", &clean_text)) {
    user_set_clean_text(usrs, clean_text);
    save_user_settings(usrs);
  }
  if (igIsItemHovered(0))
    igSetTooltip("Hides the food dots a Battledome server uses to write texts, and draws clean text instead.");
  igSeparator();

  igText("Built-in servers (they receive your userid)");
  for (int i = 0; i < server_bd_id_builtin_count(); i++)
    igBulletText("%s", server_bd_id_builtin_get(i));
  igSeparator();

  igText("Servers you added (they receive your userid too)");
  int n = bd_user_server_count();
  if (n == 0) igTextDisabled("None added yet.");
  for (int i = 0; i < n; i++) {
    igPushID_Int(i);
    igText("%s", bd_user_server_get(i));
    igSameLine(0, -1);
    if (igButton("Remove", (ImVec2){0, 0})) {
      bd_user_server_remove(i);
      igPopID();
      break;
    }
    igPopID();
  }

  static char add_buf[BD_USER_SERVER_LEN];
  static bool add_failed = false;
  igSetNextItemWidth(-igGetFrameHeight() * 3.2f);
  igInputTextWithHint("##bd_add", "ip:port  e.g. 1.2.3.4:444", add_buf,
                      sizeof add_buf, ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemEdited()) add_failed = false;
  igSameLine(0, -1);
  if (igButton("Add##bd_add_btn", (ImVec2){-1, 0})) {
    if (bd_user_server_add(add_buf)) {
      add_buf[0] = 0;
      add_failed = false;
    } else {
      add_failed = true;
    }
  }
  if (add_failed)
    igTextColored((ImVec4){1.0f, 0.45f, 0.35f, 1.0f},
                  "Enter a valid IP (and port) that is not already added.");
  igSeparator();

  if (igButton("Close", (ImVec2){-1, 0})) igCloseCurrentPopup();
  igPopFont();
  igEndPopup();
}
#endif

void ui_title_screen_init(tenv* env) {}

#ifdef ANDROID
static void draw_homepage_orientation_button(tenv* env, float frame_height) {
  static const char* const names[2] = {"Landscape", "Portrait"};
  static int mode = 0;
  static bool mode_known = false;
  if (!mode_known) {
    int saved = android_jni_get_screen_orientation_mode();
    mode = saved == 2 ? 1 : 0;
    mode_known = true;
  }

    const float button_w = hp_toggle_w();
  char label[64];
  snprintf(label, sizeof label, "Screen: %s##homepage_orientation", names[mode]);
  igSetCursorPos(hp_toggle_cursor(2, button_w));
  if (igButton(label, (ImVec2){button_w, 64.0f * g_hp_u})) {
    int next = mode ? 0 : 1;
    if (android_jni_set_screen_orientation_mode(next ? 2 : 1)) mode = next;
  }
}
#endif

static void draw_server_list_popup(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  game_data* gdata = &usr->gdata;

  if (!gdata->server_list.fetching && !gdata->server_list.fetched &&
      !gdata->server_list.fetch_error)
    server_list_fetch(env);
  server_list_poll(env);

  if (gdata->server_list.fetched && gdata->server_list.count > 0 &&
      !gdata->server_list.pinging && gdata->server_list.pings_done == 0) {
    server_list_start_ping(env);
  }

  g_sl_popup_open = igBeginPopup("##sl_popup", 0);
  if (g_sl_popup_open) {
    igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
               usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

    if (gdata->server_list.fetching) {
      igTextColored((ImVec4){0.8f, 0.8f, 0.3f, 1.0f},
                    "Fetching official server list...");
    } else if (gdata->server_list.fetch_error) {
      igTextColored((ImVec4){0.9f, 0.4f, 0.4f, 1.0f},
                    "Couldn't fetch official list \xe2\x80\x94 custom servers still available.");
    } else if (gdata->server_list.fetched && gdata->server_list.count > 0) {
      if (gdata->server_list.pinging) {
        char prog[56];
        snprintf(prog, sizeof(prog), "Pinging... %d/%d",
                 gdata->server_list.pings_done, gdata->server_list.count);
        igTextColored((ImVec4){0.8f, 0.8f, 0.3f, 1.0f}, prog);
      } else {
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "%d servers (best ping first)",
                 gdata->server_list.count);
        igTextColored((ImVec4){0.5f, 0.9f, 0.5f, 1.0f}, hdr);
      }
    }

    igSeparator();

    if (gdata->server_list.count > 0) {
      float server_list_w = homepage_min(homepage_px(440.0f),
                                         ctx->size[0] - homepage_px(32.0f));
      float server_list_h = homepage_min(homepage_px(320.0f),
                                         ctx->size[1] - homepage_px(80.0f));
      igBeginChild_Str("##sl_scroll", (ImVec2){server_list_w, server_list_h},
                       ImGuiChildFlags_None, 0);

      bool sorted = gdata->server_list.pings_done > 0;

      for (int j = 0; j < gdata->server_list.count; j++) {
        int i         = sorted ? gdata->server_list.sorted_order[j] : j;
        int ping      = gdata->server_list.pings[i];
        bool is_custom = i < gdata->server_list.custom_count;

        char name_buf[96];
        if (is_custom) {
          snprintf(name_buf, sizeof(name_buf), "\xe2\x98\x85 %s [IPv4]",
                   gdata->server_list.names[i]);
        } else if (gdata->server_list.sids[i] > 0 &&
                   gdata->server_list.sids[i] <= 9999) {
          snprintf(name_buf, sizeof(name_buf), "SID %04u  %s",
                   (unsigned)gdata->server_list.sids[i],
                   gdata->server_list.ips[i]);
        } else {
          snprintf(name_buf, sizeof(name_buf), "[IPv4] %s",
                   gdata->server_list.ips[i]);
        }

        char label[144];
        if (ping < 0) {
          snprintf(label, sizeof(label), "%-26s  --", name_buf);
        } else if (ping >= 9999) {
          snprintf(label, sizeof(label), "%-26s  !!ms", name_buf);
        } else {
          snprintf(label, sizeof(label), "%-26s  %dms", name_buf, ping);
        }

        bool pushed_color = false;
        if (is_custom) {
          igPushStyleColor_Vec4(ImGuiCol_Text,
            (ImVec4){1.0f, 0.82f, 0.25f, 1.0f});
          pushed_color = true;
        } else if (ping >= 0 && ping < 9999) {
          ImVec4 col;
          if      (ping <  80) col = (ImVec4){0.3f, 1.0f, 0.4f, 1.0f};
          else if (ping < 150) col = (ImVec4){1.0f, 1.0f, 0.3f, 1.0f};
          else if (ping < 300) col = (ImVec4){1.0f, 0.65f, 0.2f, 1.0f};
          else                  col = (ImVec4){1.0f, 0.4f, 0.4f, 1.0f};
          igPushStyleColor_Vec4(ImGuiCol_Text, col);
          pushed_color = true;
        }

        if (igSelectable_Bool(label, false,
                              ImGuiSelectableFlags_None, (ImVec2){0, 0})) {
          strncpy(usrs->server_address, gdata->server_list.ips[i],
                  MAX_SERVER_IP_LEN);
          usrs->server_address[MAX_SERVER_IP_LEN] = '\0';
          igCloseCurrentPopup();
        }
        if (is_custom && igIsItemHovered(0)) {
          igSetTooltip("%s", gdata->server_list.ips[i]);
        }

        if (pushed_color) igPopStyleColor(1);
      }
      igEndChild();
      igSeparator();
    }

    if (!gdata->server_list.fetching) {
      if (igButton("Refresh##sl_refresh", (ImVec2){0, 0}))
        server_list_fetch(env);
    }

    igPopFont();
    igEndPopup();
  }

}

static ImDrawList* g_dl;
static ImVec2 g_org;
static ImFont* g_font;
static ImFont* g_font_b;

#define HP_GOLD    g_acc.x, g_acc.y, g_acc.z
#define HP_DARK    0.04f, 0.04f, 0.045f

static ImU32 hp_col(float r, float g, float b, float a) {
  return igColorConvertFloat4ToU32((ImVec4){r, g, b, a});
}
static ImVec2 hp_sp(float x, float y) {
  return (ImVec2){g_org.x + g_ox + x * g_hp_u, g_org.y + g_oy + y * g_hp_u};
}
static ImVec2 hp_cp(float x, float y) {
  return (ImVec2){g_ox + x * g_hp_u, g_oy + y * g_hp_u};
}

static ImVec2 hp_text_size(ImFont* f, float px, const char* s) {
  ImVec2 sz;
  igPushFont(f, px);
  igCalcTextSize(&sz, s, NULL, false, -1.0f);
  igPopFont();
  return sz;
}
static void hp_text(ImFont* f, float px, ImVec2 p, ImU32 col, const char* s) {
  igPushFont(f, px);
  ImDrawList_AddText_Vec2(g_dl, p, col, s, NULL);
  igPopFont();
}
static void hp_text_c(ImFont* f, float px, ImVec2 c, ImU32 col, const char* s) {
  ImVec2 sz = hp_text_size(f, px, s);
  hp_text(f, px, (ImVec2){c.x - sz.x * 0.5f, c.y - sz.y * 0.5f}, col, s);
}

static void hp_glass(ImVec2 a, ImVec2 b, float round, float alpha) {
  ImDrawList_AddRectFilled(g_dl, a, b, hp_col(0.07f + g_acc.x * 0.05f, 0.07f + g_acc.y * 0.05f, 0.07f + g_acc.z * 0.05f, alpha), round, 0);
  ImDrawList_AddRectFilled(g_dl, a, (ImVec2){b.x, a.y + (b.y - a.y) * 0.40f},
                           hp_col(0.6f + g_acc.x * 0.4f, 0.6f + g_acc.y * 0.4f, 0.6f + g_acc.z * 0.4f, 0.05f), round,
                           ImDrawFlags_RoundCornersTop);
  ImDrawList_AddRect(g_dl, a, b, hp_col(g_acc.x * 0.92f + 0.04f, g_acc.y * 0.92f + 0.04f, g_acc.z * 0.92f + 0.04f, 0.38f), round, 0,
                     2.0f * g_hp_u);
}

static bool hp_cell(const char* id, float x, float y, float w, float h,
                    float round, ImVec2* out_a, ImVec2* out_b) {
  igSetCursorPos(hp_cp(x, y));
  bool clicked = igInvisibleButton(id, (ImVec2){w * g_hp_u, h * g_hp_u}, 0);
  bool hov = igIsItemHovered(0), act = igIsItemActive();
  ImVec2 a, b;
  igGetItemRectMin(&a);
  igGetItemRectMax(&b);
  float k = act ? 0.16f : (hov ? 0.07f : 0.0f);
  ImDrawList_AddRectFilled(g_dl, a, b,
      hp_col(0.035f + k, 0.035f + k * 0.8f, 0.04f + k * 0.5f, 0.84f),
      round * g_hp_u, 0);
  ImDrawList_AddRect(g_dl, a, b, hp_col(1, 1, 1, act ? 0.30f : 0.10f),
                     round * g_hp_u, 0, 1.5f * g_hp_u);
  if (out_a) *out_a = a;
  if (out_b) *out_b = b;
  return clicked;
}

static void hp_glyph(ImVec2 c, float px, ImU32 col, const char* g) {
  hp_text_c(g_font, px, c, col, g);
}

static void hp_icon_palette(ImVec2 c, float r) {
  ImU32 gold = hp_col(HP_GOLD, 1), dark = hp_col(HP_DARK, 1);
  ImDrawList_AddCircleFilled(g_dl, c, r, gold, 40);
  static const float dx[4] = {-0.45f, -0.12f, 0.28f, 0.55f};
  static const float dy[4] = {-0.05f, -0.50f, -0.46f, -0.02f};
  for (int i = 0; i < 4; i++)
    ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + dx[i] * r, c.y + dy[i] * r},
                               r * 0.14f, dark, 12);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + 0.30f * r, c.y + 0.50f * r},
                             r * 0.30f, dark, 16);
}

static void hp_icon_podium(ImVec2 c, float s) {
  ImU32 gold = hp_col(HP_GOLD, 1), dark = hp_col(HP_DARK, 1);
  float w = s * 0.40f, base = c.y + s * 0.55f;
  float hh[3] = {s * 0.60f, s * 1.00f, s * 0.42f};
  const char* num[3] = {"2", "1", "3"};
  for (int i = 0; i < 3; i++) {
    float x0 = c.x + (i - 1.5f) * w + w * 0.0f;
    ImVec2 a = {x0, base - hh[i]}, b = {x0 + w * 0.92f, base};
    ImDrawList_AddRectFilled(g_dl, a, b, gold, s * 0.06f, 0);
    hp_text_c(g_font_b, s * 0.34f, (ImVec2){(a.x + b.x) * 0.5f, base - hh[i] * 0.45f},
              dark, num[i]);
  }

  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x - w * 0.5f + w * 0.46f, base - hh[1] - s * 0.14f},
                             s * 0.11f, gold, 12);
}

static void hp_icon_gamepad(ImVec2 c, float s) {
  ImU32 body = hp_col(HP_GOLD, 1), dark = hp_col(HP_DARK, 1);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x - 0.58f * s, c.y + 0.22f * s}, 0.34f * s, body, 20);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + 0.58f * s, c.y + 0.22f * s}, 0.34f * s, body, 20);
  ImDrawList_AddRectFilled(g_dl, (ImVec2){c.x - 0.74f * s, c.y - 0.40f * s},
                           (ImVec2){c.x + 0.74f * s, c.y + 0.30f * s}, body, 0.30f * s, 0);

  ImVec2 d = {c.x - 0.40f * s, c.y - 0.04f * s};
  ImDrawList_AddRectFilled(g_dl, (ImVec2){d.x - 0.20f * s, d.y - 0.06f * s},
                           (ImVec2){d.x + 0.20f * s, d.y + 0.06f * s}, dark, 0, 0);
  ImDrawList_AddRectFilled(g_dl, (ImVec2){d.x - 0.06f * s, d.y - 0.20f * s},
                           (ImVec2){d.x + 0.06f * s, d.y + 0.20f * s}, dark, 0, 0);

  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + 0.34f * s, c.y - 0.16f * s}, 0.09f * s, dark, 10);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + 0.56f * s, c.y + 0.02f * s}, 0.09f * s, dark, 10);
}

static void hp_icon_skull(ImVec2 c, float s, ImU32 col, ImU32 dark) {
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x, c.y - 0.10f * s}, 0.50f * s, col, 28);
  ImDrawList_AddRectFilled(g_dl, (ImVec2){c.x - 0.28f * s, c.y + 0.20f * s},
                           (ImVec2){c.x + 0.28f * s, c.y + 0.56f * s}, col, 0.08f * s, 0);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x - 0.20f * s, c.y - 0.06f * s}, 0.14f * s, dark, 14);
  ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + 0.20f * s, c.y - 0.06f * s}, 0.14f * s, dark, 14);
  ImDrawList_AddTriangleFilled(g_dl, (ImVec2){c.x, c.y + 0.06f * s},
                               (ImVec2){c.x - 0.06f * s, c.y + 0.18f * s},
                               (ImVec2){c.x + 0.06f * s, c.y + 0.18f * s}, dark);
  for (int i = -1; i <= 1; i += 2)
    ImDrawList_AddLine(g_dl, (ImVec2){c.x + i * 0.09f * s, c.y + 0.34f * s},
                       (ImVec2){c.x + i * 0.09f * s, c.y + 0.56f * s}, dark, 0.05f * s);
}

static void hp_icon_swords(ImVec2 c, float s, ImU32 col) {
  float t = 0.12f * s, k = 0.7071f;
  for (int i = -1; i <= 1; i += 2) {
    ImVec2 tip = {c.x - i * 0.50f * s, c.y - 0.50f * s};
    ImVec2 hilt = {c.x + i * 0.50f * s, c.y + 0.50f * s};
    ImDrawList_AddLine(g_dl, tip, hilt, col, t);
    ImVec2 d = {i * k, k};
    ImVec2 p = {-k, i * k};
    ImVec2 g = {hilt.x - d.x * 0.26f * s, hilt.y - d.y * 0.26f * s};
    ImDrawList_AddLine(g_dl, (ImVec2){g.x - p.x * 0.24f * s, g.y - p.y * 0.24f * s},
                       (ImVec2){g.x + p.x * 0.24f * s, g.y + p.y * 0.24f * s}, col, t);
    ImDrawList_AddCircleFilled(g_dl, hilt, 0.09f * s, col, 10);
  }
}

static void hp_icon_user_outline(ImVec2 c, float s, ImU32 col) {
  float t = 0.085f * s;
  ImDrawList_AddCircle(g_dl, (ImVec2){c.x, c.y - 0.24f * s}, 0.30f * s, col, 28, t);
  ImDrawList_PathClear(g_dl);
  ImDrawList_PathArcTo(g_dl, (ImVec2){c.x, c.y + 0.80f * s}, 0.66f * s,
                       3.14159f * 1.12f, 3.14159f * 1.88f, 24);
  ImDrawList_PathStroke(g_dl, col, 0, t);
}

static void hp_label_in(ImVec2 a, ImVec2 b, float fy, float px, const char* s) {
  hp_text_c(g_font, px, (ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * fy},
            hp_col(1, 1, 1, 0.96f), s);
}

static void hp_inline(ImVec2 a, ImVec2 b, const char* glyph, float gpx, ImU32 gcol,
                      const char* s, float px) {
  float gw = glyph ? gpx * 1.1f : 0.0f;
  float gap = glyph ? 14.0f * g_hp_u : 0.0f;
  ImVec2 tsz = hp_text_size(g_font, px, s);
  float total = gw + gap + tsz.x;
  float cy = (a.y + b.y) * 0.5f;
  float x = (a.x + b.x) * 0.5f - total * 0.5f;
  if (glyph) hp_glyph((ImVec2){x + gw * 0.5f, cy}, gpx, gcol, glyph);
  hp_text(g_font, px, (ImVec2){x + gw + gap, cy - tsz.y * 0.5f},
          hp_col(1, 1, 1, 0.96f), s);
}

static bool hp_play_button(float x, float y, float w, float h) {
  igSetCursorPos(hp_cp(x, y));
  bool clicked = igInvisibleButton("##hp_play", (ImVec2){w * g_hp_u, h * g_hp_u}, 0);
  bool hov = igIsItemHovered(0), act = igIsItemActive();
  ImVec2 a, b;
  igGetItemRectMin(&a);
  igGetItemRectMax(&b);
  float r = 20.0f * g_hp_u, k = act ? -0.10f : (hov ? 0.06f : 0.0f);
  ImDrawList_AddRectFilled(g_dl, a, b, hp_col(g_acc.x * 0.74f + k, g_acc.y * 0.74f + k, g_acc.z * 0.74f + k, 0.96f), r, 0);
  ImDrawList_AddRectFilled(g_dl, a, (ImVec2){b.x, a.y + (b.y - a.y) * 0.50f},
                           hp_col(0.5f + g_acc.x * 0.5f, 0.5f + g_acc.y * 0.5f, 0.5f + g_acc.z * 0.5f, 0.30f), r, ImDrawFlags_RoundCornersTop);
  ImDrawList_AddRect(g_dl, a, b, hp_col(0.35f + g_acc.x * 0.65f, 0.35f + g_acc.y * 0.65f, 0.35f + g_acc.z * 0.65f, 0.95f), r, 0, 3.0f * g_hp_u);

  float px = 64.0f * g_hp_u, tri = 38.0f * g_hp_u, gap = 18.0f * g_hp_u;
  ImVec2 tsz = hp_text_size(g_font_b, px, "PLAY");
  float total = tri + gap + tsz.x;
  float cx = (a.x + b.x) * 0.5f - total * 0.5f, cy = (a.y + b.y) * 0.5f;
  ImDrawList_AddTriangleFilled(g_dl, (ImVec2){cx, cy - tri * 0.5f},
                               (ImVec2){cx, cy + tri * 0.5f},
                               (ImVec2){cx + tri * 0.9f, cy}, hp_col(1, 1, 1, 0.97f));
  hp_text(g_font_b, px, (ImVec2){cx + tri + gap, cy - tsz.y * 0.5f}, hp_col(1, 1, 1, 0.97f), "PLAY");
  return clicked;
}

static float g_bar_x0 = 48.0f, g_bar_xmax = 1e9f, g_pill_x, g_pill_y;
static bool hp_pill(const char* id, const char* label, float* x, float* y, float min_w) {
  float px = 32.0f * g_hp_u;
  ImVec2 tsz = hp_text_size(g_font, px, label);
  float w = fmaxf(min_w, tsz.x / g_hp_u + 44.0f);
  if (*x + w > g_bar_xmax) { *x = g_bar_x0; *y += 66.0f; }
  g_pill_x = *x;
  g_pill_y = *y;
  ImVec2 a, b;
  bool c = hp_cell(id, *x, *y, w, 52.0f, 14.0f, &a, &b);
  hp_label_in(a, b, 0.5f, px, label);
  *x += w + 15.0f;
  return c;
}

static void hp_play(tenv* env) {
  tuser_data* usr = env->usr;
  user_settings* usrs = &usr->usrs;
  const char* entered = usrs->server_address;
  bool sid_only = strlen(entered) == 4;
  for (int i = 0; sid_only && i < 4; ++i)
    if (entered[i] < '0' || entered[i] > '9') sid_only = false;
  if (sid_only) {
    int sid = atoi(entered);
    if (!server_list_resolve_sid(env, sid, usrs->server_address,
                                 sizeof(usrs->server_address)))
      return;
  }
  usr->gdata.preview_active = false;
  usr->gdata.restart_req = false;
  usr->gdata.suppress_reconnect = false;
  game_data_reset(env);
  usr->gdata.conn = CONNECTING;
  usr->gdata.curr_screen = PLAYING;
  glfwSetTime(0);
  server_connect(env);
}

void ui_title_screen(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  game_data* gdata = &usr->gdata;

  if (!gdata->server_list.fetching && !gdata->server_list.fetched &&
      !gdata->server_list.fetch_error) {
    server_list_fetch(env);
  }
  server_list_poll(env);
  if (gdata->server_list.fetched && gdata->server_list.count > 0 &&
      !gdata->server_list.pinging && gdata->server_list.pings_done == 0) {
    server_list_start_ping(env);
  }
  if (user_settings_is_new_player() && gdata->server_list.pings_done > 0 &&
      gdata->server_list.count > 0) {
    int best_idx = -1;
    int best_ping = 9999;
    for (int si = 0; si < gdata->server_list.count; ++si) {
      int sp = gdata->server_list.pings[si];
      if (sp > 0 && sp < best_ping && gdata->server_list.ips[si][0]) {
        best_ping = sp;
        best_idx = si;
      }
    }
    if (best_idx >= 0) {
      strncpy(usrs->server_address, gdata->server_list.ips[best_idx],
              MAX_SERVER_IP_LEN);
      usrs->server_address[MAX_SERVER_IP_LEN] = 0;
      strncpy(usrs->ipv4, gdata->server_list.ips[best_idx], MAX_SERVER_IP_LEN);
      usrs->ipv4[MAX_SERVER_IP_LEN] = 0;
      if (!gdata->server_list.pinging) {
        save_user_settings(usrs);
        user_settings_clear_new_player();
      }
    }
  }

  apply_homepage_background(env);

  const float W = (float)ctx->size[0], H = (float)ctx->size[1];
  const bool portrait = W < H;
  g_hp_portrait = portrait;
  g_hp_w = W;
  g_acc = homepage_accent(usrs->homepage_background);

  float uT = portrait ? W / 1000.0f : H / 1157.0f;
  if (uT < 0.35f) uT = 0.35f;
  const float WdT = W / uT, HdT = H / uT;
  g_ox = g_oy = 0.0f;
  g_hp_u = uT;
  float u = uT;

  g_font = usr->imgui_data.regular_font[usrs->ui_font_size];
  g_font_b = usr->imgui_data.regular_font_bold[usrs->ui_font_size];
  g_dl = igGetWindowDrawList();
  igGetWindowPos(&g_org);

  {
    char version_str[16] = {0};
    sprintf(version_str, "v%s", APP_VERSION);
    igPushFont(usr->imgui_data.regular_font[FONT_SIZE_SMALL],
               usr->imgui_data.regular_font[FONT_SIZE_SMALL]->LegacySize);
    ImVec2 vtxtsz;
    igCalcTextSize(&vtxtsz, version_str, NULL, false, -1);
    igSetCursorPos((ImVec2){W - vtxtsz.x - 8.0f * u, 4.0f * u});
    igTextColored((ImVec4){0.4f + g_acc.x * 0.6f, 0.4f + g_acc.y * 0.6f,
                           0.4f + g_acc.z * 0.6f, 0.85f}, "%s", version_str);
    igPopFont();
  }

  igPushFont(g_font, g_font->LegacySize);
  push_homepage_theme(usrs->homepage_background);
  const float frame_height = igGetFrameHeight();
  const float fs = igGetFontSize();

  if (portrait) {
    g_tog_w_p = 940.0f * u;
    for (int i = 0; i < 3; i++) {
      g_tog_x[i] = 30.0f * u;
      g_tog_y[i] = (255.0f + i * 78.0f) * u;
    }
  }
  igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 32.0f * u);
  igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_ButtonTextAlign, (ImVec2){0.0f, 0.5f});
  igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){28.0f * u, style->FramePadding.y});
  draw_homepage_background_picker(env, frame_height);
  draw_snakey_rain_homepage(env, frame_height);
#ifdef ANDROID
  draw_homepage_orientation_button(env, frame_height);
#endif
  igPopStyleVar(4);

  const float px0 = 60.0f, py0 = 68.0f, pw = 628.0f;
  float ph;
  float bar_y0 = portrait ? HdT - 128.0f : HdT - 62.0f;
  if (portrait) {
    ph = 1020.0f;
    float top_px = 500.0f * uT;
    float bot_px = (bar_y0 - 24.0f) * uT;
    float ps = (bot_px - top_px) / (ph * uT);
    if (ps > 1.3f) ps = 1.3f;
    if (ps > 940.0f / 628.0f) ps = 940.0f / 628.0f;
    if (ps < 0.5f) ps = 0.5f;
    u = uT * ps;
    g_hp_u = u;
    float left = (W - pw * u) * 0.5f;
    float top = top_px + (bot_px - top_px - ph * u) * 0.5f;
    g_ox = left - px0 * u;
    g_oy = top - py0 * u;
  } else {
    ph = HdT - 68.0f - 69.0f;
  }

  hp_glass(hp_sp(px0, py0), hp_sp(px0 + pw, py0 + ph), 30.0f * u, 0.72f);

  {
    ImVec2 a, b;

    igSetNextItemAllowOverlap();
    bool clicked = hp_cell("##hp_header", 88, 97, 572, 128, 18, &a, &b);
    ImVec2 av_b = hp_sp(88 + 128, 97 + 128);
    ImVec2 av_a = hp_sp(88, 97);
    ImDrawList_AddRectFilled(g_dl, av_a, av_b, hp_col(0.10f, 0.10f, 0.12f, 0.95f), 16 * u, 0);

    bool avatar_clicked = false;
    bool have_photo = false;
#ifdef ANDROID

    {
      static int poll = 0;
      if (usr->r && ctx && (poll++ % 30) == 0)
        renderer_reload_profile_image(usr->r, ctx);
      have_photo = usr->r && usr->r->profile_ds;
    }
#endif
    if (have_photo) {
      ImTextureRef ptex = {NULL, (ImTextureID)usr->r->profile_ds};
      ImDrawList_AddImageRounded(g_dl, ptex, av_a, av_b, (ImVec2){0, 0},
                                 (ImVec2){1, 1}, hp_col(1, 1, 1, 1), 16 * u, 0);
    } else {
      hp_icon_user_outline((ImVec2){(av_a.x + av_b.x) * 0.5f, (av_a.y + av_b.y) * 0.5f - 6 * u},
                           72.0f * u, hp_col(1, 1, 1, 0.92f));
    }
    ImDrawList_AddRect(g_dl, av_a, av_b, hp_col(1, 1, 1, 0.22f), 16 * u, 0, 1.5f * u);

    igSetCursorPos(hp_cp(88, 97));
    avatar_clicked = igInvisibleButton("##hp_avatar", (ImVec2){128 * u, 128 * u}, 0);
#ifdef ANDROID
    if (avatar_clicked) android_jni_request_profile_image();
#endif

    char name[64];
    if (usrs->nickname[0]) snprintf(name, sizeof name, "%s", usrs->nickname);
    else snprintf(name, sizeof name, "Tap to set name");
    hp_text(g_font_b, 56.0f * u, hp_sp(240, 97 + 64 - 30), hp_col(1, 1, 1, 0.97f), name);
    if (clicked && !avatar_clicked) igOpenPopup_Str("##nick_popup", 0);
  }
  if (igBeginPopup("##nick_popup", ImGuiWindowFlags_NoSavedSettings)) {
    igText("Nickname");
    igSetNextItemWidth(320.0f * u);
    igInputTextWithHint("##nickname_input", "Nickname", usrs->nickname,
                        MAX_NICKNAME_LEN + 1, ImGuiInputTextFlags_None, NULL, NULL);
    if (igIsItemDeactivatedAfterEdit()) save_user_settings(usrs);
    if (igButton("Done", (ImVec2){-1.0f, 0.0f})) {
      save_user_settings(usrs);
      igCloseCurrentPopup();
    }
    igEndPopup();
  }

  {
    float pad_y = fmaxf(2.0f, (74.0f * u - fs) * 0.5f);
    igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){20.0f * u, pad_y});
    igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 14.0f * u);
    igPushStyleVar_Float(ImGuiStyleVar_FrameBorderSize, 1.0f);
    igSetCursorPos(hp_cp(88.0f, 258.0f));
    igSetNextItemWidth(478.0f * u);
    igInputTextWithHint("##ipv4_input", "IPv4:Port or 4-digit SID",
                        usrs->server_address, MAX_SERVER_IP_LEN + 1,
                        ImGuiInputTextFlags_None, NULL, NULL);
    igPopStyleVar(3);

    ImVec2 a, b;
    if (hp_cell("##hp_globe", 587, 258, 72, 74, 14, &a, &b)) {
      if (!gdata->server_list.fetching && !gdata->server_list.fetched)
        server_list_fetch(env);
      igOpenPopup_Str("##sl_popup", 0);
    }
    hp_glyph((ImVec2){(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, 40.0f * u,
             hp_col(0.3f + g_acc.x * 0.7f, 0.3f + g_acc.y * 0.7f, 0.3f + g_acc.z * 0.7f, 1),
             "\ue9c9");
  }
  draw_server_list_popup(env);

  if (hp_play_button(88, 363, 572, 100)) hp_play(env);

  {
    ImVec2 a, b, c;
    const ImU32 gold = hp_col(HP_GOLD, 1);
    const float lab = 33.0f * u;

    if (hp_cell("##hp_skin", 88, 500, 276, 150, 18, &a, &b))
      usr->gdata.curr_screen = SKIN_EDITOR;
    hp_icon_palette((ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * 0.36f}, 31.0f * u);
    hp_label_in(a, b, 0.78f, lab, "Skin Editor");

    if (hp_cell("##hp_lb", 383, 500, 276, 150, 18, &a, &b)) {
      ui_leaderboard_panel_open();
      usr->gdata.curr_screen = LEADERBOARD_PANEL;
    }
    hp_icon_podium((ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * 0.36f}, 62.0f * u);
    hp_label_in(a, b, 0.78f, lab, "Leaderboard");

    if (hp_cell("##hp_controls", 88, 668, 276, 102, 18, &a, &b))
      usr->gdata.curr_screen = CONTROLS;
    {
      float cy = (a.y + b.y) * 0.5f;
      ImVec2 tsz = hp_text_size(g_font, lab, "Controls");
      float total = 60.0f * u + 14.0f * u + tsz.x;
      float x = (a.x + b.x) * 0.5f - total * 0.5f;
      hp_icon_gamepad((ImVec2){x + 30.0f * u, cy}, 54.0f * u);
      hp_text(g_font, lab, (ImVec2){x + 74.0f * u, cy - tsz.y * 0.5f}, hp_col(1, 1, 1, 0.96f), "Controls");
    }

    if (hp_cell("##hp_chat", 383, 668, 276, 102, 18, &a, &b))
      usr->gdata.curr_screen = NTL_PANEL;
    {
      float cy = (a.y + b.y) * 0.5f;
      ImVec2 tsz = hp_text_size(g_font, lab, "Chat");
      float total = 56.0f * u + 14.0f * u + tsz.x;
      float x = (a.x + b.x) * 0.5f - total * 0.5f;
      c = (ImVec2){x + 28.0f * u, cy};
      hp_glyph(c, 56.0f * u, gold, "\ue96b");
      for (int i = -1; i <= 1; i++)
        ImDrawList_AddCircleFilled(g_dl, (ImVec2){c.x + i * 10.0f * u, c.y - 2.0f * u},
                                   3.4f * u, hp_col(HP_DARK, 1), 8);
      hp_text(g_font, lab, (ImVec2){x + 70.0f * u, cy - tsz.y * 0.5f}, hp_col(1, 1, 1, 0.96f), "Chat");
    }

    if (hp_cell("##hp_tags", 88, 790, 179, 162, 18, &a, &b))
      android_jni_open_webview("https://vlitherandroid.onrender.com/store");
    hp_glyph((ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * 0.31f}, 66.0f * u, gold, "\ue935");
    hp_label_in(a, b, 0.76f, lab, "Tags Store");

    if (hp_cell("##hp_sound", 287, 790, 193, 162, 18, &a, &b))
      android_jni_open_audio_settings();
    hp_glyph((ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * 0.29f}, 66.0f * u, gold, "\ue911");
    hp_label_in(a, b, 0.62f, lab, "Sound/Song");
    hp_label_in(a, b, 0.82f, lab, "Management");

    if (hp_cell("##hp_settings", 500, 790, 159, 162, 18, &a, &b))
      usr->gdata.curr_screen = SETTINGS;
    hp_glyph((ImVec2){(a.x + b.x) * 0.5f, a.y + (b.y - a.y) * 0.31f}, 66.0f * u, gold, "\ue994");
    hp_label_in(a, b, 0.76f, lab, "Settings");

    if (hp_cell("##hp_quit", 88, 990, 572, 70, 16, &a, &b)) {
      env->config.running = false;
      save_user_settings(usrs);
    }
    hp_inline(a, b, "\ue9b6", 40.0f * u, gold, "Quit", lab);
  }

  g_ox = g_oy = 0.0f;
  g_hp_u = uT;
  u = uT;

  {
    float cw = portrait ? 940.0f : 702.0f, ch = 205.0f;
    float cx = portrait ? 30.0f : 955.0f, cy = portrait ? 30.0f : 68.0f;
    if (!portrait) {
      float max_x = WdT - 16.0f - 420.0f - 24.0f - cw;
      if (cx > max_x) cx = fmaxf(px0 + pw + 20.0f, max_x);
    }
    hp_glass(hp_sp(cx, cy), hp_sp(cx + cw, cy + ch), 22.0f * u, 0.74f);

    int best_score = lifetime_stats_best_length();
    int best_kills = lifetime_stats_best_match_kills();
    if (best_score < usrs->score) best_score = usrs->score;
    if (best_kills < usrs->kills) best_kills = usrs->kills;
    int tot_sec = (int)usrs->play_time;

    const float rowy[3] = {cy + 40.0f, cy + 102.0f, cy + 164.0f};
    const float c1 = cx + 56.0f, c2 = cx + cw * 0.524f;
    const float tpx = 38.0f * u, ipx = 44.0f * u;
    const ImU32 white = hp_col(1, 1, 1, 0.95f);
    const ImU32 gold = hp_col(HP_GOLD, 1);
    const ImU32 grey = hp_col(0.78f, 0.80f, 0.86f, 1);
    char buf[64];

    hp_glyph(hp_sp(c1, rowy[0]), ipx, gold, "\ue99e");
    snprintf(buf, sizeof buf, "LAST: %d", usrs->score);
    hp_text(g_font, tpx, hp_sp(c1 + 38, rowy[0] - 19), white, buf);
    hp_glyph(hp_sp(c2, rowy[0]), ipx, gold, "\ue9d9");
    snprintf(buf, sizeof buf, "BEST: %d", best_score);
    hp_text(g_font, tpx, hp_sp(c2 + 38, rowy[0] - 19), white, buf);

    hp_icon_swords(hp_sp(c1, rowy[1]), 40.0f * u, grey);
    snprintf(buf, sizeof buf, "LAST: %d", usrs->kills);
    hp_text(g_font, tpx, hp_sp(c1 + 38, rowy[1] - 19), white, buf);
    hp_glyph(hp_sp(c2, rowy[1]), ipx, hp_col(1.0f, 0.55f, 0.15f, 1), "\ue9a9");
    snprintf(buf, sizeof buf, "BEST: %d", best_kills);
    hp_text(g_font, tpx, hp_sp(c2 + 38, rowy[1] - 19), white, buf);

    hp_glyph(hp_sp(c1, rowy[2]), ipx, grey, "\ue952");
    snprintf(buf, sizeof buf, "%02d:%02d:%02d", tot_sec / 3600,
             (tot_sec % 3600) / 60, tot_sec % 60);
    hp_text(g_font, tpx, hp_sp(c1 + 38, rowy[2] - 19), white, buf);
    hp_icon_skull(hp_sp(c2, rowy[2]), 40.0f * u, hp_col(0.95f, 0.95f, 0.97f, 1),
                  hp_col(0.10f, 0.09f, 0.08f, 1));
    snprintf(buf, sizeof buf, "ALL KILLS: %d", lifetime_stats_total_kills());
    hp_text(g_font, tpx, hp_sp(c2 + 38, rowy[2] - 19), white, buf);
  }

#ifdef ANDROID
  {
    g_bar_x0 = portrait ? 30.0f : 48.0f;
    g_bar_xmax = WdT - 30.0f;
    float by = bar_y0;
    float x = g_bar_x0;
    if (hp_pill("##hp_privacy", "Privacy & Policy", &x, &by, 229)) {
      g_privacy_section = 0;
      igOpenPopup_Str("Privacy & Policy", 0);
    }

    bool events_clicked = hp_pill("##hp_events", "Events", &x, &by, 116);
    float ex = g_pill_x, ey = g_pill_y;
    if (any_event_live(event_now_ms())) {
      ImVec2 badge_c = hp_sp(x - 15.0f - 4.0f, ey + 4.0f);
      float pulse = 0.5f + 0.5f * sinf((float)igGetTime() * 4.5f);
      float r = 10.5f * u;
      ImDrawList_AddCircleFilled(
          g_dl, badge_c, r * (1.28f + 0.25f * pulse),
          hp_col(1.0f, 0.28f, 0.22f, 0.24f + 0.22f * pulse), 20);
      ImDrawList_AddCircleFilled(g_dl, badge_c, r,
                                 hp_col(0.98f, 0.24f, 0.20f, 1.0f), 20);
      ImDrawList_AddCircle(g_dl, badge_c, r,
                           hp_col(0.08f, 0.10f, 0.14f, 0.95f), 20, 2.0f * u);
      ImVec2 btsz = hp_text_size(g_font, 17.0f * u, "!");
      hp_text(g_font, 17.0f * u,
              (ImVec2){badge_c.x - btsz.x * 0.5f, badge_c.y - btsz.y * 0.5f},
              hp_col(1, 1, 1, 1), "!");
    }
    if (events_clicked) {
      vlither_event_refresh();
      vlither_ntl_events_refresh();
      usr->gdata.curr_screen = EVENTS_PANEL;
    }
    int next_event = vlither_event_next_interested();
    if (next_event >= 0) {
      long long start_ms = vlither_event_start_at_ms(next_event);
      long long now_ms = event_now_ms();
      char countdown[64];
      igSetCursorPos(hp_cp(ex, ey - 62.0f));
      igPushFont(usr->imgui_data.regular_font[FONT_SIZE_SMALL],
                 usr->imgui_data.regular_font[FONT_SIZE_SMALL]->LegacySize);
      igPushTextWrapPos(ex * u + 300.0f * u);
      if (start_ms <= now_ms) {
        igTextColored((ImVec4){0.20f, 0.95f, 0.56f, 1.0f}, "LIVE: %s",
                      vlither_event_name_at(next_event));
      } else {
        event_format_countdown(start_ms - now_ms, countdown, sizeof countdown);
        igTextColored((ImVec4){0.96f, 0.78f, 0.28f, 1.0f}, "%s\nStarts in %s",
                      vlither_event_name_at(next_event), countdown);
      }
      igPopTextWrapPos();
      igPopFont();
    } else {
      int ntl_idx = vlither_ntl_event_featured(event_now_ms());
      if (ntl_idx >= 0) {
        long long start_ms = vlither_ntl_event_start_at_ms(ntl_idx);
        long long now_ms = event_now_ms();
        char countdown[64];
        igSetCursorPos(hp_cp(ex, ey - 62.0f));
        igPushFont(usr->imgui_data.regular_font[FONT_SIZE_SMALL],
                   usr->imgui_data.regular_font[FONT_SIZE_SMALL]->LegacySize);
        igPushTextWrapPos(ex * u + 300.0f * u);
        if (start_ms <= now_ms) {
          igTextColored((ImVec4){0.20f, 0.95f, 0.56f, 1.0f}, "LIVE: %s",
                        vlither_ntl_event_type_at(ntl_idx));
        } else {
          event_format_countdown(start_ms - now_ms, countdown,
                                 sizeof countdown);
          igTextColored((ImVec4){0.96f, 0.78f, 0.28f, 1.0f},
                        "%s\nStarts in %s",
                        vlither_ntl_event_type_at(ntl_idx), countdown);
        }
        igPopTextWrapPos();
        igPopFont();
      }
    }

    char ratings_label[64];
    snprintf(ratings_label, sizeof ratings_label, "%s",
             vlither_ratings_has_unread_admin_reply() ? "Ratings & Reviews  \xe2\x80\xa2"
                                                      : "Ratings & Reviews");
    if (hp_pill("##hp_ratings", ratings_label, &x, &by, 262)) {
      ui_ratings_panel_open();
      usr->gdata.curr_screen = RATINGS_PANEL;
    }

    if (hp_pill("##hp_website", "Vlither Website", &x, &by, 220))
      android_jni_open_url("https://vlitherandroid.onrender.com/");

    if (hp_pill("##hp_support", "Support", &x, &by, 150))
      igOpenPopup_Str("Support Vlither", 0);

    if (hp_pill("##hp_screenshots", "Screenshots", &x, &by, 200))
      android_jni_open_screenshots();

    if (hp_pill("##hp_battledome", "Battledome", &x, &by, 190))
      igOpenPopup_Str("Battledome", 0);

    if (hp_pill("##hp_logs", "Logs", &x, &by, 130))
      igOpenPopup_Str("Logs", 0);

    if (usr->r && usr->r->discord_ds) {
      if (x + 64.0f > g_bar_xmax) { x = g_bar_x0; by += 66.0f; }
      ImVec2 a, b;
      if (hp_cell("##hp_discord", x, by, 64, 52, 14, &a, &b))
        android_jni_open_url("https://discord.gg/CJEeSScTJs");
      ImTextureRef tex = {NULL, (ImTextureID)usr->r->discord_ds};
      float pad = 8.0f * u;
      ImDrawList_AddImage(g_dl, tex, (ImVec2){a.x + pad, a.y + pad},
                          (ImVec2){b.x - pad, b.y - pad}, (ImVec2){0, 0},
                          (ImVec2){1, 1}, hp_col(1, 1, 1, 1));
    }
  }
#endif

  draw_privacy_policy_popup(env);
#ifdef ANDROID
  draw_support_popup(env);
  draw_battledome_popup(env);
  draw_logs_popup(env);
#endif

  igPopStyleColor(6);
  igPopFont();
}

void ui_title_screen_destroy(tenv* env) {}
