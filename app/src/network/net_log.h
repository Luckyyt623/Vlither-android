#ifndef NET_LOG_H
#define NET_LOG_H

#include <stddef.h>

/* Server-joining log. Lives in memory only: nothing is written to the phone
 * and it is gone when the game restarts. */
void net_log_init(void);
void net_log_join(const char* fmt, ...);

/* Number of stored lines. */
int net_log_count(void);
/* Copies all lines (oldest first, '\n' separated) into out. Returns length. */
size_t net_log_snapshot(char* out, size_t out_size);
/* Deletes every stored line. */
void net_log_clear(void);

#endif
