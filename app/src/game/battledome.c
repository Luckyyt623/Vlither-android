#include "battledome.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "../network/server.h"
#include "../user.h"
#ifdef ANDROID
#include "../android_path.h"
#endif

unsigned long long bd_now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long long)ts.tv_sec * 1000ULL +
         (unsigned long long)ts.tv_nsec / 1000000ULL;
}

/* ------------------------------------------------------------------------ */
/* Player-added servers                                                     */
/* ------------------------------------------------------------------------ */
static char s_servers[BD_USER_SERVER_MAX][BD_USER_SERVER_LEN];
static int s_count;
static bool s_loaded;

static void bd_path(char* out, size_t n) {
#ifdef ANDROID
  android_build_path(out, (int)n, "battledome_servers.txt");
#else
  snprintf(out, n, "battledome_servers.txt");
#endif
}

/* "ws://1.2.3.4:444/" -> "1.2.3.4:444"; returns false if it is not valid. */
static bool bd_normalize(const char* in, char* out, size_t cap) {
  if (!in) return false;
  while (isspace((unsigned char)*in)) in++;
  if (!strncasecmp(in, "wss://", 6)) in += 6;
  else if (!strncasecmp(in, "ws://", 5)) in += 5;
  size_t n = 0;
  for (; *in && *in != '/' && !isspace((unsigned char)*in); in++) {
    unsigned char c = (unsigned char)tolower((unsigned char)*in);
    if (!(isalnum(c) || c == '.' || c == '-' || c == ':')) return false;
    if (n + 1 >= cap) return false;
    out[n++] = (char)c;
  }
  out[n] = 0;
  if (*in != '/') { /* only spaces may follow the address (a /path is ignored) */
    while (isspace((unsigned char)*in)) in++;
    if (*in) return false;
  }
  if (n < 3 || out[0] == ':') return false;
  const char* colon = strchr(out, ':');
  if (colon) {
    if (strchr(colon + 1, ':')) return false;
    int digits = 0;
    for (const char* p = colon + 1; *p; p++) {
      if (!isdigit((unsigned char)*p)) return false;
      digits++;
    }
    if (digits < 1 || digits > 5) return false;
  }
  return true;
}

static void bd_save(void) {
  char path[512];
  bd_path(path, sizeof path);
  FILE* f = fopen(path, "w");
  if (!f) return;
  for (int i = 0; i < s_count; i++) fprintf(f, "%s\n", s_servers[i]);
  fclose(f);
}

static void bd_load(void) {
  if (s_loaded) return;
  s_loaded = true;
  s_count = 0;
  char path[512];
  bd_path(path, sizeof path);
  FILE* f = fopen(path, "r");
  if (!f) return;
  char line[128];
  while (s_count < BD_USER_SERVER_MAX && fgets(line, sizeof line, f)) {
    char norm[BD_USER_SERVER_LEN];
    if (bd_normalize(line, norm, sizeof norm))
      snprintf(s_servers[s_count++], BD_USER_SERVER_LEN, "%s", norm);
  }
  fclose(f);
}

int bd_user_server_count(void) {
  bd_load();
  return s_count;
}

const char* bd_user_server_get(int index) {
  bd_load();
  return (index >= 0 && index < s_count) ? s_servers[index] : "";
}

bool bd_user_server_add(const char* text) {
  bd_load();
  char norm[BD_USER_SERVER_LEN];
  if (s_count >= BD_USER_SERVER_MAX || !bd_normalize(text, norm, sizeof norm))
    return false;
  for (int i = 0; i < s_count; i++)
    if (!strcmp(s_servers[i], norm)) return false;
  snprintf(s_servers[s_count++], BD_USER_SERVER_LEN, "%s", norm);
  bd_save();
  return true;
}

void bd_user_server_remove(int index) {
  bd_load();
  if (index < 0 || index >= s_count) return;
  for (int i = index; i < s_count - 1; i++)
    memcpy(s_servers[i], s_servers[i + 1], BD_USER_SERVER_LEN);
  s_count--;
  bd_save();
}

/* "ip:port" matches an entry "ip:port"; an entry without a port matches the
 * host on any port. */
bool bd_user_server_match(const char* server_address) {
  bd_load();
  if (!server_address || !server_address[0]) return false;
  char addr[BD_USER_SERVER_LEN];
  if (!bd_normalize(server_address, addr, sizeof addr)) return false;
  char host[BD_USER_SERVER_LEN];
  snprintf(host, sizeof host, "%s", addr);
  char* colon = strchr(host, ':');
  if (colon) *colon = 0;
  for (int i = 0; i < s_count; i++) {
    if (!strcmp(s_servers[i], addr)) return true;
    if (!strchr(s_servers[i], ':') && !strcmp(s_servers[i], host)) return true;
  }
  return false;
}

bool bd_is_battledome_server(tenv* env, const char* server_address) {
  if (!server_address || !server_address[0]) return false;
  return server_is_custom_server(env, server_address) ||
         bd_user_server_match(server_address);
}
