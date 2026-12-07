#ifndef LOCAL_TAGS_H
#define LOCAL_TAGS_H

#include <stdbool.h>
#include <thermite.h>
#include "snake.h"

void local_tags_init(tenv* env);
void local_tags_update(tenv* env);
void local_tags_destroy(tenv* env);

void local_tags_skin_panel(tenv* env);
bool local_tags_has_active(void);
void local_tags_clear_active(void);
void local_tags_draw(tenv* env, snake* o, float alpha, float mww2, float mhh2);
void local_tags_draw_preview(tenv* env, float head_x, float head_y, float ang,
                             float scale);

#endif
