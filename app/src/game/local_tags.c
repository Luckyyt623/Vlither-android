#include "local_tags.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef ANDROID
#include "../android_jni.h"
#include "../android_path.h"
#endif
#include "../external/mongoose.h"
#include "../rendering/texture.h"
#include "../user.h"
#include "ntl_tags.h"
#include "tag_cord.h"
#include "vlither_tags.h"

#define LOCAL_TAG_MAX 32
#define LOCAL_TAG_MAX_BYTES (64u * 1024u * 1024u)

typedef struct local_tag_item {
  char filename[96];
  texture* tex;
  VkDescriptorSet ds;
  int width;
  int height;
  bool tried_load;
} local_tag_item;

static struct {
  bool ready;
  tenv* env;
  local_tag_item items[LOCAL_TAG_MAX];
  int count;
  char active_file[96];
  float size_scale;
  double last_scan;
  bool waiting_pick;
  char pending_file[96];
  bool open_replace_popup;
} LT;

static void local_tags_dir(char* out, size_t cap) {
#ifdef ANDROID
  snprintf(out, cap, "%s/local_tags", android_get_files_dir());
#else
  snprintf(out, cap, "local_tags");
#endif
}

static void local_tags_cfg_path(char* out, size_t cap) {
  char dir[384];
  local_tags_dir(dir, sizeof dir);
  snprintf(out, cap, "%s/state.cfg", dir);
}

static void local_tags_ensure_dir(void) {
  char dir[384];
  local_tags_dir(dir, sizeof dir);
#ifdef _WIN32
  _mkdir(dir);
#else
  mkdir(dir, 0755);
#endif
}

static void save_state(void) {
  local_tags_ensure_dir();
  char path[448];
  local_tags_cfg_path(path, sizeof path);
  FILE* f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "size=%.3f\nactive=%s\n", LT.size_scale, LT.active_file);
  fclose(f);
}

static void load_state(void) {
  LT.size_scale = 1.0f;
  LT.active_file[0] = 0;
  char path[448];
  local_tags_cfg_path(path, sizeof path);
  FILE* f = fopen(path, "rb");
  if (!f) return;
  char line[160];
  while (fgets(line, sizeof line, f)) {
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    if (!strncmp(line, "size=", 5)) {
      float v = (float)atof(line + 5);
      if (isfinite(v) && v >= 0.30f && v <= 3.00f) LT.size_scale = v;
    } else if (!strncmp(line, "active=", 7)) {
      snprintf(LT.active_file, sizeof LT.active_file, "%s", line + 7);
    }
  }
  fclose(f);
}

static bool is_tag_filename(const char* name) {
  if (!name || name[0] == '.') return false;
  if (!strcmp(name, "state.cfg")) return false;
  const char* dot = strrchr(name, '.');
  if (!dot) return false;
  return !strcmp(dot, ".img") || !strcmp(dot, ".png") || !strcmp(dot, ".jpg") ||
         !strcmp(dot, ".jpeg") || !strcmp(dot, ".webp");
}

static int find_by_name(const char* name) {
  for (int i = 0; i < LT.count; ++i)
    if (!strcmp(LT.items[i].filename, name)) return i;
  return -1;
}

static void free_item_gpu(local_tag_item* it) {
  if (!it) return;
  if (it->ds) {
    igImplVulkan_RemoveTexture(it->ds);
    it->ds = VK_NULL_HANDLE;
  }
  if (it->tex && LT.env && LT.env->ctx) {
    destroy_texture(LT.env->ctx, it->tex);
    it->tex = NULL;
  }
}

static void load_item_gpu(local_tag_item* it) {
  if (!it || it->tried_load || !LT.env || !LT.env->ctx || !LT.env->usr ||
      !LT.env->usr->r)
    return;
  it->tried_load = true;
  char dir[384], full[512];
  local_tags_dir(dir, sizeof dir);
  snprintf(full, sizeof full, "%s/%s", dir, it->filename);
  FILE* f = fopen(full, "rb");
  if (!f) return;
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return;
  }
  long sz = ftell(f);
  rewind(f);
  if (sz <= 0 || (unsigned long)sz > LOCAL_TAG_MAX_BYTES) {
    fclose(f);
    return;
  }
  unsigned char* buf = (unsigned char*)malloc((size_t)sz);
  if (!buf) {
    fclose(f);
    return;
  }
  size_t rd = fread(buf, 1, (size_t)sz, f);
  fclose(f);
  if (rd != (size_t)sz) {
    free(buf);
    return;
  }
  texture* tex = create_mipmap_texture_from_memory(LT.env->ctx, buf, rd);
  free(buf);
  if (!tex) return;
  VkDescriptorSet ds = igImplVulkan_AddTexture(
      LT.env->usr->r->linear_sampler, tex->view,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  if (!ds) {
    destroy_texture(LT.env->ctx, tex);
    return;
  }
  it->tex = tex;
  it->ds = ds;
  it->width = tex->size[0];
  it->height = tex->size[1];
}

static void scan_dir(void) {
  local_tags_ensure_dir();
  char dir[384];
  local_tags_dir(dir, sizeof dir);
  DIR* d = opendir(dir);
  if (!d) return;
  bool seen[LOCAL_TAG_MAX];
  memset(seen, 0, sizeof seen);
  struct dirent* ent;
  bool added_any = false;
  while ((ent = readdir(d)) != NULL) {
    if (!is_tag_filename(ent->d_name)) continue;
    int idx = find_by_name(ent->d_name);
    if (idx >= 0) {
      seen[idx] = true;
    } else if (LT.count < LOCAL_TAG_MAX) {
      local_tag_item* it = &LT.items[LT.count];
      memset(it, 0, sizeof *it);
      snprintf(it->filename, sizeof it->filename, "%s", ent->d_name);
      seen[LT.count] = true;
      LT.count++;
      added_any = true;
    }
  }
  closedir(d);
  for (int i = LT.count - 1; i >= 0; --i) {
    if (!seen[i]) {
      if (!strcmp(LT.active_file, LT.items[i].filename)) {
        LT.active_file[0] = 0;
        save_state();
      }
      free_item_gpu(&LT.items[i]);
      for (int j = i; j + 1 < LT.count; ++j) LT.items[j] = LT.items[j + 1];
      LT.count--;
    }
  }
  if (added_any) LT.waiting_pick = false;
}

static local_tag_item* active_item(void) {
  if (!LT.active_file[0]) return NULL;
  int idx = find_by_name(LT.active_file);
  if (idx < 0) return NULL;
  local_tag_item* it = &LT.items[idx];
  if (!it->tried_load) load_item_gpu(it);
  return it->ds ? it : NULL;
}

void local_tags_init(tenv* env) {
  memset(&LT, 0, sizeof LT);
  LT.env = env;
  LT.size_scale = 1.0f;
  load_state();
  scan_dir();
  LT.ready = true;
}

void local_tags_update(tenv* env) {
  if (!LT.ready) return;
  LT.env = env;
  double now = mg_millis() / 1000.0;
  bool in_editor = env && env->usr && env->usr->gdata.curr_screen == SKIN_EDITOR;
  if ((in_editor || LT.waiting_pick) && now - LT.last_scan >= 0.4) {
    LT.last_scan = now;
    scan_dir();
  }
}

void local_tags_destroy(tenv* env) {
  (void)env;
  if (!LT.ready) return;
  for (int i = 0; i < LT.count; ++i) free_item_gpu(&LT.items[i]);
  memset(&LT, 0, sizeof LT);
}

bool local_tags_has_active(void) { return active_item() != NULL; }

void local_tags_clear_active(void) {
  if (!LT.ready) return;
  if (LT.active_file[0]) {
    LT.active_file[0] = 0;
    save_state();
  }
}

static void request_activate_local(const char* filename) {
  if (!filename || !filename[0]) return;
  if (ntl_tags_has_active() || vlither_tags_has_active()) {
    snprintf(LT.pending_file, sizeof LT.pending_file, "%s", filename);
    LT.open_replace_popup = true;
  } else {
    snprintf(LT.active_file, sizeof LT.active_file, "%s", filename);
    save_state();
  }
}

void local_tags_skin_panel(tenv* env) {
  if (!LT.ready || !env || !env->usr) return;
  LT.env = env;
  ImGuiStyle* style = igGetStyle();

  igPushTextWrapPos(0.0f);
  igTextWrapped("Local tags load from your storage and only visible to you");
  igPopTextWrapPos();
  igSpacing();

  ImVec2 avail;
  igGetContentRegionAvail(&avail);
  igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.14f, 0.56f, 0.34f, 0.92f});
  if (igButton("Upload tag##lt_up", (ImVec2){avail.x, 0})) {
#ifdef ANDROID
    if (android_jni_request_local_tag_image()) LT.waiting_pick = true;
#else
    scan_dir();
#endif
  }
  igPopStyleColor(1);

  igSpacing();
  igSetNextItemWidth(-1.0f);
  if (igSliderFloat("##lt_size", &LT.size_scale, 0.30f, 3.00f,
                    "Tag size: %.2fx", ImGuiSliderFlags_AlwaysClamp)) {
    save_state();
  }
  igSeparator();

  if (LT.count <= 0) return;

  igGetContentRegionAvail(&avail);
  float gap = style->ItemSpacing.x;
  int cols = avail.x >= 280.0f ? 3 : 2;
  float card_w = fmaxf(68.0f, (avail.x - gap * (float)(cols - 1)) / (float)cols);
  float img_h = card_w * 0.72f;

  int delete_idx = -1;
  for (int i = 0; i < LT.count; ++i) {
    local_tag_item* it = &LT.items[i];
    if (!it->tried_load) load_item_gpu(it);
    if (i % cols != 0) igSameLine(0, gap);

    bool is_act = !strcmp(LT.active_file, it->filename);
    igPushID_Int(70000 + i);
    igPushStyleColor_Vec4(
        ImGuiCol_ChildBg,
        is_act ? (ImVec4){0.10f, 0.30f, 0.20f, 0.92f}
               : (ImVec4){0.08f, 0.10f, 0.14f, 0.85f});
    igPushStyleColor_Vec4(
        ImGuiCol_Border,
        is_act ? (ImVec4){0.24f, 0.92f, 0.54f, 0.95f}
               : (ImVec4){0.28f, 0.34f, 0.44f, 0.45f});
    igPushStyleVar_Float(ImGuiStyleVar_ChildRounding, 8.0f);
    igPushStyleVar_Float(ImGuiStyleVar_ChildBorderSize, is_act ? 2.0f : 1.0f);

    char cid[32];
    snprintf(cid, sizeof cid, "##lt_card_%d", i);
    if (igBeginChild_Str(cid, (ImVec2){card_w, img_h + 36.0f},
                         ImGuiChildFlags_Borders,
                         ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse)) {
      ImVec2 ca;
      igGetContentRegionAvail(&ca);
      if (it->ds && it->width > 0 && it->height > 0) {
        float asp = (float)it->width / (float)it->height;
        float dw = ca.x, dh = img_h - 6.0f;
        if (dw / dh > asp)
          dw = dh * asp;
        else
          dh = dw / asp;
        if (dw < 12.0f) dw = 12.0f;
        if (dh < 12.0f) dh = 12.0f;
        float ox = (ca.x - dw) * 0.5f;
        if (ox > 0.0f) igSetCursorPosX(igGetCursorPosX() + ox);
        ImTextureRef tref = {NULL, (ImTextureID)it->ds};
        if (igImageButton("##lt_img", tref, (ImVec2){dw, dh}, (ImVec2){0, 0},
                          (ImVec2){1, 1}, (ImVec4){0, 0, 0, 0},
                          (ImVec4){1, 1, 1, 1})) {
          if (is_act) {
            LT.active_file[0] = 0;
            save_state();
          } else {
            request_activate_local(it->filename);
          }
        }
      } else {
        if (igButton("Select##lt_sel", (ImVec2){ca.x, img_h - 6.0f})) {
          if (is_act) {
            LT.active_file[0] = 0;
            save_state();
          } else {
            request_activate_local(it->filename);
          }
        }
      }
      igGetContentRegionAvail(&ca);
      float del_w = 26.0f;
      float act_w = fmaxf(32.0f, ca.x - del_w - 4.0f);
      if (igButton(is_act ? "Active##lt_a" : "Use##lt_a", (ImVec2){act_w, 0})) {
        if (is_act) {
          LT.active_file[0] = 0;
          save_state();
        } else {
          request_activate_local(it->filename);
        }
      }
      igSameLine(0, 4.0f);
      if (igButton("X##lt_d", (ImVec2){del_w, 0})) delete_idx = i;
    }
    igEndChild();
    igPopStyleVar(2);
    igPopStyleColor(2);
    igPopID();
  }

  if (delete_idx >= 0 && delete_idx < LT.count) {
    char dir[384], full[512];
    local_tags_dir(dir, sizeof dir);
    snprintf(full, sizeof full, "%s/%s", dir, LT.items[delete_idx].filename);
    remove(full);
    if (!strcmp(LT.active_file, LT.items[delete_idx].filename)) {
      LT.active_file[0] = 0;
      save_state();
    }
    free_item_gpu(&LT.items[delete_idx]);
    for (int j = delete_idx; j + 1 < LT.count; ++j)
      LT.items[j] = LT.items[j + 1];
    LT.count--;
  }

  if (LT.open_replace_popup) {
    igOpenPopup_Str("Replace active tag?##lt_rep", 0);
    LT.open_replace_popup = false;
  }
  if (igBeginPopupModal("Replace active tag?##lt_rep", NULL,
                        ImGuiWindowFlags_AlwaysAutoResize)) {
    igPushTextWrapPos(igGetFontSize() * 20.0f);
    igTextWrapped(
        "Your active NTL, Vlither, or Local tag will disappear after applying "
        "this tag.");
    igPopTextWrapPos();
    igSpacing();
    if (igButton("Apply##lt_rep_ok", (ImVec2){110.0f, 0})) {
      ntl_tags_disable();
      vlither_tags_disable();
      snprintf(LT.active_file, sizeof LT.active_file, "%s", LT.pending_file);
      LT.pending_file[0] = 0;
      save_state();
      igCloseCurrentPopup();
    }
    igSameLine(0, 8.0f);
    if (igButton("Cancel##lt_rep_no", (ImVec2){110.0f, 0})) {
      LT.pending_file[0] = 0;
      igCloseCurrentPopup();
    }
    igEndPopup();
  }
}

static void calc_display_dims(const local_tag_item* it, float scale, float* ow,
                              float* oh) {
  float asp = (it->width > 0 && it->height > 0)
                  ? (float)it->width / (float)it->height
                  : 1.0f;
  float base = 68.0f * scale;
  if (asp >= 1.0f) {
    *ow = base * fminf(asp, 2.6f);
    *oh = *ow / asp;
  } else {
    *oh = base * fminf(1.0f / asp, 2.2f);
    *ow = *oh * asp;
  }
}

void local_tags_draw(tenv* env, snake* o, float alpha, float mww2, float mhh2) {
  if (!LT.ready || !env || !env->usr || !o || o->dead || alpha <= 0.01f) return;
  if (o->id != env->usr->gdata.data.snake_id) return;
  local_tag_item* it = active_item();
  if (!it || !it->ds) return;

  game_data* g = &env->usr->gdata;
  float zoom_scale = env->usr->usrs.tag_size_with_zoom
                         ? GLM_MAX(0.58f, GLM_MIN(1.75f, o->sc * g->data.gsc))
                         : 1.0f;
  float body_scale = zoom_scale * LT.size_scale;
  float width = 0.0f, height = 0.0f;
  calc_display_dims(it, body_scale, &width, &height);
  float hw = width * 0.5f, hh = height * 0.5f;

  float rad = roundf(o->sc * 29.0f) * 0.5f;
  float fan = 0.0f;
  if ((o->ntl_tag_id >= 0 && env->usr->usrs.show_ntl_tags) ||
      (o->vlither_tag_id >= 0 && env->usr->usrs.show_vlither_tags))
    fan = 8.0f * body_scale + width * 0.34f;

  tag_cord_view view = {mww2, mhh2, g->data.view_xx, g->data.view_yy,
                        g->data.gsc};
  tag_cord cord;
  tag_cord_build(&cord, o->id, 2, o->xx + o->fx, o->yy + o->fy, rad, o->ang,
                 &view, fan);

  ImDrawList* dl = igGetWindowDrawList();
  const float mc[3] = {0.14f, 0.24f, 0.42f};
  const float ec[3] = {0.42f, 0.78f, 1.0f};
  tag_cord_draw(dl, &cord, mc, ec, alpha);

  ImVec2 tip = cord.pls[cord.np - 1];
  float angle = cord.ang - PI * 0.5f;
  float ux = cosf(angle), uy = sinf(angle);
  float vx = -uy, vy = ux;
  float local_attach_y = (0.12f - 0.5f) * height;
  ImVec2 center = {tip.x - vx * local_attach_y, tip.y - vy * local_attach_y};
  ImVec2 q1 = {center.x - ux * hw - vx * hh, center.y - uy * hw - vy * hh};
  ImVec2 q2 = {center.x + ux * hw - vx * hh, center.y + uy * hw - vy * hh};
  ImVec2 q3 = {center.x + ux * hw + vx * hh, center.y + uy * hw + vy * hh};
  ImVec2 q4 = {center.x - ux * hw + vx * hh, center.y - uy * hw + vy * hh};

  ImTextureRef tex = {NULL, (ImTextureID)it->ds};
  ImDrawList_AddImageQuad(
      dl, tex, q1, q2, q3, q4, (ImVec2){0, 0}, (ImVec2){1, 0}, (ImVec2){1, 1},
      (ImVec2){0, 1}, igColorConvertFloat4ToU32((ImVec4){1, 1, 1, alpha}));
}

void local_tags_draw_preview(tenv* env, float head_x, float head_y, float ang,
                             float scale) {
  if (!LT.ready || !env) return;
  local_tag_item* it = active_item();
  if (!it || !it->ds) return;

  float body_scale = fmaxf(0.65f, scale) * LT.size_scale;
  float width = 0.0f, height = 0.0f;
  calc_display_dims(it, body_scale, &width, &height);
  float hw = width * 0.5f, hh = height * 0.5f;

  ImDrawList* dl = igGetWindowDrawList();
  const float mc[3] = {0.14f, 0.24f, 0.42f};
  const float ec[3] = {0.42f, 0.78f, 1.0f};
  tag_cord cord;
  tag_cord_build_straight(&cord, head_x, head_y, scale * 24.0f, ang);
  tag_cord_draw(dl, &cord, mc, ec, 1.0f);

  ImVec2 tip = cord.pls[cord.np - 1];
  float angle = cord.ang - PI * 0.5f;
  float ux = cosf(angle), uy = sinf(angle);
  float vx = -uy, vy = ux;
  float local_attach_y = (0.12f - 0.5f) * height;
  ImVec2 center = {tip.x - vx * local_attach_y, tip.y - vy * local_attach_y};
  ImVec2 q1 = {center.x - ux * hw - vx * hh, center.y - uy * hw - vy * hh};
  ImVec2 q2 = {center.x + ux * hw - vx * hh, center.y + uy * hw - vy * hh};
  ImVec2 q3 = {center.x + ux * hw + vx * hh, center.y + uy * hw + vy * hh};
  ImVec2 q4 = {center.x - ux * hw + vx * hh, center.y - uy * hw + vy * hh};

  ImTextureRef tex = {NULL, (ImTextureID)it->ds};
  ImDrawList_AddImageQuad(
      dl, tex, q1, q2, q3, q4, (ImVec2){0, 0}, (ImVec2){1, 0}, (ImVec2){1, 1},
      (ImVec2){0, 1}, igColorConvertFloat4ToU32((ImVec4){1, 1, 1, 1}));
}
