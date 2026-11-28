#include "snakey_rain.h"

#include "../external/mongoose.h"
#include "../user.h"
#include "ntl_team.h"
#include "vlither_tags.h"
#ifdef ANDROID
#include "../android_glfw_shim.h"
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>

#define SR_HOST "snakeyrain.com"
#define SR_PORT 8421
#define SR_VERSION_MAJOR 6
#define SR_VERSION_MINOR 36
#define SR_SPAWN_MAX 512
#define SR_MAX_CHARS 16

typedef struct sr_writer {
  uint8_t data[2048];
  size_t len;
} sr_writer;

typedef struct sr_state {
  bool initialized;
  bool enabled_at_start;
  bool mgr_ready;
  bool shutting_down;
  bool ws_open;
  bool logged_in;
  bool start_requested;
  bool bots_running;
  bool boost;
  int mode;
  int bot_count;
  int account_max_bots;
  int desired_max_bots;
  double last_position_send;
  double last_mouse_send;
  double last_keepalive_send;
  struct mg_mgr mgr;
  struct mg_connection *connection;
  char username[64];
  char password[64];
  char status[96];
  char direction[48];
  char message[160];
  uint8_t spawn_packet[SR_SPAWN_MAX];
  size_t spawn_packet_len;
} sr_state;

static sr_state S;

static const int SR_ALL_MODES[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14};

static const char *sr_mode_name(int mode) {
  switch (mode) {
    case 1: return "Follow";
    case 2: return "Unfollow";
    case 3: return "Random";
    case 4: return "Straight";
    case 5: return "Copy";
    case 6: return "Follow Mouse";
    case 7: return "Unfollow Mouse";
    case 8: return "Rain";
    case 9: return "Tornado";
    case 10: return "Circle CW";
    case 11: return "Circle CCW";
    case 12: return "Target";
    case 13: return "Heart";
    case 14: return "Wigwag";
    default: return "Follow";
  }
}

static void sr_local_chat(const char *text) {
  if (!text || !text[0]) return;
  ntl_team_system_message(text);
  vlither_chat_system_message(text);
}

static void sr_status(const char *text) {
  snprintf(S.status, sizeof S.status, "%s", text ? text : "");
  if (!text || !text[0]) return;
  if (strstr(text, "Bots running") || strstr(text, "Bots stopped") ||
      strstr(text, "Starting bots") || strstr(text, "Stopping bots") ||
      strstr(text, "Waiting for your snake to spawn")) {
    sr_local_chat(text);
  }
}

static bool sr_put_u8(sr_writer *w, unsigned value) {
  if (!w || w->len + 1 > sizeof w->data) return false;
  w->data[w->len++] = (uint8_t)value;
  return true;
}

static bool sr_put_u16(sr_writer *w, unsigned value) {
  if (!w || w->len + 2 > sizeof w->data) return false;
  w->data[w->len++] = (uint8_t)(value & 255u);
  w->data[w->len++] = (uint8_t)((value >> 8) & 255u);
  return true;
}

static bool sr_put_f64(sr_writer *w, double value) {
  if (!w || w->len + 8 > sizeof w->data) return false;
  uint64_t bits = 0;
  memcpy(&bits, &value, 8);
  for (int i = 0; i < 8; ++i)
    w->data[w->len++] = (uint8_t)((bits >> (i * 8)) & 0xFFu);
  return true;
}

static bool sr_put_string8(sr_writer *w, const char *text) {
  size_t len = text ? strlen(text) : 0;
  if (len > 255) len = 255;
  if (!sr_put_u8(w, (unsigned)len) || w->len + len > sizeof w->data)
    return false;
  if (len) memcpy(w->data + w->len, text, len);
  w->len += len;
  return true;
}

static bool sr_put_string16(sr_writer *w, const char *text) {
  size_t len = text ? strlen(text) : 0;
  if (len > 65535) len = 65535;
  if (!sr_put_u16(w, (unsigned)len) || w->len + len > sizeof w->data)
    return false;
  if (len) memcpy(w->data + w->len, text, len);
  w->len += len;
  return true;
}

static unsigned sr_read_u16(const uint8_t *data, size_t len, size_t offset) {
  if (!data || offset + 2 > len) return 0;
  return (unsigned)data[offset] | ((unsigned)data[offset + 1] << 8);
}

static void sr_send_raw(const void *data, size_t len, bool before_login) {
  if (!S.connection || !S.ws_open || !data || !len) return;
  if (!before_login && !S.logged_in) return;
  mg_ws_send(S.connection, data, len, WEBSOCKET_OP_BINARY);
}

static void sr_send_writer(const sr_writer *w, bool before_login) {
  if (w && w->len) sr_send_raw(w->data, w->len, before_login);
}

static void sr_send_login(void) {
  sr_writer w = {0};
  sr_put_u8(&w, 'a');
  sr_put_string16(&w, S.username);
  sr_put_string16(&w, S.password);
  sr_put_u8(&w, SR_VERSION_MAJOR);
  sr_put_u8(&w, SR_VERSION_MINOR);
  sr_send_writer(&w, true);
}

static void sr_send_character(tenv *env) {
  user_settings *us = (env && env->usr) ? &env->usr->usrs : NULL;
  const char *def_skin =
      "uuuuuuuauuuuuuaauuuuuaaauuuuaaaauuuaaaaauuaaaaaauaaaaaaa"
      "uuaaaaaauuuaaaaauuuuaaaauuuuuaaauuuuuuaa";
  sr_writer w = {0};
  sr_put_u8(&w, 'c');
  sr_put_u8(&w, SR_VERSION_MAJOR);
  sr_put_u8(&w, SR_VERSION_MINOR);

  int count = 0;
  if (us && us->sr_char_count > 0) {
    int n = us->sr_char_count;
    if (n > SR_MAX_CHARS) n = SR_MAX_CHARS;
    for (int i = 0; i < n; ++i)
      if (!us->sr_chars[i].disabled) count++;
  }

  if (!us || count == 0) {
    const char *name = (us && us->sr_chars[0].name[0]) ? us->sr_chars[0].name : "SnakeyRain";
    const char *skin = (us && us->sr_chars[0].skin[0]) ? us->sr_chars[0].skin : def_skin;
    sr_put_u8(&w, 1);
    sr_put_string8(&w, name);
    sr_put_string8(&w, skin);
    sr_put_string8(&w, "12");
    sr_put_u8(&w, 11);
    sr_put_string8(&w, "");
  } else {
    int n = us->sr_char_count;
    if (n > SR_MAX_CHARS) n = SR_MAX_CHARS;
    sr_put_u8(&w, (unsigned)count);
    for (int i = 0; i < n; ++i) {
      if (us->sr_chars[i].disabled) continue;
      const char *name = us->sr_chars[i].name[0] ? us->sr_chars[i].name : "SnakeyRain";
      const char *skin = us->sr_chars[i].skin[0] ? us->sr_chars[i].skin : def_skin;
      char tag_buf[16];
      snprintf(tag_buf, sizeof tag_buf, "%d", us->sr_chars[i].tag);
      int cosmetic = us->sr_chars[i].cosmetic;
      if (cosmetic < 0) cosmetic = 0;
      if (cosmetic > 255) cosmetic = 255;
      sr_put_string8(&w, name);
      sr_put_string8(&w, skin);
      sr_put_string8(&w, tag_buf);
      sr_put_u8(&w, (unsigned)cosmetic);
      sr_put_string8(&w, us->sr_chars[i].hash);
    }
  }
  sr_send_writer(&w, false);
}

static void sr_send_tuning(tenv *env) {
  user_settings *us = (env && env->usr) ? &env->usr->usrs : NULL;
  int t_size = us ? us->sr_tornado_size : 2000;
  int t_sep = us ? us->sr_tornado_separation : 800;
  int t_ang = us ? us->sr_tornado_final_ang : 90;
  float c_roc = us ? us->sr_circle_roc : 0.5f;
  int c_dir = us ? us->sr_circle_rot_dir : 1;
  int w_per = us ? us->sr_wigwag_period : 2000;
  int w_amp = us ? us->sr_wigwag_amplitude : 45;
  int r_rate = us ? us->sr_random_rate : 1000;
  bool ev_on = us ? us->sr_evolve_enabled : false;
  int ev_time = us ? us->sr_evolve_time : 30;
  int ev_bots = us ? us->sr_evolve_bots : 1;

  sr_writer w = {0};
  sr_put_u8(&w, 'T');
  sr_put_u16(&w, (unsigned)t_size);
  sr_put_u16(&w, (unsigned)t_sep);
  sr_put_u8(&w, (unsigned)t_ang);
  sr_put_u16(&w, (unsigned)lroundf(c_roc * 100.0f));
  sr_put_u8(&w, (unsigned)(c_dir ? 1 : 0));
  sr_put_u16(&w, (unsigned)w_per);
  sr_put_u8(&w, (unsigned)w_amp);
  sr_put_u16(&w, (unsigned)r_rate);
  sr_send_writer(&w, false);

  sr_writer evolve = {0};
  sr_put_u8(&evolve, 'E');
  sr_put_u8(&evolve, ev_on ? 1 : 0);
  sr_put_u16(&evolve, (unsigned)ev_time);
  sr_put_u8(&evolve, (unsigned)ev_bots);
  sr_send_writer(&evolve, false);
}

static void sr_send_max_bots(void) {
  int limit = S.desired_max_bots;
  if (S.account_max_bots > 0 && limit > S.account_max_bots)
    limit = S.account_max_bots;
  if (limit < 1) limit = 1;
  sr_writer w = {0};
  sr_put_u8(&w, 'B');
  sr_put_u16(&w, (unsigned)limit);
  sr_send_writer(&w, false);
}

static void sr_send_spawn(void) {
  if (!S.spawn_packet_len) return;
  sr_send_raw(S.spawn_packet, S.spawn_packet_len, false);
}

static bool sr_current_position(tenv *env, uint16_t *x, uint16_t *y) {
  if (!env || !env->usr || !x || !y) return false;
  game_data *g = &env->usr->gdata;
  snake *me = get_snake(g, g->data.snake_id);
  if (!me || !isfinite(me->xx) || !isfinite(me->yy)) return false;
  float fx = fmaxf(0.0f, fminf(me->xx + me->fx, 65535.0f));
  float fy = fmaxf(0.0f, fminf(me->yy + me->fy, 65535.0f));
  *x = (uint16_t)lroundf(fx);
  *y = (uint16_t)lroundf(fy);
  return true;
}

static void sr_send_origin(tenv *env) {
  uint16_t x, y;
  if (!sr_current_position(env, &x, &y)) return;
  sr_writer w = {0};
  sr_put_u8(&w, 'o');
  sr_put_u16(&w, x);
  sr_put_u16(&w, y);
  sr_send_writer(&w, false);
}

static void sr_send_mouse(tenv *env) {
  if (!env || !env->usr || !env->ctx) return;
  double mx = env->ms ? (double)env->ms->pos[0] : (double)env->ctx->size[0] * 0.5;
  double my = env->ms ? (double)env->ms->pos[1] : (double)env->ctx->size[1] * 0.5;
#ifdef ANDROID
  if (env->wnd && env->wnd->touch.down) {
    mx = (double)env->wnd->touch.x;
    my = (double)env->wnd->touch.y;
  }
#endif
  double sw = (double)env->ctx->size[0];
  double sh = (double)env->ctx->size[1];
  double gsc = (double)env->usr->gdata.data.gsc;
  if (gsc <= 0.0) gsc = 1.0;

  sr_writer w = {0};
  sr_put_u8(&w, 'm');
  sr_put_f64(&w, mx);
  sr_put_f64(&w, my);
  sr_put_f64(&w, sw);
  sr_put_f64(&w, sh);
  sr_put_f64(&w, sw);
  sr_put_f64(&w, sh);
  sr_put_f64(&w, gsc);
  sr_send_writer(&w, false);
}

static void sr_send_mode(tenv *env, int mode) {
  if (mode < 1 || mode > 14 || mode == 12) return;
  S.mode = mode;
  snprintf(S.direction, sizeof S.direction, "%s", sr_mode_name(mode));
  if (mode == 8 || mode == 9 || mode == 14) sr_send_origin(env);
  uint8_t command[2] = {'d', (uint8_t)mode};
  sr_send_raw(command, sizeof command, false);
}

static void sr_send_server(tenv *env) {
  if (!env || !env->usr || !S.logged_in || !S.spawn_packet_len) return;
  const char *address = env->usr->usrs.server_address;
  const char *colon = strrchr(address, ':');
  if (!colon || colon == address || !colon[1] ||
      strchr(address, ':') != colon) {
    sr_status("Snakey Rain requires an IPv4 game server");
    return;
  }
  char host[128] = {0};
  char port[16] = {0};
  size_t host_len = (size_t)(colon - address);
  if (host_len >= sizeof host) host_len = sizeof host - 1;
  memcpy(host, address, host_len);
  snprintf(port, sizeof port, "%s", colon + 1);

  sr_writer w = {0};
  sr_put_u8(&w, 'r');
  sr_put_string8(&w, host);
  sr_put_string8(&w, port);
  sr_send_writer(&w, false);
  sr_status("Starting bots...");
}

static void sr_try_start(tenv *env) {
  if (!S.start_requested) return;
  if (!S.logged_in) {
    sr_status("Connecting to Snakey Rain...");
    return;
  }
  if (!S.spawn_packet_len) {
    sr_status("Waiting for your snake to spawn...");
    return;
  }
  sr_send_server(env);
}

static void sr_after_login(tenv *env) {
  sr_send_character(env);
  sr_send_tuning(env);
  sr_send_max_bots();
  sr_send_spawn();
  sr_send_mode(env, S.mode);
  sr_try_start(env);
}

static void sr_read_message(const uint8_t *data, size_t len) {
  if (!data || len < 3) return;
  size_t text_len = sr_read_u16(data, len, 1);
  if (text_len > len - 3) text_len = len - 3;
  if (text_len >= sizeof S.message) text_len = sizeof S.message - 1;
  memcpy(S.message, data + 3, text_len);
  S.message[text_len] = 0;
  if (S.message[0]) sr_local_chat(S.message);
}

static void sr_callback(struct mg_connection *c, int ev, void *ev_data) {
  tenv *env = (tenv *)c->fn_data;
  if (ev == MG_EV_CONNECT) {
    if (c->is_tls) {
      struct mg_tls_opts opts = {.skip_verification = 1};
      mg_tls_init(c, &opts);
    }
  } else if (ev == MG_EV_WS_OPEN) {
    S.ws_open = true;
    sr_status("Logging in...");
    sr_send_login();
  } else if (ev == MG_EV_WS_MSG) {
    struct mg_ws_message *msg = (struct mg_ws_message *)ev_data;
    const uint8_t *data = (const uint8_t *)msg->data.buf;
    size_t len = msg->data.len;
    if (!data || len < 1) return;
    switch (data[0]) {
      case 'l':
        if (len < 2 || !data[1]) {
          sr_status("Snakey Rain login failed");
          c->is_closing = true;
          return;
        }
        S.logged_in = true;
        S.account_max_bots = len >= 4 ? (int)sr_read_u16(data, len, 2) : 0;
        sr_status("Logged in");
        sr_after_login(env);
        break;
      case 'g':
        if (len >= 2) {
          S.mode = data[1];
          snprintf(S.direction, sizeof S.direction, "%s", sr_mode_name(S.mode));
        }
        break;
      case 'b':
        if (len >= 2) S.boost = !!data[1];
        break;
      case 'i':
        if (len >= 3) S.bot_count = (int)sr_read_u16(data, len, 1);
        break;
      case 'w':
        if (len >= 2) {
          S.bots_running = !!data[1];
          sr_status(S.bots_running ? "Bots running" : "Bots stopped");
        }
        break;
      case 'm':
        sr_read_message(data, len);
        break;
      case 'd':
        if (len >= 2) {
          size_t n = data[1];
          if (n > len - 2) n = len - 2;
          if (n >= sizeof S.direction) n = sizeof S.direction - 1;
          memcpy(S.direction, data + 2, n);
          S.direction[n] = 0;
        }
        break;
      case 'P': {
        uint8_t pong[2] = {'P', 1};
        sr_send_raw(pong, sizeof pong, false);
        break;
      }
    }
  } else if (ev == MG_EV_ERROR) {
    sr_status("Snakey Rain connection error");
    c->is_closing = true;
  } else if (ev == MG_EV_CLOSE) {
    S.connection = NULL;
    S.ws_open = false;
    S.logged_in = false;
    S.bots_running = false;
    S.bot_count = 0;
    if (!S.shutting_down)
      sr_status(S.start_requested ? "Disconnected - tap Start to retry"
                                  : "Logged out");
  }
}

static void sr_connect(tenv *env) {
  if (!S.enabled_at_start || S.connection) return;
  char url[96];
  snprintf(url, sizeof url, "wss://%s:%d/", SR_HOST, SR_PORT);
  S.connection = mg_ws_connect(&S.mgr, url, sr_callback, env,
                               "Origin: https://slither.io\r\n");
  if (S.connection)
    sr_status("Connecting to Snakey Rain...");
  else
    sr_status("Unable to create Snakey Rain connection");
}

static void sr_copy_settings(user_settings *us) {
  if (!us) return;
  snprintf(S.username, sizeof S.username, "%s", us->snakey_rain_username);
  snprintf(S.password, sizeof S.password, "%s", us->snakey_rain_password);
  S.desired_max_bots = us->snakey_rain_max_bots;
  if (S.desired_max_bots < 1) S.desired_max_bots = 1;
}

static void sr_enable(tenv *env) {
  if (!env || !env->usr) return;
  sr_copy_settings(&env->usr->usrs);
  if (!S.mgr_ready) {
    mg_mgr_init(&S.mgr);
    S.mgr_ready = true;
  }
  S.enabled_at_start = true;
  sr_status("Ready");
}

static void sr_disable(void) {
  S.start_requested = false;
  S.bots_running = false;
  S.logged_in = false;
  S.ws_open = false;
  S.bot_count = 0;
  S.spawn_packet_len = 0;
  if (S.connection) {
    S.connection->is_closing = 1;
    S.connection = NULL;
  }
  S.enabled_at_start = false;
  sr_status("Disabled");
}

void snakey_rain_init(tenv *env) {
  memset(&S, 0, sizeof S);
  S.initialized = true;
  S.mode = 1;
  snprintf(S.direction, sizeof S.direction, "Follow");
  if (env && env->usr && env->usr->usrs.snakey_rain_enabled)
    sr_enable(env);
  else
    sr_status("Disabled");
}

void snakey_rain_destroy(tenv *env) {
  (void)env;
  if (!S.initialized) return;
  S.shutting_down = true;
  if (S.connection) S.connection->is_closing = 1;
  if (S.mgr_ready) mg_mgr_free(&S.mgr);
  memset(&S, 0, sizeof S);
}

bool snakey_rain_enabled_at_start(void) { return S.enabled_at_start; }

bool snakey_rain_requires_restart(tenv *env) {
  (void)env;
  return false;
}

void snakey_rain_apply_settings(tenv *env) {
  if (!S.initialized || !env || !env->usr) return;
  user_settings *us = &env->usr->usrs;
  if (!us->snakey_rain_enabled) {
    if (S.enabled_at_start) sr_disable();
    return;
  }
  if (!S.enabled_at_start) {
    sr_enable(env);
    return;
  }
  sr_copy_settings(us);
  if (S.logged_in) {
    sr_send_character(env);
    sr_send_tuning(env);
    sr_send_max_bots();
    sr_status("Settings updated");
  }
}

void snakey_rain_on_spawn(tenv *env, const uint8_t *packet,
                          size_t packet_len) {
  if (!S.enabled_at_start || !env || !env->usr || !packet || !packet_len ||
      env->usr->gdata.preview_active ||
      env->usr->gdata.curr_screen != PLAYING)
    return;
  if (packet_len + 1 > sizeof S.spawn_packet) return;
  S.spawn_packet[0] = 'S';
  memcpy(S.spawn_packet + 1, packet, packet_len);
  S.spawn_packet_len = packet_len + 1;
  if (S.logged_in) {
    sr_send_spawn();
    sr_try_start(env);
  }
}

void snakey_rain_update(tenv *env) {
  if (!S.initialized || !env || !env->usr) return;
  user_settings *us = &env->usr->usrs;
  if (us->snakey_rain_enabled && !S.enabled_at_start)
    sr_enable(env);
  else if (!us->snakey_rain_enabled && S.enabled_at_start)
    sr_disable();
  if (!S.enabled_at_start) return;
  if (!S.logged_in) sr_copy_settings(us);
  else if (S.desired_max_bots != us->snakey_rain_max_bots) {
    S.desired_max_bots = us->snakey_rain_max_bots;
    if (S.desired_max_bots < 1) S.desired_max_bots = 1;
    sr_send_max_bots();
  }
  mg_mgr_poll(&S.mgr, 0);
  if (!S.logged_in) return;

  double now = igGetTime();
  if (now - S.last_keepalive_send >= 10.0) {
    uint8_t ka[2] = {'v', 0};
    sr_send_raw(ka, sizeof ka, false);
    S.last_keepalive_send = now;
  }

  if (!S.bots_running || env->usr->gdata.curr_screen != PLAYING ||
      env->usr->gdata.conn != CONNECTED)
    return;

  if ((S.mode == 6 || S.mode == 5) && now - S.last_mouse_send >= 0.1) {
    sr_send_mouse(env);
    S.last_mouse_send = now;
  }

  if (S.mode != 1 && S.mode != 6 && S.mode != 9) return;
  if (now - S.last_position_send < 0.03) return;
  uint16_t x, y;
  if (!sr_current_position(env, &x, &y)) return;
  sr_writer w = {0};
  sr_put_u8(&w, 'p');
  sr_put_u16(&w, x);
  sr_put_u16(&w, y);
  sr_send_writer(&w, false);
  S.last_position_send = now;
}

static void sr_toggle_start(tenv *env) {
  if (S.bots_running || S.start_requested) {
    uint8_t stop[2] = {'x', 0};
    sr_send_raw(stop, sizeof stop, false);
    S.start_requested = false;
    sr_status("Stopping bots...");
    return;
  }
  S.start_requested = true;
  if (!S.connection) sr_connect(env);
  sr_try_start(env);
}

static void sr_toggle_boost(void) {
  S.boost = !S.boost;
  uint8_t boost[2] = {'b', S.boost ? 1 : 0};
  sr_send_raw(boost, sizeof boost, false);
}

static void sr_cycle_mode(tenv *env) {
  int next = SR_ALL_MODES[0];
  size_t n = sizeof SR_ALL_MODES / sizeof SR_ALL_MODES[0];
  for (size_t i = 0; i < n; ++i) {
    if (SR_ALL_MODES[i] == S.mode) {
      next = SR_ALL_MODES[(i + 1) % n];
      break;
    }
  }
  sr_send_mode(env, next);
}

void snakey_rain_draw(tenv *env) {
  if (!S.enabled_at_start || !env || !env->usr || !env->ctx ||
      env->usr->gdata.curr_screen != PLAYING)
    return;

  float sw = (float)env->ctx->size[0];
  float sh = (float)env->ctx->size[1];
  if (sw < 1.0f || sh < 1.0f) return;

  float scale = fminf(sw / 390.0f, sh / 720.0f);
  scale = fmaxf(0.70f, fminf(scale, 1.30f));

  char bots_label[32];
  snprintf(bots_label, sizeof bots_label, "Bots=%d", S.bot_count);
  const char *follow_label = S.direction[0] ? S.direction : sr_mode_name(S.mode);
  const char *boost_label = S.boost ? "Boost" : "No Boost";

  float pad, btn_h, gap, bots_w, follow_w, boost_w, width, height, x, y;
  ImVec2 bots_sz, follow_sz, boost_sz;

  for (int pass = 0; pass < 3; ++pass) {
    pad = 6.0f * scale;
    btn_h = fmaxf(26.0f, 30.0f * scale);
    gap = fmaxf(4.0f, 8.0f * scale);

    igCalcTextSize(&bots_sz, bots_label, NULL, false, -1.0f);
    igCalcTextSize(&follow_sz, follow_label, NULL, false, -1.0f);
    igCalcTextSize(&boost_sz, boost_label, NULL, false, -1.0f);

    bots_w = bots_sz.x + pad * 2.4f;
    follow_w = follow_sz.x + pad * 2.4f;
    boost_w = boost_sz.x + pad * 2.4f;
    width = bots_w + follow_w + boost_w + gap * 2.0f + pad * 2.0f;
    height = btn_h + pad * 2.0f;

    float side_margin = fmaxf(8.0f, 12.0f * scale);
    float max_w = sw - side_margin * 2.0f;
    if (width <= max_w || scale <= 0.70f) break;
    scale *= max_w / width;
    if (scale < 0.70f) scale = 0.70f;
  }

  float side_margin = fmaxf(8.0f, 12.0f * scale);
  if (width > sw - side_margin * 2.0f) {
    float max_w = fmaxf(1.0f, sw - side_margin * 2.0f);
    float fit = max_w / width;
    bots_w *= fit;
    follow_w *= fit;
    boost_w *= fit;
    gap *= fit;
    pad *= fit;
    width = bots_w + follow_w + boost_w + gap * 2.0f + pad * 2.0f;
    btn_h = fmaxf(24.0f, btn_h * fit);
    height = btn_h + pad * 2.0f;
  }

  x = (sw - width) * 0.5f;
  y = fmaxf(6.0f, 8.0f * scale);

#ifdef ANDROID
  android_ui_capture_rect(x, y, x + width, y + height);
#endif

  igSetNextWindowPos((ImVec2){x, y}, ImGuiCond_Always, (ImVec2){});
  igSetNextWindowSize((ImVec2){width, height}, ImGuiCond_Always);
  igSetNextWindowBgAlpha(0.0f);
  bool open = igBegin("##snakey_rain_bar", NULL,
                      ImGuiWindowFlags_NoTitleBar |
                          ImGuiWindowFlags_NoResize |
                          ImGuiWindowFlags_NoMove |
                          ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoBackground);
  if (open) {
    ImVec4 bots_col = S.bots_running
                          ? (ImVec4){0.35f, 0.95f, 0.55f, 1.0f}
                          : (ImVec4){1.0f, 0.55f, 0.75f, 1.0f};
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.12f, 0.12f, 0.16f, 0.92f});
    igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, (ImVec4){0.20f, 0.20f, 0.28f, 0.95f});
    igPushStyleColor_Vec4(ImGuiCol_ButtonActive, (ImVec4){0.28f, 0.28f, 0.36f, 1.0f});
    igPushStyleColor_Vec4(ImGuiCol_Text, bots_col);
    igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 14.0f * scale);
    if (igButton(bots_label, (ImVec2){bots_w, btn_h}))
      sr_toggle_start(env);
    igPopStyleColor(1);

    igSameLine(0, gap);

    igPushStyleColor_Vec4(ImGuiCol_Text, (ImVec4){0.95f, 0.95f, 1.0f, 1.0f});
    if (igButton(follow_label, (ImVec2){follow_w, btn_h}))
      sr_cycle_mode(env);
    igPopStyleColor(1);

    igSameLine(0, gap);

    ImVec4 boost_col = S.boost ? (ImVec4){1.0f, 0.85f, 0.25f, 1.0f}
                               : (ImVec4){0.85f, 0.85f, 0.90f, 1.0f};
    igPushStyleColor_Vec4(ImGuiCol_Text, boost_col);
    if (igButton(boost_label, (ImVec2){boost_w, btn_h}))
      sr_toggle_boost();
    igPopStyleColor(1);

    igPopStyleVar(1);
    igPopStyleColor(3);
  }
  igEnd();
}

void snakey_rain_panel(tenv *env) {
  if (!env || !env->usr || !env->ctx) return;
  user_settings *us = &env->usr->usrs;
  ImGuiStyle *style = igGetStyle();
  igPushFont(env->usr->imgui_data.regular_font[us->ui_font_size],
             env->usr->imgui_data.regular_font[us->ui_font_size]->LegacySize);

  ImVec2 win_sz;
  igGetWindowSize(&win_sz);
  float frame_h = igGetFrameHeight();
  float footer_h = frame_h * 1.8f;
  float body_h = fmaxf(120.0f, win_sz.y - style->WindowPadding.y * 2.0f - footer_h - style->ItemSpacing.y * 2.0f);

  igSetCursorPos((ImVec2){style->WindowPadding.x, style->WindowPadding.y});
  igBeginChild_Str("snakey_rain_page_body", (ImVec2){-1, body_h},
                   ImGuiChildFlags_None, ImGuiWindowFlags_None);

  igSeparatorText("Snakey Rain");

  bool changed = false;
  bool enabled = us->snakey_rain_enabled;
  if (igCheckbox("Enable Snakey Rain", &enabled)) {
    us->snakey_rain_enabled = enabled;
    changed = true;
  }
  igSameLine(0, 16.0f);
  if (S.logged_in)
    igTextColored((ImVec4){0.35f, 1.0f, 0.55f, 1.0f}, "Connected (%s) - Bots: %d", S.status, S.bot_count);
  else if (us->snakey_rain_enabled)
    igTextColored((ImVec4){1.0f, 0.85f, 0.35f, 1.0f}, "Status: %s", S.status[0] ? S.status : "Ready");
  else
    igTextDisabled("Status: Disabled");

  if (igCollapsingHeader_TreeNodeFlags("How to use", ImGuiTreeNodeFlags_None)) {
    igTextWrapped("1. Enable Snakey Rain and enter your SnakeyRain account credentials.");
    igTextWrapped("2. Join an inactive IPv4 server, then tap Bots=0 at the top to start.");
    igTextWrapped("3. Tap the mode button (\"Follow\") to cycle modes, or pick a mode below.");
  }

  igSeparatorText("Account");
  static bool s_cred_ok = false;
  const bool cred_default =
      strcmp(us->snakey_rain_username, "snakeyuser") == 0 ||
      strcmp(us->snakey_rain_password, "wormfood") == 0;
  const bool cred_locked = cred_default && !s_cred_ok;
  const ImGuiInputTextFlags cred_flags =
      cred_locked ? ImGuiInputTextFlags_ReadOnly : ImGuiInputTextFlags_None;

  igBeginDisabled(!us->snakey_rain_enabled);

  igText("Username");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##sr_user", "Snakey Rain username",
                      us->snakey_rain_username, sizeof us->snakey_rain_username,
                      cred_flags, NULL, NULL);
  if (cred_locked && igIsItemClicked(0))
    igOpenPopup_Str("Snakey Rain ID notice", 0);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igText("Password");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##sr_pass", "Snakey Rain password",
                      us->snakey_rain_password, sizeof us->snakey_rain_password,
                      ImGuiInputTextFlags_Password | cred_flags, NULL, NULL);
  if (cred_locked && igIsItemClicked(0))
    igOpenPopup_Str("Snakey Rain ID notice", 0);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  if (cred_locked)
    igTextDisabled("Tap username or password to change them.");

  igSeparatorText("Bot Settings & Mode");
  igText("Maximum bots");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_max_bots", &us->snakey_rain_max_bots, 1, 1000, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  int mode_idx = 0;
  size_t n_modes = sizeof SR_ALL_MODES / sizeof SR_ALL_MODES[0];
  const char *mode_labels[] = {
      "Follow", "Unfollow", "Random", "Straight", "Copy",
      "Follow Mouse", "Unfollow Mouse", "Rain", "Tornado",
      "Circle CW", "Circle CCW", "Heart", "Wigwag"
  };
  for (size_t i = 0; i < n_modes; ++i)
    if (SR_ALL_MODES[i] == S.mode) mode_idx = (int)i;
  igText("Current mode");
  igSetNextItemWidth(-1.0f);
  if (igCombo_Str_arr("##sr_mode", &mode_idx, mode_labels, (int)n_modes, -1))
    sr_send_mode(env, SR_ALL_MODES[mode_idx]);

  if (igCheckbox("Snake rotation", &us->sr_rotation_enabled))
    changed = true;

  igSeparatorText("Bot Characters");
  if (us->sr_char_count < 1) us->sr_char_count = 1;
  if (us->sr_char_count > SR_MAX_CHARS) us->sr_char_count = SR_MAX_CHARS;
  if (us->sr_active_char < 0 || us->sr_active_char >= us->sr_char_count)
    us->sr_active_char = 0;

  const char *char_names[SR_MAX_CHARS];
  for (int i = 0; i < us->sr_char_count; ++i)
    char_names[i] = us->sr_chars[i].nickname[0] ? us->sr_chars[i].nickname : "Bot";

  igSetNextItemWidth(fmaxf(120.0f, win_sz.x * 0.45f));
  igCombo_Str_arr("##sr_char_select", &us->sr_active_char, char_names,
                  us->sr_char_count, -1);
  igSameLine(0, 8.0f);
  if (igButton("Add##sr_add", (ImVec2){0, 0}) && us->sr_char_count < SR_MAX_CHARS) {
    int idx = us->sr_char_count++;
    memset(&us->sr_chars[idx], 0, sizeof us->sr_chars[idx]);
    snprintf(us->sr_chars[idx].nickname, sizeof us->sr_chars[idx].nickname,
             "SnakeyRain Bot %d", idx + 1);
    strcpy(us->sr_chars[idx].name, "SnakeyRain");
    strcpy(us->sr_chars[idx].skin,
           "uuuuuuuauuuuuuaauuuuuaaauuuuaaaauuuaaaaauuaaaaaauaaaaaaa"
           "uuaaaaaauuuaaaaauuuuaaaauuuuuaaauuuuuuaa");
    us->sr_chars[idx].tag = 12;
    us->sr_chars[idx].cosmetic = 11;
    us->sr_active_char = idx;
    changed = true;
  }
  igSameLine(0, 8.0f);
  igBeginDisabled(us->sr_char_count <= 1);
  if (igButton("Delete##sr_del", (ImVec2){0, 0}) && us->sr_char_count > 1) {
    for (int i = us->sr_active_char; i < us->sr_char_count - 1; ++i)
      us->sr_chars[i] = us->sr_chars[i + 1];
    us->sr_char_count--;
    if (us->sr_active_char >= us->sr_char_count)
      us->sr_active_char = us->sr_char_count - 1;
    changed = true;
  }
  igEndDisabled();

  int ac = us->sr_active_char;
  bool char_enabled = !us->sr_chars[ac].disabled;
  if (igCheckbox("Character enabled", &char_enabled)) {
    us->sr_chars[ac].disabled = !char_enabled;
    changed = true;
  }
  igText("Profile nickname");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##sr_char_nick", "Profile label",
                      us->sr_chars[ac].nickname, sizeof us->sr_chars[ac].nickname,
                      ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igText("Bot in-game name (max 24)");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##sr_char_name", "Name shown on bots",
                      us->sr_chars[ac].name, sizeof us->sr_chars[ac].name,
                      ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igText("Bot skin code");
  igSetNextItemWidth(-1.0f);
  igInputTextWithHint("##sr_char_skin", "Skin string (same as extension)",
                      us->sr_chars[ac].skin, sizeof us->sr_chars[ac].skin,
                      ImGuiInputTextFlags_None, NULL, NULL);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igText("Tag ID");
  igSetNextItemWidth(-1.0f);
  igInputInt("##sr_char_tag", &us->sr_chars[ac].tag, 1, 5, ImGuiInputTextFlags_None);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igText("Cosmetic ID");
  igSetNextItemWidth(-1.0f);
  igInputInt("##sr_char_cosmetic", &us->sr_chars[ac].cosmetic, 1, 5, ImGuiInputTextFlags_None);
  if (us->sr_chars[ac].cosmetic < 0) us->sr_chars[ac].cosmetic = 0;
  if (us->sr_chars[ac].cosmetic > 255) us->sr_chars[ac].cosmetic = 255;
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igSeparatorText("Evolve Settings");
  if (igCheckbox("Enable Evolve (cycle characters)", &us->sr_evolve_enabled))
    changed = true;
  igText("Bots per phase");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_ev_bots", &us->sr_evolve_bots, 1, 5, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;
  igText("Phase time (seconds)");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_ev_time", &us->sr_evolve_time, 10, 300, "%ds",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igSeparatorText("Tornado Settings");
  igText("Size");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_tor_size", &us->sr_tornado_size, 100, 3000, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;
  igText("Separation");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_tor_sep", &us->sr_tornado_separation, 0, 3000, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;
  igText("Final angle");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_tor_ang", &us->sr_tornado_final_ang, 0, 90, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igSeparatorText("Circle Settings");
  igText("Rate of change");
  igSetNextItemWidth(-1.0f);
  igSliderFloat("##sr_cir_roc", &us->sr_circle_roc, 0.0f, 1.0f, "%.1f",
                ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;
  igText("Rotation direction");
  igSetNextItemWidth(-1.0f);
  const char *rot_dirs[] = {"CCW", "CW"};
  if (igCombo_Str_arr("##sr_cir_dir", &us->sr_circle_rot_dir, rot_dirs, 2, -1))
    changed = true;

  igSeparatorText("Wigwag Settings");
  igText("Period");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_wig_per", &us->sr_wigwag_period, 100, 10000, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;
  igText("Amplitude");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_wig_amp", &us->sr_wigwag_amplitude, 0, 62, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igSeparatorText("Random Settings");
  igText("Turn rate");
  igSetNextItemWidth(-1.0f);
  igSliderInt("##sr_ran_rate", &us->sr_random_rate, 100, 5000, "%d",
              ImGuiSliderFlags_AlwaysClamp);
  if (igIsItemDeactivatedAfterEdit()) changed = true;

  igEndDisabled();

  igSetNextWindowPos((ImVec2){env->ctx->size[0] * 0.5f, env->ctx->size[1] * 0.5f},
                     ImGuiCond_Appearing, (ImVec2){0.5f, 0.5f});
  if (igBeginPopupModal("Snakey Rain ID notice", NULL,
                        ImGuiWindowFlags_AlwaysAutoResize |
                            ImGuiWindowFlags_NoSavedSettings)) {
    igTextWrapped("Use real account id otherwise bot will not spawn.");
    igSpacing();
    if (igButton("OK", (ImVec2){140.0f, 0.0f})) {
      s_cred_ok = true;
      igCloseCurrentPopup();
    }
    igSameLine(0.0f, -1.0f);
    if (igButton("Cancel", (ImVec2){140.0f, 0.0f}))
      igCloseCurrentPopup();
    igEndPopup();
  }

  if (changed) {
    save_user_settings(us);
    snakey_rain_apply_settings(env);
  }

  igEndChild();

  igSetCursorPos((ImVec2){style->WindowPadding.x,
                          win_sz.y - style->WindowPadding.y - footer_h});
  if (igButton("Back", (ImVec2){win_sz.x - style->WindowPadding.x * 2.0f, footer_h})) {
    save_user_settings(us);
    env->usr->gdata.curr_screen = TITLE_SCREEN;
  }

  igPopFont();
}
