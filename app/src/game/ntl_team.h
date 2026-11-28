#ifndef NTL_TEAM_H
#define NTL_TEAM_H

#include <stdbool.h>
#include <stdint.h>
#include <thermite.h>

void ntl_team_init(tenv* env);
void ntl_team_update(tenv* env);
void ntl_team_draw(tenv* env);
void ntl_team_draw_minimap(tenv* env, float x, float y, float size);
void ntl_team_consume_ui_touch(tenv* env);
void ntl_team_panel(tenv* env);
void ntl_team_destroy(tenv* env);
void ntl_team_system_message(const char* text);
void ntl_team_trigger_sos(void);
/* Makes sure the player's 8-character userid exists (creates it once). */
void ntl_team_ensure_client_id(tenv* env);
bool ntl_team_local_sos_active(void);
int ntl_team_leaderboard_status(const char* nickname, const char* server);
bool ntl_team_send_text(const char* text);
int ntl_team_tag_for_snake(uint16_t ntl_id, const char* server);
bool ntl_team_is_snake_teammate(uint16_t ntl_id, const char* server);
#endif
