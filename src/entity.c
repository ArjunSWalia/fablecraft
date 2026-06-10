// Mobs and item drops: physics, AI, boxy animated models.
#include "entity.h"
#include "items.h"
#include "textures.h"
#include "mesher.h"
#include "noise.h"
#include <math.h>
#include <string.h>

const EntityKindInfo EKINDS[E_KIND_COUNT] = {
    [E_PIG]     = {"Pig",     0.45f, 0.90f, 10, 1.7f, false},
    [E_SHEEP]   = {"Sheep",   0.45f, 1.15f, 8,  1.5f, false},
    [E_ZOMBIE]  = {"Zombie",  0.30f, 1.80f, 20, 2.7f, true},
    [E_CREEPER] = {"Creeper", 0.30f, 1.60f, 20, 2.4f, true},
    [E_DROP]    = {"Drop",    0.12f, 0.25f, 1,  0,    false},
};

void entity_init(Entity *e, uint8_t kind, double x, double y, double z) {
    memset(e, 0, sizeof *e);
    e->active = true;
    e->kind = kind;
    e->x = x; e->y = y; e->z = z;
    e->hp = EKINDS[kind].max_hp;
    e->yaw = hash3f((int)(x * 7), (int)(y * 5), (int)(z * 3), 0xE171u) * 2 * PI_F;
    e->wander_yaw = e->yaw;
    e->ai_t = 1.0f + hash3f((int)x, (int)z, kind, 0xA1u) * 3.0f;
    e->sound_cd = 3.0f + hash3f((int)z, (int)x, kind, 0xA2u) * 8.0f;
}

// ---------------- physics ----------------

static bool ebox_collides(World *w, double x, double y, double z, float hw, float h) {
    int x0 = floorid(x - hw), x1 = floorid(x + hw);
    int y0 = floorid(y), y1 = floorid(y + h);
    int z0 = floorid(z - hw), z1 = floorid(z + hw);
    for (int by = y0; by <= y1; by++)
        for (int bz = z0; bz <= z1; bz++)
            for (int bx = x0; bx <= x1; bx++)
                if (BLOCKS[world_block(w, bx, by, bz)].solid) return true;
    return false;
}

static bool emove_axis(World *w, Entity *e, int axis, float d, float hw, float h) {
    double *c = axis == 0 ? &e->x : axis == 1 ? &e->y : &e->z;
    float rem = d;
    bool blocked = false;
    while (rem != 0.0f) {
        float step = rem;
        if (step > 0.05f) step = 0.05f;
        if (step < -0.05f) step = -0.05f;
        double old = *c;
        *c += step;
        if (ebox_collides(w, e->x, e->y, e->z, hw, h)) {
            *c = old;
            float half = step * 0.5f;
            for (int i = 0; i < 5; i++) {
                old = *c;
                *c += half;
                if (ebox_collides(w, e->x, e->y, e->z, hw, h)) *c = old;
                half *= 0.5f;
            }
            blocked = true;
            break;
        }
        rem -= step;
    }
    return blocked;
}

void entity_move(Entity *e, World *w, float dt) {
    const EntityKindInfo *ki = &EKINDS[e->kind];
    float hw = ki->half_w, h = ki->height;
    int fx = floorid(e->x), fz = floorid(e->z);
    e->in_water = world_block(w, fx, floorid(e->y + 0.2), fz) == B_WATER ||
                  world_block(w, fx, floorid(e->y + h * 0.6), fz) == B_WATER;

    if (e->in_water) {
        e->vy += (1.8f - e->vy) * clampf(3.0f * dt, 0, 1);   // mobs float up
    } else {
        e->vy -= 28.0f * dt;
        if (e->vy < -55.0f) e->vy = -55.0f;
    }

    bool bx = emove_axis(w, e, 0, e->vx * dt, hw, h);
    bool bz = emove_axis(w, e, 2, e->vz * dt, hw, h);
    // auto-jump one block when walking into something
    if ((bx || bz) && e->on_ground && !e->in_water && e->kind != E_DROP) {
        e->vy = 8.2f;
        e->on_ground = false;
    }
    if (bx) e->vx = 0;
    if (bz) e->vz = 0;
    bool by = emove_axis(w, e, 1, e->vy * dt, hw, h);
    if (by) {
        if (e->vy < 0) e->on_ground = true;
        e->vy = 0;
    } else if (e->vy != 0.0f) {
        e->on_ground = false;
    }
    if (!by && e->vy == 0.0f)
        e->on_ground = ebox_collides(w, e->x, e->y - 0.02, e->z, hw, h);
}

// ---------------- AI ----------------

static float dist_to_player(const Entity *e, const EntCtx *c) {
    float dx = (float)(c->px - e->x), dy = (float)(c->py - e->y), dz = (float)(c->pz - e->z);
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void walk_toward(Entity *e, float yaw, float speed, float dt) {
    e->yaw = yaw;
    float tx = sinf(yaw) * speed, tz = -cosf(yaw) * speed;
    float k = clampf((e->on_ground || e->in_water ? 10.0f : 2.5f) * dt, 0, 1);
    e->vx += (tx - e->vx) * k;
    e->vz += (tz - e->vz) * k;
    e->moving = speed > 0.05f;
}

static void idle_stop(Entity *e, float dt) {
    float k = clampf(8.0f * dt, 0, 1);
    e->vx += (0 - e->vx) * k;
    e->vz += (0 - e->vz) * k;
    e->moving = false;
}

static float yaw_to_player(const Entity *e, const EntCtx *c) {
    return atan2f((float)(c->px - e->x), -(float)(c->pz - e->z));
}

static void wander_tick(Entity *e, EntCtx *c, float dt, float speed_mul) {
    e->ai_t -= dt;
    if (e->ai_t <= 0) {
        uint32_t h = hash3u((int)(e->x * 3), (int)(e->age * 60), (int)(e->z * 3), 0x3A11Du);
        if ((h & 3u) == 0) {
            e->moving = false;
            e->ai_t = 1.5f + (float)((h >> 4) % 100) * 0.03f;
        } else {
            e->wander_yaw = (float)((h >> 8) % 628) * 0.01f;
            e->moving = true;
            e->ai_t = 1.2f + (float)((h >> 4) % 100) * 0.025f;
        }
    }
    if (e->flee_t > 0) {
        e->flee_t -= dt;
        float away = yaw_to_player(e, c) + PI_F;
        walk_toward(e, away, EKINDS[e->kind].speed * 1.9f, dt);
    } else if (e->moving) {
        walk_toward(e, e->wander_yaw, EKINDS[e->kind].speed * speed_mul, dt);
    } else {
        idle_stop(e, dt);
    }
    // face the player when idle and close
    if (!e->moving && dist_to_player(e, c) < 6.0f)
        e->head_yaw = yaw_to_player(e, c);
    else
        e->head_yaw = e->yaw;
}

void entity_tick(Entity *e, EntCtx *c, float dt) {
    e->age += dt;
    if (e->hurt_t > 0) e->hurt_t -= dt;
    if (e->attack_cd > 0) e->attack_cd -= dt;
    if (e->sound_cd > 0) e->sound_cd -= dt;
    float pd = dist_to_player(e, c);

    switch (e->kind) {
        case E_PIG:
        case E_SHEEP:
            wander_tick(e, c, dt, 0.8f);
            break;

        case E_ZOMBIE: {
            bool aggro = c->player_alive && !c->creative && pd < 18.0f;
            if (aggro) {
                float yw = yaw_to_player(e, c);
                walk_toward(e, yw, EKINDS[e->kind].speed, dt);
                e->head_yaw = yw;
                if (pd < 1.7f && e->attack_cd <= 0) {
                    c->player_damage += 3.0f;
                    float kx = (float)(c->px - e->x), kz = (float)(c->pz - e->z);
                    float kl = sqrtf(kx * kx + kz * kz) + 1e-5f;
                    c->knock_x += kx / kl * 7.0f;
                    c->knock_z += kz / kl * 7.0f;
                    e->attack_cd = 1.1f;
                }
            } else {
                wander_tick(e, c, dt, 0.55f);
            }
            // burn in direct sunlight
            uint8_t l = world_light_at(c->w, floorid(e->x), floorid(e->y + 1.5), floorid(e->z));
            if (c->daylight > 0.75f && light_sky(l) >= 14) {
                e->burn_acc += dt;
                if (e->burn_acc >= 1.0f) {
                    e->burn_acc = 0;
                    e->hp -= 2;
                    e->hurt_t = 0.4f;
                }
            } else {
                e->burn_acc = 0;
            }
            break;
        }

        case E_CREEPER: {
            bool aggro = c->player_alive && !c->creative && pd < 14.0f;
            if (aggro && pd > 2.6f && e->fuse <= 0) {
                float yw = yaw_to_player(e, c);
                walk_toward(e, yw, EKINDS[e->kind].speed, dt);
                e->head_yaw = yw;
            } else if (aggro && pd <= 2.6f) {
                idle_stop(e, dt);
                e->head_yaw = yaw_to_player(e, c);
                e->fuse += dt;
                if (e->fuse >= 1.5f) {
                    c->exploded = true;
                    c->ex = (float)e->x;
                    c->ey = (float)e->y + 0.8f;
                    c->ez = (float)e->z;
                    c->explode_radius = 3.2f;
                    e->active = false;
                }
            } else {
                if (e->fuse > 0) e->fuse = fmaxf(0.0f, e->fuse - dt * 1.5f);
                wander_tick(e, c, dt, 0.55f);
            }
            break;
        }

        case E_DROP: {
            // magnet toward a close player
            if (c->player_alive && pd < 2.2f && e->age > 0.5f) {
                float kx = (float)(c->px - e->x), ky = (float)(c->py + 0.8 - e->y),
                      kz = (float)(c->pz - e->z);
                float kl = sqrtf(kx * kx + ky * ky + kz * kz) + 1e-5f;
                e->vx += kx / kl * 26.0f * dt;
                e->vy += ky / kl * 26.0f * dt;
                e->vz += kz / kl * 26.0f * dt;
            } else if (e->on_ground) {
                e->vx *= 1.0f - clampf(8.0f * dt, 0, 1);
                e->vz *= 1.0f - clampf(8.0f * dt, 0, 1);
            }
            e->yaw += dt * 2.4f;   // spin
            break;
        }
    }

    entity_move(e, c->w, dt);

    // walk animation phase follows actual speed
    float sp = sqrtf(e->vx * e->vx + e->vz * e->vz);
    e->anim_walk += sp * dt * 2.4f;
    if (e->y < -24) e->active = false;   // fell out of the world
}

// ---------------- ray pick ----------------

float entity_ray(const Entity *e, V3 ro, V3 rd, float max_t) {
    const EntityKindInfo *ki = &EKINDS[e->kind];
    float x0 = (float)e->x - ki->half_w, x1 = (float)e->x + ki->half_w;
    float y0 = (float)e->y, y1 = (float)e->y + ki->height;
    float z0 = (float)e->z - ki->half_w, z1 = (float)e->z + ki->half_w;
    float tmin = 0, tmax = max_t;
    const float bb[3][2] = {{x0, x1}, {y0, y1}, {z0, z1}};
    float ro_[3] = {ro.x, ro.y, ro.z}, rd_[3] = {rd.x, rd.y, rd.z};
    for (int a = 0; a < 3; a++) {
        if (fabsf(rd_[a]) < 1e-7f) {
            if (ro_[a] < bb[a][0] || ro_[a] > bb[a][1]) return -1;
            continue;
        }
        float t0 = (bb[a][0] - ro_[a]) / rd_[a];
        float t1 = (bb[a][1] - ro_[a]) / rd_[a];
        if (t0 > t1) { float tmp = t0; t0 = t1; t1 = tmp; }
        if (t0 > tmin) tmin = t0;
        if (t1 < tmax) tmax = t1;
        if (tmin > tmax) return -1;
    }
    return tmin;
}

// ---------------- model building ----------------

typedef struct {
    float w, h, d;        // box size, px (16 px = 1 block)
    float cx, cy, cz;     // box center in model space, px (y up from feet)
    float px, py, pz;     // pivot for rotation, px
    int u, v;             // skin unwrap origin (absolute atlas px)
    int anim;             // 0 static, 1 leg, 2 leg opposite, 3 head, 4 raised arm
} Part;

#define MAXPARTS 8
typedef struct {
    int n;
    Part p[MAXPARTS];
    float scale;          // px -> blocks multiplier (1/16 * tweak)
} Model;

static Model model_for(uint8_t kind) {
    Model m;
    m.scale = 1.0f / 16.0f;
    m.n = 0;
    int SX, SY;
    switch (kind) {
        default:
        case E_PIG:
            SX = SKIN_PIG_X; SY = SKIN_PIG_Y;
            m.p[m.n++] = (Part){10, 8, 14, 0, 10, 0,   0, 10, 0,   SX, SY + 16, 0};
            m.p[m.n++] = (Part){8, 8, 8,   0, 11, -11, 0, 11, -7,  SX, SY, 3};
            m.p[m.n++] = (Part){4, 6, 4,  -3, 3, -5,  -3, 6, -5,   SX, SY + 40, 1};
            m.p[m.n++] = (Part){4, 6, 4,   3, 3, -5,   3, 6, -5,   SX, SY + 40, 2};
            m.p[m.n++] = (Part){4, 6, 4,  -3, 3, 5,   -3, 6, 5,    SX, SY + 40, 2};
            m.p[m.n++] = (Part){4, 6, 4,   3, 3, 5,    3, 6, 5,    SX, SY + 40, 1};
            break;
        case E_SHEEP:
            SX = SKIN_SHEEP_X; SY = SKIN_SHEEP_Y;
            m.p[m.n++] = (Part){8, 10, 14, 0, 12, 0,   0, 12, 0,   SX, SY + 16, 0};
            m.p[m.n++] = (Part){6, 6, 6,   0, 16, -9,  0, 16, -6,  SX, SY, 3};
            m.p[m.n++] = (Part){4, 8, 4,  -2, 4, -4,  -2, 8, -4,   SX, SY + 40, 1};
            m.p[m.n++] = (Part){4, 8, 4,   2, 4, -4,   2, 8, -4,   SX, SY + 40, 2};
            m.p[m.n++] = (Part){4, 8, 4,  -2, 4, 4,   -2, 8, 4,    SX, SY + 40, 2};
            m.p[m.n++] = (Part){4, 8, 4,   2, 4, 4,    2, 8, 4,    SX, SY + 40, 1};
            break;
        case E_ZOMBIE:
            SX = SKIN_ZOMBIE_X; SY = SKIN_ZOMBIE_Y;
            m.scale = 0.9f / 16.0f;
            m.p[m.n++] = (Part){8, 12, 4,  0, 18, 0,   0, 18, 0,   SX, SY + 16, 0};
            m.p[m.n++] = (Part){8, 8, 8,   0, 28, 0,   0, 24, 0,   SX, SY, 3};
            m.p[m.n++] = (Part){4, 12, 4, -6, 18, 0,  -6, 23, 0,   SX + 24, SY + 16, 4};
            m.p[m.n++] = (Part){4, 12, 4,  6, 18, 0,   6, 23, 0,   SX + 24, SY + 16, 4};
            m.p[m.n++] = (Part){4, 12, 4, -2, 6, 0,   -2, 12, 0,   SX + 40, SY + 16, 1};
            m.p[m.n++] = (Part){4, 12, 4,  2, 6, 0,    2, 12, 0,   SX + 40, SY + 16, 2};
            break;
        case E_CREEPER:
            SX = SKIN_CREEPER_X; SY = SKIN_CREEPER_Y;
            m.p[m.n++] = (Part){8, 12, 4,  0, 12, 0,   0, 12, 0,   SX, SY + 16, 0};
            m.p[m.n++] = (Part){8, 8, 8,   0, 22, 0,   0, 18, 0,   SX, SY, 3};
            m.p[m.n++] = (Part){4, 6, 4,  -2, 3, -3,  -2, 6, -3,   SX + 24, SY + 16, 1};
            m.p[m.n++] = (Part){4, 6, 4,   2, 3, -3,   2, 6, -3,   SX + 24, SY + 16, 2};
            m.p[m.n++] = (Part){4, 6, 4,  -2, 3, 3,   -2, 6, 3,    SX + 24, SY + 16, 2};
            m.p[m.n++] = (Part){4, 6, 4,   2, 3, 3,    2, 6, 3,    SX + 24, SY + 16, 1};
            break;
    }
    return m;
}

static inline V3 rot_xa(V3 p, float a) {
    float c = cosf(a), s = sinf(a);
    return v3(p.x, p.y * c - p.z * s, p.y * s + p.z * c);
}
static inline V3 rot_ya(V3 p, float a) {
    float c = cosf(a), s = sinf(a);
    return v3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c);
}

// emit one textured box; returns floats written
static int emit_box(float *out, const Part *pt, const Entity *e, float scale,
                    float sky, float blk, float swell) {
    // local corners around box center
    float hw = pt->w * 0.5f, hh = pt->h * 0.5f, hd = pt->d * 0.5f;
    // face defs: normal axis, brightness, uv rect (in skin px)
    // uv unwrap: left(u,v+d) front(u+d,v+d) right(u+d+w,v+d) back(u+2d+w,v+d)
    //            top(u+d,v) bottom(u+d+w,v)
    float d_ = pt->d, w_ = pt->w, h_ = pt->h;
    struct {
        V3 c[4];          // corners CCW from outside (local, centered)
        float u0, v0, u1, v1;
        float br;
    } F[6] = {
        // front (-z)
        {{v3(-hw,-hh,-hd), v3(hw,-hh,-hd), v3(hw,hh,-hd), v3(-hw,hh,-hd)},
         d_, d_ + h_, d_ + w_, d_, 0.82f},
        // back (+z)
        {{v3(hw,-hh,hd), v3(-hw,-hh,hd), v3(-hw,hh,hd), v3(hw,hh,hd)},
         2*d_ + w_, d_ + h_, 2*d_ + 2*w_, d_, 0.82f},
        // left (-x)
        {{v3(-hw,-hh,hd), v3(-hw,-hh,-hd), v3(-hw,hh,-hd), v3(-hw,hh,hd)},
         0, d_ + h_, d_, d_, 0.65f},
        // right (+x)
        {{v3(hw,-hh,-hd), v3(hw,-hh,hd), v3(hw,hh,hd), v3(hw,hh,-hd)},
         d_ + w_, d_ + h_, 2*d_ + w_, d_, 0.65f},
        // top (+y)
        {{v3(-hw,hh,-hd), v3(hw,hh,-hd), v3(hw,hh,hd), v3(-hw,hh,hd)},
         d_, 0, d_ + w_, d_, 1.0f},
        // bottom (-y)
        {{v3(-hw,-hh,hd), v3(hw,-hh,hd), v3(hw,-hh,-hd), v3(-hw,-hh,-hd)},
         d_ + w_, 0, d_ + 2*w_, d_, 0.55f},
    };

    // animation rotation
    float rot = 0;
    int axis = 0;   // 0 = x (pitch)
    float amp = clampf(sinf(e->anim_walk) * 0.8f, -0.8f, 0.8f);
    switch (pt->anim) {
        case 1: rot = amp; break;
        case 2: rot = -amp; break;
        case 4: rot = -1.45f + sinf(e->age * 2.2f) * 0.06f; break;
        default: break;
    }
    bool is_head = pt->anim == 3;
    float hyaw = e->head_yaw - e->yaw;
    // normalize relative head yaw to [-pi, pi] and clamp
    while (hyaw > PI_F) hyaw -= 2 * PI_F;
    while (hyaw < -PI_F) hyaw += 2 * PI_F;
    hyaw = clampf(hyaw, -1.2f, 1.2f);

    int n = 0;
    for (int f = 0; f < 6; f++) {
        float quad[4][VERT_FLOATS];
        for (int k = 0; k < 4; k++) {
            V3 p = F[f].c[k];
            // to model space (center offset), then rotate about pivot
            p = v3_add(p, v3(pt->cx, pt->cy, pt->cz));
            V3 piv = v3(pt->px, pt->py, pt->pz);
            V3 rel = v3_sub(p, piv);
            if (is_head) {
                rel = rot_xa(rel, clampf(e->head_pitch, -0.8f, 0.8f));
                rel = rot_ya(rel, -hyaw);
            } else if (rot != 0 && axis == 0) {
                rel = rot_xa(rel, rot);
            }
            p = v3_add(piv, rel);
            // body yaw (model faces -z at yaw 0)
            V3 wp = rot_ya(p, -e->yaw);
            float sc = scale * swell;
            quad[k][0] = (float)e->x + wp.x * sc;
            quad[k][1] = (float)e->y + wp.y * sc;
            quad[k][2] = (float)e->z + wp.z * sc;
            float uu = k == 1 || k == 2 ? F[f].u1 : F[f].u0;
            float vv = k >= 2 ? F[f].v1 : F[f].v0;
            quad[k][3] = ((float)pt->u + uu) / ATLAS_W;
            quad[k][4] = ((float)pt->v + vv) / ATLAS_H;
            quad[k][5] = sky;
            quad[k][6] = blk;
            quad[k][7] = F[f].br;
        }
        int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; i++) {
            memcpy(out + n, quad[idx[i]], VERT_FLOATS * sizeof(float));
            n += VERT_FLOATS;
        }
    }
    return n;
}

// small spinning cross-quads / cube for drops
static int emit_drop(float *out, const Entity *e, World *w) {
    uint8_t l = world_light_at(w, floorid(e->x), floorid(e->y + 0.3), floorid(e->z));
    float sky = (float)(l & 0xF) / 15.0f, blk = (float)(l >> 4) / 15.0f;
    float bob = 0.08f * sinf(e->age * 2.6f) + 0.16f;
    float cx = (float)e->x, cy = (float)e->y + bob, cz = (float)e->z;
    int n = 0;
    if (IS_BLOCK_ID(e->item)) {
        const BlockInfo *bi = &BLOCKS[e->item];
        float s = 0.14f;
        // mini cube via 6 quads
        float u0, v0, u1, v1;
        for (int f = 0; f < 6; f++) {
            int tile = f == 2 ? bi->tile_top : f == 3 ? bi->tile_bottom : bi->tile_side;
            atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
            static const int FN[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
            static const int FC[6][4][3] = {
                {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, {{0,0,0},{0,0,1},{0,1,1},{0,1,0}},
                {{0,1,1},{1,1,1},{1,1,0},{0,1,0}}, {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},
                {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, {{1,0,0},{0,0,0},{0,1,0},{1,1,0}},
            };
            (void)FN;
            static const float FB[6] = {0.65f, 0.65f, 1.0f, 0.55f, 0.82f, 0.82f};
            float quad[4][VERT_FLOATS];
            for (int k = 0; k < 4; k++) {
                V3 p = v3(((float)FC[f][k][0] - 0.5f) * 2 * s,
                          ((float)FC[f][k][1] - 0.5f) * 2 * s,
                          ((float)FC[f][k][2] - 0.5f) * 2 * s);
                p = rot_ya(p, e->yaw);
                quad[k][0] = cx + p.x;
                quad[k][1] = cy + p.y + s;
                quad[k][2] = cz + p.z;
                quad[k][3] = (k == 1 || k == 2) ? u1 : u0;
                quad[k][4] = (k >= 2) ? v0 : v1;
                quad[k][5] = sky; quad[k][6] = blk; quad[k][7] = FB[f];
            }
            int idx[6] = {0, 1, 2, 0, 2, 3};
            for (int i = 0; i < 6; i++) {
                memcpy(out + n, quad[idx[i]], VERT_FLOATS * sizeof(float));
                n += VERT_FLOATS;
            }
        }
    } else {
        int spr = id_icon_sprite(e->item);
        if (spr < 0) spr = SPR_STICK;
        float u0, v0, u1, v1;
        atlas_tile_uv(spr, &u0, &v0, &u1, &v1);
        float s = 0.22f;
        for (int q = 0; q < 2; q++) {
            float a = e->yaw + (q ? PI_F * 0.5f : 0);
            V3 r = v3(cosf(a) * s, 0, sinf(a) * s);
            float quad[4][VERT_FLOATS];
            V3 corners[4] = {
                v3(cx - r.x, cy, cz - r.z), v3(cx + r.x, cy, cz + r.z),
                v3(cx + r.x, cy + 2 * s, cz + r.z), v3(cx - r.x, cy + 2 * s, cz - r.z),
            };
            for (int k = 0; k < 4; k++) {
                quad[k][0] = corners[k].x; quad[k][1] = corners[k].y; quad[k][2] = corners[k].z;
                quad[k][3] = (k == 1 || k == 2) ? u1 : u0;
                quad[k][4] = (k >= 2) ? v0 : v1;
                quad[k][5] = sky; quad[k][6] = blk; quad[k][7] = 0.9f;
            }
            int idx[6] = {0, 1, 2, 0, 2, 3};
            for (int i = 0; i < 6; i++) {
                memcpy(out + n, quad[idx[i]], VERT_FLOATS * sizeof(float));
                n += VERT_FLOATS;
            }
        }
    }
    return n;
}

int entity_build_mesh(const Entity *e, World *w, float *out) {
    if (e->kind == E_DROP) return emit_drop(out, e, w);
    Model m = model_for(e->kind);
    uint8_t l = world_light_at(w, floorid(e->x), floorid(e->y + 1), floorid(e->z));
    float sky = (float)(l & 0xF) / 15.0f, blk = (float)(l >> 4) / 15.0f;
    float swell = 1.0f + (e->kind == E_CREEPER ? clampf(e->fuse, 0, 1.5f) * 0.22f : 0.0f);
    int n = 0;
    for (int i = 0; i < m.n; i++)
        n += emit_box(out + n, &m.p[i], e, m.scale, sky, blk, swell);
    return n;
}
