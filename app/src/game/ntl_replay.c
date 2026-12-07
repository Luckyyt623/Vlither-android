#include "ntl_replay.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef ANDROID
#include "../android_glfw_shim.h"
#include "../android_jni.h"
#endif
#include "../external/mongoose.h"
#include "../user.h"

#define NTL_REPLAY_ARCHIVE_HOST "81.169.165.225:447"
#define NTL_REPLAY_ARCHIVE_ORIGIN "http://" NTL_REPLAY_ARCHIVE_HOST
#define NTL_REPLAY_LIST_URL NTL_REPLAY_ARCHIVE_ORIGIN "/stats/list.json"
#define NTL_REPLAY_MODV "2026.12.06"
#define NTL_REPLAY_MAX 128
#define NTL_REPLAY_CLIPS_MAX 128
#define NTL_REPLAY_STALE_SECONDS 60.0
#define NTL_REPLAY_HTTP_TIMEOUT 12.0
#define NTL_REPLAY_ENTER_TIMEOUT 4.0
#define NTL_REPLAY_IRP_TIMEOUT 90.0
#define NTL_REPLAY_MATCH_WINDOW_MS (20LL * 60LL * 1000LL)
#define NTL_REPLAY_FEED_MAX 6
#define NTL_REPLAY_FEED_SECONDS 7.0

enum {
  RP_ENTER = 1,
  RP_LEAVE = 2,
  RP_PLAY_FILE = 4,
  RP_SEEK = 5,
  RP_PAUSE = 6,
  RP_SPEED = 7,
  RP_FOCUS = 8,
  RP_CLIP = 9,
  RP_STATUS = 10,
  RP_KILL = 11,
  RP_TOAST = 12,
  RP_FREECAM = 13,
  RP_HINT = 14,
  RP_IRP_START = 15,
  RP_IRP_CHECK = 16,
  RP_ZOOM = 17,
  RP_HELLO = 18
};

static const char* const OURS[] = {
    "81.169.165.225", "45.77.5.207",   "139.84.170.60", "216.128.169.33",
    "45.76.102.107",  "130.94.45.154", "155.138.244.82"};
#define OURS_COUNT ((int)(sizeof OURS / sizeof OURS[0]))

static const char* const GAME_NAMES[] = {
    "Paintball", "Paintball VS", "Knockout", "Battledome",
    "Last One Standing", "Team Last Standing", "Private", "Slither Games",
    "1vs1 Tournament"};
#define GAME_NAME_COUNT ((int)(sizeof GAME_NAMES / sizeof GAME_NAMES[0]))

typedef struct node_name {
  const char* code;
  const char* name;
  const char* server;
} node_name;

static const node_name NODES[] = {
    {"IN", "India", "139.84.170.60:444"},
    {"EU", "Europe", "81.169.165.225:444"},
    {"US", "America", "45.77.5.207:444"},
    {"BR", "Brazil", "216.128.169.33:444"},
    {"JP", "Japan", "45.76.102.107:444"},
    {"AE", "Dubai", "130.94.45.154:444"},
    {"DA", "Dallas", "155.138.244.82:444"},
    {"KR", "Korea", "141.164.36.225:444"},
    {"SG", "Singapore", "5.223.78.163:444"},
};
#define NODE_COUNT ((int)(sizeof NODES / sizeof NODES[0]))

typedef struct replay_entry {
  char file[96];
  char node[8];
  char winner[40];
  long long t0_ms;
  int game;
  int players;
} replay_entry;

typedef struct community_clip {
  char id[96];
  char host[64];
  char node[8];
  char name[48];
  char title[64];
  long long t_ms;
  int dur_ms;
  bool has_gif;
  bool has_meta;
  bool has_me;
  int kills;
  int deaths;
  int slithers;
} community_clip;

typedef enum rp_state {
  RP_IDLE = 0,
  RP_WAIT_CONNECT,
  RP_WAIT_ENTER,
  RP_PLAYING
} rp_state;

typedef enum irp_mode {
  IRP_MODE_NONE = 0,
  IRP_MODE_WATCH,
  IRP_MODE_CLIP_GIF,
  IRP_MODE_CLIP_MP4
} irp_mode;

typedef struct feed_item {
  char killer[32];
  char victim[32];
  double at;
} feed_item;

static struct {
  bool ready;
  struct mg_mgr mgr;
  struct mg_connection* http;
  double http_started;
  double last_fetch;
  bool loaded;
  char status[96];
  replay_entry list[NTL_REPLAY_MAX];
  int count;

  struct mg_connection* comm_http[OURS_COUNT];
  double comm_started[OURS_COUNT];
  int comm_active;
  double comm_last_fetch;
  bool comm_loaded;
  char comm_status[96];
  community_clip clips[NTL_REPLAY_CLIPS_MAX];
  int clip_count;

  rp_state state;
  bool started_ingame;
  char file[96];
  char origin[96];
  char play_nick[64];
  bool is_instant;
  double enter_sent_at;
  bool seen_connecting;
  bool return_to_events;

  bool panel_open;
  int panel_tab;
  bool controls_collapsed;

  bool irp_check_pending;
  double irp_check_sent_at;
  bool irp_avail;
  char irp_mins[24];

  irp_mode irp_wait_mode;
  double irp_start_sent_at;

  uint32_t t, dur;
  bool playing, loading;
  int clock_s;
  int speed_idx;
  bool seeking;
  int seek_val;
  char focus_name[32];
  char prev_server[MAX_SERVER_IP_LEN + 1];
  char error[96];

  bool has_clip_a;
  bool has_clip_b;
  uint32_t clip_a;
  uint32_t clip_b;

  struct mg_connection* hello_conn;
  int zoom_last_sent;
  double zoom_sent_at;
  double zoom_poll_at;
  bool zoom_manual_override;

  bool drag_active;
  float drag_last_x;
  float drag_last_y;

  bool focus_suggest_open;
  bool freecam_active;
  float freecam_ang;
  double freecam_send_at;
  float freecam_acc_x;
  float freecam_acc_y;
  bool freecam_tp_tracking;
  float freecam_tp_anchor_x;
  float freecam_tp_anchor_y;
  float freecam_tp_last_tx;
  float freecam_tp_last_ty;
  float freecam_tp_cursor_x;
  float freecam_tp_cursor_y;

  feed_item feed[NTL_REPLAY_FEED_MAX];
  int feed_count;
  char toast[128];
  double toast_at;
} S;

static const int SPEEDS[] = {1, 2, 4, 8, 16, 32};
#define SPEED_COUNT ((int)(sizeof SPEEDS / sizeof SPEEDS[0]))

static void set_status(const char* s) {
  snprintf(S.status, sizeof S.status, "%s", s);
}

static void set_comm_status(const char* s) {
  snprintf(S.comm_status, sizeof S.comm_status, "%s", s);
}

static void set_toast(const char* s) {
  snprintf(S.toast, sizeof S.toast, "%s", s ? s : "");
  S.toast_at = mg_millis() / 1000.0;
}

static void extract_host(const char* addr, char* out, size_t cap) {
  out[0] = 0;
  if (!addr || !addr[0] || cap < 2) return;
  const char* p = addr;
  const char* scheme = strstr(p, "://");
  if (scheme) p = scheme + 3;
  size_t n = 0;
  while (p[n] && p[n] != ':' && p[n] != '/' && p[n] != '?' && p[n] != '#' &&
         !isspace((unsigned char)p[n]) && n + 1 < cap) {
    out[n] = p[n];
    ++n;
  }
  out[n] = 0;
}

static void extract_host_port(const char* addr, char* out, size_t cap) {
  out[0] = 0;
  if (!addr || !addr[0] || cap < 2) return;
  const char* p = addr;
  const char* scheme = strstr(p, "://");
  if (scheme) p = scheme + 3;
  size_t n = 0;
  while (p[n] && p[n] != '/' && p[n] != '?' && p[n] != '#' &&
         !isspace((unsigned char)p[n]) && n + 1 < cap) {
    out[n] = p[n];
    ++n;
  }
  out[n] = 0;
}

bool ntl_replay_is_ours_server(const char* server_address) {
  char host[64];
  extract_host(server_address, host, sizeof host);
  if (!host[0]) return false;
  for (int i = 0; i < OURS_COUNT; ++i)
    if (!strcmp(host, OURS[i])) return true;
  return false;
}

static void game_origin(tenv* env, char* out, size_t cap) {
  char hp[64];
  if (env && env->usr) {
    extract_host_port(env->usr->usrs.server_address, hp, sizeof hp);
    if (hp[0]) {
      snprintf(out, cap, "http://%s", hp);
      return;
    }
  }
  snprintf(out, cap, "%s", NTL_REPLAY_ARCHIVE_ORIGIN);
}

static void url_encode(const char* src, char* out, size_t cap) {
  static const char HEX[] = "0123456789ABCDEF";
  size_t o = 0;
  if (!src || cap == 0) return;
  for (const unsigned char* p = (const unsigned char*)src; *p && o + 4 < cap;
       ++p) {
    if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
        (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' ||
        *p == '~') {
      out[o++] = (char)*p;
    } else {
      out[o++] = '%';
      out[o++] = HEX[(*p >> 4) & 0xF];
      out[o++] = HEX[*p & 0xF];
    }
  }
  out[o] = 0;
}

static void open_web_url(const char* url) {
  if (!url || !url[0]) return;
#ifdef ANDROID
  android_jni_open_webview(url);
#else
  (void)url;
#endif
}

static bool json_truthy(struct mg_str item, const char* path) {
  struct mg_str tok = mg_json_get_tok(item, path);
  if (!tok.buf || tok.len == 0) return false;
  if (tok.len == 5 && !strncmp(tok.buf, "false", 5)) return false;
  if (tok.len == 4 && !strncmp(tok.buf, "null", 4)) return false;
  if (tok.len == 1 && tok.buf[0] == '0') return false;
  if (tok.len == 2 && !strncmp(tok.buf, "\"\"", 2)) return false;
  return true;
}

static void json_copy_str(struct mg_str item, const char* path, char* out,
                          size_t cap) {
  out[0] = 0;
  char* s = mg_json_get_str(item, path);
  if (!s) return;
  snprintf(out, cap, "%s", s);
  mg_free(s);
}

static int replay_cmp(const void* a, const void* b) {
  const replay_entry *x = a, *y = b;
  return (y->t0_ms > x->t0_ms) - (y->t0_ms < x->t0_ms);
}

static int clip_cmp(const void* a, const void* b) {
  const community_clip *x = a, *y = b;
  return (y->t_ms > x->t_ms) - (y->t_ms < x->t_ms);
}

static void parse_list(struct mg_str json) {
  S.count = 0;
  for (int i = 0; S.count < NTL_REPLAY_MAX; ++i) {
    char path[24];
    snprintf(path, sizeof path, "$[%d]", i);
    struct mg_str item = mg_json_get_tok(json, path);
    if (!item.buf || item.len < 2) break;
    if (!json_truthy(item, "$.replay")) continue;
    replay_entry* e = &S.list[S.count];
    memset(e, 0, sizeof *e);
    json_copy_str(item, "$.file", e->file, sizeof e->file);
    if (!e->file[0]) continue;
    json_copy_str(item, "$.node", e->node, sizeof e->node);
    json_copy_str(item, "$.winner", e->winner, sizeof e->winner);
    double t0 = 0;
    if (mg_json_get_num(item, "$.t0", &t0) && t0 > 0)
      e->t0_ms = (long long)(t0 * 1000.0);
    e->game = (int)mg_json_get_long(item, "$.game", -1);
    e->players = (int)mg_json_get_long(item, "$.players", 0);
    ++S.count;
  }
  if (S.count > 1) qsort(S.list, (size_t)S.count, sizeof S.list[0], replay_cmp);
  S.loaded = true;
  if (S.count == 0)
    set_status("No replays yet.");
  else {
    char msg[64];
    snprintf(msg, sizeof msg, "%d replay%s available.", S.count,
             S.count == 1 ? "" : "s");
    set_status(msg);
  }
}

static void list_cb(struct mg_connection* c, int ev, void* ev_data) {
  if (c != S.http) return;
  if (ev == MG_EV_CONNECT) {
    mg_printf(c,
              "GET /stats/list.json HTTP/1.1\r\nHost: %s\r\n"
              "User-Agent: Vlither/Replays\r\nAccept: application/json\r\n"
              "Connection: close\r\n\r\n",
              NTL_REPLAY_ARCHIVE_HOST);
  } else if (ev == MG_EV_HTTP_MSG) {
    struct mg_http_message* hm = (struct mg_http_message*)ev_data;
    int status = mg_http_status(hm);
    if (status >= 200 && status < 300) {
      parse_list(hm->body);
    } else {
      char msg[64];
      snprintf(msg, sizeof msg, "Replay list failed (HTTP %d).", status);
      set_status(msg);
    }
    S.http = NULL;
    S.http_started = 0;
    c->is_draining = 1;
  } else if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) {
    if (S.http == c) {
      S.http = NULL;
      S.http_started = 0;
      if (!S.loaded) set_status("The replay list could not be loaded.");
    }
  }
}

bool ntl_replay_refresh(void) {
  if (!S.ready || S.http) return false;
  double now = mg_millis() / 1000.0;
  if (S.last_fetch > 0 && now - S.last_fetch < 3.0) return false;
  S.http = mg_http_connect(&S.mgr, NTL_REPLAY_LIST_URL, list_cb, NULL);
  S.last_fetch = now > 0 ? now : 0.001;
  if (!S.http) {
    set_status("Could not start replay request.");
    return false;
  }
  S.http_started = now;
  if (!S.loaded) set_status("Loading replays...");
  return true;
}

void ntl_replay_ensure_loaded(void) {
  if (!S.ready || S.http) return;
  double now = mg_millis() / 1000.0;
  if (!S.loaded || S.last_fetch <= 0 ||
      now - S.last_fetch > NTL_REPLAY_STALE_SECONDS)
    ntl_replay_refresh();
}

static void parse_community_clips(struct mg_str json, const char* ip) {
  char node[8] = "";
  json_copy_str(json, "$.node", node, sizeof node);
  for (int i = 0; S.clip_count < NTL_REPLAY_CLIPS_MAX; ++i) {
    char path[32];
    snprintf(path, sizeof path, "$.clips[%d]", i);
    struct mg_str item = mg_json_get_tok(json, path);
    if (!item.buf || item.len < 2) break;
    community_clip* cl = &S.clips[S.clip_count];
    memset(cl, 0, sizeof *cl);
    json_copy_str(item, "$.id", cl->id, sizeof cl->id);
    if (!cl->id[0]) continue;
    snprintf(cl->host, sizeof cl->host, "%s:444", ip);
    snprintf(cl->node, sizeof cl->node, "%s", node);
    json_copy_str(item, "$.name", cl->name, sizeof cl->name);
    double tv = 0;
    if (mg_json_get_num(item, "$.t", &tv) && tv > 0)
      cl->t_ms = tv > 1e11 ? (long long)tv : (long long)(tv * 1000.0);
    cl->dur_ms = (int)mg_json_get_long(item, "$.dur", 0);
    cl->has_gif = json_truthy(item, "$.gif");
    struct mg_str meta = mg_json_get_tok(item, "$.meta");
    if (meta.buf && meta.len > 2) {
      cl->has_meta = true;
      json_copy_str(meta, "$.title", cl->title, sizeof cl->title);
      cl->kills = (int)mg_json_get_long(meta, "$.kills", 0);
      cl->deaths = (int)mg_json_get_long(meta, "$.deaths", 0);
      cl->has_me = json_truthy(meta, "$.me");
      cl->slithers = (int)mg_json_get_long(meta, "$.slithers", 0);
    }
    ++S.clip_count;
  }
}

static void comm_finish_slot(int idx) {
  if (idx < 0 || idx >= OURS_COUNT) return;
  S.comm_http[idx] = NULL;
  S.comm_started[idx] = 0;
  if (S.comm_active > 0) S.comm_active--;
  if (S.comm_active == 0) {
    if (S.clip_count > 1)
      qsort(S.clips, (size_t)S.clip_count, sizeof S.clips[0], clip_cmp);
    S.comm_loaded = true;
    if (S.clip_count == 0)
      set_comm_status("No community clips yet. Save one in a replay or use 5s GIF/MP4.");
    else {
      char msg[64];
      snprintf(msg, sizeof msg, "%d community clip%s.", S.clip_count,
               S.clip_count == 1 ? "" : "s");
      set_comm_status(msg);
    }
  }
}

static void comm_cb(struct mg_connection* c, int ev, void* ev_data) {
  int idx = (int)(intptr_t)c->fn_data;
  if (idx < 0 || idx >= OURS_COUNT || S.comm_http[idx] != c) return;
  if (ev == MG_EV_CONNECT) {
    mg_printf(c,
              "GET /irp/clips.json HTTP/1.1\r\nHost: %s:444\r\n"
              "User-Agent: Vlither/Replays\r\nAccept: application/json\r\n"
              "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
              OURS[idx]);
  } else if (ev == MG_EV_HTTP_MSG) {
    struct mg_http_message* hm = (struct mg_http_message*)ev_data;
    int status = mg_http_status(hm);
    if (status >= 200 && status < 300) parse_community_clips(hm->body, OURS[idx]);
    c->is_draining = 1;
    comm_finish_slot(idx);
  } else if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) {
    comm_finish_slot(idx);
  }
}

bool ntl_replay_community_refresh(void) {
  if (!S.ready || S.comm_active > 0) return false;
  double now = mg_millis() / 1000.0;
  if (S.comm_last_fetch > 0 && now - S.comm_last_fetch < 3.0) return false;
  S.clip_count = 0;
  S.comm_last_fetch = now > 0 ? now : 0.001;
  set_comm_status("Loading community clips...");
  for (int i = 0; i < OURS_COUNT; ++i) {
    char url[96];
    snprintf(url, sizeof url, "http://%s:444/irp/clips.json", OURS[i]);
    struct mg_connection* c =
        mg_http_connect(&S.mgr, url, comm_cb, (void*)(intptr_t)i);
    if (c) {
      S.comm_http[i] = c;
      S.comm_started[i] = now;
      S.comm_active++;
    }
  }
  if (S.comm_active == 0) {
    S.comm_loaded = true;
    set_comm_status("Could not load community clips.");
    return false;
  }
  return true;
}

void ntl_replay_community_ensure_loaded(void) {
  if (!S.ready || S.comm_active > 0) return;
  double now = mg_millis() / 1000.0;
  if (!S.comm_loaded || S.comm_last_fetch <= 0 ||
      now - S.comm_last_fetch > NTL_REPLAY_STALE_SECONDS)
    ntl_replay_community_refresh();
}

int ntl_replay_count(void) { return S.count; }
const char* ntl_replay_status(void) { return S.status; }
const char* ntl_replay_last_error(void) { return S.error; }

static const replay_entry* entry_at(int i) {
  return i >= 0 && i < S.count ? &S.list[i] : NULL;
}

long long ntl_replay_t0_ms_at(int i) {
  const replay_entry* e = entry_at(i);
  return e ? e->t0_ms : 0;
}

const char* ntl_replay_game_name_at(int i) {
  const replay_entry* e = entry_at(i);
  if (!e || e->game < 0 || e->game >= GAME_NAME_COUNT) return "Event";
  return GAME_NAMES[e->game];
}

static const node_name* node_lookup(const char* code) {
  if (!code) return NULL;
  for (int i = 0; i < NODE_COUNT; ++i)
    if (!strcmp(NODES[i].code, code)) return &NODES[i];
  return NULL;
}

const char* ntl_replay_node_name_at(int i) {
  const replay_entry* e = entry_at(i);
  if (!e) return "";
  const node_name* n = node_lookup(e->node);
  return n ? n->name : e->node;
}

const char* ntl_replay_winner_at(int i) {
  const replay_entry* e = entry_at(i);
  return e ? e->winner : "";
}

int ntl_replay_players_at(int i) {
  const replay_entry* e = entry_at(i);
  return e ? e->players : 0;
}

int ntl_replay_community_count(void) { return S.clip_count; }
const char* ntl_replay_community_status(void) { return S.comm_status; }

static const community_clip* clip_at(int i) {
  return i >= 0 && i < S.clip_count ? &S.clips[i] : NULL;
}

const char* ntl_replay_community_title_at(int i) {
  const community_clip* c = clip_at(i);
  return c ? c->title : "";
}

const char* ntl_replay_community_name_at(int i) {
  const community_clip* c = clip_at(i);
  return (c && c->name[0]) ? c->name : "someone";
}

const char* ntl_replay_community_node_at(int i) {
  const community_clip* c = clip_at(i);
  if (!c) return "";
  const node_name* n = node_lookup(c->node);
  return n ? n->name : c->node;
}

int ntl_replay_community_dur_ms_at(int i) {
  const community_clip* c = clip_at(i);
  return c ? c->dur_ms : 0;
}

int ntl_replay_community_kills_at(int i) {
  const community_clip* c = clip_at(i);
  return (c && c->has_meta) ? c->kills : -1;
}

int ntl_replay_community_deaths_at(int i) {
  const community_clip* c = clip_at(i);
  return (c && c->has_meta) ? c->deaths : 0;
}

bool ntl_replay_community_has_me_at(int i) {
  const community_clip* c = clip_at(i);
  return c && c->has_meta && c->has_me;
}

int ntl_replay_community_slithers_at(int i) {
  const community_clip* c = clip_at(i);
  return (c && c->has_meta) ? c->slithers : 0;
}

int ntl_replay_find_for_event(long long start_ms, int game) {
  if (start_ms <= 0) return -1;
  int best = -1;
  long long best_d = NTL_REPLAY_MATCH_WINDOW_MS + 1;
  for (int i = 0; i < S.count; ++i) {
    const replay_entry* e = &S.list[i];
    if (e->t0_ms <= 0) continue;
    if (game >= 0 && e->game >= 0 && e->game != game) continue;
    long long d = e->t0_ms - start_ms;
    if (d < 0) d = -d;
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

static struct mg_connection* game_conn(tenv* env) {
  if (!env || !env->usr) return NULL;
  game_data* g = &env->usr->gdata;
  return (g->closed || !g->connection) ? NULL : g->connection;
}

static bool rp_send(tenv* env, const uint8_t* body, size_t n) {
  struct mg_connection* c = game_conn(env);
  if (!c || n == 0 || n > 120) return false;
  uint8_t buf[128];
  buf[0] = 'R';
  buf[1] = 'P';
  memcpy(buf + 2, body, n);
  mg_ws_send(c, buf, n + 2, WEBSOCKET_OP_BINARY);
  return true;
}

static size_t put_u32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
  return 4;
}

static void send_enter(tenv* env) {
  uint8_t b[1] = {RP_ENTER};
  rp_send(env, b, 1);
  S.enter_sent_at = mg_millis() / 1000.0;
  S.state = RP_WAIT_ENTER;
}

static void send_play_file(tenv* env) {
  const char* nick = S.play_nick[0] ? S.play_nick : env->usr->usrs.nickname;
  uint8_t b[120];
  size_t n = 0;
  size_t fl = strlen(S.file);
  if (fl > 60) fl = 60;
  size_t nl = strlen(nick);
  if (nl > 60) nl = 60;
  b[n++] = RP_PLAY_FILE;
  b[n++] = (uint8_t)fl;
  memcpy(b + n, S.file, fl);
  n += fl;
  n += put_u32(b + n, 0);
  b[n++] = (uint8_t)nl;
  memcpy(b + n, nick, nl);
  n += nl;
  rp_send(env, b, n);
}

static void send_seek(tenv* env, uint32_t t) {
  uint8_t b[5] = {RP_SEEK};
  put_u32(b + 1, t);
  rp_send(env, b, 5);
}

static void send_pause(tenv* env, bool play) {
  uint8_t b[2] = {RP_PAUSE, play ? 1 : 0};
  rp_send(env, b, 2);
}

static void send_speed(tenv* env, int q) {
  if (q < 1) q = 1;
  if (q > 32) q = 32;
  uint8_t b[2] = {RP_SPEED, (uint8_t)q};
  rp_send(env, b, 2);
}

static void send_focus(tenv* env, const char* name) {
  uint8_t b[64];
  size_t nl = name ? strlen(name) : 0;
  if (nl > 60) nl = 60;
  b[0] = RP_FOCUS;
  b[1] = (uint8_t)nl;
  if (nl) memcpy(b + 2, name, nl);
  S.zoom_manual_override = false;
  S.freecam_active = false;
  rp_send(env, b, 2 + nl);
}

static void send_clip(tenv* env, uint32_t a, uint32_t b_t) {
  if (b_t <= a) return;
  uint8_t b[9] = {RP_CLIP};
  put_u32(b + 1, a);
  put_u32(b + 5, b_t);
  rp_send(env, b, 9);
}

static void send_freecam(tenv* env, int16_t dx, int16_t dy) {
  uint8_t b[5];
  b[0] = RP_FREECAM;
  b[1] = (uint8_t)((dx >> 8) & 0xFF);
  b[2] = (uint8_t)(dx & 0xFF);
  b[3] = (uint8_t)((dy >> 8) & 0xFF);
  b[4] = (uint8_t)(dy & 0xFF);
  S.zoom_manual_override = true;
  rp_send(env, b, 5);
}

static void send_irp_check(tenv* env) {
  uint8_t b[1] = {RP_IRP_CHECK};
  S.irp_avail = false;
  S.irp_mins[0] = 0;
  if (rp_send(env, b, 1)) {
    S.irp_check_pending = true;
    S.irp_check_sent_at = mg_millis() / 1000.0;
  }
}

static void send_irp_start(tenv* env, irp_mode mode) {
  if (S.irp_wait_mode != IRP_MODE_NONE) {
    set_toast("Still preparing the last request");
    return;
  }
  uint8_t b[1] = {RP_IRP_START};
  if (!rp_send(env, b, 1)) {
    set_toast("Join one of NTL servers first");
    return;
  }
  S.irp_wait_mode = mode;
  S.irp_start_sent_at = mg_millis() / 1000.0;
  if (mode == IRP_MODE_WATCH)
    set_toast("Preparing the last minutes of this server");
  else if (mode == IRP_MODE_CLIP_GIF)
    set_toast("Preparing last 5s GIF clip...");
  else
    set_toast("Preparing last 5s MP4 clip...");
}

static void send_hello(tenv* env) {
  if (!env || !env->usr) return;
  char msg[96];
  snprintf(msg, sizeof msg, "%s\t%s", NTL_REPLAY_MODV,
           env->usr->usrs.nickname);
  size_t len = strlen(msg);
  if (len > 60) len = 60;
  uint8_t b[64];
  b[0] = RP_HELLO;
  memcpy(b + 1, msg, len);
  rp_send(env, b, 1 + len);
}

static void send_zoom_level(tenv* env, int z) {
  uint8_t b[3];
  b[0] = RP_ZOOM;
  b[1] = (uint8_t)((z >> 8) & 0xFF);
  b[2] = (uint8_t)(z & 0xFF);
  rp_send(env, b, 3);
}

static void end_replay(tenv* env, const char* why) {
  if (env && env->usr && S.prev_server[0]) {
    user_settings* us = &env->usr->usrs;
    if (strcmp(us->server_address, S.prev_server)) {
      snprintf(us->server_address, sizeof us->server_address, "%s",
               S.prev_server);
      save_user_settings(us);
    }
  }
  S.prev_server[0] = 0;
  snprintf(S.error, sizeof S.error, "%s", why ? why : "");
  S.state = RP_IDLE;
  S.started_ingame = false;
  S.playing = S.loading = false;
  S.t = S.dur = 0;
  S.seeking = false;
  S.has_clip_a = false;
  S.has_clip_b = false;
  S.zoom_manual_override = false;
  S.drag_active = false;
  S.focus_suggest_open = false;
  S.freecam_active = false;
  S.freecam_acc_x = 0.0f;
  S.freecam_acc_y = 0.0f;
  S.freecam_tp_tracking = false;
  S.feed_count = 0;
}

static void drop_connection(tenv* env) {
  if (!env || !env->usr) return;
  game_data* g = &env->usr->gdata;
  g->suppress_reconnect = true;
  g->restart_req = false;
  if (g->connection) g->connection->is_closing = true;
}

static void arm_playback_state(const char* file, const char* origin,
                               const char* nick) {
  snprintf(S.file, sizeof S.file, "%s", file ? file : "");
  snprintf(S.origin, sizeof S.origin, "%s",
           (origin && origin[0]) ? origin : NTL_REPLAY_ARCHIVE_ORIGIN);
  snprintf(S.play_nick, sizeof S.play_nick, "%s", nick ? nick : "");
  S.is_instant = strncmp(S.file, "I_", 2) == 0;
  S.playing = S.loading = false;
  S.t = S.dur = 0;
  S.clock_s = -1;
  S.speed_idx = 0;
  S.seeking = false;
  S.has_clip_a = false;
  S.has_clip_b = false;
  S.focus_name[0] = 0;
  S.zoom_manual_override = false;
  S.drag_active = false;
  S.focus_suggest_open = false;
  S.freecam_active = false;
  S.freecam_ang = 0.0f;
  S.freecam_acc_x = 0.0f;
  S.freecam_acc_y = 0.0f;
  S.freecam_tp_tracking = false;
  S.controls_collapsed = false;
  S.feed_count = 0;
  S.error[0] = 0;
}

static void start_ingame_file(tenv* env, const char* file, const char* origin,
                              const char* who) {
  if (!env || !env->usr || !file || !file[0]) return;
  S.panel_open = false;
  bool already_playing = (S.state == RP_PLAYING);
  arm_playback_state(file, origin, who);
  user_set_replay_hide_info(&env->usr->usrs, false);
  S.started_ingame = true;
  S.prev_server[0] = 0;
  if (already_playing) {
    S.state = RP_PLAYING;
    send_play_file(env);
  } else {
    send_enter(env);
  }
}

bool ntl_replay_begin(tenv* env, int index, const char* fallback_server,
                      char* server_out, size_t cap) {
  const replay_entry* e = entry_at(index);
  if (!env || !e || !server_out || cap < 8) return false;
  const node_name* n = node_lookup(e->node);
  const char* server = n ? n->server : fallback_server;
  if (!server || !server[0]) {
    set_status("No server known for this replay.");
    return false;
  }
  snprintf(server_out, cap, "%s", server);
  if (env->usr) {
    snprintf(S.prev_server, sizeof S.prev_server, "%s",
             env->usr->usrs.server_address);
  }
  arm_playback_state(e->file, NTL_REPLAY_ARCHIVE_ORIGIN, "");
  if (env->usr) user_set_replay_hide_info(&env->usr->usrs, false);
  S.started_ingame = false;
  S.state = RP_WAIT_CONNECT;
  S.seen_connecting = false;
  S.toast[0] = 0;
  return true;
}

bool ntl_replay_begin_community(tenv* env, int index,
                                char* server_out, size_t cap) {
  const community_clip* c = clip_at(index);
  if (!env || !c || !server_out || cap < 8 || !c->host[0]) return false;
  snprintf(server_out, cap, "%s", c->host);
  if (env->usr) {
    snprintf(S.prev_server, sizeof S.prev_server, "%s",
             env->usr->usrs.server_address);
  }
  char orig[96];
  snprintf(orig, sizeof orig, "http://%s", c->host);
  arm_playback_state(c->id, orig, "");
  if (env->usr) user_set_replay_hide_info(&env->usr->usrs, false);
  S.started_ingame = false;
  S.state = RP_WAIT_CONNECT;
  S.seen_connecting = false;
  S.toast[0] = 0;
  return true;
}

void ntl_replay_open_ingame_panel(tenv* env) {
  if (!S.ready || !env || !env->usr) return;
  if (env->usr->gdata.conn != CONNECTED) return;
  S.panel_open = true;
  ntl_replay_ensure_loaded();
  ntl_replay_community_ensure_loaded();
  send_irp_check(env);
}

void ntl_replay_close_ingame_panel(void) { S.panel_open = false; }
bool ntl_replay_panel_open(void) { return S.panel_open; }

void ntl_replay_trigger_quick_clip(tenv* env, bool mp4) {
  if (!S.ready || !env || !env->usr) return;
  if (env->usr->gdata.conn != CONNECTED || S.state != RP_IDLE) return;
  if (!ntl_replay_is_ours_server(env->usr->usrs.server_address)) return;
  send_irp_start(env, mp4 ? IRP_MODE_CLIP_MP4 : IRP_MODE_CLIP_GIF);
}

void ntl_replay_on_manual_zoom(void) {
  if (S.state == RP_PLAYING) S.zoom_manual_override = true;
}

bool ntl_replay_busy(void) { return S.state != RP_IDLE; }
bool ntl_replay_active(void) { return S.state == RP_PLAYING; }

bool ntl_replay_hide_info(tenv* env) {
  if (S.state != RP_PLAYING || !env || !env->usr) return false;
  return user_replay_hide_info(&env->usr->usrs);
}

bool ntl_replay_hide_chat(tenv* env) {
  if (S.state != RP_PLAYING || !env || !env->usr) return false;
  return user_replay_hide_chat(&env->usr->usrs);
}

bool ntl_replay_consume_return_to_events(void) {
  bool r = S.return_to_events;
  S.return_to_events = false;
  return r;
}

void ntl_replay_leave(tenv* env) {
  S.panel_open = false;
  if (S.state == RP_IDLE) return;
  bool stay_connected = S.started_ingame;
  if (S.state == RP_PLAYING || S.state == RP_WAIT_ENTER) {
    uint8_t b[1] = {RP_LEAVE};
    rp_send(env, b, 1);
  }
  if (stay_connected) {
    end_replay(env, "");
    set_toast("Returned to live server");
  } else {
    S.return_to_events = true;
    end_replay(env, "");
    drop_connection(env);
  }
}

void ntl_replay_on_packet(tenv* env, const uint8_t* a, int len) {
  if (!env || len < 5) return;
  int cmd = a[3];
  bool ok = a[4] == 1;
  const uint8_t* p = a + 5;
  int pl = len - 5;

  if (cmd == RP_STATUS) {
    if (!ok) {
      if (S.state != RP_IDLE) {
        if (S.started_ingame) {
          end_replay(env, "");
          set_toast("The replay ended");
        } else {
          S.return_to_events = true;
          end_replay(env, "The replay stopped.");
          drop_connection(env);
        }
      }
      return;
    }
    if (pl >= 12) {
      S.t = ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
      S.playing = p[4] != 0;
      S.loading = p[5] != 0;
      int clk = (p[6] << 8) | p[7];
      S.clock_s = clk == 0xFFFF ? -1 : clk;
      S.dur = ((uint32_t)p[8] << 24) | (p[9] << 16) | (p[10] << 8) | p[11];
      if (S.state == RP_WAIT_ENTER) S.state = RP_PLAYING;
    }
    return;
  }

  char text[160];
  int tl = pl < (int)sizeof text - 1 ? pl : (int)sizeof text - 1;
  if (tl < 0) tl = 0;
  memcpy(text, p, (size_t)tl);
  text[tl] = 0;

  if (cmd == RP_KILL) {
    char* tab = strchr(text, '\t');
    feed_item it;
    memset(&it, 0, sizeof it);
    if (tab) {
      *tab = 0;
      snprintf(it.killer, sizeof it.killer, "%s", text);
      snprintf(it.victim, sizeof it.victim, "%s", tab + 1);
    } else {
      snprintf(it.victim, sizeof it.victim, "%s", text);
    }
    it.at = mg_millis() / 1000.0;
    if (S.feed_count == NTL_REPLAY_FEED_MAX) {
      memmove(S.feed, S.feed + 1, sizeof S.feed[0] * (NTL_REPLAY_FEED_MAX - 1));
      S.feed_count--;
    }
    S.feed[S.feed_count++] = it;
    return;
  }

  if (cmd == RP_TOAST) {
    set_toast(text);
    return;
  }

  if (cmd == RP_ZOOM) {
    if (S.state == RP_PLAYING && env->usr &&
        user_replay_zoom_follow(&env->usr->usrs) && !S.zoom_manual_override) {
      int zm = atoi(text);
      float z = (float)zm / 1000.0f;
      if (z >= 0.07f && z <= 4.0f) {
        env->usr->gdata.data.ms_zoom = z;
        env->usr->gdata.data.gsc = z;
      }
    }
    return;
  }

  if (cmd == RP_IRP_CHECK) {
    S.irp_check_pending = false;
    S.irp_avail = ok;
    snprintf(S.irp_mins, sizeof S.irp_mins, "%s", ok ? text : "");
    return;
  }

  if (cmd == RP_IRP_START) {
    irp_mode mode = S.irp_wait_mode;
    S.irp_wait_mode = IRP_MODE_NONE;
    if (mode == IRP_MODE_NONE) return;
    if (!ok) {
      set_toast(text[0] ? text : "Not now");
      return;
    }
    char sid[96] = "", snick[64] = "";
    char* tab = strchr(text, '\t');
    if (tab) {
      *tab = 0;
      snprintf(sid, sizeof sid, "%s", text);
      snprintf(snick, sizeof snick, "%s", tab + 1);
    } else {
      snprintf(sid, sizeof sid, "%s", text);
    }
    char orig[96];
    game_origin(env, orig, sizeof orig);
    if (mode == IRP_MODE_WATCH) {
      start_ingame_file(env, sid, orig, snick);
    } else {
      const char* nick = snick[0] ? snick : env->usr->usrs.nickname;
      char esid[192], enick[160], url[512];
      url_encode(sid, esid, sizeof esid);
      url_encode(nick, enick, sizeof enick);
      int vh = env->ctx ? env->ctx->size[1] : 720;
      snprintf(url, sizeof url,
               "%s/live/view?replay=%s&last=5000&dl=%s&fps=30&res=480&post=1&save=1&vh=%d%s%s%s%s",
               orig, esid, mode == IRP_MODE_CLIP_MP4 ? "mp4" : "gif", vh,
               enick[0] ? "&name=" : "", enick,
               enick[0] ? "&player=" : "", enick);
      set_toast(mode == IRP_MODE_CLIP_MP4 ? "Opening 5s MP4 clip..."
                                          : "Opening 5s GIF clip...");
      open_web_url(url);
    }
    return;
  }

  if (cmd == RP_ENTER && S.state == RP_WAIT_ENTER) {
    if (ok) {
      send_play_file(env);
    } else if (S.started_ingame) {
      end_replay(env, "");
      set_toast(text[0] ? text : "Replays are not available on this server.");
    } else {
      S.return_to_events = true;
      end_replay(env, text[0] ? text : "Replays are not available on this server.");
      drop_connection(env);
    }
    return;
  }

  if (cmd == RP_PLAY_FILE && !ok && S.state != RP_IDLE) {
    if (S.started_ingame) {
      end_replay(env, "");
      set_toast(text[0] ? text : "Could not start this replay.");
    } else {
      S.return_to_events = true;
      end_replay(env, text[0] ? text : "Could not start this replay.");
      drop_connection(env);
    }
  }
}

void ntl_replay_init(tenv* env) {
  (void)env;
  memset(&S, 0, sizeof S);
  S.clock_s = -1;
  mg_mgr_init(&S.mgr);
  set_status("Replays not loaded yet.");
  set_comm_status("Community clips not loaded yet.");
  S.ready = true;
}

void ntl_replay_destroy(tenv* env) {
  (void)env;
  if (!S.ready) return;
  mg_mgr_free(&S.mgr);
  S.ready = false;
}

void ntl_replay_update(tenv* env) {
  if (!S.ready) return;
  mg_mgr_poll(&S.mgr, 0);
  double now = mg_millis() / 1000.0;

  if (S.http && S.http_started > 0 &&
      now - S.http_started > NTL_REPLAY_HTTP_TIMEOUT) {
    S.http->is_closing = 1;
    S.http = NULL;
    S.http_started = 0;
    if (!S.loaded) set_status("Replay list timed out.");
  }

  for (int i = 0; i < OURS_COUNT; ++i) {
    if (S.comm_http[i] && S.comm_started[i] > 0 &&
        now - S.comm_started[i] > NTL_REPLAY_HTTP_TIMEOUT) {
      S.comm_http[i]->is_closing = 1;
      comm_finish_slot(i);
    }
  }

  if (S.irp_check_pending && now - S.irp_check_sent_at > NTL_REPLAY_ENTER_TIMEOUT) {
    S.irp_check_pending = false;
    S.irp_avail = false;
  }
  if (S.irp_wait_mode != IRP_MODE_NONE &&
      now - S.irp_start_sent_at > NTL_REPLAY_IRP_TIMEOUT) {
    S.irp_wait_mode = IRP_MODE_NONE;
    set_toast("Instant replay timed out");
  }

  if (!env || !env->usr) return;
  game_data* g = &env->usr->gdata;
  user_settings* us = &env->usr->usrs;

  if (g->conn != CONNECTED || g->closed || !g->connection) {
    S.hello_conn = NULL;
    S.panel_open = false;
    S.irp_check_pending = false;
    S.irp_wait_mode = IRP_MODE_NONE;
  } else if (S.state == RP_IDLE && ntl_replay_is_ours_server(us->server_address)) {
    if (S.hello_conn != g->connection && g->data.snake_id >= 0) {
      S.hello_conn = g->connection;
      send_hello(env);
    }
    if (now - S.zoom_poll_at >= 0.025) {
      S.zoom_poll_at = now;
      float gsc = g->data.gsc;
      if (gsc > 0.05f) {
        int z = (int)lroundf(gsc * 1000.0f);
        int dz = z - S.zoom_last_sent;
        if (dz < 0) dz = -dz;
        if (dz * 200 > S.zoom_last_sent || now - S.zoom_sent_at > 2.0) {
          send_zoom_level(env, z);
          S.zoom_last_sent = z;
          S.zoom_sent_at = now;
        }
      }
    }
  }

  if (S.state == RP_IDLE) return;

  switch (S.state) {
    case RP_WAIT_CONNECT:
      if (g->conn == CONNECTING) S.seen_connecting = true;
      if (g->conn == CONNECTED && !g->closed && g->connection) {
        send_enter(env);
      } else if (g->conn == DISCONNECTED && S.seen_connecting) {
        S.return_to_events = true;
        end_replay(env, "Could not connect to the replay server.");
      }
      break;
    case RP_WAIT_ENTER:
      if (g->conn != CONNECTED) {
        if (!S.started_ingame) S.return_to_events = true;
        end_replay(env, "Disconnected from the server.");
      } else if (now - S.enter_sent_at > NTL_REPLAY_ENTER_TIMEOUT) {
        if (S.started_ingame) {
          end_replay(env, "");
          set_toast("This server has no replays yet.");
        } else {
          S.return_to_events = true;
          end_replay(env, "This server has no replays yet.");
          drop_connection(env);
        }
      }
      break;
    case RP_PLAYING:
      if (g->conn != CONNECTED) {
        if (!S.started_ingame) S.return_to_events = true;
        end_replay(env, "Disconnected from the server.");
      }
      break;
    default:
      break;
  }
}

static void fmt_time(uint32_t raw, uint32_t dur, char* out, size_t cap) {
  uint32_t secs = dur < 20000 ? raw : raw / 1000;
  snprintf(out, cap, "%u:%02u", secs / 60, secs % 60);
}

static void capture_window_rect(void) {
#ifdef ANDROID
  ImVec2 p, sz;
  igGetWindowPos(&p);
  igGetWindowSize(&sz);
  android_ui_capture_rect(p.x, p.y, p.x + sz.x, p.y + sz.y);
#endif
}

static bool str_icontains(const char* hay, const char* needle) {
  if (!needle || !needle[0]) return true;
  if (!hay || !hay[0]) return false;
  size_t nl = strlen(needle);
  for (; *hay; ++hay) {
    size_t i = 0;
    while (i < nl && hay[i] &&
           tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
      ++i;
    if (i == nl) return true;
  }
  return false;
}

static void handle_freecam_drag(tenv* env, float W, float H, float u) {
  if (!env || !env->usr || S.state != RP_PLAYING || S.panel_open) {
    S.drag_active = false;
    return;
  }
  ImGuiIO* io = igGetIO_Nil();
  bool captured = !io || io->WantCaptureMouse;
  bool down = false;
  float cx = W * 0.5f, cy = H * 0.5f;
  float px = cx, py = cy;
#ifdef ANDROID
  if (env->usr->usrs.external_input_mode == 1 && env->wnd->hw_mouse_present) {
    down = !captured && twindow_button_down(env->wnd, GLFW_MOUSE_BUTTON_LEFT);
    px = env->wnd->hw_mouse_x;
    py = env->wnd->hw_mouse_y;
  } else {
    down = !captured && env->wnd->touch.down;
    px = env->wnd->touch.x;
    py = env->wnd->touch.y;
  }
#else
  down = !captured && twindow_button_down(env->wnd, GLFW_MOUSE_BUTTON_LEFT);
  px = env->ms->pos[0];
  py = env->ms->pos[1];
#endif

  if (S.freecam_active) {
    game_data* gd = &env->usr->gdata;
    user_settings* us = &env->usr->usrs;
    bool boosting = false;
    bool steering = false;
#ifdef ANDROID
    bool use_hw_mouse = us->external_input_mode == 1 && env->wnd->hw_mouse_present;
    if (use_hw_mouse) {
      S.freecam_tp_tracking = false;
      gd->touch_ctrl.tp_tracking = false;
      gd->touch_ctrl.tp_visible = false;
      float vx = env->wnd->hw_mouse_x - cx;
      float vy = env->wnd->hw_mouse_y - cy;
      if (vx * vx + vy * vy > 36.0f) {
        S.freecam_ang = atan2f(vy, vx);
        steering = !captured;
      }
      boosting = (!captured && twindow_button_down(env->wnd, GLFW_MOUSE_BUTTON_LEFT)) ||
                 twindow_key_down(env->wnd, GLFW_KEY_SPACE) ||
                 twindow_key_down(env->wnd, GLFW_KEY_UP);
    } else {
      bool touch_down = !captured && env->wnd->touch.down;
      if (us->ctrl_mode_trackpad) {
        if (touch_down) {
          steering = true;
          float gsc = gd->data.gsc > 0.01f ? gd->data.gsc : 0.9f;
          if (env->wnd->touch.just_down || !S.freecam_tp_tracking) {
            float spawn_r = fmaxf(28.0f, 58.0f * gsc);
            S.freecam_tp_tracking = true;
            S.freecam_tp_anchor_x = cx + spawn_r * cosf(S.freecam_ang);
            S.freecam_tp_anchor_y = cy + spawn_r * sinf(S.freecam_ang);
            S.freecam_tp_last_tx = px;
            S.freecam_tp_last_ty = py;
            S.freecam_tp_cursor_x = S.freecam_tp_anchor_x;
            S.freecam_tp_cursor_y = S.freecam_tp_anchor_y;
          } else {
            float nx = S.freecam_tp_anchor_x +
                       (px - S.freecam_tp_last_tx) * us->arrow_sensitivity;
            float ny = S.freecam_tp_anchor_y +
                       (py - S.freecam_tp_last_ty) * us->arrow_sensitivity;
            S.freecam_tp_cursor_x += (nx - S.freecam_tp_cursor_x) * 0.6f;
            S.freecam_tp_cursor_y += (ny - S.freecam_tp_cursor_y) * 0.6f;
            float dx_a = nx - cx, dy_a = ny - cy;
            if (dx_a * dx_a + dy_a * dy_a > 4.0f)
              S.freecam_ang = atan2f(dy_a, dx_a);
          }
          gd->touch_ctrl.tp_tracking = true;
          gd->touch_ctrl.tp_visible = true;
          gd->touch_ctrl.tp_cursor_x = S.freecam_tp_cursor_x;
          gd->touch_ctrl.tp_cursor_y = S.freecam_tp_cursor_y;
          gd->touch_ctrl.tp_cursor_angle_deg =
              atan2f(cy - S.freecam_tp_cursor_y, cx - S.freecam_tp_cursor_x) *
              (180.0f / PI);
        } else {
          S.freecam_tp_tracking = false;
          gd->touch_ctrl.tp_tracking = false;
          gd->touch_ctrl.tp_visible = false;
        }
      } else {
        if (touch_down) {
          steering = true;
          float margin = W * 0.025f;
          float jr, jcx, jcy;
          if (us->joy_pos_custom) {
            jr = H * us->joy_rel_size * 0.47f;
            jcx = W * us->joy_rel_x;
            jcy = H * us->joy_rel_y;
          } else {
            jr = H * 0.082f;
            jcx = us->ctrl_swap_sides ? (W - jr - margin) : (jr + margin);
            jcy = H - jr - margin;
          }
          float jdx = px - jcx, jdy = py - jcy;
          if (jdx * jdx + jdy * jdy > 0.0001f) {
            S.freecam_ang = atan2f(jdy, jdx);
            gd->touch_ctrl.joy_angle = S.freecam_ang;
            gd->touch_ctrl.joy_has_direction = true;
          }
          gd->touch_ctrl.joy_tracking = true;
        } else {
          gd->touch_ctrl.joy_tracking = false;
        }
      }
      boosting = env->wnd->touch.boost_down;
    }
#else
    float vx = px - cx, vy = py - cy;
    if (!captured && vx * vx + vy * vy > 36.0f) {
      S.freecam_ang = atan2f(vy, vx);
      steering = true;
    }
    boosting = (!captured && twindow_button_down(env->wnd, GLFW_MOUSE_BUTTON_LEFT)) ||
               twindow_key_down(env->wnd, GLFW_KEY_SPACE) ||
               twindow_key_down(env->wnd, GLFW_KEY_UP);
#endif
    gd->data.wmd = boosting;
    bool moving = steering || boosting;
    if (moving) {
      float dt = io ? io->DeltaTime : (1.0f / 60.0f);
      if (dt < 0.001f) dt = 0.001f;
      if (dt > 0.1f) dt = 0.1f;
      float vfr = (dt * 1000.0f) / 8.0f;
      float sp = boosting ? 14.0f : 6.2f;
      float csp = fminf(sp * vfr / 4.0f, 42.0f);
      float step_x = cosf(S.freecam_ang) * csp;
      float step_y = sinf(S.freecam_ang) * csp;
      gd->data.view_xx += step_x;
      gd->data.view_yy += step_y;
      S.freecam_acc_x += step_x;
      S.freecam_acc_y += step_y;
      double now = mg_millis() / 1000.0;
      if (now - S.freecam_send_at >= 0.028) {
        int dx = (int)lroundf(S.freecam_acc_x);
        int dy = (int)lroundf(S.freecam_acc_y);
        if (dx < -32000) dx = -32000;
        if (dx > 32000) dx = 32000;
        if (dy < -32000) dy = -32000;
        if (dy > 32000) dy = 32000;
        if (dx != 0 || dy != 0) {
          S.freecam_acc_x -= (float)dx;
          S.freecam_acc_y -= (float)dy;
          S.freecam_send_at = now;
          send_freecam(env, (int16_t)dx, (int16_t)dy);
        }
      }
    }
    (void)u;
    S.drag_active = false;
    return;
  }

  if (down) {
    if (!S.drag_active) {
      S.drag_active = true;
      S.drag_last_x = px;
      S.drag_last_y = py;
    } else {
      float dx_px = px - S.drag_last_x;
      float dy_px = py - S.drag_last_y;
      if (fabsf(dx_px) >= 2.0f || fabsf(dy_px) >= 2.0f) {
        S.drag_last_x = px;
        S.drag_last_y = py;
        float z = env->usr->gdata.data.gsc;
        if (z <= 0.01f) z = 0.9f;
        int dx = (int)lroundf(-dx_px / z);
        int dy = (int)lroundf(-dy_px / z);
        if (dx < -32000) dx = -32000;
        if (dx > 32000) dx = 32000;
        if (dy < -32000) dy = -32000;
        if (dy > 32000) dy = 32000;
        if (dx != 0 || dy != 0) send_freecam(env, (int16_t)dx, (int16_t)dy);
      }
    }
  } else {
    S.drag_active = false;
  }
}

static void draw_ingame_panel(tenv* env, float W, float H, float u) {
  if (!S.panel_open || !env || !env->usr) return;
  const float pw = fminf(W - 24.0f * u, 680.0f * u);
  const float ph = fminf(H - 64.0f * u, 500.0f * u);
  igSetNextWindowPos((ImVec2){W * 0.5f, H * 0.5f}, ImGuiCond_Always,
                     (ImVec2){0.5f, 0.5f});
  igSetNextWindowSize((ImVec2){pw, ph}, ImGuiCond_Always);
  igSetNextWindowBgAlpha(0.90f);
  igPushStyleVar_Float(ImGuiStyleVar_WindowRounding, 12.0f * u);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){14.0f * u, 12.0f * u});
  igPushStyleColor_Vec4(ImGuiCol_WindowBg, (ImVec4){0.04f, 0.06f, 0.09f, 0.92f});
  igPushStyleColor_Vec4(ImGuiCol_Border, (ImVec4){0.30f, 0.55f, 0.90f, 0.45f});

  if (igBegin("##ntlrp_panel", NULL,
              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
    capture_window_rect();

    igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "Event Replays");
    igSameLine(0, 10.0f * u);
    if (igButton("Refresh##rp_p_ref", (ImVec2){82.0f * u, 0})) {
      ntl_replay_refresh();
      ntl_replay_community_refresh();
      send_irp_check(env);
    }
    igSameLine(0, 6.0f * u);
    if (igButton("5s GIF##rp_p_gif", (ImVec2){72.0f * u, 0})) {
      S.panel_open = false;
      send_irp_start(env, IRP_MODE_CLIP_GIF);
    }
    igSameLine(0, 6.0f * u);
    if (igButton("5s MP4##rp_p_mp4", (ImVec2){72.0f * u, 0})) {
      S.panel_open = false;
      send_irp_start(env, IRP_MODE_CLIP_MP4);
    }
    igSameLine(0, 6.0f * u);
    if (igButton("Live View##rp_p_lv", (ImVec2){88.0f * u, 0})) {
      char orig[96], url[128];
      game_origin(env, orig, sizeof orig);
      snprintf(url, sizeof url, "%s/live/view", orig);
      open_web_url(url);
    }
    igSameLine(0, 0);
    ImVec2 av;
    igGetContentRegionAvail(&av);
    float close_w = 64.0f * u;
    if (av.x > close_w + 4.0f * u)
      igSetCursorPosX(igGetCursorPosX() + av.x - close_w);
    if (igButton("Close##rp_p_x", (ImVec2){close_w, 0})) S.panel_open = false;

    igTextDisabled("Plays only for you; you stay on this server as a spectator.");
    igSeparator();

    if (igBeginTabBar("##ntlrp_panel_tabs", 0)) {
      if (igBeginTabItem("Events", NULL, 0)) {
        igBeginChild_Str("##rp_ev_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None,
                         ImGuiWindowFlags_AlwaysVerticalScrollbar);
        if (S.irp_avail) {
          char label[128];
          snprintf(label, sizeof label,
                   "Now  |  This server: last %s min  (clip a kill)",
                   S.irp_mins[0] ? S.irp_mins : "?");
          igPushStyleColor_Vec4(ImGuiCol_Button,
                                (ImVec4){0.14f, 0.56f, 0.34f, 0.92f});
          if (igButton(label, (ImVec2){-1.0f, 36.0f * u})) {
            S.panel_open = false;
            send_irp_start(env, IRP_MODE_WATCH);
          }
          igPopStyleColor(1);
          igSeparator();
        }
        if (S.count <= 0) {
          igTextDisabled("%s", S.status);
        } else {
          for (int i = 0; i < S.count; ++i) {
            igPushID_Int(20000 + i);
            const replay_entry* e = &S.list[i];
            char when[48] = "";
            if (e->t0_ms > 0) {
              time_t sec = (time_t)(e->t0_ms / 1000LL);
              struct tm lt;
#ifdef _WIN32
              localtime_s(&lt, &sec);
#else
              localtime_r(&sec, &lt);
#endif
              strftime(when, sizeof when, "%d %b %H:%M", &lt);
            }
            const node_name* n = node_lookup(e->node);
            const char* nname = n ? n->name : e->node;
            const char* gname =
                (e->game >= 0 && e->game < GAME_NAME_COUNT) ? GAME_NAMES[e->game]
                                                            : "Event";
            igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s", gname);
            igSameLine(0, 8.0f * u);
            igTextDisabled("%s  |  %s  |  %dp", when, nname, e->players);
            if (e->winner[0]) {
              igSameLine(0, 8.0f * u);
              igTextColored((ImVec4){1.0f, 0.84f, 0.42f, 1.0f}, "%s", e->winner);
            }
            igSameLine(0, 8.0f * u);
            if (igButton("Watch##rp_ev_w", (ImVec2){72.0f * u, 0})) {
              start_ingame_file(env, e->file, NTL_REPLAY_ARCHIVE_ORIGIN, "");
            }
            igSeparator();
            igPopID();
          }
        }
        igEndChild();
        igEndTabItem();
      }
      if (igBeginTabItem("Community", NULL, 0)) {
        igBeginChild_Str("##rp_cm_scroll", (ImVec2){0, 0}, ImGuiChildFlags_None,
                         ImGuiWindowFlags_AlwaysVerticalScrollbar);
        if (S.clip_count <= 0) {
          igTextDisabled("%s", S.comm_status);
        } else {
          for (int i = 0; i < S.clip_count; ++i) {
            igPushID_Int(40000 + i);
            const community_clip* c = &S.clips[i];
            const node_name* n = node_lookup(c->node);
            const char* nname = n ? n->name : c->node;
            if (c->title[0])
              igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s", c->title);
            else
              igTextColored((ImVec4){0.94f, 0.97f, 1.0f, 1.0f}, "%s",
                            c->name[0] ? c->name : "someone");
            char meta[128];
            int secs = c->dur_ms > 0 ? (c->dur_ms + 500) / 1000 : 0;
            if (c->has_meta) {
              snprintf(meta, sizeof meta, "%s  |  %s%s%d s  |  %d kill%s",
                       c->name[0] ? c->name : "someone", nname,
                       secs > 0 ? ", " : "", secs, c->kills,
                       c->kills == 1 ? "" : "s");
            } else {
              snprintf(meta, sizeof meta, "%s%s%d s", nname,
                       secs > 0 ? ", " : "", secs);
            }
            igTextDisabled("%s", meta);
            igSameLine(0, 8.0f * u);
            if (igButton("Watch##rp_cm_w", (ImVec2){72.0f * u, 0})) {
              char orig[96];
              snprintf(orig, sizeof orig, "http://%s", c->host);
              start_ingame_file(env, c->id, orig, "");
            }
            igSeparator();
            igPopID();
          }
        }
        igEndChild();
        igEndTabItem();
      }
      igEndTabBar();
    }
  }
  igEnd();
  igPopStyleColor(2);
  igPopStyleVar(2);
}

void ntl_replay_draw(tenv* env) {
  if (!S.ready || !env || !env->ctx || !env->usr) return;
  tcontext* ctx = env->ctx;
  user_settings* us = &env->usr->usrs;
  const float W = (float)ctx->size[0], H = (float)ctx->size[1];
  const float u = fmaxf(0.8f, fminf(1.6f, H / 720.0f));
  const double now = mg_millis() / 1000.0;
  const ImGuiWindowFlags overlay_flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

  if (S.toast[0] && now - S.toast_at < 3.5) {
    igSetNextWindowPos((ImVec2){W * 0.5f, 14.0f * u}, ImGuiCond_Always,
                       (ImVec2){0.5f, 0.0f});
    igSetNextWindowBgAlpha(0.78f);
    igBegin("##rp_toast", NULL,
            (overlay_flags & ~ImGuiWindowFlags_NoBackground) |
                ImGuiWindowFlags_AlwaysAutoResize);
    igTextUnformatted(S.toast, NULL);
    igEnd();
  }

  if (S.panel_open) draw_ingame_panel(env, W, H, u);

  if (S.state == RP_IDLE) {
    if (!S.panel_open && env->usr->gdata.conn == CONNECTED &&
        user_replay_btn_ingame(us) &&
        ntl_replay_is_ours_server(us->server_address)) {
      igSetNextWindowPos((ImVec2){8.0f * u, 8.0f * u}, ImGuiCond_Always,
                         (ImVec2){0.0f, 0.0f});
      igBegin("##rp_open_btn", NULL,
              overlay_flags | ImGuiWindowFlags_AlwaysAutoResize);
      capture_window_rect();
      igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.04f, 0.06f, 0.09f, 0.65f});
      if (igButton("Replays##rp_hud_btn", (ImVec2){86.0f * u, 30.0f * u}))
        ntl_replay_open_ingame_panel(env);
      igPopStyleColor(1);
      igEnd();
    }
    return;
  }

  if (S.state != RP_PLAYING) {
    igSetNextWindowPos((ImVec2){W * 0.5f, H * 0.5f - 60.0f * u},
                       ImGuiCond_Always, (ImVec2){0.5f, 0.5f});
    igBegin("##rp_wait", NULL, overlay_flags | ImGuiWindowFlags_AlwaysAutoResize);
    capture_window_rect();
    igTextColored((ImVec4){0.95f, 0.85f, 0.45f, 1.0f},
                  S.state == RP_WAIT_CONNECT ? "Joining the replay server..."
                                             : "Starting the replay...");
    if (igButton("Cancel##rp_cancel", (ImVec2){140.0f * u, 38.0f * u}))
      ntl_replay_leave(env);
    igEnd();
    return;
  }

  handle_freecam_drag(env, W, H, u);

  {
    int shown = 0;
    for (int i = 0; i < S.feed_count; ++i)
      if (now - S.feed[i].at < NTL_REPLAY_FEED_SECONDS) ++shown;
    if (shown) {
      igSetNextWindowPos((ImVec2){10.0f * u, 10.0f * u}, ImGuiCond_Always,
                         (ImVec2){0, 0});
      igBegin("##rp_feed", NULL, overlay_flags | ImGuiWindowFlags_AlwaysAutoResize);
      for (int i = 0; i < S.feed_count; ++i) {
        if (now - S.feed[i].at >= NTL_REPLAY_FEED_SECONDS) continue;
        if (S.feed[i].killer[0])
          igTextColored((ImVec4){1, 0.9f, 0.6f, 1}, "%s  >  %s",
                        S.feed[i].killer, S.feed[i].victim);
        else
          igTextColored((ImVec4){1, 0.9f, 0.6f, 1}, "%s", S.feed[i].victim);
      }
      igEnd();
    }
  }

  if (S.controls_collapsed) {
    igSetNextWindowPos((ImVec2){W * 0.5f, H - 10.0f * u}, ImGuiCond_Always,
                       (ImVec2){0.5f, 1.0f});
    igBegin("##rp_mini", NULL, overlay_flags | ImGuiWindowFlags_AlwaysAutoResize);
    capture_window_rect();
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.05f, 0.08f, 0.12f, 0.72f});
    if (igButton("Replay Controls##rp_show", (ImVec2){144.0f * u, 34.0f * u}))
      S.controls_collapsed = false;
    igSameLine(0, 6.0f * u);
    if (igButton(S.started_ingame ? "Back##rp_m_ex" : "Exit##rp_m_ex",
                 (ImVec2){68.0f * u, 34.0f * u}))
      ntl_replay_leave(env);
    igPopStyleColor(1);
    igEnd();
    return;
  }

  const float bar_w = fminf(W - 20.0f * u, 820.0f * u);
  igSetNextWindowPos((ImVec2){W * 0.5f, H - 10.0f * u}, ImGuiCond_Always,
                     (ImVec2){0.5f, 1.0f});
  igSetNextWindowSize((ImVec2){bar_w, 0}, ImGuiCond_Always);
  igSetNextWindowBgAlpha(0.80f);
  igPushStyleVar_Float(ImGuiStyleVar_WindowRounding, 14.0f * u);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){12.0f * u, 10.0f * u});
  igBegin("##rp_bar", NULL, overlay_flags & ~ImGuiWindowFlags_NoBackground);
  capture_window_rect();
  const float bh = 36.0f * u;

  if (igButton(S.playing ? "Pause##rp" : "Play##rp", (ImVec2){72.0f * u, bh})) {
    S.playing = !S.playing;
    send_pause(env, S.playing);
  }
  igSameLine(0, 6.0f * u);
  char sp[16];
  snprintf(sp, sizeof sp, "x%d##rp_speed", SPEEDS[S.speed_idx]);
  if (igButton(sp, (ImVec2){54.0f * u, bh})) {
    S.speed_idx = (S.speed_idx + 1) % SPEED_COUNT;
    send_speed(env, SPEEDS[S.speed_idx]);
  }
  igSameLine(0, 6.0f * u);
  {
    ImVec2 avail;
    float exit_w = 68.0f * u;
    float hide_w = 56.0f * u;
    char cur[16], tot[16], tl[40];
    fmt_time(S.seeking ? (uint32_t)S.seek_val : S.t, S.dur, cur, sizeof cur);
    fmt_time(S.dur, S.dur, tot, sizeof tot);
    snprintf(tl, sizeof tl, "%s / %s", cur, tot);
    igAlignTextToFramePadding();
    igTextUnformatted(tl, NULL);
    igSameLine(0, 8.0f * u);
    igGetContentRegionAvail(&avail);
    float slider_w = avail.x - exit_w - hide_w - 14.0f * u;
    if (slider_w < 60.0f * u) slider_w = 60.0f * u;
    igSetNextItemWidth(slider_w);
    int val = S.seeking ? S.seek_val : (int)(S.t > 0x7FFFFFFF ? 0x7FFFFFFF : S.t);
    int maxv = S.dur > 0x7FFFFFFF ? 0x7FFFFFFF : (int)S.dur;
    if (maxv < 1) maxv = 1;
    if (igSliderInt("##rp_seek", &val, 0, maxv, "", ImGuiSliderFlags_None)) {
      S.seeking = true;
      S.seek_val = val;
    }
    if (igIsItemDeactivatedAfterEdit()) {
      send_seek(env, (uint32_t)S.seek_val);
      S.seeking = false;
    }
    igSameLine(0, 6.0f * u);
    if (igButton("Hide##rp_hide", (ImVec2){hide_w, bh}))
      S.controls_collapsed = true;
    igSameLine(0, 6.0f * u);
    if (igButton(S.started_ingame ? "Back##rp_exit" : "Exit##rp_exit",
                 (ImVec2){exit_w, bh}))
      ntl_replay_leave(env);
  }

  float focus_w = fmaxf(130.0f * u, bar_w * 0.34f);
  ImVec2 focus_pos;
  igGetCursorScreenPos(&focus_pos);
  igSetNextItemWidth(focus_w);
  igInputTextWithHint("##rp_focus", "Follow player", S.focus_name,
                      sizeof S.focus_name, 0, NULL, NULL);
  if (igIsItemActivated() || igIsItemClicked(0) || igIsItemActive())
    S.focus_suggest_open = true;
  igSameLine(0, 6.0f * u);
  if (igButton("Follow##rp_follow", (ImVec2){64.0f * u, 0})) {
    S.focus_suggest_open = false;
    send_focus(env, S.focus_name);
  }
  igSameLine(0, 6.0f * u);
  if (S.freecam_active)
    igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.58f, 0.36f, 0.95f});
  if (igButton("Free##rp_free", (ImVec2){54.0f * u, 0})) {
    S.focus_name[0] = 0;
    S.focus_suggest_open = false;
    S.freecam_active = true;
    S.freecam_acc_x = 0.0f;
    S.freecam_acc_y = 0.0f;
    send_freecam(env, 0, 0);
  }
  if (S.freecam_active) igPopStyleColor(1);
  igSameLine(0, 6.0f * u);
  if (igButton("Replays##rp_list", (ImVec2){72.0f * u, 0}))
    ntl_replay_open_ingame_panel(env);
  if (S.is_instant) {
    igSameLine(0, 6.0f * u);
    if (igButton("Refresh##rp_irp_ref", (ImVec2){72.0f * u, 0}))
      send_irp_start(env, IRP_MODE_WATCH);
  }
  igSameLine(0, 6.0f * u);
  if (igButton("Web UI##rp_web", (ImVec2){68.0f * u, 0})) {
    char efile[192], enick[160], url[512];
    url_encode(S.file, efile, sizeof efile);
    const char* nick = S.play_nick[0] ? S.play_nick : us->nickname;
    url_encode(nick, enick, sizeof enick);
    snprintf(url, sizeof url, "%s/live/view?replay=%s&ntl=1&ui=1%s%s",
             S.origin[0] ? S.origin : NTL_REPLAY_ARCHIVE_ORIGIN, efile,
             enick[0] ? "&player=" : "", enick);
    open_web_url(url);
  }

  if (igButton("Mark A##rp_ca", (ImVec2){64.0f * u, 0})) {
    S.clip_a = S.t;
    S.has_clip_a = true;
    set_toast("Clip start marked");
  }
  igSameLine(0, 5.0f * u);
  if (igButton("Mark B##rp_cb", (ImVec2){64.0f * u, 0})) {
    S.clip_b = S.t;
    S.has_clip_b = true;
    set_toast("Clip end marked");
  }
  igSameLine(0, 5.0f * u);
  bool can_clip = S.has_clip_a && S.has_clip_b && S.clip_b > S.clip_a;
  igBeginDisabled(!can_clip);
  if (igButton("Loop Clip##rp_cl", (ImVec2){82.0f * u, 0}))
    send_clip(env, S.clip_a, S.clip_b);
  igEndDisabled();

  igSameLine(0, 10.0f * u);
  bool zf = user_replay_zoom_follow(us);
  if (igCheckbox("Zoom Follow##rp_zf", &zf)) {
    user_set_replay_zoom_follow(us, zf);
    if (zf) S.zoom_manual_override = false;
    save_user_settings(us);
  }
  igSameLine(0, 8.0f * u);
  bool hi = user_replay_hide_info(us);
  if (igCheckbox("Hide HUD##rp_hi", &hi)) {
    user_set_replay_hide_info(us, hi);
    save_user_settings(us);
  }
  igSameLine(0, 8.0f * u);
  bool hc = user_replay_hide_chat(us);
  if (igCheckbox("Hide Chat##rp_hc", &hc)) {
    user_set_replay_hide_chat(us, hc);
    save_user_settings(us);
  }

  if (S.loading) {
    igTextColored((ImVec4){1, 0.85f, 0.4f, 1}, "Loading...");
  } else if (S.clock_s >= 0) {
    igTextDisabled("Round clock %d:%02d", S.clock_s / 60, S.clock_s % 60);
  }
  igEnd();
  igPopStyleVar(2);

  if (S.focus_suggest_open && !S.panel_open && env->usr) {
    char names[96][32];
    int ncount = 0;
    game_data* g = &env->usr->gdata;
    int slen = tdarray_length(g->data.snakes);
    for (int i = 0; i < slen && ncount < 96; ++i) {
      const char* nk = g->data.snakes[i].nk;
      if (!nk || !nk[0] || !str_icontains(nk, S.focus_name)) continue;
      bool dup = false;
      for (int j = 0; j < ncount; ++j)
        if (!strcmp(names[j], nk)) { dup = true; break; }
      if (!dup) snprintf(names[ncount++], 32, "%s", nk);
    }
    if (g->data.gotlb) {
      for (int i = 0; i < NUM_LEADERBOARD_ENTRIES && ncount < 96; ++i) {
        const char* nk = g->data.lb.entries[i].nickname;
        if (!nk || !nk[0] || !str_icontains(nk, S.focus_name)) continue;
        bool dup = false;
        for (int j = 0; j < ncount; ++j)
          if (!strcmp(names[j], nk)) { dup = true; break; }
        if (!dup) snprintf(names[ncount++], 32, "%s", nk);
      }
    }
    float sw_pop = fmaxf(focus_w, 220.0f * u);
    float sh_pop = fminf(240.0f * u, 42.0f * u + (float)(ncount > 0 ? ncount : 1) * 30.0f * u);
    igSetNextWindowPos((ImVec2){focus_pos.x, focus_pos.y - 8.0f * u},
                       ImGuiCond_Always, (ImVec2){0.0f, 1.0f});
    igSetNextWindowSize((ImVec2){sw_pop, sh_pop}, ImGuiCond_Always);
    igSetNextWindowBgAlpha(0.92f);
    igPushStyleVar_Float(ImGuiStyleVar_WindowRounding, 10.0f * u);
    if (igBegin("##rp_suggest", NULL,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoFocusOnAppearing)) {
      capture_window_rect();
      igTextDisabled("Players (%d)", ncount);
      igSameLine(0, 8.0f * u);
      if (igButton("Close##rp_sg_x", (ImVec2){54.0f * u, 0}))
        S.focus_suggest_open = false;
      igSeparator();
      if (ncount == 0) {
        igTextDisabled("No matching players");
      } else {
        for (int i = 0; i < ncount; ++i) {
          igPushID_Int(88000 + i);
          if (igButton(names[i], (ImVec2){-1.0f, 26.0f * u})) {
            snprintf(S.focus_name, sizeof S.focus_name, "%s", names[i]);
            S.focus_suggest_open = false;
            send_focus(env, S.focus_name);
          }
          igPopID();
        }
      }
    }
    igEnd();
    igPopStyleVar(1);
  }
}
