#ifndef NET_LOG_H
#define NET_LOG_H

#include <stdint.h>

void net_log_init(void);
void net_log_join(const char* fmt, ...);
void net_log_packet(const char* dir, const uint8_t* data, int len);
const char* net_log_get_dir(void);

#endif
