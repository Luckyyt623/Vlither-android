#ifndef NTL_REPLAY_H
#define NTL_REPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <thermite.h>

void ntl_replay_init(tenv* env);
void ntl_replay_update(tenv* env);
void ntl_replay_destroy(tenv* env);

bool ntl_replay_is_ours_server(const char* server_address);

bool ntl_replay_refresh(void);
void ntl_replay_ensure_loaded(void);
int ntl_replay_count(void);
const char* ntl_replay_status(void);
const char* ntl_replay_last_error(void);
long long ntl_replay_t0_ms_at(int index);
const char* ntl_replay_game_name_at(int index);
const char* ntl_replay_node_name_at(int index);
const char* ntl_replay_winner_at(int index);
int ntl_replay_players_at(int index);

bool ntl_replay_community_refresh(void);
void ntl_replay_community_ensure_loaded(void);
int ntl_replay_community_count(void);
const char* ntl_replay_community_status(void);
const char* ntl_replay_community_title_at(int index);
const char* ntl_replay_community_name_at(int index);
const char* ntl_replay_community_node_at(int index);
int ntl_replay_community_dur_ms_at(int index);
int ntl_replay_community_kills_at(int index);
int ntl_replay_community_deaths_at(int index);
bool ntl_replay_community_has_me_at(int index);
int ntl_replay_community_slithers_at(int index);

int ntl_replay_find_for_event(long long start_ms, int game);

bool ntl_replay_begin(tenv* env, int index, const char* fallback_server,
                      char* server_out, size_t cap);
bool ntl_replay_begin_community(tenv* env, int index,
                                char* server_out, size_t cap);

void ntl_replay_open_ingame_panel(tenv* env);
void ntl_replay_close_ingame_panel(void);
bool ntl_replay_panel_open(void);
void ntl_replay_trigger_quick_clip(tenv* env, bool mp4);
void ntl_replay_on_manual_zoom(void);

bool ntl_replay_busy(void);
bool ntl_replay_active(void);
bool ntl_replay_hide_info(tenv* env);
bool ntl_replay_hide_chat(tenv* env);

void ntl_replay_on_packet(tenv* env, const uint8_t* a, int len);
void ntl_replay_draw(tenv* env);
void ntl_replay_leave(tenv* env);
bool ntl_replay_consume_return_to_events(void);

#endif
