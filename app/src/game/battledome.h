#ifndef BATTLEDOME_H
#define BATTLEDOME_H

#include <stdbool.h>
#include <stddef.h>
#include <thermite.h>

#define BD_USER_SERVER_MAX 16
#define BD_USER_SERVER_LEN 48

/* Monotonic clock in milliseconds. */
unsigned long long bd_now_ms(void);

/* True for the built-in Battledome servers and for servers the player added. */
bool bd_is_battledome_server(tenv* env, const char* server_address);

/* Servers added by the player (saved in battledome_servers.txt). */
bool bd_user_server_match(const char* server_address);
int bd_user_server_count(void);
const char* bd_user_server_get(int index);
bool bd_user_server_add(const char* text); /* false: invalid, duplicate or full */
void bd_user_server_remove(int index);

#endif
