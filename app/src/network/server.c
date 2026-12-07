#include "server.h"

#include "../user.h"
#include "../game/ntl_team.h"
#include "../game/battledome.h"
#include "../game/oef.h"
#include "../game/vlither_tags.h"
#ifdef ANDROID
#include "../android_path.h"
#endif
#include "callback.h"
#include "net_log.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <arpa/inet.h>

#ifdef ANDROID
#include <android/log.h>
#define DLOG(fmt,...) do{char _b[256];snprintf(_b,sizeof(_b),fmt,##__VA_ARGS__);    __android_log_print(ANDROID_LOG_ERROR,"vlither","%s",_b);}while(0)
#else
#define DLOG(fmt,...) do{}while(0)
#endif

static void normalize_server_authority(const char *input, char *out,
                                       size_t out_size) {
  if (!input || !out || out_size == 0) return;
  out[0] = 0;
  if (input[0] == '[' || !strchr(input, ':') ||
      strchr(input, ':') == strrchr(input, ':')) {
    snprintf(out, out_size, "%s", input);
    return;
  }
  const char *last_colon = strrchr(input, ':');
  if (last_colon && last_colon[1])
    snprintf(out, out_size, "[%.*s]:%s", (int)(last_colon - input), input,
             last_colon + 1);
}

void server_init(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;
  mg_log_set(MG_LL_NONE);
  mg_mgr_init(&gdata->network_manager);
}

static bool addr_is_local(const char* a) {
  return strncmp(a, "127.", 4) == 0 || strncmp(a, "[::1]", 5) == 0 ||
         strncmp(a, "localhost", 9) == 0 || strncmp(a, "192.168.", 8) == 0 ||
         strncmp(a, "10.", 3) == 0;
}

static void server_connect_ex(tenv* env, bool want_tls, int attempt) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;

  if (gdata->curr_screen == PLAYING)
    gdata->server_list.ping_stop = 1;

  if (gdata->connection) {
    gdata->connection->is_closing = true;
    gdata->connection = NULL;
  }

  gdata->closed = false;
  gdata->ws_opened = false;
  gdata->conn_attempt = attempt;
  gdata->connect_started_at = glfwGetTime();
  if (!gdata->restart_req) {
    gdata->suppress_reconnect = false;
    gdata->reconnect_attempts = 0;
  }

  char url[256] = {};

  bool is_local = addr_is_local(usrs->server_address);
  bool tls = want_tls && !is_local;
  gdata->conn_tls = tls;
  char authority[MAX_SERVER_IP_LEN + 8] = {};
  normalize_server_authority(usrs->server_address, authority,
                             sizeof authority);
  snprintf(url, sizeof url, "%s://%s/slither", tls ? "wss" : "ws", authority);
  DLOG("conn: connecting %s (try %d)", url, attempt);
  net_log_join("connecting url=%s addr=%s try=%d tls=%d local=%d",
               url, usrs->server_address, attempt, (int)tls, (int)is_local);

  gdata->connection =
    mg_ws_connect(&gdata->network_manager, url, server_callback, env,
                  "Origin: https://slither.com\r\n");
  if (!gdata->connection) {
    net_log_join("mg_ws_connect FAILED url=%s", url);
    gdata->closed = true;
    return;
  }
#ifdef ANDROID

  mg_mgr_poll(&gdata->network_manager, 5);
  mg_mgr_poll(&gdata->network_manager, 5);
#endif
}

void server_connect(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
  bool tls = gdata->tls_pref_addr[0] &&
             strcmp(gdata->tls_pref_addr, usr->usrs.server_address) == 0;
  server_connect_ex(env, tls, 0);
}

bool server_connect_fallback(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
  if (gdata->preview_active || gdata->ws_opened || gdata->conn_attempt != 0 ||
      gdata->suppress_reconnect || addr_is_local(usr->usrs.server_address))
    return false;
  DLOG("conn: closed before WebSocket opened, retrying with %s",
       gdata->conn_tls ? "plain ws" : "TLS");
  server_connect_ex(env, !gdata->conn_tls, 1);
  return true;
}

void server_poll(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;
#ifdef ANDROID
  uint64_t previous_rx = gdata->network_rx_bytes;
  for (int i = 0; i < 4; ++i) {
    ping_note_poll(gdata);
    mg_mgr_poll(&gdata->network_manager, 0);
    if (gdata->closed || !gdata->connection) break;
    uint64_t current_rx = gdata->network_rx_bytes;
    if (current_rx == previous_rx) break;
    previous_rx = current_rx;
  }
#else
  ping_note_poll(gdata);
  mg_mgr_poll(&gdata->network_manager, 0);
#endif
}

void server_destroy(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* gdata = &usr->gdata;

  mg_mgr_free(&gdata->network_manager);
}

#define SL_URL_HTTP  "http://slither.io/i80124.txt"
#define SL_URL_HTTPS "https://slither.io/i80124.txt"

static const char* CUSTOM_SERVER_IPS[CUSTOM_SERVER_COUNT] = {
  "206.206.76.190:444",
  "139.84.170.60:444",
  "51.91.19.175:444",
  "206.221.176.241:444",
  "81.169.165.225:444",
  "81.169.165.225:446",
  "81.169.165.225:447",
  "149.28.247.102:444",
  "216.128.169.33:444",
  "45.76.102.107:444",
};
const char* CUSTOM_SERVER_NAMES[CUSTOM_SERVER_COUNT] = {
  "Singapore Battledome",
  "India Battledome",
  "EU Battledome",
  "USA Battledome",
  "Europe Battledome",
  "Europe Knockout Only",
  "Europe Paintball Only",
  "North America Battledome",
  "Brazil Battledome",
  "Japan Battledome",
};

#define BD_ID_SERVER_COUNT 10
static const char* BD_ID_SERVER_IPS[BD_ID_SERVER_COUNT] = {
  "81.169.165.225:444",
  "81.169.165.225:446",
  "45.77.5.207:444",
  "45.77.5.207:443",
  "139.84.170.60:444",
  "139.84.170.60:443",
  "45.76.102.107:444",
  "45.76.102.107:443",
  "216.128.169.33:444",
  "216.128.169.33:443",
};

int server_bd_id_builtin_count(void) { return BD_ID_SERVER_COUNT; }
const char* server_bd_id_builtin_get(int index) {
  return (index >= 0 && index < BD_ID_SERVER_COUNT) ? BD_ID_SERVER_IPS[index]
                                                    : "";
}

bool server_is_bd_id_target(const char* server_address) {
  if (!server_address) return false;
  for (int i = 0; i < BD_ID_SERVER_COUNT; i++) {
    if (strcmp(server_address, BD_ID_SERVER_IPS[i]) == 0) return true;
  }
  return false;
}

bool server_is_custom_server(tenv* env, const char* address) {
  if (!address || !address[0]) return false;
  for (int i = 0; i < CUSTOM_SERVER_COUNT; i++)
    if (strcmp(CUSTOM_SERVER_IPS[i], address) == 0) return true;
  if (env && env->usr) {
    game_data* gdata = &env->usr->gdata;
    for (int i = 0; i < gdata->server_list.custom_count; i++)
      if (strcmp(gdata->server_list.ips[i], address) == 0) return true;
  }
  return server_is_bd_id_target(address);
}

static bool g_bd_id_force = false;

bool server_bd_id_should_send(const char* server_address) {
  return g_bd_id_force || server_is_bd_id_target(server_address) ||
         bd_user_server_match(server_address);
}

bool server_bd_id_handle_command(tenv* env, const char* input) {
  if (!input) return false;
  while (isspace((unsigned char)*input)) ++input;

  if (!strncmp(input, "!idlist", 7) &&
      (!input[7] || isspace((unsigned char)input[7]))) {
    char msg[300];
    snprintf(msg, sizeof msg, "Player-ID servers (%s):", g_bd_id_force
             ? "idforce is ON, sending to all" : "sending to these only");
    ntl_team_system_message(msg);
    for (int i = 0; i < BD_ID_SERVER_COUNT; i++)
      ntl_team_system_message(BD_ID_SERVER_IPS[i]);
    for (int i = 0; i < bd_user_server_count(); i++)
      ntl_team_system_message(bd_user_server_get(i));
    return true;
  }

  if (!strncmp(input, "!idforce", 8) &&
      (!input[8] || isspace((unsigned char)input[8]))) {
    g_bd_id_force = !g_bd_id_force;
    ntl_team_system_message(
        g_bd_id_force
            ? "Player-ID packet: forced on for every server (dev mode, not saved)."
            : "Player-ID packet: back to using the server list only.");
    return true;
  }

  if (!strncmp(input, "!id", 3) &&
      (!input[3] || isspace((unsigned char)input[3]))) {
    if (!env || !env->usr) return true;
    ensure_bd_client_id(&env->usr->usrs);
    char msg[64];
    snprintf(msg, sizeof msg, "Your player ID: %s",
             env->usr->usrs.bd_client_id);
    ntl_team_system_message(msg);
    return true;
  }

  return false;
}

#define CUSTOM_SERVERS_CACHE_FILE "custom_servers.txt"

static FILE* custom_cache_open(const char* mode) {
#ifdef ANDROID
  char path[512];
  android_build_path(path, sizeof(path), CUSTOM_SERVERS_CACHE_FILE);
  return fopen(path, mode);
#else
  return fopen(CUSTOM_SERVERS_CACHE_FILE, mode);
#endif
}

static bool custom_ip_valid(const char* ip) {
  size_t n = ip ? strlen(ip) : 0;
  if (n < 3 || n > MAX_SERVER_IP_LEN || !strchr(ip, ':')) return false;
  for (size_t i = 0; i < n; i++)
    if (!isdigit((unsigned char)ip[i]) && ip[i] != '.' && ip[i] != ':')
      return false;
  return true;
}

static bool custom_add(game_data* gdata, const char* name, const char* ip) {
  int i = gdata->server_list.count;
  if (i >= MAX_CUSTOM_SERVERS || !custom_ip_valid(ip) || !name || !name[0])
    return false;
  snprintf(gdata->server_list.ips[i], MAX_SERVER_IP_LEN + 1, "%s", ip);
  snprintf(gdata->server_list.names[i], MAX_CUSTOM_NAME_LEN + 1, "%s", name);
  gdata->server_list.families[i] = 4;
  gdata->server_list.sids[i] = 0;
  gdata->server_list.count++;
  gdata->server_list.custom_count = gdata->server_list.count;
  return true;
}

static void custom_cache_save(game_data* gdata) {
  FILE* f = custom_cache_open("wb");
  if (!f) return;
  for (int i = 0; i < gdata->server_list.custom_count; i++)
    fprintf(f, "%s\t%s\n", gdata->server_list.ips[i],
            gdata->server_list.names[i]);
  fclose(f);
}

static bool custom_cache_load(game_data* gdata) {
  FILE* f = custom_cache_open("rb");
  if (!f) return false;
  char line[200];
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    char* tab = strchr(line, '\t');
    if (!tab) continue;
    *tab = 0;
    custom_add(gdata, tab + 1, line);
  }
  fclose(f);
  return gdata->server_list.count > 0;
}

static void server_list_seed_custom(game_data* gdata) {
  gdata->server_list.count = 0;
  gdata->server_list.custom_count = 0;
  if (custom_cache_load(gdata)) return;
  gdata->server_list.count = 0;
  for (int i = 0; i < CUSTOM_SERVER_COUNT; i++)
    custom_add(gdata, CUSTOM_SERVER_NAMES[i], CUSTOM_SERVER_IPS[i]);
}

static void server_list_parse(const char* data, int len,
                               char ips[][MAX_SERVER_IP_LEN + 1],
                               uint8_t families[], uint16_t sids[], int* count) {

  enum { MAX_HB = MAX_SERVER_LIST * 28 + 28 };
  static int hb[MAX_SERVER_LIST * 28 + 28];
  int hb_len = 0;
  int cb = 0, eb = 0, gb = 0;

  for (int i = 1; i < len && hb_len < MAX_HB; i++) {
    int ch = (unsigned char)data[i];
    int bb = (((ch - 97 - eb) % 26) + 26) % 26;
    cb = cb * 16 + bb;
    eb = (eb + 7) % 26;
    if (gb == 1) {
      hb[hb_len++] = cb;
      gb = 0;
      cb = 0;
    } else {
      gb++;
    }
  }

  if (hb_len > 0 && hb_len % 28 == 0) {

    for (int i = 0; i + 27 < hb_len && *count < MAX_SERVER_LIST; i += 28) {
      if (hb[i] <= 120) {
        int port = (hb[i + 21] << 8) | hb[i + 22];
        snprintf(ips[*count], MAX_SERVER_IP_LEN + 1,
                 "%d.%d.%d.%d:%d",
                 hb[i+1], hb[i+2], hb[i+3], hb[i+4], port);
        families[*count] = 4;
        sids[*count] = (uint16_t)((hb[i + 26] << 8) | hb[i + 27]);
        (*count)++;
      }
    }
  } else if (hb_len > 0 && hb_len % 11 == 0) {

    for (int i = 0; i + 10 < hb_len && *count < MAX_SERVER_LIST; i += 11) {
      int port = (hb[i + 5] << 8) | hb[i + 6];
      snprintf(ips[*count], MAX_SERVER_IP_LEN + 1,
               "%d.%d.%d.%d:%d",
               hb[i+0], hb[i+1], hb[i+2], hb[i+3], port);
      families[*count] = 4;
      sids[*count] = 0;
      (*count)++;
    }
  }
}

static void sl_do_https(game_data* gdata);

static void sl_http_cb(struct mg_connection* c, int ev, void* ev_data) {
  game_data* gdata = (game_data*)c->fn_data;

  if (ev == MG_EV_CONNECT) {
    if (gdata->server_list.retry_https) {
      struct mg_tls_opts tls = {.skip_verification = 1};
      mg_tls_init(c, &tls);
    }
    mg_printf(c,
              "GET /i80124.txt HTTP/1.0\r\n"
              "Host: slither.io\r\n"
              "User-Agent: Mozilla/5.0\r\n"
              "Connection: close\r\n\r\n");
  } else if (ev == MG_EV_HTTP_MSG) {
    struct mg_http_message* hm = (struct mg_http_message*)ev_data;
    int status = mg_http_status(hm);
    if (status == 200 && hm->body.len > 0) {
      server_list_parse(hm->body.buf, (int)hm->body.len,
                        gdata->server_list.ips, gdata->server_list.families,
                        gdata->server_list.sids,
                        &gdata->server_list.count);
      gdata->server_list.fetching   = false;
      gdata->server_list.fetched    = true;
      gdata->server_list.fetch_error = false;
    } else if ((status >= 301 && status <= 308) &&
               !gdata->server_list.retry_https) {

      gdata->server_list.retry_https = true;
      sl_do_https(gdata);
    } else if (!gdata->server_list.retry_https) {

      gdata->server_list.retry_https = true;
      sl_do_https(gdata);
    } else {
      gdata->server_list.fetching    = false;
      gdata->server_list.fetch_error = true;
    }
    c->is_draining = 1;
  } else if (ev == MG_EV_ERROR) {
    if (!gdata->server_list.retry_https) {

      gdata->server_list.retry_https = true;
      sl_do_https(gdata);
    } else {
      gdata->server_list.fetching    = false;
      gdata->server_list.fetch_error = true;
    }
  } else if (ev == MG_EV_CLOSE) {
    if (gdata->server_list.fetching && !gdata->server_list.retry_https) {
      gdata->server_list.fetching    = false;
      gdata->server_list.fetch_error = true;
    }
  }
}

static void sl_do_https(game_data* gdata) {
  mg_http_connect(&gdata->server_list.mgr, SL_URL_HTTPS, sl_http_cb, gdata);
}

#define CUSTOM_FETCH_TIMEOUT_MS 4000

static void server_list_start_official(game_data* gdata) {
  mg_http_connect(&gdata->server_list.mgr, SL_URL_HTTP, sl_http_cb, gdata);
}

static void custom_stage_finish(game_data* gdata) {
  if (!gdata->server_list.custom_stage) return;
  gdata->server_list.custom_stage = false;
  gdata->server_list.custom_conn = NULL;
  server_list_start_official(gdata);
}

static void custom_apply_json(game_data* gdata, struct mg_str json) {
  char names[MAX_CUSTOM_SERVERS][MAX_CUSTOM_NAME_LEN + 1];
  char ips[MAX_CUSTOM_SERVERS][MAX_SERVER_IP_LEN + 1];
  int n = 0;
  for (; n < MAX_CUSTOM_SERVERS; n++) {
    char path[48];
    snprintf(path, sizeof path, "$.servers[%d].ip", n);
    char* ip = mg_json_get_str(json, path);
    if (!ip) break;
    snprintf(path, sizeof path, "$.servers[%d].name", n);
    char* name = mg_json_get_str(json, path);
    bool ok = name && name[0] && custom_ip_valid(ip);
    if (ok) {
      snprintf(ips[n], sizeof ips[n], "%s", ip);
      snprintf(names[n], sizeof names[n], "%s", name);
    }
    mg_free(ip);
    if (name) mg_free(name);
    if (!ok) return;
  }
  if (n == 0) return;
  gdata->server_list.count = 0;
  gdata->server_list.custom_count = 0;
  for (int i = 0; i < n; i++) custom_add(gdata, names[i], ips[i]);
  custom_cache_save(gdata);
}

static void custom_http_cb(struct mg_connection* c, int ev, void* ev_data) {
  game_data* gdata = (game_data*)c->fn_data;
  if (!gdata) return;
  if (ev == MG_EV_CONNECT) {
    const char* base = vlither_backend_base_url();
    char url[256];
    snprintf(url, sizeof url, "%s/api/v1/servers", base);
    if (c->is_tls) {
      struct mg_tls_opts tls = {.name = mg_url_host(url),
                                .skip_verification = 1};
      mg_tls_init(c, &tls);
    }
    struct mg_str host = mg_url_host(url);
    mg_printf(c,
              "GET /api/v1/servers HTTP/1.1\r\nHost: %.*s\r\n"
              "User-Agent: Vlither/Servers\r\nAccept: application/json\r\n"
              "Connection: close\r\n\r\n",
              (int)host.len, host.buf);
  } else if (ev == MG_EV_HTTP_MSG) {
    struct mg_http_message* hm = (struct mg_http_message*)ev_data;
    bool ok = false;
    mg_json_get_bool(hm->body, "$.ok", &ok);
    if (mg_http_status(hm) == 200 && ok) custom_apply_json(gdata, hm->body);
    c->fn_data = NULL;
    c->is_draining = 1;
    custom_stage_finish(gdata);
  } else if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) {
    c->fn_data = NULL;
    custom_stage_finish(gdata);
  }
}

static void custom_stage_start(game_data* gdata) {
  char url[256];
  snprintf(url, sizeof url, "%s/api/v1/servers", vlither_backend_base_url());
  gdata->server_list.custom_stage = true;
  gdata->server_list.custom_started_ms = mg_millis();
  gdata->server_list.custom_conn =
      mg_http_connect(&gdata->server_list.mgr, url, custom_http_cb, gdata);
  if (!gdata->server_list.custom_conn) custom_stage_finish(gdata);
}

void server_list_init(tenv* env) {
  game_data* gdata = &((tuser_data*)env->usr)->gdata;
  mg_mgr_init(&gdata->server_list.mgr);
  gdata->server_list.fetching    = false;
  gdata->server_list.fetched     = false;
  gdata->server_list.fetch_error = false;
  gdata->server_list.retry_https = false;
  gdata->server_list.custom_stage = false;
  gdata->server_list.custom_conn  = NULL;
  gdata->server_list.pinging     = 0;
  gdata->server_list.ping_stop   = 0;
  gdata->server_list.pings_done  = 0;
  for (int i = 0; i < MAX_SERVER_LIST; i++) {
    gdata->server_list.pings[i]        = -1;
    gdata->server_list.sorted_order[i] = i;
    gdata->server_list.sids[i]         = 0;
  }
  server_list_seed_custom(gdata);
}

void server_list_fetch(tenv* env) {
  game_data* gdata = &((tuser_data*)env->usr)->gdata;
  if (gdata->server_list.fetching) return;
  gdata->server_list.ping_stop   = 1;
  gdata->server_list.pings_done  = 0;
  gdata->server_list.fetching    = true;
  gdata->server_list.fetched     = false;
  gdata->server_list.fetch_error = false;
  gdata->server_list.retry_https = false;
  for (int i = 0; i < MAX_SERVER_LIST; i++) {
    gdata->server_list.pings[i]        = -1;
    gdata->server_list.sorted_order[i] = i;
    gdata->server_list.sids[i]         = 0;
  }
  server_list_seed_custom(gdata);
  custom_stage_start(gdata);
}

bool server_list_resolve_sid(tenv* env, int sid, char* address,
                             size_t address_size) {
  if (!env || !address || address_size == 0 || sid < 0 || sid > 9999)
    return false;
  game_data* gdata = &env->usr->gdata;
  for (int i = gdata->server_list.custom_count;
       i < gdata->server_list.count; ++i) {
    if (gdata->server_list.families[i] == 4 &&
        gdata->server_list.sids[i] == (uint16_t)sid) {
      snprintf(address, address_size, "%s", gdata->server_list.ips[i]);
      return true;
    }
  }
  return false;
}

void server_list_poll(tenv* env) {
  game_data* gdata = &((tuser_data*)env->usr)->gdata;
  if (gdata->server_list.custom_stage &&
      mg_millis() - gdata->server_list.custom_started_ms >
          CUSTOM_FETCH_TIMEOUT_MS) {
    if (gdata->server_list.custom_conn) {
      gdata->server_list.custom_conn->fn_data = NULL;
      gdata->server_list.custom_conn->is_closing = 1;
    }
    custom_stage_finish(gdata);
  }
  mg_mgr_poll(&gdata->server_list.mgr, 0);
}

void server_list_destroy(tenv* env) {
  game_data* gdata = &((tuser_data*)env->usr)->gdata;
  gdata->server_list.ping_stop = 1;
  mg_mgr_free(&gdata->server_list.mgr);
}

#define PING_BATCH    48
#define PING_TIMEOUT  1600
#define PING_SAMPLES  2
#define PING_BYTE     0x70

typedef struct {
  uint64_t start_ms;
  int      sample_count;
  int      samples[PING_SAMPLES];
  bool     done;
  int      result;
} ping_probe;

static void sl_ping_tcp_cb(struct mg_connection* c, int ev, void* ev_data) {
  (void)ev_data;
  ping_probe* p = (ping_probe*)c->fn_data;
  if (!p || p->done) return;

  if (ev == MG_EV_CONNECT) {
    p->result = (int)(mg_millis() - p->start_ms);
    p->done = true;
    c->is_closing = 1;
  } else if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) {
    if (!p->done) {
      p->result = 9999;
      p->done = true;
    }
  }
}

static void sl_ping_ws_cb(struct mg_connection* c, int ev, void* ev_data) {
  ping_probe* p = (ping_probe*)c->fn_data;
  if (p->done) return;

  if (ev == MG_EV_WS_OPEN) {
    p->start_ms = mg_millis();
    uint8_t b = PING_BYTE;
    mg_ws_send(c, &b, 1, WEBSOCKET_OP_BINARY);

  } else if (ev == MG_EV_WS_MSG) {
    struct mg_ws_message* wm = (struct mg_ws_message*)ev_data;
    if (wm->data.len == 1 && (uint8_t)wm->data.buf[0] == PING_BYTE) {
      int elapsed = (int)(mg_millis() - p->start_ms);
      if (p->sample_count < PING_SAMPLES) p->samples[p->sample_count++] = elapsed;

      if (p->sample_count < PING_SAMPLES) {
        p->start_ms = mg_millis();
        uint8_t b = PING_BYTE;
        mg_ws_send(c, &b, 1, WEBSOCKET_OP_BINARY);
      } else {
        int best = 9999;
        for (int i = 0; i < p->sample_count; i++)
          if (p->samples[i] < best) best = p->samples[i];
        p->result = best;
        p->done   = true;
        c->is_closing = 1;
      }
    }

  } else if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) {
    if (!p->done) {
      int best = 9999;
      for (int i = 0; i < p->sample_count; i++)
        if (p->samples[i] < best) best = p->samples[i];
      p->result = best;
      p->done   = true;
    }
  }
}

static bool split_server_endpoint(const char *endpoint, char *host,
                                  size_t host_size, int *port) {
  if (!endpoint || !host || host_size == 0 || !port) return false;
  host[0] = 0;
  if (endpoint[0] == '[') {
    const char *end = strchr(endpoint, ']');
    if (!end || end[1] != ':' || !end[2]) return false;
    size_t n = (size_t)(end - endpoint - 1);
    if (n >= host_size) n = host_size - 1;
    memcpy(host, endpoint + 1, n);
    host[n] = 0;
    return sscanf(end + 2, "%d", port) == 1;
  }
  const char *colon = strrchr(endpoint, ':');
  if (!colon || !colon[1]) return false;
  size_t n = (size_t)(colon - endpoint);
  if (n >= host_size) n = host_size - 1;
  memcpy(host, endpoint, n);
  host[n] = 0;
  return sscanf(colon + 1, "%d", port) == 1;
}

static void* sl_ping_thread(void* arg) {
  game_data* gdata = (game_data*)arg;
  int n = gdata->server_list.count;

  for (int bs = 0; bs < n; bs += PING_BATCH) {
    if (gdata->server_list.ping_stop) break;

    int be  = (bs + PING_BATCH < n) ? bs + PING_BATCH : n;
    int bsz = be - bs;

    struct mg_mgr ping_mgr;
    mg_mgr_init(&ping_mgr);

    ping_probe probes[PING_BATCH];
    memset(probes, 0, sizeof(probes));

    for (int j = 0; j < bsz; j++) {
      int idx = bs + j;
      char ip_buf[INET6_ADDRSTRLEN] = {0};
      int  port = 0;
      if (!split_server_endpoint(gdata->server_list.ips[idx], ip_buf,
                                 sizeof ip_buf, &port)) {
        probes[j].done   = true;
        probes[j].result = 9999;
        continue;
      }

      struct mg_connection* c = NULL;
      probes[j].start_ms = mg_millis();
      if (idx < gdata->server_list.custom_count) {
        char url[128];
        snprintf(url, sizeof(url), strchr(ip_buf, ':') ? "tcp://[%s]:%d"
                                                       : "tcp://%s:%d",
                 ip_buf, port);
        c = mg_connect(&ping_mgr, url, sl_ping_tcp_cb, &probes[j]);
      } else {
        char url[128];
        snprintf(url, sizeof(url), strchr(ip_buf, ':') ? "ws://[%s]:80/ptc"
                                                       : "ws://%s:80/ptc",
                 ip_buf);
        c = mg_ws_connect(
          &ping_mgr, url, sl_ping_ws_cb, &probes[j],
          "Origin: https://slither.com\r\n");
      }

      if (!c) {
        probes[j].done   = true;
        probes[j].result = 9999;
      }
    }

    uint64_t t0 = mg_millis();
    while (!gdata->server_list.ping_stop) {
      bool all_done = true;
      for (int j = 0; j < bsz; j++) {
        if (!probes[j].done) { all_done = false; break; }
      }
      if (all_done) break;
      if (mg_millis() - t0 >= PING_TIMEOUT) break;
      mg_mgr_poll(&ping_mgr, 10);
    }

    for (int j = 0; j < bsz; j++) {
      int idx = bs + j;
      if (!probes[j].done) {
        int best = 9999;
        for (int i = 0; i < probes[j].sample_count; i++)
          if (probes[j].samples[i] < best) best = probes[j].samples[i];
        probes[j].result = best;
      }
      gdata->server_list.pings[idx] = probes[j].result;
      gdata->server_list.pings_done++;
    }

    mg_mgr_free(&ping_mgr);

    if (!gdata->server_list.ping_stop) {
      int n2 = gdata->server_list.count;
      int tmp[256];
      int lim = n2 < 256 ? n2 : 256;
      for (int i = 0; i < lim; i++) tmp[i] = i;
      for (int i = 1; i < lim; i++) {
        int ki = tmp[i];
        int kp = gdata->server_list.pings[ki];
        if (kp <= 0) kp = 9998;
        int j = i - 1;
        while (j >= 0) {
          int jp = gdata->server_list.pings[tmp[j]];
          if (jp <= 0) jp = 9998;
          if (jp <= kp) break;
          tmp[j + 1] = tmp[j];
          j--;
        }
        tmp[j + 1] = ki;
      }
      for (int i = 0; i < lim; i++) gdata->server_list.sorted_order[i] = tmp[i];
    }
  }

  if (!gdata->server_list.ping_stop) {
    int n2 = gdata->server_list.count;
    for (int i = 0; i < n2; i++) gdata->server_list.sorted_order[i] = i;
    for (int i = 1; i < n2; i++) {
      int ki = gdata->server_list.sorted_order[i];
      int kp = gdata->server_list.pings[ki];
      int j  = i - 1;
      while (j >= 0 && gdata->server_list.pings[gdata->server_list.sorted_order[j]] > kp) {
        gdata->server_list.sorted_order[j+1] = gdata->server_list.sorted_order[j];
        j--;
      }
      gdata->server_list.sorted_order[j+1] = ki;
    }
  }

  gdata->server_list.pinging = 0;
  return NULL;
}

void server_list_start_ping(tenv* env) {
  game_data* gdata = &((tuser_data*)env->usr)->gdata;
  if (gdata->server_list.pinging || gdata->server_list.count == 0) return;
  gdata->server_list.ping_stop  = 0;
  gdata->server_list.pings_done = 0;
  gdata->server_list.pinging    = 1;
  for (int i = 0; i < gdata->server_list.count; i++) {
    gdata->server_list.pings[i]        = -1;
    gdata->server_list.sorted_order[i] = i;
  }
  pthread_t tid;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  pthread_create(&tid, &attr, sl_ping_thread, gdata);
  pthread_attr_destroy(&attr);
}
