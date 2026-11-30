#include "net_log.h"

#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifdef ANDROID
#include "android_path.h"
#endif

#define NET_LOG_LINES 300
#define NET_LOG_LINE_LEN 200

static char g_lines[NET_LOG_LINES][NET_LOG_LINE_LEN];
static int g_head = 0;  /* index of the oldest line */
static int g_count = 0;
static bool g_legacy_cleaned = false;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* Older versions wrote server_join_*.log and packets_*.log into the phone's
 * storage. Remove those leftovers once so no log files stay on the phone. */
static void remove_legacy_in_dir(const char* dir) {
  if (!dir || !dir[0]) return;
  DIR* d = opendir(dir);
  if (!d) return;
  struct dirent* ent;
  while ((ent = readdir(d)) != NULL) {
    const char* name = ent->d_name;
    size_t n = strlen(name);
    if (n < 5 || strcmp(name + n - 4, ".log") != 0) continue;
    if (strncmp(name, "server_join_", 12) != 0 &&
        strncmp(name, "packets_", 8) != 0)
      continue;
    char full[640];
    snprintf(full, sizeof full, "%s/%s", dir, name);
    unlink(full);
  }
  closedir(d);
}

static void remove_legacy_files(void) {
  if (g_legacy_cleaned) return;
  g_legacy_cleaned = true;
#ifdef ANDROID
  const char* ext = android_get_external_files_dir();
  const char* intl = android_get_files_dir();
  char buf[512];
  remove_legacy_in_dir("/storage/emulated/0/Android/data/Vlither");
  remove_legacy_in_dir("/sdcard/Android/data/Vlither");
  if (ext && ext[0]) {
    snprintf(buf, sizeof buf, "%s/Vlither", ext);
    remove_legacy_in_dir(buf);
  }
  if (intl && intl[0]) {
    snprintf(buf, sizeof buf, "%s/Vlither", intl);
    remove_legacy_in_dir(buf);
  }
#else
  remove_legacy_in_dir("Vlither_logs");
#endif
}

void net_log_init(void) {
  pthread_mutex_lock(&g_lock);
  remove_legacy_files();
  pthread_mutex_unlock(&g_lock);
}

void net_log_join(const char* fmt, ...) {
  if (!fmt) return;

  struct timeval tv;
  gettimeofday(&tv, NULL);
  struct tm tm_now;
  localtime_r(&tv.tv_sec, &tm_now);

  char line[NET_LOG_LINE_LEN];
  int off = snprintf(line, sizeof line, "[%02d:%02d:%02d.%03d] ",
                     tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec,
                     (int)(tv.tv_usec / 1000));
  if (off < 0 || off >= (int)sizeof line) return;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line + off, sizeof line - (size_t)off, fmt, ap);
  va_end(ap);

  /* Plain ASCII only: keeps the text safe for the screen and for sharing. */
  for (char* p = line; *p; ++p)
    if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E) *p = '?';

  pthread_mutex_lock(&g_lock);
  remove_legacy_files();
  int slot;
  if (g_count < NET_LOG_LINES) {
    slot = (g_head + g_count) % NET_LOG_LINES;
    ++g_count;
  } else {
    slot = g_head;
    g_head = (g_head + 1) % NET_LOG_LINES;
  }
  memcpy(g_lines[slot], line, sizeof line);
  pthread_mutex_unlock(&g_lock);
}

int net_log_count(void) {
  pthread_mutex_lock(&g_lock);
  int n = g_count;
  pthread_mutex_unlock(&g_lock);
  return n;
}

size_t net_log_snapshot(char* out, size_t out_size) {
  if (!out || out_size == 0) return 0;
  size_t len = 0;
  out[0] = '\0';
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < g_count; ++i) {
    const char* s = g_lines[(g_head + i) % NET_LOG_LINES];
    size_t n = strlen(s);
    if (len + n + 2 > out_size) break;
    memcpy(out + len, s, n);
    len += n;
    out[len++] = '\n';
    out[len] = '\0';
  }
  pthread_mutex_unlock(&g_lock);
  return len;
}

void net_log_clear(void) {
  pthread_mutex_lock(&g_lock);
  g_head = 0;
  g_count = 0;
  pthread_mutex_unlock(&g_lock);
}
