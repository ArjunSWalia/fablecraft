#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "mathx.h"
#include "world.h"

typedef struct {
    V3 eye, fwd, right, up;
    M4 vp;
    float fovy, aspect;
    Frustum fr;
    int cx, cz;          // camera chunk
} Cam;

typedef struct {
    float day_t;         // 0..1
    float sun;           // sky-light multiplier 0.14..1
    float daylight;      // 0..1 (for sky/cloud colors)
    float time;          // seconds, for waves/scroll
    V3 sun_dir;
    V3 fog_color;
    float fog0, fog1;
    bool underwater;
    int view_dist;       // chunks
} Env;

typedef struct {
    V3 pos, vel;
    float life, max_life;
    float u0, v0;        // atlas uv of the sub-square
    float size;
    float sky, blk;      // light sampled at spawn
} Particle;

bool r_init(void);
Cam r_make_cam(V3 eye, float yaw, float pitch, float fovy, int fb_w, int fb_h);

// chunk meshes
void r_chunk_update_mesh(World *w, Chunk *c);
void r_chunk_free(Chunk *c);    // also used as world unload callback

// passes (call in this order)
void r_frame_begin(int fb_w, int fb_h, const Env *env);
void r_sky(const Cam *cam, const Env *env);
void r_world_opaque(World *w, const Cam *cam, const Env *env);
void r_entity_begin(const Cam *cam, const Env *env);
void r_entity_draw(const float *verts, int n_floats, float tr, float tg, float tb);
void r_entity_end(void);
void r_viewmodel_begin(int fb_w, int fb_h, float sun);
void r_outline(const Cam *cam, int x, int y, int z);
void r_crack(const Cam *cam, int x, int y, int z, int stage);
void r_clouds(const Cam *cam, const Env *env);
void r_world_translucent(World *w, const Cam *cam, const Env *env);
void r_particles(const Cam *cam, const Env *env, const Particle *p, int n);

// ui, pixel coords with origin top-left; flush once at the end
void r_ui_begin(int fb_w, int fb_h);
void r_ui_rect(float x, float y, float w, float h, uint32_t rgba);
void r_ui_tile(float x, float y, float size, int tile, uint32_t rgba);
void r_ui_quad4(const float pos[8], const float uv[8], uint32_t rgba);
float r_ui_text(float x, float y, float s, uint32_t rgba, const char *str);
float r_ui_text_sh(float x, float y, float s, uint32_t rgba, const char *str);  // with shadow
float r_ui_text_width(float s, const char *str);
void r_ui_block_icon(float x, float y, float size, uint8_t block);
void r_ui_flush(void);

// stats from the last world pass
void r_stats(int *chunks_drawn, int *verts_drawn);
