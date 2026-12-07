#ifndef USER_SETTINGS_H
#define USER_SETTINGS_H

#include <cglm/cglm.h>
#include <stdbool.h>
#include <stdint.h>

#include "../constants.h"

#define MAX_NTL_TEAM_PROFILES 12
#define MAX_NTL_TEAM_NAME 47

/* Leaderboard text font: kept in leaderboard_title_settings_reserved so existing
   save files stay compatible (0 = Normal). [0] = style, [1] = also style player names. */
/* Per-mode "Show all tags" (0 = Normal, 1 = Assist). Stored in the unused
   integrated_mode_settings_reserved bytes: 0 = tags shown (default), 1 = off. */
#define MODE_TAGS_OFF(u, i) ((u)->integrated_mode_settings_reserved[(i) ? 1 : 0] != 0)
#define MODE_SET_TAGS_OFF(u, i, off) \
  ((u)->integrated_mode_settings_reserved[(i) ? 1 : 0] = (off) ? 1 : 0)
#define LB_FONT_STYLE(u) ((u)->leaderboard_title_settings_reserved[0])
#define LB_FONT_ON_NAMES(u) ((u)->leaderboard_title_settings_reserved[1])

typedef struct hotkey {
  int key;
  bool active;
  int mode;
  char description[MAX_HOTKEY_DESC_LENGTH + 1];
} hotkey;

typedef struct gameplay_mode {
  bool food_flicker;
  bool food_float;
  bool uniform_food_color;
  bool show_crosshair;
  bool show_boost;
  bool show_shadows;
  bool show_background;
  bool show_accessories;
  bool death_effect;
  bool player_names_outline;
  int food_type;
  int boost_type;
  int render_mode;
  bool transparent_skin;
  bool center_line;
  float food_scale;
  float qsm;
  float bg_scale;
  float boost_strength;
  vec3 food_color;
} gameplay_mode;

typedef struct ntl_team_profile {
  char name[MAX_NTL_TEAM_NAME + 1];
  char team_id[96];
  char auth_key[96];
} ntl_team_profile;

typedef struct custom_key_btn {
  bool  active;
  int   glfw_key;
  char  label[8];
  float rel_x;
  float rel_y;
  float rel_size;
  float opacity;
} custom_key_btn;

typedef enum vis_element {
  VIS_EL_PREY_FILL = 0,
  VIS_EL_THREAT_LINES,
  VIS_EL_COLLIDERS,
  VIS_EL_HEAD_CIRCLE,
  VIS_EL_ENCIRCLE_ZONE,
  VIS_EL_AVOID_VECTORS,
  VIS_EL_FOOD_TARGET,
  VIS_EL_GOAL_MARKER,
  VIS_EL_STATUS_BADGE,
  VIS_EL_COUNT
} vis_element;

typedef struct user_settings {
  char version[4];
  char nickname[MAX_NICKNAME_LEN + 1];
  char ipv4[MAX_IPV4_LEN + 1];
  char skin_code[MAX_SKIN_CODE_LEN + 1];
  uint8_t accessory;
  bool custom_skin;
  uint8_t default_skin;
  int score;
  double play_time;
  int kills;
  font_size ui_font_size;
  font_size lb_font_size;
  font_size snake_names_font_size;
  font_size stats_font_size;

  vec3 bd_color;
  vec4 laser_color;
  int laser_thickness;
  int cursor_size;
  int minimap_size;
  bool minimap_pos_custom;
  float minimap_rel_x;
  float minimap_rel_y;
  bool restart_rc;
  bool quit_mc;
  bool vsync;
  bool smooth_zoom;
  bool snake_scores;
  bool instant_restart;
  float zoom_step;
  int bot_radius_mult;
  int bot_follow_circle_score;

  bool ctrl_mode_trackpad;

  bool ctrl_swap_sides;

  bool  boost_pos_custom;
  float boost_rel_x;
  float boost_rel_y;
  float boost_rel_size;
  float boost_opacity;

  bool  joy_pos_custom;
  float joy_rel_x;
  float joy_rel_y;
  float joy_rel_size;
  float joy_opacity;

  float arrow_size;
  float arrow_sensitivity;
  bool  boost_arrow_anim;
  bool  arrow_invisible;
  bool  bot_vis;

  float zoom_sensitivity;
  float zslider_rel_x;
  float zslider_rel_y;
  float zslider_rel_h;
  float zslider_opacity;
  bool  zslider_horizontal;
  bool  zslider_hidden;

  bool  ntl_enabled;
  char  ntl_team_id[96];
  char  ntl_auth_key[96];

  bool  hk_show_btn[NUM_HOTKEYS];

  gameplay_mode modes[2];

  hotkey hotkeys[NUM_HOTKEYS];

  custom_key_btn key_btns[MAX_KEY_BTNS];

  float transparent_skin_opacity[2];
  bool minimap_drag_enabled;
  int fps_limit;
  bool performance_mode;

  float ntl_chat_rel_x;
  float ntl_chat_rel_y;
  float ntl_chat_rel_w;
  float ntl_chat_rel_h;
  float ntl_players_rel_x;
  float ntl_players_rel_y;
  float ntl_players_rel_w;
  float ntl_players_rel_h;

  bool ntl_chat_minimized;
  bool ntl_show_teammates;
  bool ntl_marker_labels;
  int ntl_marker_shape;
  float ntl_marker_size;
  vec4 ntl_marker_color;
  int own_marker_shape;
  float own_marker_size;
  vec4 own_marker_color;

  int ntl_team_profile_count;
  int ntl_active_team_profile;
  ntl_team_profile ntl_team_profiles[MAX_NTL_TEAM_PROFILES];

  char ntl_client_id[9];

  int ntl_tag_id;
  char ntl_tag_password_md5[33];

  char vlither_tag_backend_url[192];
  int vlither_tag_id;
  char vlither_tag_name[64];

  bool show_tags;
  bool show_ntl_tags;
  bool show_vlither_tags;

  int background_style;
  uint8_t key_btn_shape[MAX_KEY_BTNS];

  float tag_size_scale;
  bool tag_size_with_zoom;

  int external_input_mode;

  bool vlither_show_minimap_players;
  bool vlither_show_player_stats;
  bool ntl_show_player_stats;

  bool voice_chat_enabled;
  uint8_t voice_settings_reserved[15];
  bool voice_status_icons_hidden;

  uint8_t arrow_head_settings_reserved[16];
  bool arrow_sync_with_zoom;
  vec3 head_dot_color;

  uint8_t arrow_style_settings_reserved[16];
  int arrow_style;

  uint8_t homepage_settings_reserved[16];
  int homepage_background;
  float homepage_blur;

  uint8_t vlither_feature_settings_reserved[16];
  char leaderboard_title[33];
  bool food_glow[2];
  bool center_line_others[2];
  float snake_shadow_strength[2];
  char minimap_display_name[MAX_NICKNAME_LEN + 1];
  bool minimap_show_own_name;
  bool vlither_chat_joined;
  int shader_cycle_key;
  int invisible_skin_key;
  int shader_cycle_index;
  bool own_skin_invisible;
  float zslider_thickness;
  float zslider_thumb_scale;
  bool custom_arrow_enabled;
  int server_address_filter;
  char server_address[MAX_SERVER_IP_LEN + 1];

  uint8_t clock_map_settings_reserved[16];
  bool minimap_clock;

  uint8_t ntl_competitive_settings_reserved[16];
  bool ntl_hide_enemy_tags;
  bool ntl_hide_enemy_cosmetics;
  bool ntl_high_visibility_skins;
  bool ntl_nicks_plus;
  bool ntl_names_on_top;
  bool ntl_legacy_option_1;
  bool ntl_legacy_option_2;
  bool ntl_legacy_option_3;
  bool ntl_chat_timestamps;
  bool ntl_dynamic_minimap;
  bool ntl_border_indicator;
  bool ntl_skinless_peek;
  bool ntl_own_true_skin;
  bool ntl_team_true_skin;
  int ntl_graphics_preset;
  int ntl_leaderboard_style;
  vec4 ntl_leaderboard_color;
  bool ntl_stealth_mode;

  uint8_t integrated_mode_settings_reserved[16];
  bool mode_hide_enemy_tags[2];
  bool mode_hide_enemy_cosmetics[2];
  bool mode_high_visibility_skins[2];
  bool mode_nicks_plus[2];
  bool mode_names_on_top[2];
  bool mode_skinless_peek[2];
  bool mode_own_true_skin[2];
  bool mode_team_true_skin[2];
  int mode_graphics_preset[2];

  uint8_t capture_settings_reserved[16];
  bool record_gameplay;
  bool screenshot_on_kill;

  uint8_t ratings_settings_reserved[16];
  char ratings_owner_token[65];
  long long ratings_admin_reply_seen_ms;

  uint8_t leaderboard_title_settings_reserved[16];
  vec4 leaderboard_title_color;

  uint8_t vlither_profile_settings_reserved[16];
  bool vlither_profile_color_custom;
  vec3 vlither_profile_color;
  int vlither_profile_emoji;

  uint8_t chat_hud_settings_reserved[16];
  bool vlither_chat_hud_visible;
  bool ntl_chat_hud_visible;

  uint8_t friends_panel_settings_reserved[16];
  float friends_panel_zoom;

  uint8_t snakey_rain_settings_reserved[16];
  bool snakey_rain_enabled;
  char snakey_rain_username[64];
  char snakey_rain_password[64];
  int snakey_rain_max_bots;
  char snakey_rain_bot_name[25];
  char snakey_rain_bot_skin[128];

  uint8_t bd_id_settings_reserved[16];
  char bd_client_id[17];

  uint8_t instant_death_settings_reserved[16];
  bool instant_death;
  bool show_own_nickname_ingame;

  uint8_t food_origin_scale_settings_reserved[16];
  float death_food_scale[2];
  float normal_food_scale[2];
  float boost_food_scale[2];

  uint8_t vis_settings_reserved[16];
  bool    vis_manual;
  uint8_t vis_el[VIS_EL_COUNT];

  uint8_t ntl_own_tags_reserved[16];
  int ntl_own_tag_count;
  struct {
    int id;
    char password_md5[33];
  } ntl_own_tags[32];
  bool ntl_load_all_tags;
  int settings_key;
  int controls_key;

  uint8_t ulg_settings_reserved[16];
  bool ultra_low_graphics;
  int ulg_render_scale_pct;
  bool ulg_has_backup;
  struct {
    bool food_glow[2];
    bool food_float[2];
    bool food_flicker[2];
    bool player_names_outline[2];
    bool show_tags;
    uint8_t tags_off[2];
    int render_mode[2];
    float qsm[2];
    int food_type[2];
    bool show_boost[2];
    int fps_limit;
    float homepage_blur;
    bool performance_mode;
    int mode_graphics_preset[2];
    bool show_background[2];
    bool vsync;
  } ulg_bak;

  uint8_t sr_full_settings_reserved[16];
  int sr_char_count;
  int sr_active_char;
  struct {
    bool disabled;
    char nickname[32];
    char name[25];
    char skin[128];
    int tag;
    int cosmetic;
    char hash[33];
  } sr_chars[16];
  int sr_tornado_size;
  int sr_tornado_separation;
  int sr_tornado_final_ang;
  float sr_circle_roc;
  int sr_circle_rot_dir;
  int sr_wigwag_period;
  int sr_wigwag_amplitude;
  int sr_random_rate;
  bool sr_evolve_enabled;
  int sr_evolve_bots;
  int sr_evolve_time;
  bool sr_rotation_enabled;
} user_settings;

static inline int user_skinless_opacity_pct(const user_settings* u, int mode) {
  int v = u->food_origin_scale_settings_reserved[mode & 1];
  return (v >= 5 && v <= 100) ? v : 100;
}

static inline int user_laser_len_pct(const user_settings* u) {
  int v = u->instant_death_settings_reserved[0];
  return (v >= 10 && v <= 200) ? v : 95;
}
static inline void user_set_laser_len_pct(user_settings* u, int pct) {
  if (pct < 10) pct = 10;
  if (pct > 200) pct = 200;
  u->instant_death_settings_reserved[0] = (uint8_t)pct;
}
static inline void user_set_skinless_opacity_pct(user_settings* u, int mode,
                                                 int pct) {
  if (pct < 5) pct = 5;
  if (pct > 100) pct = 100;
  u->food_origin_scale_settings_reserved[mode & 1] = (uint8_t)pct;
}

static inline bool user_clean_lines(const user_settings* u) {
  return u->ratings_settings_reserved[2] == 0;
}
static inline bool user_clean_text(const user_settings* u) {
  return u->ratings_settings_reserved[3] != 0;
}
static inline void user_set_clean_lines(user_settings* u, bool on) {
  u->ratings_settings_reserved[2] = on ? 0 : 1;
}
static inline void user_set_clean_text(user_settings* u, bool on) {
  u->ratings_settings_reserved[3] = on ? 1 : 0;
}

/* Look ahead (camera leads the snake). OFF by default.
   Stored in reserved bytes: [0] = marker 0x4C, [1] = on/off. The marker keeps
   old save files (with uninitialised reserved bytes) from reading as ON. */
#define LOOK_AHEAD_MARK 0x4C
static inline bool user_look_ahead(const user_settings* u) {
  return u->ntl_own_tags_reserved[0] == LOOK_AHEAD_MARK &&
         u->ntl_own_tags_reserved[1] == 1;
}
static inline void user_set_look_ahead(user_settings* u, bool on) {
  u->ntl_own_tags_reserved[0] = LOOK_AHEAD_MARK;
  u->ntl_own_tags_reserved[1] = on ? 1 : 0;
}

#define REPLAY_SETTINGS_MARK 0x52
static inline void user_init_replay_settings(user_settings* u) {
  u->ntl_own_tags_reserved[2] = REPLAY_SETTINGS_MARK;
  u->ntl_own_tags_reserved[3] = 0;
  u->ntl_own_tags_reserved[4] = 1;
  u->ntl_own_tags_reserved[5] = 0;
  u->ntl_own_tags_reserved[6] = 1;
}
static inline bool user_replay_btn_ingame(const user_settings* u) {
  return u->ntl_own_tags_reserved[2] == REPLAY_SETTINGS_MARK &&
         u->ntl_own_tags_reserved[3] == 1;
}
static inline void user_set_replay_btn_ingame(user_settings* u, bool on) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK)
    user_init_replay_settings(u);
  u->ntl_own_tags_reserved[3] = on ? 1 : 0;
}
static inline bool user_replay_hide_chat(const user_settings* u) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK) return true;
  return u->ntl_own_tags_reserved[4] != 0;
}
static inline void user_set_replay_hide_chat(user_settings* u, bool on) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK)
    user_init_replay_settings(u);
  u->ntl_own_tags_reserved[4] = on ? 1 : 0;
}
static inline bool user_replay_hide_info(const user_settings* u) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK) return false;
  return u->ntl_own_tags_reserved[5] != 0;
}
static inline void user_set_replay_hide_info(user_settings* u, bool on) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK)
    user_init_replay_settings(u);
  u->ntl_own_tags_reserved[5] = on ? 1 : 0;
}
static inline bool user_replay_zoom_follow(const user_settings* u) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK) return true;
  return u->ntl_own_tags_reserved[6] != 0;
}
static inline void user_set_replay_zoom_follow(user_settings* u, bool on) {
  if (u->ntl_own_tags_reserved[2] != REPLAY_SETTINGS_MARK)
    user_init_replay_settings(u);
  u->ntl_own_tags_reserved[6] = on ? 1 : 0;
}

#define BORDER_IND_MIGRATED_MARK 0x42
#define SPLIT_RM_MARK 0x53
static inline void user_init_split_render_mode(user_settings* u) {
  u->ntl_own_tags_reserved[7] = SPLIT_RM_MARK;
  u->ntl_own_tags_reserved[8] = 0;
  u->ntl_own_tags_reserved[9] = 0;
  u->ntl_own_tags_reserved[10] = 0;
  u->ntl_own_tags_reserved[11] = 0;
  u->ntl_own_tags_reserved[12] = 0;
  u->ntl_own_tags_reserved[13] = 0;
}
static inline bool user_split_rm_enabled(const user_settings* u, int mode) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK) return false;
  return u->ntl_own_tags_reserved[8 + (mode & 1) * 3] != 0;
}
static inline void user_set_split_rm_enabled(user_settings* u, int mode,
                                             bool on) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK)
    user_init_split_render_mode(u);
  u->ntl_own_tags_reserved[8 + (mode & 1) * 3] = on ? 1 : 0;
}
static inline int user_split_rm_enemy(const user_settings* u, int mode) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK) return 0;
  int v = u->ntl_own_tags_reserved[9 + (mode & 1) * 3];
  return (v >= 0 && v <= 3) ? v : 0;
}
static inline void user_set_split_rm_enemy(user_settings* u, int mode, int rm) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK)
    user_init_split_render_mode(u);
  if (rm < 0) rm = 0;
  if (rm > 3) rm = 3;
  u->ntl_own_tags_reserved[9 + (mode & 1) * 3] = (uint8_t)rm;
}
static inline int user_split_rm_self(const user_settings* u, int mode) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK) return 0;
  int v = u->ntl_own_tags_reserved[10 + (mode & 1) * 3];
  return (v >= 0 && v <= 3) ? v : 0;
}
static inline void user_set_split_rm_self(user_settings* u, int mode, int rm) {
  if (u->ntl_own_tags_reserved[7] != SPLIT_RM_MARK)
    user_init_split_render_mode(u);
  if (rm < 0) rm = 0;
  if (rm > 3) rm = 3;
  u->ntl_own_tags_reserved[10 + (mode & 1) * 3] = (uint8_t)rm;
}

#define HISTOGRAM_MARK 0x48
static inline void user_init_histogram_settings(user_settings* u) {
  u->ulg_settings_reserved[0] = HISTOGRAM_MARK;
  u->ulg_settings_reserved[1] = 0;
  u->ulg_settings_reserved[2] = 100;
  u->ulg_settings_reserved[3] = 1;
  u->ulg_settings_reserved[4] = 88;
}
static inline bool user_histogram_enabled(const user_settings* u) {
  return u->ulg_settings_reserved[0] == HISTOGRAM_MARK &&
         u->ulg_settings_reserved[1] != 0;
}
static inline void user_set_histogram_enabled(user_settings* u, bool on) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK)
    user_init_histogram_settings(u);
  u->ulg_settings_reserved[1] = on ? 1 : 0;
}
static inline int user_histogram_size_pct(const user_settings* u) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK) return 100;
  int v = u->ulg_settings_reserved[2];
  return (v >= 50 && v <= 200) ? v : 100;
}
static inline void user_set_histogram_size_pct(user_settings* u, int pct) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK)
    user_init_histogram_settings(u);
  if (pct < 50) pct = 50;
  if (pct > 200) pct = 200;
  u->ulg_settings_reserved[2] = (uint8_t)pct;
}
static inline int user_histogram_pos_x(const user_settings* u) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK) return 1;
  int v = u->ulg_settings_reserved[3];
  return (v >= 0 && v <= 100) ? v : 1;
}
static inline void user_set_histogram_pos_x(user_settings* u, int pct) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK)
    user_init_histogram_settings(u);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  u->ulg_settings_reserved[3] = (uint8_t)pct;
}
static inline int user_histogram_pos_y(const user_settings* u) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK) return 88;
  int v = u->ulg_settings_reserved[4];
  return (v >= 0 && v <= 100) ? v : 88;
}
static inline void user_set_histogram_pos_y(user_settings* u, int pct) {
  if (u->ulg_settings_reserved[0] != HISTOGRAM_MARK)
    user_init_histogram_settings(u);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  u->ulg_settings_reserved[4] = (uint8_t)pct;
}

void user_settings_default(user_settings* usr_settings);
void read_user_settings(user_settings* usr_settings);
void save_user_settings(user_settings* usr_settings);

void ensure_bd_client_id(user_settings* usr_settings);
bool user_settings_is_new_player(void);
void user_settings_clear_new_player(void);

#endif
