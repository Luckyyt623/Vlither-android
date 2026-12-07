#include "controls.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "../arrow_styles.h"
#include "../user.h"
#include "key_buttons.h"
#ifdef ANDROID
#include "../android_jni.h"
#endif

static const char* const ARROW_STYLE_NAMES[ARROW_STYLE_COUNT] = {
    "Red Arrow", "Red 3D", "Blue 3D", "Blue Neon", "Colourful",
    "Wing 3D", "Yellow Double", "Purple", "Magenta",
};

enum { VROW_BOT_VIS = -2, VROW_MANUAL = -1 };

typedef struct {
  int id;
  const char* label;
  const char* keywords;
} vis_row;

static const vis_row VIS_ROWS[] = {
    {VROW_MANUAL, "Show visuals without bot",
     "manual shadow play gameplay own snake no bot master off default"},
    {VROW_BOT_VIS, "Show bot thinking",
     "bot auto autopilot hotkey thinking decisions"},
    {VIS_EL_PREY_FILL, "Prey fill (blue)",
     "blue fill prey target edible snake body points"},
    {VIS_EL_THREAT_LINES, "Danger lines + glow",
     "danger threat lines glow heat red orange yellow green distance warning"},
    {VIS_EL_COLLIDERS, "Collision rings",
     "collision collider rings red yellow circle hit crash enemy"},
    {VIS_EL_HEAD_CIRCLE, "Head circle",
     "head circle pulse yellow turn radius"},
    {VIS_EL_ENCIRCLE_ZONE, "Encircle / coil zone",
     "encircle coil zone radius circle trap surround ring blue"},
    {VIS_EL_AVOID_VECTORS, "Avoid arrows",
     "avoid avoidance arrow vector direction escape line dodge"},
    {VIS_EL_FOOD_TARGET, "Food target",
     "food target green cross pellet eat"},
    {VIS_EL_GOAL_MARKER, "Goal marker",
     "goal destination magenta pink cross where going aim"},
    {VIS_EL_STATUS_BADGE, "Status badge",
     "status badge label text corner stage boost coast avoid"},
};
#define VIS_ROW_COUNT ((int)(sizeof VIS_ROWS / sizeof VIS_ROWS[0]))

enum {
  CCAT_INPUT = 0,
  CCAT_BOOST_JOY,
  CCAT_ARROW,
  CCAT_ZOOM,
  CCAT_KEYS,
  CCAT_VISUALS,
  CCAT_COUNT
};

static const char* const CCAT_NAMES[CCAT_COUNT] = {
    "Input & Layout",
    "Boost & Joystick",
    "Arrow & Cursor",
    "Zoom Slider",
    "Key Buttons",
    "Decision Visuals",
};

static int s_ctrl_cat = CCAT_INPUT;
static char s_ctrl_search[64] = "";
static bool s_ctrl_sec_open = false;
static const char* s_ctrl_sec_title = NULL;
static int s_ctrl_sec_uid = 0;
static int s_ctrl_matches = 0;

static bool cf_has(const char* hay, const char* needle, size_t nlen) {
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

static bool cf_match(const char* label, const char* kw) {
  if (!s_ctrl_search[0]) return true;
  const char* p = s_ctrl_search;
  while (*p) {
    while (*p == ' ') ++p;
    if (!*p) break;
    const char* e = p;
    while (*e && *e != ' ') ++e;
    size_t n = (size_t)(e - p);
    if (!cf_has(label, p, n) && !cf_has(kw, p, n) &&
        !cf_has(s_ctrl_sec_title, p, n))
      return false;
    p = e;
  }
  return true;
}

static void csec_begin(const char* title) {
  s_ctrl_sec_title = title;
  s_ctrl_sec_open = false;
}

static void csec_open_now(void) {
  if (s_ctrl_sec_open) return;
  s_ctrl_sec_open = true;
  ++s_ctrl_sec_uid;
  igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                        (ImVec4){0.055f, 0.085f, 0.135f, 0.78f});
  igPushStyleColor_Vec4(ImGuiCol_Border,
                        (ImVec4){0.24f, 0.44f, 0.78f, 0.34f});
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 12.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f, 12.0f});
  char id[32];
  snprintf(id, sizeof id, "##csec_%d", s_ctrl_sec_uid);
  igBeginChild_Str(id, (ImVec2){0.0f, 0.0f},
                   ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                   ImGuiWindowFlags_NoScrollbar |
                       ImGuiWindowFlags_NoScrollWithMouse);
  if (s_ctrl_sec_title && s_ctrl_sec_title[0]) {
    igTextColored((ImVec4){0.56f, 0.80f, 1.0f, 1.0f}, "%s", s_ctrl_sec_title);
    igSpacing();
  }
}

static void csec_end(void) {
  if (!s_ctrl_sec_open) return;
  igEndChild();
  igPopStyleVar(2);
  igPopStyleColor(2);
  igSpacing();
  s_ctrl_sec_open = false;
}

static bool crow_begin(const char* label, const char* kw) {
  if (!cf_match(label, kw)) return false;
  csec_open_now();
  ++s_ctrl_matches;
  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  float ctrl_w = avail.x * 0.48f;
  if (ctrl_w < 130.0f) ctrl_w = avail.x * 0.46f;
  if (ctrl_w > 270.0f) ctrl_w = 270.0f;
  float lbl_w = avail.x - ctrl_w - 10.0f;
  if (lbl_w < 80.0f) lbl_w = 80.0f;

  igAlignTextToFramePadding();
  igPushTextWrapPos(igGetCursorPosX() + lbl_w);
  igTextUnformatted(label, NULL);
  igPopTextWrapPos();
  igSameLine(avail.x - ctrl_w + igGetStyle()->WindowPadding.x, 0.0f);
  igSetNextItemWidth(ctrl_w);
  return true;
}

static void reset_all_controls(user_settings* usrs) {
  usrs->external_input_mode = 0;
  usrs->ctrl_mode_trackpad = true;
  usrs->boost_pos_custom = false;
  usrs->boost_rel_x = 0.875f;
  usrs->boost_rel_y = 0.875f;
  usrs->boost_rel_size = 0.125f;
  usrs->boost_opacity = 1.0f;

  usrs->joy_pos_custom = false;
  usrs->joy_rel_x = 0.125f;
  usrs->joy_rel_y = 0.825f;
  usrs->joy_rel_size = 0.175f;
  usrs->joy_opacity = 1.0f;

  usrs->zoom_sensitivity = 1.0f;
  usrs->arrow_size = 1.0f;
  usrs->arrow_sensitivity = 1.0f;
  usrs->boost_arrow_anim = false;
  usrs->arrow_style = 0;
  usrs->arrow_invisible = false;
  usrs->arrow_sync_with_zoom = true;
  usrs->custom_arrow_enabled = false;
  usrs->head_dot_color[0] = 1.0f;
  usrs->head_dot_color[1] = 1.0f;
  usrs->head_dot_color[2] = 1.0f;
  usrs->bot_vis = true;
  usrs->vis_manual = false;
  for (int v = 0; v < VIS_EL_COUNT; ++v) usrs->vis_el[v] = 1;
  usrs->zslider_rel_x = 0.968f;
  usrs->zslider_rel_y = 0.500f;
  usrs->zslider_rel_h = 0.280f;
  usrs->zslider_opacity = 1.0f;
  usrs->zslider_thickness = 1.0f;
  usrs->zslider_thumb_scale = 1.0f;
  usrs->zslider_horizontal = false;
  usrs->zslider_hidden = false;

  for (int i = 0; i < NUM_HOTKEYS; ++i) usrs->hk_show_btn[i] = false;
  usrs->ctrl_swap_sides = false;
}

static void draw_cat_input(tenv* env, user_settings* usrs, game_data* gdata) {
  ImGuiStyle* style = igGetStyle();
  bool swapped = usrs->ctrl_swap_sides;

#ifdef ANDROID
  csec_begin("Control Scheme");
  if (cf_match("Control Scheme",
               "joystick arrow mouse keyboard input trackpad scheme")) {
    csec_open_now();
    ++s_ctrl_matches;
    ImVec2 avail;
    igGetContentRegionAvail(&avail);
    float gap = style->ItemSpacing.x;
    float btn_w = (avail.x - gap * 2.0f) / 3.0f;
    float btn_h = igGetFrameHeight() * 1.45f;
    bool mouse_keyboard = usrs->external_input_mode == 1;
    bool is_joy = !mouse_keyboard && !usrs->ctrl_mode_trackpad;
    bool is_arrow = !mouse_keyboard && usrs->ctrl_mode_trackpad;

    if (is_joy) {
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.17f, 0.47f, 0.78f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.25f, 0.56f, 0.88f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonActive,
                            (ImVec4){0.12f, 0.38f, 0.68f, 1.0f});
    }
    if (igButton("Joystick", (ImVec2){btn_w, btn_h})) {
      usrs->external_input_mode = 0;
      usrs->ctrl_mode_trackpad = false;
    }
    if (is_joy) igPopStyleColor(3);

    igSameLine(0, gap);
    if (is_arrow) {
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.10f, 0.56f, 0.38f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.16f, 0.66f, 0.46f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonActive,
                            (ImVec4){0.06f, 0.46f, 0.30f, 1.0f});
    }
    if (igButton("Arrow", (ImVec2){btn_w, btn_h})) {
      usrs->external_input_mode = 0;
      usrs->ctrl_mode_trackpad = true;
    }
    if (is_arrow) igPopStyleColor(3);

    igSameLine(0, gap);
    if (mouse_keyboard) {
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.50f, 0.32f, 0.78f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.60f, 0.42f, 0.88f, 1.0f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonActive,
                            (ImVec4){0.40f, 0.22f, 0.68f, 1.0f});
    }
    if (igButton("Mouse + KB", (ImVec2){btn_w, btn_h})) {
      usrs->external_input_mode = 1;
      gdata->touch_ctrl.tp_tracking = false;
      gdata->touch_ctrl.tp_visible = false;
    }
    if (mouse_keyboard) igPopStyleColor(3);

    igSpacing();
    if (mouse_keyboard) {
      igTextWrapped(
          "Connect a USB/Bluetooth mouse and physical keyboard. The snake "
          "follows the real mouse pointer; left mouse button boosts. The "
          "on-screen boost button and zoom bar are hidden in this mode. "
          "Space/Up and normal Vlither hotkeys work from the physical "
          "keyboard.");
      if (env->wnd->hw_mouse_present)
        igTextColored((ImVec4){0.45f, 0.90f, 0.52f, 1.0f}, "Mouse detected");
      else
        igTextColored((ImVec4){0.92f, 0.76f, 0.36f, 1.0f},
                      "Move the connected mouse once to detect it");
    } else {
      igTextDisabled("Mouse + Keyboard uses Android's default system cursor.");
    }
  }
  csec_end();
#endif

  csec_begin("Handedness & Sides");
  if (crow_begin("Control sides", "swap left right layout handedness")) {
    if (swapped) {
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.26f, 0.52f, 0.86f, 0.85f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.34f, 0.62f, 0.96f, 0.92f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonActive,
                            (ImVec4){0.20f, 0.44f, 0.76f, 0.95f});
    }
    if (igButton(swapped ? "Swapped (Tap to restore)" : "Default (Tap to swap)",
                 (ImVec2){-1.0f, 0.0f})) {
      usrs->ctrl_swap_sides = !usrs->ctrl_swap_sides;
    }
    if (swapped) igPopStyleColor(3);
  }
  csec_end();
}

static void draw_cat_boost_joy(user_settings* usrs) {
  bool swapped = usrs->ctrl_swap_sides;

  csec_begin("Boost Button");
  if (crow_begin("Custom position", "boost button position custom"))
    igCheckbox("##boost_custom", &usrs->boost_pos_custom);
  if (crow_begin("X position", "boost button x horizontal")) {
    igBeginDisabled(!usrs->boost_pos_custom);
    igSliderFloat("##boost_x", &usrs->boost_rel_x, 0.05f, 0.95f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Y position", "boost button y vertical")) {
    igBeginDisabled(!usrs->boost_pos_custom);
    igSliderFloat("##boost_y", &usrs->boost_rel_y, 0.05f, 0.98f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Button size", "boost button size scale")) {
    igBeginDisabled(!usrs->boost_pos_custom);
    igSliderFloat("##boost_size", &usrs->boost_rel_size, 0.06f, 0.22f, "%.3f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Opacity", "boost button opacity alpha transparency")) {
    igSliderFloat("##boost_opacity", &usrs->boost_opacity, 0.0f, 1.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (s_ctrl_sec_open) {
    igSpacing();
    if (igButton("Reset boost position##rst_boost", (ImVec2){-1.0f, 0.0f})) {
      usrs->boost_pos_custom = false;
      usrs->boost_rel_x = swapped ? 0.125f : 0.875f;
      usrs->boost_rel_y = 0.875f;
      usrs->boost_rel_size = 0.125f;
    }
  }
  csec_end();

  csec_begin("Slither Joystick");
  if (crow_begin("Custom position", "joystick position custom"))
    igCheckbox("##joy_custom", &usrs->joy_pos_custom);
  if (crow_begin("X position", "joystick x horizontal")) {
    igBeginDisabled(!usrs->joy_pos_custom);
    igSliderFloat("##joy_x", &usrs->joy_rel_x, 0.05f, 0.95f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Y position", "joystick y vertical")) {
    igBeginDisabled(!usrs->joy_pos_custom);
    igSliderFloat("##joy_y", &usrs->joy_rel_y, 0.30f, 0.98f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Joystick size", "joystick size scale radius")) {
    igBeginDisabled(!usrs->joy_pos_custom);
    igSliderFloat("##joy_size", &usrs->joy_rel_size, 0.08f, 0.60f, "%.3f",
                  ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
  }
  if (crow_begin("Opacity", "joystick opacity alpha transparency")) {
    igSliderFloat("##joy_opacity", &usrs->joy_opacity, 0.0f, 1.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (s_ctrl_sec_open) {
    igSpacing();
    if (igButton("Reset Slither joystick position##rst_joy",
                 (ImVec2){-1.0f, 0.0f})) {
      usrs->joy_pos_custom = false;
      usrs->joy_rel_x = swapped ? 0.875f : 0.125f;
      usrs->joy_rel_y = 0.825f;
      usrs->joy_rel_size = 0.175f;
    }
  }
  csec_end();
}

static void draw_cat_arrow(tenv* env, user_settings* usrs) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  ImGuiStyle* style = igGetStyle();

  csec_begin("Touch Arrow Cursor");
  if (crow_begin("Size", "arrow cursor size scale")) {
    igSliderFloat("##arrow_size", &usrs->arrow_size, 0.40f, 2.50f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Sensitivity", "arrow cursor sensitivity speed")) {
    igSliderFloat("##arrow_sens", &usrs->arrow_sensitivity, 0.25f, 3.00f,
                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Invisible arrow", "arrow cursor hide invisible"))
    igCheckbox("##arrow_invisible", &usrs->arrow_invisible);
  if (crow_begin("Sync with zoom", "arrow cursor zoom sync"))
    igCheckbox("##arrow_sync_zoom", &usrs->arrow_sync_with_zoom);
  if (crow_begin("Head dot colour", "head dot color colour cursor")) {
    igColorEdit3("##head_dot_colour", usrs->head_dot_color,
                 ImGuiColorEditFlags_None);
  }
  if (s_ctrl_sec_open) {
    igSpacing();
    if (usrs->arrow_sync_with_zoom)
      igTextDisabled(
          "Arrow size follows game zoom. Head dot size always stays fixed.");
    else
      igTextDisabled(
          "Arrow and head dot keep a fixed on-screen size while zooming.");
  }
  csec_end();

  csec_begin("Arrow Design & Custom Upload");
  if (cf_match("Arrow Design", "arrow style design skin custom upload image")) {
    csec_open_now();
    ++s_ctrl_matches;
    int displayed = usrs->arrow_style;
    if (displayed < 0 || displayed >= ARROW_STYLE_COUNT) displayed = 0;
    igText("Selected design: %s", ARROW_STYLE_NAMES[displayed]);
    igSpacing();

    ImVec2 avail;
    igGetContentRegionAvail(&avail);
    int cols = avail.x >= 420.0f ? 5 : 3;
    float tile = (avail.x - style->ItemSpacing.x * (float)(cols - 1)) /
                     (float)cols -
                 style->FramePadding.x * 2.0f;
    if (tile > 74.0f) tile = 74.0f;
    if (tile < 42.0f) tile = 42.0f;

    if (igBeginTable("arrow_design_picker", cols, ImGuiTableFlags_None,
                     (ImVec2){0, 0}, 0)) {
      for (int i = 0; i < ARROW_STYLE_COUNT; ++i) {
        igTableNextColumn();
        char aid[32];
        snprintf(aid, sizeof aid, "##arrow_style_%d", i);
        bool selected = usrs->arrow_style == i;
        igPushStyleColor_Vec4(
            ImGuiCol_Button,
            selected ? (ImVec4){0.72f, 0.14f, 0.20f, 0.92f}
                     : (ImVec4){0.06f, 0.09f, 0.14f, 0.80f});
        igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                              (ImVec4){0.28f, 0.46f, 0.72f, 0.90f});
        bool picked = false;
        if (usr->r && usr->r->arrow_atlas_ds) {
          float u0, v0, u1, v1;
          arrow_style_uv_bounds(i, &u0, &v0, &u1, &v1);
          float pw = tile;
          float ph = tile / arrow_style_aspect(i);
          ImTextureRef tex = {NULL, (ImTextureID)usr->r->arrow_atlas_ds};
          picked = igImageButton(aid, tex, (ImVec2){pw, ph}, (ImVec2){u0, v0},
                                 (ImVec2){u1, v1}, (ImVec4){0, 0, 0, 0},
                                 (ImVec4){1, 1, 1, 1});
        } else {
          picked = igButton(ARROW_STYLE_NAMES[i], (ImVec2){tile, tile});
        }
        if (picked) usrs->arrow_style = i;
        if (igIsItemHovered(0)) igSetTooltip("%s", ARROW_STYLE_NAMES[i]);
        igPopStyleColor(2);
      }
      igEndTable();
    }

    igSpacing();
#ifdef ANDROID
    bool custom_ready = usr->r && renderer_reload_custom_arrow(usr->r, ctx);
    if (igButton("Upload arrow image from device", (ImVec2){-1.0f, 0.0f}))
      android_jni_request_custom_arrow();
    if (!custom_ready) igBeginDisabled(true);
    igCheckbox("Use uploaded arrow", &usrs->custom_arrow_enabled);
    if (!custom_ready) {
      usrs->custom_arrow_enabled = false;
      igEndDisabled();
      igTextDisabled("Choose a PNG, JPEG or WebP image (maximum 12 MB).");
    }
#else
    (void)ctx;
    igTextDisabled("Custom arrow upload is available in the Android build.");
#endif
    igSpacing();
    if (igButton("Reset arrow and head dot##rst_arrow", (ImVec2){-1.0f, 0.0f})) {
      usrs->arrow_size = 1.0f;
      usrs->arrow_sensitivity = 1.0f;
      usrs->boost_arrow_anim = false;
      usrs->arrow_style = 0;
      usrs->arrow_invisible = false;
      usrs->arrow_sync_with_zoom = true;
      usrs->custom_arrow_enabled = false;
      usrs->head_dot_color[0] = 1.0f;
      usrs->head_dot_color[1] = 1.0f;
      usrs->head_dot_color[2] = 1.0f;
    }
  }
  csec_end();
}

static void draw_cat_zoom(user_settings* usrs) {
  csec_begin("Zoom Slider");
  if (crow_begin("X position", "zoom slider bar x horizontal")) {
    igSliderFloat("##zoom_x", &usrs->zslider_rel_x, 0.02f, 0.98f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Y position", "zoom slider bar y vertical")) {
    igSliderFloat("##zoom_y", &usrs->zslider_rel_y, 0.10f, 0.90f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Length", "zoom slider bar length height")) {
    igSliderFloat("##zoom_h", &usrs->zslider_rel_h, 0.08f, 0.48f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Thickness / width", "zoom slider bar thickness width")) {
    igSliderFloat("##zoom_thickness", &usrs->zslider_thickness, 0.35f, 3.0f,
                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Thumb size", "zoom slider thumb knob size")) {
    igSliderFloat("##zoom_thumb", &usrs->zslider_thumb_scale, 0.5f, 3.0f,
                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Opacity", "zoom slider bar opacity alpha")) {
    igSliderFloat("##zoom_opacity", &usrs->zslider_opacity, 0.0f, 1.0f, "%.2f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Zoom speed", "zoom slider sensitivity speed")) {
    igSliderFloat("##zoom_speed", &usrs->zoom_sensitivity, 0.2f, 3.0f, "%.1f",
                  ImGuiSliderFlags_AlwaysClamp);
  }
  if (crow_begin("Horizontal orientation", "zoom slider horizontal vertical"))
    igCheckbox("##zoom_horizontal", &usrs->zslider_horizontal);
  if (crow_begin("Hide zoom bar", "zoom slider hide hidden"))
    igCheckbox("##zoom_hidden", &usrs->zslider_hidden);
  if (s_ctrl_sec_open) {
    igSpacing();
    if (igButton("Reset zoom slider##rst_zoom", (ImVec2){-1.0f, 0.0f})) {
      usrs->zoom_sensitivity = 1.0f;
      usrs->zslider_rel_x = 0.968f;
      usrs->zslider_rel_y = 0.500f;
      usrs->zslider_rel_h = 0.280f;
      usrs->zslider_opacity = 1.0f;
      usrs->zslider_thickness = 1.0f;
      usrs->zslider_thumb_scale = 1.0f;
      usrs->zslider_horizontal = false;
      usrs->zslider_hidden = false;
    }
  }
  csec_end();
}

static void draw_cat_keys(tenv* env, user_settings* usrs) {
  csec_begin("On-Screen Keyboard Buttons");
  if (cf_match("Keyboard Buttons",
               "keyboard hotkeys buttons custom overlay editor")) {
    csec_open_now();
    ++s_ctrl_matches;
    igTextWrapped(
        "Create, resize, and arrange only the on-screen keyboard buttons you "
        "need during gameplay.");
    igSpacing();
    igPushStyleColor_Vec4(ImGuiCol_Button,
                          (ImVec4){0.16f, 0.46f, 0.78f, 0.92f});
    igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                          (ImVec4){0.24f, 0.56f, 0.88f, 0.96f});
    igPushStyleColor_Vec4(ImGuiCol_ButtonActive,
                          (ImVec4){0.12f, 0.38f, 0.68f, 1.0f});
    if (igButton("Adjust keyboard buttons",
                 (ImVec2){-1.0f, igGetFrameHeight() * 1.7f})) {
      save_user_settings(usrs);
      ui_key_buttons_open_editor(env);
    }
    igPopStyleColor(3);
  }
  csec_end();
}

static void draw_cat_visuals(user_settings* usrs) {
  csec_begin("Decision Visuals");
  for (int i = 0; i < VIS_ROW_COUNT; ++i) {
    const vis_row* r = &VIS_ROWS[i];
    if (!crow_begin(r->label, r->keywords)) continue;
    bool v;
    if (r->id == VROW_MANUAL)
      v = usrs->vis_manual;
    else if (r->id == VROW_BOT_VIS)
      v = usrs->bot_vis;
    else
      v = usrs->vis_el[r->id] != 0;
    char cid[32];
    snprintf(cid, sizeof cid, "##vis_row_%d", i);
    if (igCheckbox(cid, &v)) {
      if (r->id == VROW_MANUAL)
        usrs->vis_manual = v;
      else if (r->id == VROW_BOT_VIS)
        usrs->bot_vis = v;
      else
        usrs->vis_el[r->id] = v ? 1 : 0;
    }
  }
  csec_end();
}

void ui_controls_init(tenv* env) { (void)env; }

void ui_controls(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  game_data* gdata = &usr->gdata;

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  float fh = igGetFrameHeight();
  float panel_w = ctx->size[0] * 0.88f;
  float panel_h = ctx->size[1] * 0.84f;
  if (panel_w > 1180.0f) panel_w = 1180.0f;
  if (panel_h > ctx->size[1] - 28.0f) panel_h = ctx->size[1] - 28.0f;
  if (panel_w < 320.0f) panel_w = ctx->size[0] - 16.0f;
  if (panel_h < 300.0f) panel_h = ctx->size[1] - 16.0f;
  float panel_x = (ctx->size[0] - panel_w) * 0.5f;
  float panel_y = (ctx->size[1] - panel_h) * 0.5f;

  igSetCursorPos((ImVec2){panel_x, panel_y});
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 16.0f);
  igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, 1.0f);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){16.0f, 14.0f});
  igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 8.0f);
  igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                        (ImVec4){0.035f, 0.060f, 0.105f, 0.86f});
  igPushStyleColor_Vec4(ImGuiCol_Border,
                        (ImVec4){0.22f, 0.44f, 0.80f, 0.42f});
  igPushStyleColor_Vec4(ImGuiCol_Separator,
                        (ImVec4){0.26f, 0.42f, 0.66f, 0.36f});

  if (igBeginChild_Str("controls_panel_root", (ImVec2){panel_w, panel_h},
                       ImGuiChildFlags_Borders,
                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav)) {
    ImVec2 hdr_avail;
    igGetContentRegionAvail(&hdr_avail);
    igAlignTextToFramePadding();
    igTextColored((ImVec4){0.92f, 0.96f, 1.0f, 1.0f}, "Controls");

    float clear_w = s_ctrl_search[0] ? 64.0f : 0.0f;
    float search_w = hdr_avail.x * 0.44f;
    if (search_w < 140.0f) search_w = 140.0f;
    if (search_w > 340.0f) search_w = 340.0f;
    float right_x = hdr_avail.x - search_w -
                    (clear_w > 0.0f ? clear_w + style->ItemSpacing.x : 0.0f) +
                    style->WindowPadding.x;
    igSameLine(right_x, 0.0f);
    igSetNextItemWidth(search_w);
    igInputTextWithHint("##ctrl_search", "Search controls...", s_ctrl_search,
                        sizeof s_ctrl_search, ImGuiInputTextFlags_None, NULL,
                        NULL);
    if (clear_w > 0.0f) {
      igSameLine(0, style->ItemSpacing.x);
      if (igButton("Clear##ctrl_clr", (ImVec2){clear_w, 0}))
        s_ctrl_search[0] = 0;
    }

    igSeparator();

    float footer_h = fh * 1.65f + style->ItemSpacing.y + 12.0f;
    ImVec2 body_avail;
    igGetContentRegionAvail(&body_avail);
    float body_h = body_avail.y - footer_h;
    if (body_h < 120.0f) body_h = 120.0f;

    bool wide_layout = body_avail.x >= 600.0f;
    bool searching = s_ctrl_search[0] != 0;

    if (!wide_layout && !searching) {
      float tab_h = fh * 1.25f;
      if (igBeginChild_Str("ctrl_tabs_bar", (ImVec2){0.0f, tab_h + 6.0f},
                           ImGuiChildFlags_None,
                           ImGuiWindowFlags_HorizontalScrollbar |
                               ImGuiWindowFlags_NoBackground)) {
        for (int c = 0; c < CCAT_COUNT; ++c) {
          if (c > 0) igSameLine(0, 6.0f);
          bool act = (s_ctrl_cat == c);
          igPushStyleColor_Vec4(
              ImGuiCol_Button,
              act ? (ImVec4){0.18f, 0.48f, 0.82f, 0.95f}
                  : (ImVec4){0.08f, 0.12f, 0.18f, 0.80f});
          if (igButton(CCAT_NAMES[c], (ImVec2){0.0f, tab_h})) s_ctrl_cat = c;
          igPopStyleColor(1);
        }
      }
      igEndChild();
      body_h -= (tab_h + 6.0f + style->ItemSpacing.y);
      if (body_h < 90.0f) body_h = 90.0f;
    }

    if (wide_layout && !searching) {
      float side_w = body_avail.x * 0.24f;
      if (side_w < 155.0f) side_w = 155.0f;
      if (side_w > 220.0f) side_w = 220.0f;

      igPushStyleColor_Vec4(ImGuiCol_ChildBg,
                            (ImVec4){0.045f, 0.072f, 0.118f, 0.72f});
      igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 12.0f);
      if (igBeginChild_Str("ctrl_sidebar", (ImVec2){side_w, body_h},
                           ImGuiChildFlags_Borders, ImGuiWindowFlags_None)) {
        for (int c = 0; c < CCAT_COUNT; ++c) {
          bool act = (s_ctrl_cat == c);
          igPushStyleColor_Vec4(
              ImGuiCol_Button,
              act ? (ImVec4){0.18f, 0.48f, 0.82f, 0.95f}
                  : (ImVec4){0.0f, 0.0f, 0.0f, 0.0f});
          igPushStyleColor_Vec4(
              ImGuiCol_ButtonHovered,
              act ? (ImVec4){0.24f, 0.56f, 0.90f, 1.0f}
                  : (ImVec4){0.14f, 0.24f, 0.38f, 0.65f});
          igPushStyleVar_Vec2(ImGuiStyleVar_ButtonTextAlign,
                              (ImVec2){0.06f, 0.5f});
          if (igButton(CCAT_NAMES[c], (ImVec2){-1.0f, fh * 1.45f}))
            s_ctrl_cat = c;
          igPopStyleVar(1);
          igPopStyleColor(2);
        }
      }
      igEndChild();
      igPopStyleVar(1);
      igPopStyleColor(1);
      igSameLine(0, 12.0f);
    }

    if (igBeginChild_Str("ctrl_content", (ImVec2){0.0f, body_h},
                         ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
      s_ctrl_sec_uid = 0;
      s_ctrl_matches = 0;
      if (searching) {
        draw_cat_input(env, usrs, gdata);
        draw_cat_boost_joy(usrs);
        draw_cat_arrow(env, usrs);
        draw_cat_zoom(usrs);
        draw_cat_keys(env, usrs);
        draw_cat_visuals(usrs);
        if (s_ctrl_matches == 0)
          igTextDisabled("No control setting matches \"%s\".", s_ctrl_search);
      } else {
        switch (s_ctrl_cat) {
          case CCAT_INPUT:
            draw_cat_input(env, usrs, gdata);
            break;
          case CCAT_BOOST_JOY:
            draw_cat_boost_joy(usrs);
            break;
          case CCAT_ARROW:
            draw_cat_arrow(env, usrs);
            break;
          case CCAT_ZOOM:
            draw_cat_zoom(usrs);
            break;
          case CCAT_KEYS:
            draw_cat_keys(env, usrs);
            break;
          case CCAT_VISUALS:
            draw_cat_visuals(usrs);
            break;
        }
      }
    }
    igEndChild();

    igSeparator();
    {
      ImVec2 avail;
      igGetContentRegionAvail(&avail);
      float gap = style->ItemSpacing.x;
      float rst_w = 132.0f;
      if (rst_w > avail.x * 0.38f) rst_w = avail.x * 0.38f;
      float ok_w = avail.x - rst_w - gap;
      if (ok_w < 100.0f) ok_w = 100.0f;
      float btn_h = fh * 1.55f;

      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.48f, 0.16f, 0.18f, 0.85f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.62f, 0.22f, 0.24f, 0.95f});
      if (igButton("Reset All", (ImVec2){rst_w, btn_h}))
        igOpenPopup_Str("Reset all controls?##ctrl_rst", 0);
      igPopStyleColor(2);

      igSameLine(0, gap);
      igPushStyleColor_Vec4(ImGuiCol_Button,
                            (ImVec4){0.14f, 0.56f, 0.34f, 0.92f});
      igPushStyleColor_Vec4(ImGuiCol_ButtonHovered,
                            (ImVec4){0.20f, 0.66f, 0.42f, 0.98f});
      if (igButton("OK", (ImVec2){ok_w, btn_h})) {
        save_user_settings(usrs);
        gdata->curr_screen =
            (!gdata->preview_active &&
             (gdata->conn == CONNECTED || gdata->conn == CONNECTING))
                ? PLAYING
                : TITLE_SCREEN;
      }
      igPopStyleColor(2);

      if (igBeginPopupModal("Reset all controls?##ctrl_rst", NULL,
                            ImGuiWindowFlags_AlwaysAutoResize)) {
        igTextWrapped(
            "Reset all touch controls, arrow, zoom slider, and decision "
            "visuals back to default?");
        igSpacing();
        if (igButton("Reset##ctrl_rst_ok", (ImVec2){110.0f, 0})) {
          reset_all_controls(usrs);
          igCloseCurrentPopup();
        }
        igSameLine(0, 8.0f);
        if (igButton("Cancel##ctrl_rst_no", (ImVec2){110.0f, 0}))
          igCloseCurrentPopup();
        igEndPopup();
      }
    }
  }
  igEndChild();

  igPopStyleColor(3);
  igPopStyleVar(4);
  igPopFont();
}

void ui_controls_destroy(tenv* env) { (void)env; }
