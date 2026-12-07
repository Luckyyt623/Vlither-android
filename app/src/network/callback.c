#ifdef ANDROID
#include "../android_glfw_shim.h"
#include <android/log.h>
#define DLOG(fmt,...) do{char _b[256];snprintf(_b,sizeof(_b),fmt,##__VA_ARGS__);    __android_log_print(ANDROID_LOG_ERROR,"vlither","%s",_b);}while(0)
#else
#define DLOG(fmt,...) do{}while(0)
#endif
#include "callback.h"

#include "server.h"
#include "net_log.h"
#include "../game/food.h"
#include "../game/snake.h"
#include "../game/ntl_tags.h"
#include "../game/oef.h"
#include "../game/lifetime_stats.h"
#include "../game/snakey_rain.h"
#include "../user.h"
#include "../ui/skin_wheel.h"
#include "../game/battledome.h"
#include "../game/ntl_replay.h"
#ifdef ANDROID
#include "../android_jni.h"
#endif

/* Kills received within this many ms after joining are ignored
   (some servers send ~5 fake kills on join). */
#define KILL_JOIN_IGNORE_MS 5000ULL

void snl(game_data* gdata, snake* o) {
  float orl = o->tl;
  o->tl = o->sct + fminf(1, o->fam);
  float d = o->tl - orl;
  int k = o->flpos;
  for (int j = 0; j < GD_EEZ; j++) {
    o->fls[k] -= d * gdata->data.xfas[j];
    k++;
    if (k >= GD_EEZ) k = 0;
  }
  o->fl = o->fls[o->flpos];
  o->fltg = GD_EEZ;
}

void decode_secret(const uint8_t* packet, size_t packet_len, uint8_t* result) {
  uint8_t string[92] = {0};
  int string_idx = 0;
  int a, b, c = 23, d = 0, e = 0, f = 1;

  while (f < 184 && f < packet_len) {
    b = packet[f];
    f++;

    if (b <= 96) b += 32;
    b = (b - 97 - c) % 26;
    if (b < 0) b += 26;

    d *= 16;
    d += b;
    c += 17;

    if (e == 1) {
      string[string_idx++] = d;
      e = 0;
      d = 0;
    } else {
      e++;
    }
  }

  uint8_t secret_1[27] = {0};
  int idx = 0;
  for (int i = 0; i < 92; i++) {
    if ((i >= 9 && i <= 13) || (i >= 20 && i <= 41)) {
      secret_1[idx++] = string[i];
    }
  }

  int b2 = 0;
  for (int i = 0; i < 27; i++) {
    int d2 = 65;
    a = secret_1[i];

    if (a >= 97) {
      d2 += 32;
      a -= 32;
    }

    a -= 65;

    if (i == 0) {
      b2 = 3 + a;
    }

    int e2 = (a + b2) % 26;
    b2 += 2 + a;

    result[i] = e2 + d2;
  }
}

uint8_t* get_skin_compressed(tuser_data* usr) {
  user_settings* usrs = &usr->usrs;

  int skin_len = strlen(usrs->skin_code);
  uint8_t* reduced = tdarray_create(uint8_t);
  uint8_t sequence_count = 0;

  for (int i = 0; i < skin_len; i++) {
    sequence_count++;

    uint8_t cg_id = get_cg_id(&usr->gdata, usrs->skin_code[i]);

    if (usrs->skin_code[i + 1] != usrs->skin_code[i]) {
      tdarray_push(&reduced, &sequence_count);
      tdarray_push(&reduced, &cg_id);
      sequence_count = 0;
    }
  }
  return reduced;
}

static uint8_t* get_default_skin_compressed(tuser_data* usr) {
  user_settings* usrs = &usr->usrs;
  game_data* gdata = &usr->gdata;
  int skin = usrs->default_skin % NUM_DEFAULT_SKINS;
  int skin_len = gdata->default_skins[skin][0];
  uint8_t* reduced = tdarray_create(uint8_t);
  if (skin_len <= 0) return reduced;

  uint8_t sequence_count = 0;
  for (int i = 0; i < skin_len; ++i) {
    uint8_t cg_id = gdata->default_skins[skin][i + 1];
    ++sequence_count;
    if (i + 1 == skin_len ||
        gdata->default_skins[skin][i + 2] != cg_id) {
      tdarray_push(&reduced, &sequence_count);
      tdarray_push(&reduced, &cg_id);
      sequence_count = 0;
    }
  }
  return reduced;
}

static int nearest_classic_cg(const game_data* gdata, int r, int g, int b) {
  int best = 0;
  float best_d = 1e30f;
  for (int id = 0; id < NUM_COLOR_GROUPS; id++) {
    if (!rgb_skin_palette_ok(id)) continue;
    float dr = gdata->cg_colors[id].r * 255.0f - (float)r;
    float dg = gdata->cg_colors[id].g * 255.0f - (float)g;
    float db = gdata->cg_colors[id].b * 255.0f - (float)b;
    float d = dr * dr + dg * dg + db * db;
    if (d < best_d) {
      best_d = d;
      best = id;
    }
  }
  return best;
}

void got_packet(tenv* env, uint8_t* a, int a_len) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  game_data* gdata = &usr->gdata;
  struct mg_connection* c = gdata->connection;

  if (a_len >= 5 && a[0] == 0xF0 && a[1] == 'R' && a[2] == 'P') {
    ntl_replay_on_packet(env, a, a_len);
    return;
  }
  if (a_len >= 7 && a[2] == 0xF0 && a[3] == 'R' && a[4] == 'P') {
    ntl_replay_on_packet(env, a + 2, a_len - 2);
    return;
  }

  char cmd = (char)a[0];

  int alen = a_len;
  int plen = a_len;
  int dlen = a_len - 1;

  int m = 1;
  if (cmd == '6') {
    uint8_t secret[27] = {0};
    decode_secret(a, a_len, secret);
    net_log_join("RX '6' challenge len=%d -> sending decoded secret (27B)", a_len);
    mg_ws_send(c, secret, 27, WEBSOCKET_OP_BINARY);

    if (server_bd_id_should_send(usrs->server_address)) {
      ensure_bd_client_id(usrs);
      uint8_t bd_msg[1 + 16];
      bd_msg[0] = BD_ID_OPCODE;
      memcpy(bd_msg + 1, usrs->bd_client_id, 16);
      mg_ws_send(c, bd_msg, sizeof bd_msg, WEBSOCKET_OP_BINARY);
    }

    int nick_len = strlen(usrs->nickname);
    uint8_t* ba = NULL;
    uint8_t* skin_compressed = NULL;
    int skin_compressed_len = 0;
    /* Official servers get what the web client sends:
       [115,30,ver,cpw(20),skin,nick_len,nick,0,255, 8 byte header + skin pairs].
       Accessory and the tag marker bytes are only for custom and Battledome servers. */
    bool official = !bd_is_battledome_server(env, usrs->server_address);
    int selected_tag = usrs->ntl_tag_id;
    bool packet_tag = !official && ntl_tags_is_packet_tag(selected_tag);
    bool custom_for_server =
        usrs->custom_skin && (usrs->skin_code[0] || !sk_wheel_active());
    bool send_skin_payload = custom_for_server || packet_tag;

    if (send_skin_payload) {
      skin_compressed = custom_for_server
                            ? get_skin_compressed(usr)
                            : get_default_skin_compressed(usr);
      skin_compressed_len = tdarray_length(skin_compressed);
      ba = malloc(8 + 20 + nick_len + 8 + skin_compressed_len);
    } else {
      ba = malloc(8 + 20 + nick_len);
    }

    ba[0] = 115;
    ba[1] = 30;
    ba[2] = CLIENT_VERSION >> 8 & 255;
    ba[3] = CLIENT_VERSION & 255;
    uint8_t cwa[20] = {54, 206, 204, 169, 97, 178, 74,  136, 124, 117,
                       14, 210, 106, 236, 8,  208, 136, 213, 140, 111};
    for (int i = 0; i < 20; i++) {
      ba[4 + i] = cwa[i];
    }
    ba[24] = usrs->default_skin;
    ba[25] = nick_len;
    int m = 26;
    for (int i = 0; i < nick_len; i++) {
      ba[m] = (uint8_t)usrs->nickname[i];
      m++;
    }
    ba[m] = 0;
    m++;
    ba[m] = official ? 255 : usrs->accessory;
    m++;

    if (send_skin_payload) {
      /* The 8 byte header is part of the skin data the web client sends
         (its custom skin array starts with it, readers skip it with m = 8),
         so it is written for official servers too. */
      uint8_t marker0 = 255;
      uint8_t marker1 = 255;
      uint8_t marker6 = (uint8_t)(rand() % 256);
      if (packet_tag && selected_tag <= 59) {
        marker0 = 254;
        marker1 = 18;
        marker6 = (uint8_t)selected_tag;
      } else if (packet_tag) {
        marker0 = 255;
        marker1 = 38;
        marker6 = (uint8_t)(selected_tag >= 668 ? selected_tag - 500
                                                : selected_tag - 200);
      }

      ba[m++] = marker0;
      ba[m++] = marker1;
      ba[m++] = custom_for_server ? 255 : usrs->default_skin;
      ba[m++] = 0;
      ba[m++] = 0;
      ba[m++] = 0;
      ba[m++] = marker6;
      ba[m++] = rand() % 256;

      for (int i = 0; i < skin_compressed_len; i++) ba[m++] = skin_compressed[i];
      tdarray_destroy(skin_compressed);
    }

    net_log_join("TX spawn packet len=%d nick='%s' official=%d tag=%d custom_skin=%d",
                 m, usrs->nickname, (int)official, selected_tag, (int)custom_for_server);
    mg_ws_send(c, ba, m, WEBSOCKET_OP_BINARY);
    snakey_rain_on_spawn(env, ba, (size_t)m);
    free(ba);
  } else if (cmd == 'a') {
    net_log_join("RX 'a' world init len=%d", a_len);
    gdata->data.grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
    m += 3;
    int nmscps = a[m] << 8 | a[m + 1];
    m += 2;
    gdata->data.sector_size = a[m] << 8 | a[m + 1];
    gdata->data.ssd256 = gdata->data.sector_size / 256.0f;
    m += 2;
    m += 2;
    gdata->data.spangdv = a[m] / 10.0f;
    m++;
    gdata->data.nsp1 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.nsp2 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.nsp3 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.mamu = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;
    gdata->data.mamu2 = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;
    gdata->data.cst = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;

    if (m < alen) {
      gdata->data.protocol_version = a[m];
      m++;
    }
    if (m < alen) {
      gdata->data.default_msl = a[m];
      m++;
    }

    if (m < alen) {
      m += 2;
    }

    if (m < alen) {
      gdata->data.flux_grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
      m += 3;
    } else
      gdata->data.flux_grd = gdata->data.grd * .98;
    gdata->data.real_flux_grd = gdata->data.flux_grd;

    for (int i = 0; i < GD_FLXC; i++)
      gdata->data.flux_grds[i] = gdata->data.flux_grd;

    recalc_sep_mults(gdata);
    set_mscps(gdata, nmscps);
  } else if (cmd == 's') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;

    if (dlen > 6) {
      snake o = {0};
      float ang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      int dir = a[m] - 48;
      m++;
      float wang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float speed = (a[m] << 8 | a[m + 1]) / 1E3;
      m += 2;
      float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
      m += 3;
      int cv = a[m];
      m++;
      float snx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float sny = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      int nl = a[m];
      m++;
      size_t cp_len = GLM_MIN(nl, MAX_NICKNAME_LEN);
      memcpy(o.nk, a + m, cp_len);
      o.nk[cp_len] = '\0';
      m += nl;
      int skl = a[m];
      m++;
      o.ntl_tag_id = -1;
      o.ntl_packet_tag_id = -1;
      o.vlither_tag_id = -1;
      o.ntl_id = (uint16_t)id;
      if (skl >= 8 && m + skl <= alen) {
        if (a[m] == 254 && a[m + 1] == 18 && a[m + 6] <= 59) {
          o.ntl_packet_tag_id = (int)a[m + 6];
        } else if (a[m] == 255 && a[m + 1] == 38) {
          int pidx = (int)a[m + 6];
          int public_tag = pidx < 168 ? 200 + pidx : 500 + pidx;
          if (ntl_tags_exists(public_tag)) o.ntl_packet_tag_id = public_tag;
        }
        o.ntl_tag_id = o.ntl_packet_tag_id;

        for (int j = 8; j + 1 < skl; j += 2) {
          for (int i = 0; i < a[m + j]; i++) {
            if (o.cusk_len < MAX_SKIN_CODE_LEN)
              o.cusk_data[o.cusk_len++] = a[m + j + 1];
          }
        }
      }
      m += skl;
      uint8_t accessory = a[m++];
      float msl = gdata->data.default_msl;
      float xx = 0;
      float yy = 0;
      float lx = 0;
      float ly = 0;
      bool fp = false;
      int alen_m2 = alen - 2;

      int pts_dp_len = tdarray_length(gdata->data.pts_dp);
      body_part* pts;
      if (pts_dp_len) {
        pts = gdata->data.pts_dp[pts_dp_len - 1];
        tdarray_pop(gdata->data.pts_dp);
        tdarray_clear(pts);
      } else
        pts = tdarray_create(body_part);

      body_part po = {0};

      while (m < alen) {
        lx = xx;
        ly = yy;
        if (!fp) {

          xx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
          m += 3;
          yy = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
          m += 3;
          lx = xx;
          ly = yy;
          fp = true;
        } else if (m == alen_m2) {

          float iang = a[m] << 8 | a[m + 1];
          po.iang = iang;
          m += 2;
          float ang = iang * GD_K64A;
          xx += cosf(ang) * gdata->data.default_msl;
          yy += sinf(ang) * gdata->data.default_msl;
        } else {

          xx += (a[m] - 127) / 2.0f;
          m++;
          yy += (a[m] - 127) / 2.0f;
          m++;
        }

        po.smu = 1;
        po.xx = xx;
        po.yy = yy;
        po.ltn = 1;
        po.ebx = xx - lx;
        po.eby = yy - ly;

        tdarray_push(&pts, &po);
      }

      int j = 0;
      int pts_len = tdarray_length(pts);
      float k = 1;
      for (int i = pts_len - 1; i >= 0; i--) {
        if (j < GD_SMUC_M3) {
          k = gdata->data.smus[j];
          j++;
        }
        pts[i].smu = k;
      }

      int gptz_dp_len = tdarray_length(gdata->data.gptz_dp);
      if (gptz_dp_len) {
        o.gptz = gdata->data.gptz_dp[gptz_dp_len - 1];
        tdarray_pop(gdata->data.gptz_dp);
        tdarray_clear(o.gptz);
      } else
        o.gptz = tdarray_create(gpt);

      o.pts = pts;
      if (pts) {
        o.pts = pts;
        o.sct = pts_len;
        if (pts[0].dying) o.sct--;
      };

      const bool own_snake = gdata->data.dead;
      if (gdata->data.dead) {

        usr->r->global.lview[0] = gdata->data.lview_xx;
        usr->r->global.lview[1] = gdata->data.lview_yy;

        gdata->data.snake_id = id;
        gdata->data.dead = false;
        gdata->data.join_ms = (unsigned long long)mg_millis();
#ifdef ANDROID
        if (!gdata->preview_active)
          android_jni_audio_event(AJNI_AUDIO_GAME_START, 0);
#endif
        gdata->data.follow_view = true;

        gdata->data.view_xx = xx;
        gdata->data.view_yy = yy;
        gdata->data.md = false;
        gdata->data.wmd = false;

        gdata->data.lfsx = -1;
        gdata->data.lfsy = -1;
        gdata->data.lfcv = 0;
        gdata->data.lfvsx = -1;
        gdata->data.lfvsy = -1;
        gdata->data.lfesid = -1;

        DLOG("conn: CONNECTED!");
        gdata->conn = CONNECTED;
        if (gdata->data.protocol_version < 5) {
          printf("Protocol version %d is not supported.\n", gdata->data.protocol_version);
          DLOG("conn: server protocol %d != client %d, closing",
               gdata->data.protocol_version, PROTOCOL_VERSION);
          gdata->restart_req = false;
          gdata->suppress_reconnect = true;
          c->is_closing = true;
        } else {
          gdata->restart_req = false;
          gdata->suppress_reconnect = false;
          gdata->reconnect_attempts = 0;
        }
        glfwSetTime(0);
      }

      o.accessory = accessory;
      o.tl = o.sct + o.fam;
      o.cfl = o.tl - .6;
      o.id = id;
      o.xx = snx;
      o.yy = sny;
      o.cv = cv % NUM_DEFAULT_SKINS;
      o.cusk = skl != 0;
      if (own_snake && usr->usrs.custom_skin) {
        o.rgb_len = sk_wheel_export(o.rgb_data, RGB_SKIN_MAX);
        if (o.rgb_len > 0) {
          for (int j = 0; j < o.rgb_len; j++) {
            const rgb_seg* sg = &o.rgb_data[j];
            o.cusk_data[j] = (uint8_t)nearest_classic_cg(gdata, sg->r, sg->g,
                                                         sg->b);
          }
          o.cusk_len = o.rgb_len;
          o.cusk = true;
          o.rgbsk = true;
        }
      }
      o.sc = 1;
      o.ssp = gdata->data.nsp1 + gdata->data.nsp2 * o.sc;
      o.fsp = o.ssp + .1;
      o.msp = gdata->data.nsp3;
      o.ehang = ang;
      o.wehang = ang;
      o.msl = msl;
      o.ang = ang;
      o.eang = o.wang = wang;
      o.sp = o.tsp = speed;
      o.spang = o.sp / gdata->data.spangdv;
      if (o.spang > 1) o.spang = 1;
      o.fam = fam;
      o.sc = fminf(6, 1 + (o.sct - 2) / 106.0f);
      o.scang = .13 + .87 * powf((7 - o.sc) / 6.0f, 2);
      o.ssp = gdata->data.nsp1 + gdata->data.nsp2 * o.sc;
      o.fsp = o.ssp + .1;
      o.wsep = 6 * o.sc;
      float mwsep = GD_NSEP / 1;
      if (o.wsep < mwsep) o.wsep = mwsep;
      o.sep = o.wsep;
      snl(gdata, &o);
      tdarray_insert(&gdata->data.snakes, 0, &o);
    } else {
      bool is_kill = a[m] == 1;
      m++;
      int snakes_len = tdarray_length(gdata->data.snakes);
      for (int i = snakes_len - 1; i >= 0; i--) {
        snake* o = gdata->data.snakes + i;
        if (o->id == id) {
          if (o->id == gdata->data.snake_id) {
            o->id = gdata->data.snake_id = -1;
          } else
            o->id = -1234;
          if (is_kill) {
#ifdef ANDROID
            if (!gdata->preview_active && o->iiv && gdata->data.mscps > 0) {
              float lf = (float)o->sct / (float)gdata->data.mscps;
              lf = lf < 0.0f ? 0.0f : (lf > 1.0f ? 1.0f : lf);
              android_jni_audio_event(AJNI_AUDIO_SNAKE_DEAD, (int)(lf * 1000.0f));
            }
#endif
            o->dead = true;
            o->dead_amt = 0;
            o->edir = 0;
#ifdef ANDROID
            if (!gdata->preview_active) android_jni_note_snake_death();
#endif
          } else {
            tdarray_push(&gdata->data.pts_dp, &o->pts);
            tdarray_push(&gdata->data.gptz_dp, &o->gptz);

            tdarray_remove(gdata->data.snakes, i);
          }
          break;
        }
      }
    }
  } else if (cmd == 'S') {
    if (alen >= 7) {
      int snake_id = a[m] << 8 | a[m + 1];
      m += 2;
      uint32_t encoded = ((uint32_t)a[m] << 24) |
                         ((uint32_t)a[m + 1] << 16) |
                         ((uint32_t)a[m + 2] << 8) |
                         (uint32_t)a[m + 3];
      uint16_t ntl_id = (uint16_t)((((encoded & 63u) << 10) |
                                    ((uint32_t)snake_id & 1023u)) & 65535u);
      snake* mapped = get_snake(gdata, snake_id);
      if (mapped) mapped->ntl_id = ntl_id;
    }
  } else if (cmd == 'e' || cmd == 'E' || cmd == '3' || cmd == '4' ||
             cmd == '5' || cmd == 'd' || cmd == '7') {
    snake* o = NULL;
    bool is_my_snake = false;
    if (cmd == 'd' || cmd == '7' ||
        dlen <= 2 && (cmd == 'e' || cmd == 'E' || cmd == '3' || cmd == '4' ||
                      cmd == '5')) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      o = gdata->data.snakes + (snakes_len - 1);
      is_my_snake = true;
    } else {
      int id = a[m] << 8 | a[m + 1];
      m += 2;
      o = get_snake(gdata, id);
    }

    if (o) {
      int dir = -1;
      float ang = -1;
      float wang = -1;
      float speed = -1;

      if (plen == 6) {
        if (cmd == 'e')
          dir = 1;
        else
          dir = 2;
        ang = a[m] * 2 * PI / 256.0f;
        m++;
        wang = a[m] * 2 * PI / 256.0f;
        m++;
        speed = a[m] / 18.0f;
        m++;
      } else if (plen == 5 || plen == 3) {
        if (cmd == 'e') {
          ang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == 'E') {
          dir = 1;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == '4') {
          dir = 2;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == '3') {
          dir = 1;
          ang = a[m] * 2 * PI / 256.0f;
          m++;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
        } else {
          if (cmd == '5') {
            dir = 2;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          }
        }
      } else {
        if (plen == 4 || plen == 2) {
          if (cmd == 'e') {
            ang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == 'E') {
            dir = 1;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == '4') {
            dir = 2;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == '3') {
            speed = a[m] / 18.0f;
            m++;
          } else if (cmd == 'd') {
            dir = 1;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
            speed = a[m] / 18.0f;
            m++;
          } else if (cmd == '7') {
            dir = 2;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
            speed = a[m] / 18.0f;
            m++;
          }
        }
      }

      if (dir != -1) o->dir = dir;
      if (ang != -1) {
        float da = fmodf(ang - o->ang, PI2);
        if (da < 0) da += PI2;
        if (da > PI) da -= PI2;
        int k = o->fapos;
        for (int j = 0; j < GD_AFC; j++) {
          o->fas[k] -= da * gdata->data.afas[j];
          k++;
          if (k >= GD_AFC) k = 0;
        }
        o->fatg = GD_AFC;
        o->ang = ang;
      }
      if (wang != -1) {
        o->wang = wang;
        if (!is_my_snake) o->eang = wang;
      }
      if (speed != -1) {
        o->sp = speed;
        o->spang = o->sp / gdata->data.spangdv;
        if (o->spang > 1) o->spang = 1;
      }
    }
  } else if (cmd == 'h') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
    m += 3;
    snake* o = get_snake(gdata, id);
    if (o) {
      o->fam = fam;
      snl(gdata, o);
    }
  } else if (cmd == 'r') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    snake* o = get_snake(gdata, id);
    if (o) {
      if (dlen >= 4) {
        o->fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
        m += 3;
      }
      int pts_len = tdarray_length(o->pts);
      for (int j = 0; j < pts_len; j++)
        if (!o->pts[j].dying) {
          o->pts[j].dying = true;
          o->sct--;
          o->sc = fminf(6, 1 + (o->sct - 2) / 106.0f);
          o->scang = .13 + .87 * powf((7 - o->sc) / 6.0f, 2);
          o->ssp = gdata->data.nsp1 + gdata->data.nsp2 * o->sc;
          o->fsp = o->ssp + .1;
          o->wsep = 6 * o->sc;
          float mwsep = GD_NSEP / 1;
          if (o->wsep < mwsep) o->wsep = mwsep;
          break;
        }
      snl(gdata, o);
    }
  } else if (cmd == 'R') {
    int snakes_len = tdarray_length(gdata->data.snakes);
    snake* o = gdata->data.snakes + (snakes_len - 1);
    o->rsc = a[m];
    m++;
  } else if (cmd == 'g' || cmd == 'n' || cmd == 'G' || cmd == 'N' ||
             cmd == '+' || cmd == '=') {
    bool adding_only = cmd == 'n' || cmd == 'N' || cmd == '+';
    snake* o = NULL;
    bool is_my_snake = false;
    if (cmd == 'G' || cmd == 'N' || cmd == '=' && dlen == 6 ||
        cmd == '+' && dlen == 9) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      o = gdata->data.snakes + (snakes_len - 1);
      is_my_snake = true;
    } else {
      int id = a[m] << 8 | a[m + 1];
      m += 2;
      o = get_snake(gdata, id);
    }
    if (o) {
      if (adding_only)
        o->sct++;
      else {
        int pts_len = tdarray_length(o->pts);
        for (int j = 0; j < pts_len; j++)
          if (!o->pts[j].dying) {
            o->pts[j].dying = true;
            break;
          }
      }

      int pts_len = tdarray_length(o->pts);
      int lpo_i = pts_len - 1;
      float dx, dy, ox, oy, xx, yy;
      float dltn;
      float dsmu;
      float osmu;
      float d;
      body_part tmppo = {0};
      body_part* po = &tmppo;
      float msl = o->msl;
      if (cmd == '+' || cmd == '=') {
        float iang = a[m] << 8 | a[m + 1];
        po->iang = iang;
        m += 2;
        xx = a[m] << 8 | a[m + 1];
        m += 2;
        yy = a[m] << 8 | a[m + 1];
        m += 2;
      } else {
        float iang;
        if (cmd == 'G' && dlen == 2 || cmd == 'N' && dlen == 5 ||
            cmd == 'g' && dlen == 4 || cmd == 'n' && dlen == 7) {
          iang = a[m] << 8 | a[m + 1];
          m += 2;
        } else
          iang = o->pts[lpo_i].iang;

        po->iang = iang;
        float ang = iang * GD_K64A;
        xx = o->pts[lpo_i].xx + cosf(ang) * msl;
        yy = o->pts[lpo_i].yy + sinf(ang) * msl;
      }

      if (adding_only) {
        o->fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
        m += 3;
      }

      po->fpos = 0;
      po->ftg = 0;
      po->smu = 1;
      po->fsmu = 0;
      po->xx = xx;
      po->yy = yy;
      po->fx = 0;
      po->fy = 0;
      po->fltn = 0;
      po->da = 0;
      po->ltn = sqrtf(powf(po->xx - o->pts[lpo_i].xx, 2) +
                      powf(po->yy - o->pts[lpo_i].yy, 2)) /
                msl;
      po->ebx = po->xx - o->pts[lpo_i].xx;
      po->eby = po->yy - o->pts[lpo_i].yy;

      tdarray_push(&o->pts, po);
      po = o->pts + (tdarray_length(o->pts) - 1);

      if (o->iiv) {
        float hx = o->xx + o->fx;
        float hy = o->yy + o->fy;
        dx = hx - (o->pts[lpo_i].xx + o->pts[lpo_i].fx);
        dy = hy - (o->pts[lpo_i].yy + o->pts[lpo_i].fy);
        d = sqrtf(dx * dx + dy * dy);

        if (d > 1) {
          dx /= d;
          dy /= d;
        }
        float d2 = po->ltn * msl;
        float d3 = 0;
        if (d < msl)
          d3 = d;
        else
          d3 = d2;
        ox = o->pts[lpo_i].xx + o->pts[lpo_i].fx + dx * d3;
        oy = o->pts[lpo_i].yy + o->pts[lpo_i].fy + dy * d3;
        dltn = 1 - d3 / d2;
        dx = po->xx - ox;
        dy = po->yy - oy;
        int k = po->fpos;
        for (int j = 0; j < GD_EEZ; j++) {
          po->fxs[k] -= dx * gdata->data.xfas[j];
          po->fys[k] -= dy * gdata->data.xfas[j];
          po->fltns[k] -= dltn * gdata->data.xfas[j];
          k++;
          if (k >= GD_EEZ) k = 0;
        }
        po->fx = po->fxs[po->fpos];
        po->fy = po->fys[po->fpos];
        po->fltn = po->fltns[po->fpos];
        po->fsmu = po->fsmus[po->fpos];
        po->ftg = GD_EEZ;
      }
      int n2 = 3;
      pts_len = tdarray_length(o->pts);
      int k = pts_len - 3;
      int lmpo_i;
      int mpo_i;

      if (k >= 1) {
        lmpo_i = k;
        int n = 0;
        float mv = 0;
        dsmu = 0;
        for (int m = k - 1; m >= 0; m--) {
          mpo_i = m;
          n++;
          ox = o->pts[mpo_i].xx;
          oy = o->pts[mpo_i].yy;
          osmu = o->pts[mpo_i].smu;
          if (n <= 4) mv = gdata->data.cst * n / 4.0f;
          o->pts[mpo_i].xx += (o->pts[lmpo_i].xx - o->pts[mpo_i].xx) * mv;
          o->pts[mpo_i].yy += (o->pts[lmpo_i].yy - o->pts[mpo_i].yy) * mv;
          if (o->pts[mpo_i].smu != gdata->data.smus[n2]) {
            osmu = o->pts[mpo_i].smu;
            o->pts[mpo_i].smu = gdata->data.smus[n2];
            dsmu = o->pts[mpo_i].smu - osmu;
          } else
            dsmu = 0;
          if (n2 < GD_SMUC_M3) n2++;
          if (o->iiv) {
            dx = o->pts[mpo_i].xx - ox;
            dy = o->pts[mpo_i].yy - oy;
            k = o->pts[mpo_i].fpos;
            for (int j = 0; j < GD_EEZ; j++) {
              o->pts[mpo_i].fxs[k] -= dx * gdata->data.xfas[j];
              o->pts[mpo_i].fys[k] -= dy * gdata->data.xfas[j];
              o->pts[mpo_i].fsmus[k] -= dsmu * gdata->data.xfas[j];
              k++;
              if (k >= GD_EEZ) k = 0;
            }
            o->pts[mpo_i].fx = o->pts[mpo_i].fxs[o->pts[mpo_i].fpos];
            o->pts[mpo_i].fy = o->pts[mpo_i].fys[o->pts[mpo_i].fpos];
            o->pts[mpo_i].fsmu = o->pts[mpo_i].fsmus[o->pts[mpo_i].fpos];
            o->pts[mpo_i].ftg = GD_EEZ;
          }
          lmpo_i = mpo_i;
        }
      }
      o->sc = fminf(6, 1 + (o->sct - 2) / 106.0f);
      o->scang = .13 + .87 * powf((7 - o->sc) / 6.0f, 2);
      o->ssp = gdata->data.nsp1 + gdata->data.nsp2 * o->sc;
      o->fsp = o->ssp + .1;
      o->wsep = 6 * o->sc;
      float mwsep = GD_NSEP / 1;
      if (o->wsep < mwsep) o->wsep = mwsep;
      if (adding_only) snl(gdata, o);
      if (is_my_snake) {
        gdata->data.ovxx = o->xx + o->fx;
        gdata->data.ovyy = o->yy + o->fy;
      }

      float csp = o->sp * (gdata->data.etm / 8.0f) / 4.0f;
      csp *= gdata->data.lag_mult;
      float ochl = o->chl - 1;
      o->chl = csp / o->msl;
      dx = xx - o->xx;
      dy = yy - o->yy;
      float dchl = o->chl - ochl;
      o->xx = xx;
      o->yy = yy;
      k = o->fpos;
      for (int j = 0; j < GD_EEZ; j++) {
        o->fxs[k] -= dx * gdata->data.xfas[j];
        o->fys[k] -= dy * gdata->data.xfas[j];
        o->fchls[k] -= dchl * gdata->data.xfas[j];
        k++;
        if (k >= GD_EEZ) k = 0;
      }
      o->fx = o->fxs[o->fpos];
      o->fy = o->fys[o->fpos];
      o->fchl = o->fchls[o->fpos];
      o->ftg = GD_EEZ;
      if (is_my_snake) {
        float lvx = gdata->data.view_xx;
        float lvy = gdata->data.view_yy;
        if (gdata->data.follow_view) {
          gdata->data.view_xx = o->xx + o->fx;
          gdata->data.view_yy = o->yy + o->fy;
        }
        float dx = gdata->data.view_xx - gdata->data.ovxx;
        float dy = gdata->data.view_yy - gdata->data.ovyy;
        k = gdata->data.fvpos;
        for (int j = 0; j < GD_VFC; j++) {
          gdata->data.fvxs[k] -= dx * gdata->data.vfas[j];
          gdata->data.fvys[k] -= dy * gdata->data.vfas[j];
          k++;
          if (k >= GD_VFC) k = 0;
        }
        gdata->data.fvtg = GD_VFC;
      }
    }
  } else if (cmd == 'p') {
    gdata->data.wfpr = false;
    ping_mark_received(gdata);
    if (gdata->data.lagging) {
      gdata->data.etm *= gdata->data.lag_mult;
      gdata->data.lagging = false;
    }
  } else if (cmd == 'z') {
    gdata->data.real_flux_grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
    m += 3;
    int k = gdata->data.flux_grd_pos;
    for (int j = 0; j < GD_FLXC; j++) {
      gdata->data.flux_grds[k] =
          gdata->data.flux_grds[k] +
          (gdata->data.real_flux_grd - gdata->data.flux_grds[k]) *
              gdata->data.flxas[j];
      k++;
      if (k >= GD_FLXC) k = 0;
    }
    gdata->data.flx_tg = GD_FLXC;
  } else if (cmd == 'F') {
    int sx = a[m];
    m++;
    int sy = a[m];
    m++;
    float axx = sx * gdata->data.sector_size;
    float ayy = sy * gdata->data.sector_size;
    float xx, yy;
    int rx, ry;
    int cv;
    float rad;
    int id;
    while (m < alen) {
      cv = a[m];
      m++;
      rx = a[m];
      m++;
      ry = a[m];
      m++;
      xx = axx + rx * gdata->data.ssd256;
      yy = ayy + ry * gdata->data.ssd256;
      rad = a[m] / 5.0f;
      m++;
      id = sx << 24 | sy << 16 | rx << 8 | ry;
      tdarray_push(
          &gdata->data.foods,
          (&(food){.id = id,
                   .cv = cv % NUM_COLOR_GROUPS,
                   .cv2 = GLM_MIN(NUM_FOOD_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_FOOD_SIZES * rad / 16.5f))),
                   .xx = xx,
                   .yy = yy,
                   .rsp = 3,
                   .rad = 1e-5,
                   .sz = rad,
                   .lrrad = 1e-5,
                   .gfr = rand() % 64,
                   .gr = 0.65f + 0.1f * rad,
                   .wsp = (2 * ((float)rand() / RAND_MAX) - 1) * 0.0225f,
                   .sx = sx,
                   .sy = sy,
                   .origin = FOOD_ORIGIN_NORMAL}));
    }
  } else if (cmd == 'b' || cmd == 'f') {
    int sx, sy;
    if (dlen >= 5) {
      sx = a[m];
      m++;
      sy = a[m];
      m++;
      gdata->data.lfsx = sx;
      gdata->data.lfsy = sy;
    } else {
      sx = gdata->data.lfsx;
      sy = gdata->data.lfsy;
    }
    int rx = a[m];
    m++;
    int ry = a[m];
    m++;
    float xx = sx * gdata->data.sector_size + rx * gdata->data.ssd256;
    float yy = sy * gdata->data.sector_size + ry * gdata->data.ssd256;
    int id = sx << 24 | sy << 16 | rx << 8 | ry;
    int cv;
    if (dlen == 4 || dlen == 6) {
      cv = a[m];
      m++;
      gdata->data.lfcv = cv;
    } else
      cv = gdata->data.lfcv;
    float rad = a[m] / 5.0f;
    m++;
    tdarray_push(&gdata->data.foods,
                 (&(food){.id = id,
                          .cv = cv % NUM_COLOR_GROUPS,
                          .cv2 = GLM_MIN(NUM_FOOD_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_FOOD_SIZES * rad / 16.5f))),
                          .xx = xx,
                          .yy = yy,
                          .rsp = (cmd == 'b') ? 3 : 1,
                          .rad = 1e-5,
                          .sz = rad,
                          .lrrad = 1e-5,
                          .gfr = rand() % 64,
                          .gr = 0.65f + 0.1f * rad,
                          .wsp = (2 * ((float)rand() / RAND_MAX) - 1) * 0.0225f,
                          .sx = sx,
                          .sy = sy,
                          .origin = (cmd == 'b') ? FOOD_ORIGIN_BOOST
                                                 : FOOD_ORIGIN_DEATH}));
  } else if (cmd == 'c' || cmd == 'C' || cmd == '<') {
    int id;
    int ebid = -1;
    int sx, sy, rx, ry;
    if (cmd == 'c' && dlen == 2 || cmd == '<' && dlen == 4 ||
        cmd == 'C' && dlen == 2) {
      sx = gdata->data.lfvsx;
      sy = gdata->data.lfvsy;
    } else {
      sx = a[m];
      m++;
      sy = a[m];
      m++;
      gdata->data.lfvsx = sx;
      gdata->data.lfvsy = sy;
    }
    rx = a[m];
    m++;
    ry = a[m];
    m++;
    id = sx << 24 | sy << 16 | rx << 8 | ry;
    if (cmd == '<') {
      ebid = a[m] << 8 | a[m + 1];
      m += 2;
      gdata->data.lfesid = ebid;
    } else if (cmd == 'C')
      ebid = gdata->data.lfesid;

    int cm1 = (int)tdarray_length(gdata->data.foods) - 1;
    for (int i = cm1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;
      if (fo->id == id) {
        fo->eaten = true;
#ifdef ANDROID
        if (ebid >= 0 && ebid == gdata->data.snake_id && !gdata->data.dead &&
            !gdata->preview_active) {
          float t = (fo->sz - 0.209f) / (0.652f - 0.209f);
          t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
          android_jni_audio_event(AJNI_AUDIO_EAT, (int)((0.15f + 0.85f * t) * 1000.0f));
        }
#endif
        if (ebid >= 0) {
          fo->ebid = ebid;
          fo->eaten_fr = 0;
        } else {
          if (i != cm1) {
            gdata->data.foods[i] = gdata->data.foods[cm1];
          }
          tdarray_pop(gdata->data.foods);
          cm1--;
        }
        id = -1;
        break;
      }
    }
  } else if (cmd == 'w') {
    int xx = a[m];
    m++;
    int yy = a[m];
    m++;

    int cm1 = (int)tdarray_length(gdata->data.foods) - 1;
    for (int i = cm1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;
      if (fo->sx == xx)
        if (fo->sy == yy) {
          if (i != cm1) {
            gdata->data.foods[i] = gdata->data.foods[cm1];
          }
          tdarray_pop(gdata->data.foods);
          cm1--;
        }
    }
  } else if (cmd == 'j') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    float xx = 1 + (a[m] << 8 | a[m + 1]) * 3;
    m += 2;
    float yy = 1 + (a[m] << 8 | a[m + 1]) * 3;
    m += 2;
    prey* pr = NULL;
    int preys_len = tdarray_length(gdata->data.preys);
    for (int i = preys_len - 1; i >= 0; i--) {
      if (gdata->data.preys[i].id == id) {
        pr = gdata->data.preys + i;
        break;
      }
    }
    if (pr) {
      float csp = pr->sp * (gdata->data.etm / 8) / 4;
      csp *= gdata->data.lag_mult;
      float ox = pr->xx;
      float oy = pr->yy;
      if (dlen == 15) {
        pr->dir = a[m] - 48;
        m++;
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 11) {
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 12) {
        pr->dir = a[m] - 48;
        m++;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 13) {
        pr->dir = a[m] - 48;
        m++;
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 9) {
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 10) {
        pr->dir = a[m] - 48;
        m++;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 8) {
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      }
      pr->xx = xx + cosf(pr->ang) * csp;
      pr->yy = yy + sinf(pr->ang) * csp;
      float dx = pr->xx - ox;
      float dy = pr->yy - oy;
      int k = pr->fpos;
      for (int j = 0; j < GD_EEZ; j++) {
        pr->fxs[k] -= dx * gdata->data.xfas[j];
        pr->fys[k] -= dy * gdata->data.xfas[j];
        k++;
        if (k >= GD_EEZ) k = 0;
      }
      pr->fx = pr->fxs[pr->fpos];
      pr->fy = pr->fys[pr->fpos];
      pr->ftg = GD_EEZ;
    }
  } else if (cmd == 'y') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    if (dlen == 2) {
      int preys_len = tdarray_length(gdata->data.preys);
      for (int i = preys_len - 1; i >= 0; i--) {
        prey* pr = gdata->data.preys + i;
        if (pr->id == id) {
          tdarray_remove(gdata->data.preys, i);
          break;
        }
      }
    }
    else if (dlen == 4) {
      int ebid = a[m] << 8 | a[m + 1];
      m += 2;
      int preys_len = tdarray_length(gdata->data.preys);
      for (int i = preys_len - 1; i >= 0; i--) {
        prey* pr = gdata->data.preys + i;
        if (pr->id == id) {
          pr->eaten = true;
          pr->ebid = ebid;
          if (get_snake(gdata, ebid))
            pr->eaten_fr = 0;
          else {
            tdarray_remove(gdata->data.preys, i);
          }
          break;
        }
      }
    } else {
      int cv = a[m];
      m++;
      float xx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float yy = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float rad = a[m] / 5.0f;
      m++;
      int dir = a[m] - 48;
      m++;
      float wang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float ang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float speed = (a[m] << 8 | a[m + 1]) / 1E3;
      m += 2;

      tdarray_push(&gdata->data.preys, (&(prey){
        .id = id,
        .xx = xx,
        .yy = yy,
        .rad = 1e-5,
        .sz = rad,
        .cv = cv % NUM_COLOR_GROUPS,
        .dir = dir,
        .wang = wang,
        .ang = ang,
        .sp = speed,
        .gfr = rand() % 64,
        .gr = 0.5f + ((float)rand() / (float)RAND_MAX) * 0.15f + 0.1f * 6,
        .cv2 = GLM_MIN(NUM_PREY_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_PREY_SIZES * rad / 9)))
      }));
    }
  } else if (cmd == 'M') {
    int sz = a[m] << 8 | a[m + 1];
    m += 2;
    if (sz > MAX_MINIMAP_SIZE) sz = MAX_MINIMAP_SIZE;
    if (gdata->data.mmsz != sz) gdata->data.mmsz = sz;

    for (int row = 0; row < gdata->data.mmsz; row++)
      memset(gdata->data.mm_data + row * MAX_MINIMAP_SIZE, 0, gdata->data.mmsz);

    int i;
    int k = 0;
    int xx = gdata->data.mmsz - 1;
    int yy = gdata->data.mmsz - 1;
    while (m < alen) {
      if (yy < 0) break;
      k = a[m++];
      if (k >= 128) {
        if (k == 255)
          k = 126 * a[m++];
        else
          k -= 128;
        for (i = 0; i < k; i++) {
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
      } else
        for (i = 0; i < 7; i++) {
          if ((k & gdata->u_m[i]) > 0) {
            gdata->data.mm_data[yy * MAX_MINIMAP_SIZE + xx] = 255;
          }
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
    }
    if (!gdata->data.mmgad) {
      gdata->data.mmgad = true;
    }
  } else if (cmd == 'V') {
    int i;
    int j;
    int k = 0;
    int xx = gdata->data.mmsz - 1;
    int yy = gdata->data.mmsz - 1;
    while (m < alen) {
      if (yy < 0) break;
      k = a[m++];
      if (k >= 128) {
        if (k == 255)
          k = 126 * a[m++];
        else
          k -= 128;
        for (i = 0; i < k; i++) {
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
      } else
        for (i = 0; i < 7; i++) {
          if ((k & gdata->u_m[i]) > 0) {
            j = yy * MAX_MINIMAP_SIZE + xx;
            if (gdata->data.mm_data[j] == 255) {
              gdata->data.mm_data[j] = 0;
            } else {
              gdata->data.mm_data[j] = 255;
            }
          }
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
    }
  } else if (cmd == 'l') {
    gdata->data.gotlb = true;

    gdata->data.lb_pos = a[m];
    int pos = 0;
    m++;
    gdata->data.rank = a[m] << 8 | a[m + 1];
    m += 2;
    gdata->data.slither_count = a[m] << 8 | a[m + 1];
    m += 2;

    while (m < alen) {
      pos++;
      int sct = a[m] << 8 | a[m + 1];
      m += 2;
      float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
      m += 3;
      gdata->data.lb.entries[pos - 1].score = (int) floorf((gdata->data.fpsls[sct] + fam / gdata->data.fmlts[sct] - 1) * 15 - 5) / 1;
      gdata->data.lb.entries[pos - 1].cv = a[m] % 9;
      m++;
      int nl = a[m];
      m++;
      if (gdata->data.lb_pos == pos) {
        memcpy(gdata->data.lb.entries[pos - 1].nickname, usrs->nickname, MAX_NICKNAME_LEN + 1);
      } else {
        char nk[MAX_NICKNAME_LEN + 1] = {0};
        size_t cp_len = GLM_MIN(nl, MAX_NICKNAME_LEN);
        memcpy(gdata->data.lb.entries[pos - 1].nickname, a + m, cp_len);
        gdata->data.lb.entries[pos - 1].nickname[cp_len] = '\0';
      }
      m += nl;
    }
  } else if (cmd == 'k') {
    /* Some servers send a burst of fake kills right after you join.
       Ignore every kill in the first KILL_JOIN_IGNORE_MS after joining:
       no kill count, no stats, no kill sound and no screenshot. */
    const unsigned long long kill_now = (unsigned long long)mg_millis();
    const bool join_burst =
        gdata->data.join_ms != 0 &&
        kill_now - gdata->data.join_ms < KILL_JOIN_IGNORE_MS;
    if (!join_burst) {
      gdata->data.kills++;
      if (!gdata->preview_active) {
        lifetime_stats_add_kill();
        lifetime_stats_note_match_kills(gdata->data.kills);
      }
#ifdef ANDROID
      if (!gdata->preview_active && gdata->curr_screen == PLAYING)
        android_jni_capture_confirmed_kill();
      if (!gdata->preview_active && gdata->curr_screen == PLAYING)
        android_jni_audio_event(AJNI_AUDIO_KILL, 0);
#endif
    }
  } else if (cmd == 'v') {
#ifdef ANDROID
    if (!gdata->preview_active) android_jni_audio_event(AJNI_AUDIO_DIE, 0);
#endif
    gdata->data.follow_view = false;
    gdata->data.lview_xx = gdata->data.view_xx;
    gdata->data.lview_yy = gdata->data.view_yy;

    if (!gdata->preview_active) {
      usrs->kills = gdata->data.kills;
      usrs->score = gdata->data.score;
      usrs->play_time = gdata->data.play_etm;

      save_user_settings(usrs);
      lifetime_stats_save_if_dirty();
    }

    if (usrs->instant_restart) {
      gdata->restart_req = true;
      c->is_closing = true;
    } else if (usrs->instant_death) {
      gdata->suppress_reconnect = true;
      gdata->restart_req = false;
      c->is_closing = true;
    }
  }
}

void server_callback(struct mg_connection* c, int ev, void* ev_data) {
  tenv* env = c->fn_data;
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;

  if (c != gdata->connection) {
    if (ev == MG_EV_ERROR || ev == MG_EV_CLOSE) c->is_closing = true;
    return;
  }

  if (ev == MG_EV_OPEN) {
    DLOG("conn: TCP connected");
    net_log_join("MG_EV_OPEN addr=%s", env->usr->usrs.server_address);
    printf("Connection opened\n");
  } else if (ev == MG_EV_CONNECT) {
    DLOG("conn: TCP connect done (tls=%d)", (int)gdata->conn_tls);
    net_log_join("MG_EV_CONNECT tls=%d", (int)gdata->conn_tls);
    if (c->is_tls && gdata->conn_tls) {
      struct mg_tls_opts tls = {.skip_verification = 1};
      mg_tls_init(c, &tls);
    }
  } else if (ev == MG_EV_WS_OPEN) {
    DLOG("conn: WebSocket opened!");
    printf("Connection established\n");
    gdata->ws_opened = true;
    if (gdata->conn_tls) {
      snprintf(gdata->tls_pref_addr, sizeof gdata->tls_pref_addr, "%s",
               env->usr->usrs.server_address);
    } else if (!strcmp(gdata->tls_pref_addr, env->usr->usrs.server_address)) {
      gdata->tls_pref_addr[0] = 0;
    }

    net_log_join("MG_EV_WS_OPEN addr=%s tls=%d", env->usr->usrs.server_address, (int)gdata->conn_tls);
    {
      uint8_t p1[1] = {1};
      uint8_t p2[2] = {'c', 0};
      mg_ws_send(c, p1, 1, WEBSOCKET_OP_BINARY);
      mg_ws_send(c, p2, 2, WEBSOCKET_OP_BINARY);
    }
  } else if (ev == MG_EV_WS_MSG) {
    struct mg_ws_message* msg = (struct mg_ws_message*)ev_data;
    gdata->network_rx_bytes += msg->data.len;
    if (msg->data.len == 0) return;
    uint8_t* a = (uint8_t*)msg->data.buf;
    int m = 0;
    if (a[m] < 32) {
      int l = msg->data.len;
      while (m < l) {
        int len;
        if (a[m] < 32) {
          if (l - m < 2) break;
          len = a[m] << 8 | a[m + 1];
          m += 2;
        } else {
          len = a[m] - 32;
          m++;
        }
        if (len <= 0 || len > l - m) break;
        uint8_t* a2 = a + m;
        got_packet(env, a2, len);
        m += len;
      }
    } else {
      uint8_t* a2 = a + m;
      int len = msg->data.len - m;
      got_packet(env, a2, len);
    }
  } else if (ev == MG_EV_ERROR) {
    DLOG("conn error: %s", (char*)ev_data);
    net_log_join("MG_EV_ERROR: %s", ev_data ? (char*)ev_data : "unknown");
    printf("Connection error: %s, closing connection...\n", (char*)ev_data);
    c->is_closing = true;
  } else if (ev == MG_EV_CLOSE) {
    DLOG("conn closed (ws_opened=%d, connected=%d)", (int)gdata->ws_opened,
         (int)(gdata->conn == CONNECTED));
    net_log_join("MG_EV_CLOSE ws_opened=%d connected=%d",
                 (int)gdata->ws_opened, (int)(gdata->conn == CONNECTED));
    printf("Connection closed\n");
    if (gdata->connection == c) gdata->connection = NULL;
    gdata->closed = true;
#ifdef ANDROID
    if (!gdata->preview_active) android_jni_audio_event(AJNI_AUDIO_GAME_STOP, 0);
#endif
  }
}
