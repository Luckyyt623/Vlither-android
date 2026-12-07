#ifndef UI_OVERLAY_H
#define UI_OVERLAY_H

#include <stdbool.h>
#include <thermite.h>

void ui_overlay(tenv* env);
void ntl_histogram_record(double now_ms, bool force, float pong_ms,
                          bool has_pong, bool playing, bool connected,
                          float fps_val, float ping_val);

#endif
