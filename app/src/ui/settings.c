#include <ctype.h>
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../user.h"
#include "../game/ntl_replay.h"
#ifdef ANDROID
#include "../android_jni.h"
#endif

#ifdef ANDROID
static bool settings_transfer_unavailable = false;
#endif
static int s_cat = 0;
static int s_gfx_mode = 0;
static char s_set_search[64];

static const char* const CAT_NAMES[7] = {
    "Display", "HUD & Tags", "Camera & Map", "Gameplay",
    "Bot & Visuals", "Graphics", "Hotkeys"
};

static void draw_vlither_key_selector(const char *label, int *key) {
  char preview[2] = {(char)*key, 0};
  if (!igBeginCombo(label, preview, ImGuiComboFlags_None)) return;
  for (int c = GLFW_KEY_0; c <= GLFW_KEY_9; ++c) {
    char item[2] = {(char)c, 0};
    if (igSelectable_Bool(item, *key == c, ImGuiSelectableFlags_None,
                          (ImVec2){0, 0}))
      *key = c;
  }
  for (int c = GLFW_KEY_A; c <= GLFW_KEY_Z; ++c) {
    char item[2] = {(char)c, 0};
    if (igSelectable_Bool(item, *key == c, ImGuiSelectableFlags_None,
                          (ImVec2){0, 0}))
      *key = c;
  }
  igEndCombo();
}

static void apply_mode_graphics_preset(user_settings *us, int mode_index,
                                       int preset) {
  if (!us || mode_index < 0 || mode_index > 1 || preset < 1 || preset > 4)
    return;
  us->mode_graphics_preset[mode_index] = preset;
  gameplay_mode *m = &us->modes[mode_index];
  if (preset == 1) {
    m->show_background = false;
    m->show_accessories = false;
    m->show_shadows = true;
    m->death_effect = false;
    m->food_flicker = false;
    m->food_float = false;
    m->food_type = 1;
    m->render_mode = 1;
    us->food_glow[mode_index] = false;
    us->snake_shadow_strength[mode_index] = 0.6f;
  } else if (preset == 2) {
    m->show_background = false;
    m->show_accessories = false;
    m->show_shadows = true;
    m->death_effect = false;
    m->food_flicker = false;
    m->food_float = false;
    m->food_type = 0;
    m->render_mode = 2;
    us->food_glow[mode_index] = false;
    us->snake_shadow_strength[mode_index] = 0.6f;
  } else {
    m->show_background = true;
    m->show_accessories = true;
    m->show_shadows = true;
    m->death_effect = true;
    m->food_flicker = true;
    m->food_float = true;
    m->food_type = 0;
    m->render_mode = 0;
    us->food_glow[mode_index] = preset == 4;
    us->snake_shadow_strength[mode_index] = preset == 4 ? 1.35f : 1.0f;
    if (preset == 4) m->qsm = 1.0f;
  }
  m->show_boost = (preset == 3 || preset == 4);
  us->mode_high_visibility_skins[mode_index] = preset == 1;
  us->mode_skinless_peek[mode_index] = preset == 1;
  us->mode_hide_enemy_cosmetics[mode_index] = preset == 1;
  us->mode_hide_enemy_tags[mode_index] = preset == 1;
  us->performance_mode =
      us->mode_graphics_preset[0] <= 2 && us->mode_graphics_preset[1] <= 2;
}

static void apply_ultra_low_graphics(user_settings *us, bool enable) {
  if (!us) return;
  if (enable) {
    if (!us->ulg_has_backup) {
      for (int i = 0; i < 2; ++i) {
        us->ulg_bak.food_glow[i] = us->food_glow[i];
        us->ulg_bak.food_float[i] = us->modes[i].food_float;
        us->ulg_bak.food_flicker[i] = us->modes[i].food_flicker;
        us->ulg_bak.player_names_outline[i] = us->modes[i].player_names_outline;
        us->ulg_bak.tags_off[i] = MODE_TAGS_OFF(us, i) ? 1 : 0;
        us->ulg_bak.render_mode[i] = us->modes[i].render_mode;
        us->ulg_bak.qsm[i] = us->modes[i].qsm;
        us->ulg_bak.food_type[i] = us->modes[i].food_type;
        us->ulg_bak.show_boost[i] = us->modes[i].show_boost;
        us->ulg_bak.mode_graphics_preset[i] = us->mode_graphics_preset[i];
        us->ulg_bak.show_background[i] = us->modes[i].show_background;
      }
      us->ulg_bak.show_tags = us->show_tags;
      us->ulg_bak.fps_limit = us->fps_limit;
      us->ulg_bak.vsync = us->vsync;
      us->ulg_bak.homepage_blur = us->homepage_blur;
      us->ulg_bak.performance_mode = us->performance_mode;
      us->ulg_has_backup = true;
    }
    for (int i = 0; i < 2; ++i) {
      us->food_glow[i] = false;
      us->modes[i].food_float = false;
      us->modes[i].food_flicker = false;
      us->modes[i].player_names_outline = false;
      MODE_SET_TAGS_OFF(us, i, true);
      us->modes[i].render_mode = 2;
      us->modes[i].qsm = 1.7f;
      us->modes[i].food_type = 2;
      us->modes[i].show_boost = false;
      us->modes[i].show_background = false;
      us->mode_graphics_preset[i] = 0;
    }
    us->show_tags = false;
    us->fps_limit = 0;
    us->vsync = false;
    us->homepage_blur = 0.0f;
    us->performance_mode = true;
    us->ultra_low_graphics = true;
  } else {
    if (us->ulg_has_backup) {
      for (int i = 0; i < 2; ++i) {
        us->food_glow[i] = us->ulg_bak.food_glow[i];
        us->modes[i].food_float = us->ulg_bak.food_float[i];
        us->modes[i].food_flicker = us->ulg_bak.food_flicker[i];
        us->modes[i].player_names_outline = us->ulg_bak.player_names_outline[i];
        MODE_SET_TAGS_OFF(us, i, us->ulg_bak.tags_off[i] != 0);
        us->modes[i].render_mode = us->ulg_bak.render_mode[i];
        us->modes[i].qsm = us->ulg_bak.qsm[i];
        us->modes[i].food_type = us->ulg_bak.food_type[i];
        us->modes[i].show_boost = us->ulg_bak.show_boost[i];
        us->modes[i].show_background = us->ulg_bak.show_background[i];
        us->mode_graphics_preset[i] = us->ulg_bak.mode_graphics_preset[i];
      }
      us->show_tags = us->ulg_bak.show_tags;
      us->fps_limit = us->ulg_bak.fps_limit;
      us->vsync = us->ulg_bak.vsync;
      us->homepage_blur = us->ulg_bak.homepage_blur;
      us->performance_mode = us->ulg_bak.performance_mode;
      us->ulg_has_backup = false;
    }
    us->ultra_low_graphics = false;
  }
}

static void copy_mode_settings(user_settings *us, int src, int dst) {
  us->modes[dst] = us->modes[src];
  us->transparent_skin_opacity[dst] = us->transparent_skin_opacity[src];
  us->food_glow[dst] = us->food_glow[src];
  us->center_line_others[dst] = us->center_line_others[src];
  us->snake_shadow_strength[dst] = us->snake_shadow_strength[src];
  us->mode_hide_enemy_tags[dst] = us->mode_hide_enemy_tags[src];
  us->mode_hide_enemy_cosmetics[dst] = us->mode_hide_enemy_cosmetics[src];
  us->mode_high_visibility_skins[dst] = us->mode_high_visibility_skins[src];
  us->mode_nicks_plus[dst] = us->mode_nicks_plus[src];
  us->mode_names_on_top[dst] = us->mode_names_on_top[src];
  us->mode_skinless_peek[dst] = us->mode_skinless_peek[src];
  us->mode_own_true_skin[dst] = us->mode_own_true_skin[src];
  us->mode_team_true_skin[dst] = us->mode_team_true_skin[src];
  us->mode_graphics_preset[dst] = us->mode_graphics_preset[src];
  us->death_food_scale[dst] = us->death_food_scale[src];
  us->normal_food_scale[dst] = us->normal_food_scale[src];
  us->boost_food_scale[dst] = us->boost_food_scale[src];
  MODE_SET_TAGS_OFF(us, dst, MODE_TAGS_OFF(us, src));
  user_set_skinless_opacity_pct(us, dst, user_skinless_opacity_pct(us, src));
  user_set_split_rm_enabled(us, dst, user_split_rm_enabled(us, src));
  user_set_split_rm_enemy(us, dst, user_split_rm_enemy(us, src));
  user_set_split_rm_self(us, dst, user_split_rm_self(us, src));
}

static bool sf_has(const char* hay, const char* needle, size_t nlen) {
  if (!nlen) return true;
  if (!hay) return false;
  for (; *hay; ++hay) {
    size_t i = 0;
    while (i < nlen && hay[i] &&
           tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
      ++i;
    if (i == nlen) return true;
  }
  return false;
}

static bool sf_match(const char* label, const char* kw) {
  const char* p = s_set_search;
  while (*p) {
    while (*p == ' ') ++p;
    if (!*p) break;
    const char* e = p;
    while (*e && *e != ' ') ++e;
    size_t n = (size_t)(e - p);
    if (!sf_has(label, p, n) && !(kw && sf_has(kw, p, n))) return false;
    p = e;
  }
  return true;
}

static bool sf_searching(void) {
  const char* p = s_set_search;
  while (*p == ' ') ++p;
  return *p != 0;
}

static bool s_in_card = false;
static bool s_in_tbl = false;
static const char* s_pending_sec = NULL;

static void sec_begin(const char* title) {
  s_pending_sec = title;
}

static void sec_flush(void) {
  if (!s_pending_sec) return;
  if (s_in_tbl) {
    igEndTable();
    s_in_tbl = false;
  }
  if (s_in_card) {
    igEndChild();
    igPopStyleColor(2);
    igPopStyleVar(3);
    igSpacing();
    s_in_card = false;
  }
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 12.0f);
  igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f, 10.0f});
  igPushStyleColor_Vec4(ImGuiCol_ChildBg, (ImVec4){0.07f, 0.10f, 0.16f, 0.88f});
  igPushStyleColor_Vec4(ImGuiCol_Border, (ImVec4){0.22f, 0.38f, 0.64f, 0.35f});
  char cid[96];
  snprintf(cid, sizeof cid, "##sc_%s", s_pending_sec);
  igBeginChild_Str(cid, (ImVec2){-1.0f, 0.0f},
                   ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                   ImGuiWindowFlags_None);
  s_in_card = true;
  igTextColored((ImVec4){0.52f, 0.80f, 1.0f, 1.0f}, "%s", s_pending_sec);
  igSeparator();
  char tid[96];
  snprintf(tid, sizeof tid, "##st_%s", s_pending_sec);
  if (igBeginTable(tid, 2, ImGuiTableFlags_SizingStretchProp, (ImVec2){-1, 0}, 0)) {
    igTableSetupColumn("##lbl", ImGuiTableColumnFlags_WidthStretch, 0.56f, 0);
    igTableSetupColumn("##val", ImGuiTableColumnFlags_WidthStretch, 0.44f, 0);
    s_in_tbl = true;
  }
  s_pending_sec = NULL;
}

static void sec_end(void) {
  if (s_in_tbl) {
    igEndTable();
    s_in_tbl = false;
  }
  if (s_in_card) {
    igEndChild();
    igPopStyleColor(2);
    igPopStyleVar(3);
    igSpacing();
    s_in_card = false;
  }
  s_pending_sec = NULL;
}

static bool row_begin(const char* label, const char* kw) {
  if (!sf_match(label, kw)) return false;
  sec_flush();
  if (!s_in_tbl) return false;
  igTableNextRow(ImGuiTableRowFlags_None, 0);
  igTableSetColumnIndex(0);
  igAlignTextToFramePadding();
  igTextWrapped("%s", label);
  igTableSetColumnIndex(1);
  igSetNextItemWidth(-1.0f);
  return true;
}

static bool vis_cb(const char* id, uint8_t* v) {
  bool b = *v != 0;
  bool ch = igCheckbox(id, &b);
  if (ch) *v = b ? 1 : 0;
  return ch;
}

static void draw_cat_display(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Performance & Refresh");
  if (row_begin("VSync", "display fps sync refresh")) {
    if (igCheckbox("##vsync", &usrs->vsync)) {
      env->config.vsync = usrs->vsync;
      twindow_request_refresh(env->wnd);
    }
  }
  if (row_begin("FPS limit", "display refresh frame rate cap")) {
    int fps_index = 0;
    const int fps_values[] = {0, 60, 90, 120, 144, 165, 240, 360};
    for (int fi = 0; fi < 8; ++fi)
      if (usrs->fps_limit == fps_values[fi]) fps_index = fi;
    if (igCombo_Str_arr("##fps limit", &fps_index,
                        (const char*[]){"No software cap", "60 FPS", "90 FPS",
                                        "120 FPS", "144 FPS", "165 FPS",
                                        "240 FPS", "360 FPS"}, 8, -1))
      usrs->fps_limit = fps_values[fps_index];
  }
  if (row_begin("Uncapped FPS", "display immediate vulkan refresh")) {
    bool uncapped_fps = !usrs->vsync && usrs->fps_limit == 0;
    if (igCheckbox("##uncapped fps", &uncapped_fps)) {
      if (uncapped_fps) {
        usrs->fps_limit = 0;
        usrs->vsync = false;
      } else {
        usrs->vsync = true;
      }
      env->config.vsync = usrs->vsync;
      twindow_request_refresh(env->wnd);
    }
#ifdef ANDROID
    if (igIsItemHovered(0)) {
      if (env->ctx && env->ctx->supports_immediate)
        igSetTooltip("Uses Vulkan IMMEDIATE present mode on this device.");
      else
        igSetTooltip("Falls back to display-synced FIFO if IMMEDIATE mode is unavailable.");
    }
#endif
  }
  if (row_begin("Performance mode", "display fps lag boost")) {
    igCheckbox("##performance mode", &usrs->performance_mode);
  }
  sec_end();

  sec_begin("Typography & Fonts");
  if (row_begin("UI font size", "display text menu")) {
    igCombo_Str_arr("##ui font size", (int*)&usrs->ui_font_size,
                    (const char*[]){"Small", "Regular", "Large"}, 3, -1);
  }
  if (row_begin("Stats font size", "display text hud score")) {
    igCombo_Str_arr("##stats font size", (int*)&usrs->stats_font_size,
                    (const char*[]){"Small", "Regular", "Large"}, 3, -1);
  }
  if (row_begin("Leaderboard font size", "display text lb")) {
    igCombo_Str_arr("##leaderboard font size", (int*)&usrs->lb_font_size,
                    (const char*[]){"Small", "Regular", "Large"}, 3, -1);
  }
  if (row_begin("Names font size", "display text snake player")) {
    igCombo_Str_arr("##snake name font size", (int*)&usrs->snake_names_font_size,
                    (const char*[]){"Small", "Regular", "Large"}, 3, -1);
  }
  sec_end();

  sec_begin("Background");
  if (row_begin("Background style", "display wallpaper theme custom")) {
    igCombo_Str_arr("##background style", &usrs->background_style,
                    (const char*[]){
                        "Classic", "Dark tiles", "USA Star", "Stained Glass",
                        "Snakey", "Seigaiha", "Rizz", "Red Cube",
                        "Purple Cube", "Paint", "Leaves", "Kitties",
                        "Hex Ice", "Hex B", "Blue Cube", "Asanoha",
                        "2016 Background", "Custom (Upload)"}, 18, -1);
  }
#ifdef ANDROID
  if (row_begin("Custom background", "display upload gallery image wallpaper")) {
    if (igButton("Upload from gallery##up_bg", (ImVec2){-1, 0})) {
      if (android_jni_request_custom_background()) {
        usrs->background_style = 17;
        save_user_settings(usrs);
      }
    }
  }
#endif
  sec_end();
}

static void draw_cat_hud(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Leaderboard");
  if (row_begin("Leaderboard title", "hud lb header")) {
    igInputTextWithHint("##leaderboard title", "Vlither Leaderboard",
                        usrs->leaderboard_title, sizeof usrs->leaderboard_title,
                        ImGuiInputTextFlags_None, NULL, NULL);
  }
  if (row_begin("Title text colour", "hud lb color")) {
    igColorEdit4("##leaderboard title colour", usrs->leaderboard_title_color,
                 ImGuiColorEditFlags_AlphaBar);
  }
  if (row_begin("Leaderboard style", "hud lb gradient color")) {
    igCombo_Str_arr("##leaderboard style", &usrs->ntl_leaderboard_style,
                    (const char*[]){"Snake colours", "Top-10 gradient",
                                    "Single colour"}, 3, -1);
  }
  if (row_begin("Player text colour", "hud lb single color")) {
    igBeginDisabled(usrs->ntl_leaderboard_style != 2);
    igColorEdit4("##leaderboard player colour", usrs->ntl_leaderboard_color,
                 ImGuiColorEditFlags_AlphaBar);
    igEndDisabled();
  }
  sec_end();

  sec_begin("HUD, Chat & Tags");
  if (row_begin("Show snake scores", "hud length score")) {
    igCheckbox("##snake scores", &usrs->snake_scores);
  }
  if (row_begin("Chat timestamps", "hud chat time")) {
    igCheckbox("##chat timestamps", &usrs->ntl_chat_timestamps);
  }
  if (row_begin("Stealth mode", "hud hide name privacy")) {
    igCheckbox("##stealth mode", &usrs->ntl_stealth_mode);
  }
  if (row_begin("In-game Replays button", "hud replay replays button")) {
    bool rp_btn = user_replay_btn_ingame(usrs);
    if (igCheckbox("##in-game replays button", &rp_btn))
      user_set_replay_btn_ingame(usrs, rp_btn);
    if (igIsItemHovered(0))
      igSetTooltip("Shows the Replays button in-game. Off by default; you can still open Replays from Settings or Events.");
  }
  if (row_begin("Show NTL tags", "hud tags")) {
    igCheckbox("##show NTL tags", &usrs->show_ntl_tags);
  }
  if (row_begin("Show Vlither tags", "hud tags")) {
    igCheckbox("##show Vlither tags", &usrs->show_vlither_tags);
  }
  if (row_begin("Show own nickname", "hud name self")) {
    igCheckbox("##show own nickname ingame", &usrs->show_own_nickname_ingame);
    if (igIsItemHovered(0))
      igSetTooltip("Shows your own nickname above your snake when Show Names is active.");
  }
  sec_end();
}

static void draw_cat_camera_map(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Camera & Zoom");
  if (row_begin("Smooth zoom", "camera zoom")) {
    igCheckbox("##smooth zoom", &usrs->smooth_zoom);
  }
  if (row_begin("Zoom step", "camera zoom speed")) {
    igSliderFloat("##zoom step", &usrs->zoom_step, 0.05f, 0.5f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Look ahead", "camera lead view")) {
    bool look_ahead = user_look_ahead(usrs);
    if (igCheckbox("##look ahead", &look_ahead))
      user_set_look_ahead(usrs, look_ahead);
    if (igIsItemHovered(0))
      igSetTooltip("Camera leads your snake so you see more space ahead. Off by default.");
  }
  if (row_begin("Border color", "map arena edge color")) {
    igColorEdit3("##border color", usrs->bd_color, ImGuiColorEditFlags_None);
  }
  sec_end();

  sec_begin("Minimap");
  if (row_begin("Minimap size", "map radar")) {
    igSliderInt("##minimap size", &usrs->minimap_size, 96, 512, "%d px",
                ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Clock map", "map radar numbers 12 3 6 9")) {
    igCheckbox("##clock map", &usrs->minimap_clock);
  }
  if (row_begin("Dynamic minimap", "map radar scale")) {
    igCheckbox("##dynamic minimap", &usrs->ntl_dynamic_minimap);
  }
  if (row_begin("Border-distance indicator", "map edge warning")) {
    igCheckbox("##border indicator", &usrs->ntl_border_indicator);
  }
  if (row_begin("Show my minimap name", "map name self")) {
    igCheckbox("##show own minimap name", &usrs->minimap_show_own_name);
  }
  if (row_begin("My minimap name", "map label")) {
    igInputTextWithHint("##own minimap name", "Use nickname",
                        usrs->minimap_display_name,
                        sizeof usrs->minimap_display_name,
                        ImGuiInputTextFlags_None, NULL, NULL);
  }
  if (row_begin("Custom minimap position", "map move")) {
    igCheckbox("##minimap custom", &usrs->minimap_pos_custom);
  }
  if (row_begin("Drag/resize minimap", "map touch edit")) {
    igCheckbox("##minimap drag", &usrs->minimap_drag_enabled);
  }
  if (row_begin("Minimap X", "map position horizontal")) {
    igBeginDisabled(!usrs->minimap_pos_custom);
    igSliderFloat("##minimap x", &usrs->minimap_rel_x, 0.0f, 1.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (row_begin("Minimap Y", "map position vertical")) {
    igBeginDisabled(!usrs->minimap_pos_custom);
    igSliderFloat("##minimap y", &usrs->minimap_rel_y, 0.0f, 1.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (row_begin("Reset minimap position", "map default")) {
    if (igButton("Reset##minimap", (ImVec2){-1, 0})) {
      usrs->minimap_pos_custom = false;
      usrs->minimap_rel_x = 0.84f;
      usrs->minimap_rel_y = 0.78f;
    }
  }
  sec_end();

  sec_begin("Ping & FPS Histogram");
  bool hist_on = user_histogram_enabled(usrs);
  if (row_begin("Show Ping & FPS histogram",
                "hud ntl histogram graph ping fps stats")) {
    if (igCheckbox("##hist_en", &hist_on))
      user_set_histogram_enabled(usrs, hist_on);
  }
  if (row_begin("Histogram size", "hud ntl histogram size scale")) {
    igBeginDisabled(!hist_on);
    int hsz = user_histogram_size_pct(usrs);
    if (igSliderInt("##hist_sz", &hsz, 50, 200, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      user_set_histogram_size_pct(usrs, hsz);
    igEndDisabled();
  }
  if (row_begin("Histogram X position", "hud ntl histogram x horizontal")) {
    igBeginDisabled(!hist_on);
    int hx = user_histogram_pos_x(usrs);
    if (igSliderInt("##hist_x", &hx, 0, 100, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      user_set_histogram_pos_x(usrs, hx);
    igEndDisabled();
  }
  if (row_begin("Histogram Y position", "hud ntl histogram y vertical")) {
    igBeginDisabled(!hist_on);
    int hy = user_histogram_pos_y(usrs);
    if (igSliderInt("##hist_y", &hy, 0, 100, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      user_set_histogram_pos_y(usrs, hy);
    igEndDisabled();
  }
  if (row_begin("Reset histogram", "hud ntl histogram default")) {
    if (igButton("Reset##hist_rst", (ImVec2){-1, 0})) {
      user_set_histogram_size_pct(usrs, 100);
      user_set_histogram_pos_x(usrs, 1);
      user_set_histogram_pos_y(usrs, 88);
    }
  }
  sec_end();
}

static void draw_cat_gameplay(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Gameplay & Controls");
  if (row_begin("Instant restart", "gameplay respawn")) {
    igCheckbox("##instant restart", &usrs->instant_restart);
  }
  if (row_begin("Instant death", "gameplay skip spectator")) {
    igCheckbox("##instant death", &usrs->instant_death);
    if (igIsItemHovered(0))
      igSetTooltip("Skips the after-death spectator view and returns to the homepage right away.");
  }
  if (row_begin("Restart with right click", "gameplay mouse")) {
    igCheckbox("##restart rc", &usrs->restart_rc);
  }
  if (row_begin("Quit with middle click", "gameplay mouse")) {
    igCheckbox("##quit mc", &usrs->quit_mc);
  }
  sec_end();

#ifdef ANDROID
  sec_begin("Recording & Screenshots");
  if (row_begin("Record gameplay in server", "capture video record")) {
    igCheckbox("##record gameplay", &usrs->record_gameplay);
    if (igIsItemHovered(0))
      igSetTooltip("Starts after joining a server and stops on the homepage.");
  }
  if (row_begin("Screenshot after kill", "capture kill shots")) {
    if (igButton("Open Screenshots##shots", (ImVec2){-1, 0}))
      android_jni_open_screenshots();
    if (igIsItemHovered(0))
      igSetTooltip("Configure kill screenshots and view saved shots.");
  }
  sec_end();
#endif

  sec_begin("Assist Laser");
  if (row_begin("Laser color", "gameplay assist aim line")) {
    igColorEdit4("##laser color", usrs->laser_color,
                 ImGuiColorEditFlags_AlphaBar);
  }
  if (row_begin("Laser thickness", "gameplay assist width")) {
    igSliderInt("##laser thickness", &usrs->laser_thickness, 1, 4, "%d px",
                ImGuiSliderFlags_AlwaysClamp);
  }
#ifdef ANDROID
  if (row_begin("Joystick laser length", "gameplay assist reach")) {
    int laser_len = user_laser_len_pct(usrs);
    if (igSliderInt("##laser length", &laser_len, 10, 200, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      user_set_laser_len_pct(usrs, laser_len);
  }
#endif
  sec_end();
}

static void draw_cat_bot(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Bot Behavior");
  if (row_begin("Bot circle after score", "bot coil score")) {
    igSliderInt("##circle after", &usrs->bot_follow_circle_score, 1000, 6000,
                "%d", ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Bot radius multiplier", "bot avoid circle radius")) {
    igSliderInt("##rad mult", &usrs->bot_radius_mult, 10, 40, "%dx",
                ImGuiSliderFlags_AlwaysClamp);
  }
  sec_end();

  sec_begin("Decision Visuals");
  if (row_begin("Visuals without bot", "manual shadow overlay decision")) {
    igCheckbox("##vis_manual", &usrs->vis_manual);
  }
  if (row_begin("Visual: prey fill", "bot blue target")) {
    vis_cb("##vis_el_0", &usrs->vis_el[0]);
  }
  if (row_begin("Visual: danger lines", "bot threat warning")) {
    vis_cb("##vis_el_1", &usrs->vis_el[1]);
  }
  if (row_begin("Visual: collision rings", "bot collider crash")) {
    vis_cb("##vis_el_2", &usrs->vis_el[2]);
  }
  if (row_begin("Visual: head circle", "bot head turn")) {
    vis_cb("##vis_el_3", &usrs->vis_el[3]);
  }
  if (row_begin("Visual: encircle zone", "bot coil zone")) {
    vis_cb("##vis_el_4", &usrs->vis_el[4]);
  }
  if (row_begin("Visual: avoid arrows", "bot dodge vector")) {
    vis_cb("##vis_el_5", &usrs->vis_el[5]);
  }
  if (row_begin("Visual: food target", "bot pellet cross")) {
    vis_cb("##vis_el_6", &usrs->vis_el[6]);
  }
  if (row_begin("Visual: goal marker", "bot destination aim")) {
    vis_cb("##vis_el_7", &usrs->vis_el[7]);
  }
  if (row_begin("Visual: status badge", "bot stage label")) {
    vis_cb("##vis_el_8", &usrs->vis_el[8]);
  }
  sec_end();
}

static void draw_cat_graphics(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  sec_begin("Ultra Low Graphics");
  if (row_begin("Ultra low graphics", "ulg flat low fps render scale")) {
    bool ulg_on = usrs->ultra_low_graphics;
    if (igCheckbox("##ultra low graphics", &ulg_on)) {
      apply_ultra_low_graphics(usrs, ulg_on);
      env->config.vsync = usrs->vsync;
      twindow_request_refresh(env->wnd);
    }
    if (igIsItemHovered(0))
      igSetTooltip("Ultra Low Graphics: flat snakes, square food, no background/glow/tags, uncapped FPS, and render scale. Restores previous settings when turned off.");
  }
  if (row_begin("Render scale", "ulg resolution scale percentage")) {
    igBeginDisabled(!usrs->ultra_low_graphics);
    igSliderInt("##ulg render scale", &usrs->ulg_render_scale_pct, 50, 100,
                "%d%%", ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (row_begin("Snake style", "ulg snake render mode flat orb skinless texture")) {
    igBeginDisabled(!usrs->ultra_low_graphics);
    int ulg_rm = usrs->modes[0].render_mode;
    if (ulg_rm < 0 || ulg_rm > 3) ulg_rm = 2;
    if (igCombo_Str_arr("##ulg render mode", &ulg_rm,
                        (const char*[]){"Texture", "Orb", "Flat", "Skinless"},
                        4, -1)) {
      usrs->modes[0].render_mode = ulg_rm;
      usrs->modes[1].render_mode = ulg_rm;
    }
    igEndDisabled();
  }
  sec_end();

  if (!sf_searching()) {
    ImGuiStyle* style = igGetStyle();
    ImVec2 av;
    igGetContentRegionAvail(&av);
    float mw = (av.x - style->ItemSpacing.x * 2.0f) * 0.34f;
    float cw = av.x - mw * 2.0f - style->ItemSpacing.x * 2.0f;
    if (s_gfx_mode == 0)
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.50f, 0.78f, 0.95f});
    if (igButton("Normal Mode##gm0", (ImVec2){mw, 0})) s_gfx_mode = 0;
    if (s_gfx_mode == 0) igPopStyleColor(1);
    igSameLine(0, style->ItemSpacing.x);
    if (s_gfx_mode == 1)
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.16f, 0.56f, 0.36f, 0.95f});
    if (igButton("Assist Mode##gm1", (ImVec2){mw, 0})) s_gfx_mode = 1;
    if (s_gfx_mode == 1) igPopStyleColor(1);
    igSameLine(0, style->ItemSpacing.x);
    if (igButton(s_gfx_mode == 0 ? "Copy -> Assist##gmc" : "Copy -> Normal##gmc",
                 (ImVec2){fmaxf(80.0f, cw), 0})) {
      copy_mode_settings(usrs, s_gfx_mode, 1 - s_gfx_mode);
    }
    igSpacing();
  }

  int i = s_gfx_mode;
  gameplay_mode* mode = usrs->modes + i;
  igPushID_Int(i + 10);

  sec_begin(i == 0 ? "Normal Mode - Preset & Visibility" : "Assist Mode - Preset & Visibility");
  if (row_begin("Graphics preset", "graphics competitive low normal high")) {
    int selected_preset = usrs->mode_graphics_preset[i];
    if (igCombo_Str_arr("##graphics preset", &selected_preset,
                        (const char*[]){"Custom", "Competitive",
                                        "Low quality", "Normal",
                                        "High quality"}, 5, -1)) {
      if (selected_preset > 0)
        apply_mode_graphics_preset(usrs, i, selected_preset);
      else
        usrs->mode_graphics_preset[i] = 0;
    }
  }
  if (row_begin("Show all tags", "graphics tags")) {
    bool tags_on = !MODE_TAGS_OFF(usrs, i);
    if (igCheckbox("##show all tags", &tags_on))
      MODE_SET_TAGS_OFF(usrs, i, !tags_on);
  }
  if (row_begin("Hide enemy tags", "graphics tags competitive")) {
    igCheckbox("##hide enemy tags", &usrs->mode_hide_enemy_tags[i]);
  }
  if (row_begin("Hide enemy cosmetics", "graphics accessories competitive")) {
    igCheckbox("##hide enemy cosmetics", &usrs->mode_hide_enemy_cosmetics[i]);
  }
  if (row_begin("High-visibility skins", "graphics skins competitive")) {
    igCheckbox("##high visibility skins", &usrs->mode_high_visibility_skins[i]);
  }
  if (row_begin("Snake Nicks+", "graphics names")) {
    igCheckbox("##nicks plus", &usrs->mode_nicks_plus[i]);
  }
  if (row_begin("Names above body", "graphics names top")) {
    igCheckbox("##names above", &usrs->mode_names_on_top[i]);
  }
  if (row_begin("Skinless (always)", "graphics skinless peek")) {
    igCheckbox("##skinless peek", &usrs->mode_skinless_peek[i]);
  }
  if (row_begin("Own true skin", "graphics skin self")) {
    igCheckbox("##own true skin", &usrs->mode_own_true_skin[i]);
  }
  if (row_begin("Team true skins", "graphics skin team")) {
    igCheckbox("##team true skins", &usrs->mode_team_true_skin[i]);
  }
  if (row_begin("Show background", "graphics bg")) {
    igCheckbox("##bg", &mode->show_background);
  }
  if (row_begin("Background scale", "graphics bg zoom")) {
    igSliderFloat("##bgs", &mode->bg_scale, 0.05f, 4.0f, "%.2fx",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Show accessories", "graphics cosmetics hats")) {
    igCheckbox("##acc", &mode->show_accessories);
  }
  if (row_begin("Death effect", "graphics wave particles")) {
    igCheckbox("##death effect", &mode->death_effect);
  }
  if (row_begin("Outline player names", "graphics text names")) {
    igCheckbox("##player names outline", &mode->player_names_outline);
  }
  sec_end();

  sec_begin(i == 0 ? "Normal Mode - Snake Rendering" : "Assist Mode - Snake Rendering");
  if (row_begin("Render mode", "graphics snake flat orb texture skinless")) {
    igCombo_Str_arr("##render mode", &mode->render_mode,
                    (const char*[]){"Texture", "Orb", "Flat", "Skinless"}, 4, -1);
  }
  bool split_rm = user_split_rm_enabled(usrs, i);
  if (row_begin("Make other players texture and your other",
                "graphics snake enemy yourself texture orb flat skinless")) {
    if (igCheckbox("##split_rm_en", &split_rm))
      user_set_split_rm_enabled(usrs, i, split_rm);
  }
  int enemy_rm = user_split_rm_enemy(usrs, i);
  int self_rm = user_split_rm_self(usrs, i);
  if (row_begin("Enemy", "graphics snake enemy texture orb flat skinless")) {
    igBeginDisabled(!split_rm);
    if (igCombo_Str_arr("##split_rm_enemy", &enemy_rm,
                        (const char*[]){"Texture", "Orb", "Flat", "Skinless"},
                        4, -1))
      user_set_split_rm_enemy(usrs, i, enemy_rm);
    igEndDisabled();
  }
  if (row_begin("Yourself", "graphics snake yourself own texture orb flat skinless")) {
    igBeginDisabled(!split_rm);
    if (igCombo_Str_arr("##split_rm_self", &self_rm,
                        (const char*[]){"Texture", "Orb", "Flat", "Skinless"},
                        4, -1))
      user_set_split_rm_self(usrs, i, self_rm);
    igEndDisabled();
  }
  if (row_begin("Snake shadow", "graphics shadow")) {
    igCheckbox("##shad", &mode->show_shadows);
  }
  if (row_begin("Shadow strength", "graphics shadow")) {
    igBeginDisabled(!mode->show_shadows);
    igSliderFloat("##shadow strength", &usrs->snake_shadow_strength[i],
                  0.0f, 3.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (row_begin("Segment separation", "graphics qsm ring spacing")) {
    igSliderFloat("##bps", &mode->qsm, 1.0f, 4.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Transparent skin", "graphics alpha opacity")) {
    igCheckbox("##transparent skin", &mode->transparent_skin);
  }
  if (row_begin("Skin opacity", "graphics transparent alpha")) {
    igBeginDisabled(!mode->transparent_skin);
    int opacity_percent = (int)(usrs->transparent_skin_opacity[i] * 100.0f + 0.5f);
    if (igSliderInt("##skin opacity", &opacity_percent, 15, 85, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      usrs->transparent_skin_opacity[i] = opacity_percent / 100.0f;
    igEndDisabled();
  }
  if (row_begin("Skinless opacity", "graphics skinless alpha")) {
    bool any_skinless = (mode->render_mode == 3) ||
                        (split_rm && (enemy_rm == 3 || self_rm == 3));
    igBeginDisabled(!any_skinless);
    int skinless_pct = user_skinless_opacity_pct(usrs, i);
    if (igSliderInt("##skinless opacity", &skinless_pct, 5, 100, "%d%%",
                    ImGuiSliderFlags_AlwaysClamp))
      user_set_skinless_opacity_pct(usrs, i, skinless_pct);
    igEndDisabled();
  }
  if (row_begin("Center line (your snake)", "graphics spine")) {
    igCheckbox("##center line", &mode->center_line);
  }
  if (row_begin("Center line (other snakes)", "graphics spine")) {
    igCheckbox("##center line others", &usrs->center_line_others[i]);
  }
  if (row_begin("Head dot", "graphics crosshair")) {
    igCheckbox("##head dot", &mode->show_crosshair);
  }
  if (row_begin("Boost effect", "graphics glow")) {
    igCheckbox("##boost", &mode->show_boost);
  }
  if (row_begin("Boost style", "graphics boost normal simple")) {
    igBeginDisabled(!mode->show_boost);
    igCombo_Str_arr("##boost type", &mode->boost_type,
                    (const char*[]){"Normal", "Simple"}, 2, -1);
    igEndDisabled();
  }
  if (row_begin("Boost effect strength", "graphics boost intensity")) {
    igBeginDisabled(!mode->show_boost);
    igSliderFloat("##boost strength", &mode->boost_strength, 0.25f, 3.0f,
                  "%.2fx", ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  sec_end();

  sec_begin(i == 0 ? "Normal Mode - Food" : "Assist Mode - Food");
  if (row_begin("Food shader", "graphics food solid rings square")) {
    igCombo_Str_arr("##food type", &mode->food_type,
                    (const char*[]){"Solid", "Rings", "Square food"}, 3, -1);
  }
  if (row_begin("Food scale (all)", "graphics food size")) {
    igSliderFloat("##food scale", &mode->food_scale, 0.25f, 3.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Normal food scale", "graphics food ambient size")) {
    igSliderFloat("##normal food scale", &usrs->normal_food_scale[i],
                  0.25f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Death food scale", "graphics food kill size")) {
    igSliderFloat("##death food scale", &usrs->death_food_scale[i],
                  0.25f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Boost food scale", "graphics food trail size")) {
    igSliderFloat("##boost food scale", &usrs->boost_food_scale[i],
                  0.25f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (row_begin("Food float", "graphics food animation")) {
    igCheckbox("##food float", &mode->food_float);
  }
  if (row_begin("Food flicker", "graphics food pulse")) {
    igCheckbox("##food flicker", &mode->food_flicker);
  }
  if (row_begin("Food glow", "graphics food bloom")) {
    igCheckbox("##food glow", &usrs->food_glow[i]);
  }
  if (row_begin("Uniform food color", "graphics food single color")) {
    igCheckbox("##uniform food color", &mode->uniform_food_color);
    igSameLine(0, 8.0f);
    igBeginDisabled(!mode->uniform_food_color);
    igSetNextItemWidth(-1.0f);
    igColorEdit3("##fdcolor", mode->food_color, ImGuiColorEditFlags_None);
    igEndDisabled();
  }
  sec_end();

  igPopID();
}

static void draw_cat_hotkeys(tenv* env) {
  user_settings* usrs = &env->usr->usrs;
  ImGuiStyle* style = igGetStyle();
  float frame_h = igGetFrameHeight();

  sec_begin("Gameplay Hotkeys");
  for (int i = 0; i < NUM_HOTKEYS; i++) {
    hotkey* hk = usrs->hotkeys + i;
    if (!row_begin(hk->description, "hotkey key bind")) continue;
    igPushID_Int(i);
    igSetNextItemWidth(frame_h * 2.1f);
    char preview_char[2] = {(char)hk->key, 0};
    if (igBeginCombo("##hotkey code", preview_char, ImGuiComboFlags_None)) {
      for (int c = 48; c < 58; c++) {
        char sel[2] = {(char)c, 0};
        bool used = false;
        for (int d = 0; d < NUM_HOTKEYS; d++)
          if (c == usrs->hotkeys[d].key && hk->key != usrs->hotkeys[d].key)
            used = true;
        if (igSelectable_Bool(sel, c == hk->key,
                              used ? ImGuiSelectableFlags_Disabled
                                   : ImGuiSelectableFlags_None,
                              (ImVec2){0, 0}))
          hk->key = c;
      }
      for (int c = 65; c < 91; c++) {
        char sel[2] = {(char)c, 0};
        bool used = (c == GLFW_KEY_M || c == GLFW_KEY_N);
        for (int d = 0; d < NUM_HOTKEYS; d++)
          if (c == usrs->hotkeys[d].key && hk->key != usrs->hotkeys[d].key)
            used = true;
        if (igSelectable_Bool(sel, c == hk->key,
                              used ? ImGuiSelectableFlags_Disabled
                                   : ImGuiSelectableFlags_None,
                              (ImVec2){0, 0}))
          hk->key = c;
      }
      igEndCombo();
    }
    igSameLine(0, style->ItemInnerSpacing.x);
    igSetNextItemWidth(-1.0f);
    if (i == HOTKEY_RESTART || i == HOTKEY_QUIT) {
      igBeginDisabled(true);
      igCombo_Str_arr("##hotkey mode", &(int){0}, (const char*[]){"Toggle"}, 1, -1);
      igEndDisabled();
    } else {
      igCombo_Str_arr("##hotkey mode", &hk->mode,
                      (const char*[]){"Toggle", "Press and hold"}, 2, -1);
    }
    igPopID();
  }
  sec_end();

  sec_begin("Shortcuts");
  if (row_begin("Cycle snake shader", "hotkey key shader")) {
    igSetNextItemWidth(frame_h * 2.4f);
    draw_vlither_key_selector("##shader cycle key", &usrs->shader_cycle_key);
  }
  if (row_begin("Toggle invisible own skin", "hotkey key invisible")) {
    igSetNextItemWidth(frame_h * 2.4f);
    draw_vlither_key_selector("##invisible skin key", &usrs->invisible_skin_key);
  }
  if (row_begin("Open settings", "hotkey key menu")) {
    igSetNextItemWidth(frame_h * 2.4f);
    draw_vlither_key_selector("##open settings key", &usrs->settings_key);
  }
  if (row_begin("Open controls", "hotkey key controls")) {
    igSetNextItemWidth(frame_h * 2.4f);
    draw_vlither_key_selector("##open controls key", &usrs->controls_key);
  }
  if (row_begin("SOS help (fixed S)", "hotkey key sos")) {
    igTextDisabled("S = 4 min + Help me!");
  }
  sec_end();
}

void ui_settings_init(tenv* env) { (void)env; }

void ui_settings(tenv* env) {
  tuser_data* usr = env->usr;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  game_data* gdata = &usr->gdata;

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  ImVec2 win_sz;
  igGetWindowSize(&win_sz);
  float frame_h = igGetFrameHeight();
  float pad = fmaxf(12.0f, style->WindowPadding.x);
  float panel_w = fminf(win_sz.x - pad * 2.0f, 1140.0f);
  float panel_h = win_sz.y - pad * 2.0f;
  float panel_x = (win_sz.x - panel_w) * 0.5f;
  float panel_y = (win_sz.y - panel_h) * 0.5f;

  igSetCursorPos((ImVec2){panel_x, panel_y});
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 16.0f);
  igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){16.0f, 14.0f});
  igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 8.0f);
  igPushStyleColor_Vec4(ImGuiCol_ChildBg, (ImVec4){0.04f, 0.06f, 0.11f, 0.93f});
  igPushStyleColor_Vec4(ImGuiCol_Border, (ImVec4){0.24f, 0.48f, 0.88f, 0.45f});

  if (igBeginChild_Str("##settings_root", (ImVec2){panel_w, panel_h},
                       ImGuiChildFlags_Borders,
                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav)) {
    bool show_rp_quick = !gdata->preview_active && gdata->conn == CONNECTED &&
                         ntl_replay_is_ours_server(usrs->server_address);

    igTextColored((ImVec4){0.55f, 0.84f, 1.0f, 1.0f}, "Settings");
    igSameLine(0, 14.0f);
    ImVec2 hdr_av;
    igGetContentRegionAvail(&hdr_av);
    float clear_w = s_set_search[0] ? 64.0f : 0.0f;
    float rp_w = show_rp_quick ? fminf(160.0f, hdr_av.x * 0.32f) : 0.0f;
    float search_w = hdr_av.x - clear_w - rp_w -
                     (clear_w > 0 ? style->ItemSpacing.x : 0.0f) -
                     (rp_w > 0 ? style->ItemSpacing.x : 0.0f);
    igSetNextItemWidth(fmaxf(100.0f, search_w));
    igInputTextWithHint("##settings_search", "Search any setting...",
                        s_set_search, sizeof s_set_search,
                        ImGuiInputTextFlags_None, NULL, NULL);
    if (clear_w > 0.0f) {
      igSameLine(0, style->ItemSpacing.x);
      if (igButton("Clear##s_clr", (ImVec2){clear_w, 0})) s_set_search[0] = 0;
    }
    if (show_rp_quick) {
      igSameLine(0, style->ItemSpacing.x);
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.48f, 0.72f, 0.92f});
      if (igButton("Replays##set_open_rp", (ImVec2){rp_w, 0})) {
        save_user_settings(usrs);
        gdata->curr_screen = PLAYING;
        ntl_replay_open_ingame_panel(env);
      }
      igPopStyleColor(1);
    }

    igSpacing();

    bool searching = sf_searching();
    bool landscape = panel_w >= 680.0f;
    float btn_h = fmaxf(34.0f, frame_h * 1.45f);
    float footer_h = btn_h + style->ItemSpacing.y * 2.0f + 4.0f;

    if (!searching && !landscape) {
      ImVec2 cav;
      igGetContentRegionAvail(&cav);
      int cols = 4;
      float cw = (cav.x - style->ItemSpacing.x * (cols - 1)) / (float)cols;
      for (int c = 0; c < 7; ++c) {
        if (c > 0 && c % cols != 0) igSameLine(0, style->ItemSpacing.x);
        bool act = (s_cat == c);
        if (act)
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.16f, 0.48f, 0.82f, 0.95f});
        char lbl[40];
        snprintf(lbl, sizeof lbl, "%s##cat_%d", CAT_NAMES[c], c);
        if (igButton(lbl, (ImVec2){cw, 0})) s_cat = c;
        if (act) igPopStyleColor(1);
      }
      igSeparator();
    }

    ImVec2 body_av;
    igGetContentRegionAvail(&body_av);
    float body_h = fmaxf(80.0f, body_av.y - footer_h);

    if (!searching && landscape) {
      float side_w = fminf(190.0f, panel_w * 0.24f);
      igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                            (ImVec4){0.05f, 0.08f, 0.13f, 0.75f});
      igBeginChild_Str("##settings_nav", (ImVec2){side_w, body_h},
                       ImGuiChildFlags_Borders, ImGuiWindowFlags_None);
      for (int c = 0; c < 7; ++c) {
        bool act = (s_cat == c);
        if (act)
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.16f, 0.48f, 0.82f, 0.95f});
        else
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.10f, 0.14f, 0.22f, 0.55f});
        char lbl[40];
        snprintf(lbl, sizeof lbl, "%s##snav_%d", CAT_NAMES[c], c);
        if (igButton(lbl, (ImVec2){-1.0f, fmaxf(34.0f, frame_h * 1.4f)}))
          s_cat = c;
        igPopStyleColor(1);
      }
      igEndChild();
      igPopStyleColor(1);
      igSameLine(0, 12.0f);
    }

    igBeginChild_Str("##settings_content", (ImVec2){0, body_h},
                     ImGuiChildFlags_None,
                     ImGuiWindowFlags_AlwaysVerticalScrollbar);
    if (searching) {
      draw_cat_display(env);
      draw_cat_hud(env);
      draw_cat_camera_map(env);
      draw_cat_gameplay(env);
      draw_cat_bot(env);
      draw_cat_graphics(env);
      draw_cat_hotkeys(env);
    } else {
      switch (s_cat) {
        case 0: draw_cat_display(env); break;
        case 1: draw_cat_hud(env); break;
        case 2: draw_cat_camera_map(env); break;
        case 3: draw_cat_gameplay(env); break;
        case 4: draw_cat_bot(env); break;
        case 5: draw_cat_graphics(env); break;
        case 6: draw_cat_hotkeys(env); break;
        default: break;
      }
    }
    igEndChild();

    igSeparator();
    ImVec2 fav;
    igGetContentRegionAvail(&fav);
#ifdef ANDROID
    float fbtn_w = (fav.x - style->ItemSpacing.x * 3.0f) * 0.25f;
    if (igButton("Backup##s_bak", (ImVec2){fbtn_w, btn_h})) {
      save_user_settings(usrs);
      if (!android_jni_request_settings_backup())
        settings_transfer_unavailable = true;
    }
    igSameLine(0, style->ItemSpacing.x);
    if (igButton("Restore##s_res", (ImVec2){fbtn_w, btn_h}))
      igOpenPopup_Str("Load Vlither backup?", 0);
    igSameLine(0, style->ItemSpacing.x);
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.54f, 0.20f, 0.20f, 0.90f});
    if (igButton("Reset##s_rst", (ImVec2){fbtn_w, btn_h}))
      igOpenPopup_Str("Reset all settings?", 0);
    igPopStyleColor(1);
    igSameLine(0, style->ItemSpacing.x);
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.62f, 0.36f, 0.95f});
    if (igButton("OK##s_ok", (ImVec2){fbtn_w, btn_h})) {
      save_user_settings(usrs);
      gdata->curr_screen =
          (!gdata->preview_active &&
           (gdata->conn == CONNECTED || gdata->conn == CONNECTING))
              ? PLAYING
              : TITLE_SCREEN;
    }
    igPopStyleColor(1);
#else
    float fbtn_w = (fav.x - style->ItemSpacing.x) * 0.5f;
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.54f, 0.20f, 0.20f, 0.90f});
    if (igButton("Reset##s_rst", (ImVec2){fbtn_w, btn_h}))
      igOpenPopup_Str("Reset all settings?", 0);
    igPopStyleColor(1);
    igSameLine(0, style->ItemSpacing.x);
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.62f, 0.36f, 0.95f});
    if (igButton("OK##s_ok", (ImVec2){fbtn_w, btn_h})) {
      save_user_settings(usrs);
      gdata->curr_screen =
          (!gdata->preview_active &&
           (gdata->conn == CONNECTED || gdata->conn == CONNECTING))
              ? PLAYING
              : TITLE_SCREEN;
    }
    igPopStyleColor(1);
#endif

    if (igBeginPopupModal("Reset all settings?", NULL,
                          ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings)) {
      igTextWrapped("Reset every setting back to Vlither defaults?");
      igSpacing();
      if (igButton("Cancel##rst_c", (ImVec2){120.0f, btn_h}))
        igCloseCurrentPopup();
      igSameLine(0, style->ItemSpacing.x);
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.64f, 0.20f, 0.20f, 0.95f});
      if (igButton("Reset##rst_y", (ImVec2){120.0f, btn_h})) {
        user_settings_default(usrs);
        env->config.vsync = usrs->vsync;
        twindow_request_refresh(env->wnd);
        igCloseCurrentPopup();
      }
      igPopStyleColor(1);
      igEndPopup();
    }

#ifdef ANDROID
    if (igBeginPopupModal("Load Vlither backup?", NULL,
                          ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings)) {
      igTextWrapped("This replaces all current settings, Controls and custom buttons. Vlither will close after a successful load; reopen it to apply the backup.");
      igSpacing();
      igTextColored((ImVec4){0.96f, 0.73f, 0.25f, 1.0f},
                    "Only choose a backup you created in Vlither.");
      igSpacing();
      if (igButton("Cancel##bak_c", (ImVec2){120.0f, btn_h}))
        igCloseCurrentPopup();
      igSameLine(0, style->ItemSpacing.x);
      if (igButton("Choose backup##bak_y", (ImVec2){160.0f, btn_h})) {
        if (!android_jni_request_settings_restore())
          settings_transfer_unavailable = true;
        igCloseCurrentPopup();
      }
      igEndPopup();
    }
    if (settings_transfer_unavailable) {
      igOpenPopup_Str("Backup unavailable", 0);
      settings_transfer_unavailable = false;
    }
    if (igBeginPopupModal("Backup unavailable", NULL,
                          ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings)) {
      igTextWrapped("Android could not open the file picker. Please try again.");
      if (igButton("OK##backup unavailable", (ImVec2){120.0f, btn_h}))
        igCloseCurrentPopup();
      igEndPopup();
    }
#endif
  }
  igEndChild();
  igPopStyleColor(2);
  igPopStyleVar(4);
  igPopFont();
}

void ui_settings_destroy(tenv* env) { (void)env; }
