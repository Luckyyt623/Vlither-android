#include "net_log.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifdef ANDROID
#include "android_path.h"
#endif

static char g_log_dir[512] = "";
static char g_current_date[16] = "";
static FILE* g_join_fp = NULL;
static FILE* g_pkt_fp = NULL;
static bool g_dir_ready = false;

static bool ensure_dir_writable(const char* path) {
  if (!path || !path[0]) return false;
  char tmp[512];
  snprintf(tmp, sizeof tmp, "%s", path);
  size_t len = strlen(tmp);
  if (len == 0) return false;
  if (tmp[len - 1] == '/') tmp[len - 1] = '\0';

  for (char* p = tmp + 1; *p; ++p) {
    if (*p == '/') {
      *p = '\0';
      mkdir(tmp, 0775);
      *p = '/';
    }
  }
  if (mkdir(tmp, 0775) != 0 && errno != EEXIST) return false;

  char probe[560];
  snprintf(probe, sizeof probe, "%s/.write_test", tmp);
  FILE* f = fopen(probe, "a");
  if (!f) return false;
  fclose(f);
  unlink(probe);
  return true;
}

static void resolve_log_dir(void) {
  if (g_dir_ready) return;

#ifdef ANDROID
  const char* ext = android_get_external_files_dir();
  const char* intl = android_get_files_dir();

  const char* candidates[4] = {
      "/storage/emulated/0/Android/data/Vlither",
      "/sdcard/Android/data/Vlither",
      NULL,
      NULL,
  };
  char ext_buf[512] = "";
  char int_buf[512] = "";
  if (ext && ext[0]) {
    snprintf(ext_buf, sizeof ext_buf, "%s/Vlither", ext);
    candidates[2] = ext_buf;
  }
  if (intl && intl[0]) {
    snprintf(int_buf, sizeof int_buf, "%s/Vlither", intl);
    candidates[3] = int_buf;
  }

  for (int i = 0; i < 4; ++i) {
    if (candidates[i] && ensure_dir_writable(candidates[i])) {
      snprintf(g_log_dir, sizeof g_log_dir, "%s", candidates[i]);
      g_dir_ready = true;
      return;
    }
  }
#else
  if (ensure_dir_writable("Vlither_logs")) {
    snprintf(g_log_dir, sizeof g_log_dir, "Vlither_logs");
    g_dir_ready = true;
    return;
  }
#endif
}

static void cleanup_old_logs(time_t now, const char* today_str) {
  if (!g_dir_ready || !g_log_dir[0]) return;
  DIR* d = opendir(g_log_dir);
  if (!d) return;

  struct dirent* ent;
  while ((ent = readdir(d)) != NULL) {
    const char* name = ent->d_name;
    if (name[0] == '.') continue;
    size_t nlen = strlen(name);
    if (nlen < 4 || strcmp(name + nlen - 4, ".log") != 0) continue;

    char full[640];
    snprintf(full, sizeof full, "%s/%s", g_log_dir, name);

    bool remove_file = false;
    /* Keep only today's log files and anything modified within the last 24h */
    if (strstr(name, today_str) == NULL) {
      struct stat st;
      if (stat(full, &st) == 0) {
        if (difftime(now, st.st_mtime) >= 86400.0) {
          remove_file = true;
        }
      } else {
        remove_file = true;
      }
      /* Also remove any previous day's server_join_ or packets_ log */
      if (strncmp(name, "server_join_", 12) == 0 ||
          strncmp(name, "packets_", 8) == 0) {
        remove_file = true;
      }
    }

    if (remove_file) {
      unlink(full);
    }
  }
  closedir(d);
}

static void ensure_open_files(struct tm* tm_now, time_t now) {
  resolve_log_dir();
  if (!g_dir_ready) return;

  char date_buf[16];
  snprintf(date_buf, sizeof date_buf, "%04d-%02d-%02d", tm_now->tm_year + 1900,
           tm_now->tm_mon + 1, tm_now->tm_mday);

  if (strcmp(g_current_date, date_buf) == 0 && g_join_fp && g_pkt_fp) return;

  if (g_join_fp) {
    fclose(g_join_fp);
    g_join_fp = NULL;
  }
  if (g_pkt_fp) {
    fclose(g_pkt_fp);
    g_pkt_fp = NULL;
  }

  snprintf(g_current_date, sizeof g_current_date, "%s", date_buf);
  cleanup_old_logs(now, g_current_date);

  char join_path[640];
  char pkt_path[640];
  snprintf(join_path, sizeof join_path, "%s/server_join_%s.log", g_log_dir,
           g_current_date);
  snprintf(pkt_path, sizeof pkt_path, "%s/packets_%s.log", g_log_dir,
           g_current_date);

  g_join_fp = fopen(join_path, "a");
  if (g_join_fp) setvbuf(g_join_fp, NULL, _IOLBF, 2048);

  g_pkt_fp = fopen(pkt_path, "a");
  if (g_pkt_fp) setvbuf(g_pkt_fp, NULL, _IOLBF, 4096);
}

static void get_now(struct tm* out_tm, int* out_ms, time_t* out_t) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  *out_t = tv.tv_sec;
  *out_ms = (int)(tv.tv_usec / 1000);
  localtime_r(&tv.tv_sec, out_tm);
}

void net_log_init(void) {
  struct tm tm_now;
  int ms = 0;
  time_t now = 0;
  get_now(&tm_now, &ms, &now);
  ensure_open_files(&tm_now, now);
  if (g_join_fp) {
    fprintf(g_join_fp, "[%02d:%02d:%02d.%03d] === log initialized (%s) ===\n",
            tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec, ms, g_log_dir);
    fflush(g_join_fp);
  }
}

const char* net_log_get_dir(void) {
  resolve_log_dir();
  return g_log_dir;
}

void net_log_join(const char* fmt, ...) {
  if (!fmt) return;
  struct tm tm_now;
  int ms = 0;
  time_t now = 0;
  get_now(&tm_now, &ms, &now);
  ensure_open_files(&tm_now, now);
  if (!g_join_fp) return;

  fprintf(g_join_fp, "[%02d:%02d:%02d.%03d] ", tm_now.tm_hour, tm_now.tm_min,
          tm_now.tm_sec, ms);
  va_list ap;
  va_start(ap, fmt);
  vfprintf(g_join_fp, fmt, ap);
  va_end(ap);
  fputc('\n', g_join_fp);
  fflush(g_join_fp);
}

void net_log_packet(const char* dir, const uint8_t* data, int len) {
  if (!data || len <= 0) return;
  struct tm tm_now;
  int ms = 0;
  time_t now = 0;
  get_now(&tm_now, &ms, &now);
  ensure_open_files(&tm_now, now);
  if (!g_pkt_fp) return;

  uint8_t op = data[0];
  char op_ch = isprint((unsigned char)op) ? (char)op : '.';

  fprintf(g_pkt_fp, "[%02d:%02d:%02d.%03d] %s op='%c'(0x%02X) len=%d hex=",
          tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec, ms,
          dir ? dir : "??", op_ch, (unsigned)op, len);

  int show = len < 48 ? len : 48;
  for (int i = 0; i < show; ++i) {
    fprintf(g_pkt_fp, "%02X%s", (unsigned)data[i], (i + 1 < show) ? " " : "");
  }
  if (len > show) fprintf(g_pkt_fp, " ...");
  fputc('\n', g_pkt_fp);
}
