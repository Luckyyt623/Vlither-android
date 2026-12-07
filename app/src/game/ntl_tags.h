#ifndef NTL_TAGS_H
#define NTL_TAGS_H

#include <stdbool.h>
#include <thermite.h>

#include "snake.h"

void ntl_tags_init(tenv *env);
void ntl_tags_update(tenv *env);
void ntl_tags_destroy(tenv *env);

bool ntl_tags_handle_command(const char *input);

bool ntl_tags_select_public(int id);
bool ntl_tags_request_private(int id, const char *password);
void ntl_tags_disable(void);
bool ntl_tags_has_active(void);
void ntl_tags_skin_panel(tenv *env);
int ntl_tags_preview_id(void);
void ntl_tags_draw_preview(tenv *env, int id, float head_x, float head_y,
                           float angle, float preview_snake_scale);

/* Draw one NTL atlas sprite (e.g. a default-skin antenna bulb) as a rotated
 * quad. (x0,y0,w,h) is the sprite rect in screen pixels relative to `origin`
 * before rotating by `ang` around it. Returns false when the atlas or the tag
 * is unavailable so the caller can fall back to its own drawing. */
bool ntl_tags_draw_bulb(tenv *env, int tag_id, float ox, float oy, float ang,
                        float x0, float y0, float w, float h, float alpha);

/* Optional extra skin art that is not part of the NTL atlas. Drop the files
 * in app/res/textures/ to enable them; callers fall back to drawn shapes when
 * this returns false. */
enum { NTL_SKIN_IMG_JMOU = 0, NTL_SKIN_IMG_SEST = 1, NTL_SKIN_IMG_COUNT };
bool ntl_tags_draw_skin_image(tenv *env, int which, float ox, float oy,
                              float ang, float x0, float y0, float w, float h,
                              float alpha);

bool ntl_tags_is_packet_tag(int id);
bool ntl_tags_is_protected_tag(int id);
bool ntl_tags_exists(int id);

void ntl_tags_begin_frame(void);
void ntl_tags_draw(tenv *env, snake *o, float alpha,
                   float viewport_half_w, float viewport_half_h);

#endif
