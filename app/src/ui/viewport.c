#include "viewport.h"
#include <math.h>

#include "../user.h"

void ui_viewport_init(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;

  usr->viewport_widget.scene = malloc(ctx->fif * sizeof(VkDescriptorSet));
  for (int i = 0; i < ctx->fif; i++)
    usr->viewport_widget.scene[i] = igImplVulkan_AddTexture(
        usr->r->linear_sampler, usr->r->images[i].color_view_alpha,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void ui_viewport(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  ImGuiStyle* style = igGetStyle();

  ImDrawList_AddImage(
      igGetBackgroundDrawList(igGetMainViewport()),
      (ImTextureRef){
          NULL, (ImTextureID)usr->viewport_widget.scene[ctx->current_frame]},
      (ImVec2){}, (ImVec2){ctx->size[0], ctx->size[1]},
      (ImVec2){0, 0}, (ImVec2){1, 1}, igGetColorU32_Vec4((ImVec4){1, 1, 1, 1}));
}

void ui_viewport_resize(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  float rs = 1.0f;
  if (usr->usrs.ultra_low_graphics) {
    int pct = usr->usrs.ulg_render_scale_pct;
    if (pct < 50) pct = 50;
    if (pct > 100) pct = 100;
    rs = pct / 100.0f;
  }
  ivec2 target = {
      (int)fmaxf(64.0f, roundf((float)ctx->size[0] * rs)),
      (int)fmaxf(64.0f, roundf((float)ctx->size[1] * rs))
  };
  if (usr->r->size[0] == target[0] && usr->r->size[1] == target[1]) return;
  renderer_resize(usr->r, ctx, target);
  for (int i = 0; i < ctx->fif; i++)
    igImplVulkan_RemoveTexture(usr->viewport_widget.scene[i]);
  for (int i = 0; i < ctx->fif; i++)
    usr->viewport_widget.scene[i] = igImplVulkan_AddTexture(
        usr->r->linear_sampler, usr->r->images[i].color_view_alpha,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void ui_viewport_destroy(tenv* env) {
  tuser_data* usr = env->usr;
  free(usr->viewport_widget.scene);
}
