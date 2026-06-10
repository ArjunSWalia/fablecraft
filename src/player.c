#include "player.h"
#include "items.h"
#include <math.h>
#include <string.h>

void player_init(Player *p, int mode) {
    memset(p, 0, sizeof *p);
    p->health = 20;
    p->air = 10;
    p->sel = 0;
    if (mode == MODE_CREATIVE) {
        uint16_t defaults[9] = {B_GRASS, B_DIRT, B_STONE, B_COBBLE, B_PLANKS,
                                B_LOG, B_TORCH, B_GLASS, B_GLOWSTONE};
        for (int i = 0; i < 9; i++) p->inv[i] = (Slot){defaults[i], -1, 0};
    }
}

bool player_box_collides(World *w, double x, double y, double z) {
    int x0 = floorid(x - P_W), x1 = floorid(x + P_W);
    int y0 = floorid(y), y1 = floorid(y + P_H);
    int z0 = floorid(z - P_W), z1 = floorid(z + P_W);
    for (int by = y0; by <= y1; by++)
        for (int bz = z0; bz <= z1; bz++)
            for (int bx = x0; bx <= x1; bx++)
                if (BLOCKS[world_block(w, bx, by, bz)].solid) return true;
    return false;
}

bool player_intersects_block(const Player *p, int bx, int by, int bz) {
    return p->x + P_W > bx && p->x - P_W < bx + 1 &&
           p->y + P_H > by && p->y < by + 1 &&
           p->z + P_W > bz && p->z - P_W < bz + 1;
}

// move along one axis with collision; returns true if blocked
static bool move_axis(World *w, Player *p, int axis, float d) {
    double *c = axis == 0 ? &p->x : axis == 1 ? &p->y : &p->z;
    float rem = d;
    bool blocked = false;
    while (rem != 0.0f) {
        float step = rem;
        if (step > 0.05f) step = 0.05f;
        if (step < -0.05f) step = -0.05f;
        double old = *c;
        *c += step;
        if (player_box_collides(w, p->x, p->y, p->z)) {
            *c = old;
            // close the remaining gap so we rest flush against the surface
            float half = step * 0.5f;
            for (int i = 0; i < 6; i++) {
                old = *c;
                *c += half;
                if (player_box_collides(w, p->x, p->y, p->z)) *c = old;
                half *= 0.5f;
            }
            blocked = true;
            break;
        }
        rem -= step;
    }
    return blocked;
}

float player_step(Player *p, World *w, const MoveIn *in, float dt) {
    float fell = 0;
    int sub = (int)ceilf(dt / 0.0166f);
    if (sub < 1) sub = 1;
    if (sub > 8) sub = 8;
    float h = dt / (float)sub;

    for (int s = 0; s < sub; s++) {
        int fx = floorid(p->x), fz = floorid(p->z);
        p->in_water = world_block(w, fx, floorid(p->y + 0.2), fz) == B_WATER ||
                      world_block(w, fx, floorid(p->y + 0.9), fz) == B_WATER;
        p->head_in_water = world_block(w, fx, floorid(p->y + P_EYE), fz) == B_WATER;

        // wish direction in world space (yaw 0 looks toward -z)
        float syaw = sinf(p->yaw), cyaw = cosf(p->yaw);
        float wx = in->mz * syaw + in->mx * cyaw;
        float wz = -in->mz * cyaw + in->mx * syaw;
        float wl = sqrtf(wx * wx + wz * wz);
        if (wl > 1.0f) { wx /= wl; wz /= wl; }

        float speed = 4.35f;
        if (p->sprinting) speed *= 1.55f;
        if (p->sneaking && !p->flying) speed *= 0.4f;
        if (p->flying) speed = p->sprinting ? 21.0f : 10.5f;
        if (p->in_water && !p->flying) speed *= 0.55f;

        float accel = (p->on_ground || p->flying) ? 16.0f : (p->in_water ? 8.0f : 4.5f);
        float k = clampf(accel * h, 0, 1);
        p->vx += (wx * speed - p->vx) * k;
        p->vz += (wz * speed - p->vz) * k;

        if (p->flying) {
            float vt = (in->up ? 9.0f : 0.0f) + (in->down ? -9.0f : 0.0f);
            p->vy += (vt - p->vy) * clampf(16.0f * h, 0, 1);
        } else if (p->in_water) {
            p->vy -= 10.0f * h;
            if (in->jump) p->vy += 26.0f * h;
            if (p->vy < -4.5f) p->vy = -4.5f;
            if (p->vy > 3.6f) p->vy = 3.6f;
        } else {
            p->vy -= 28.0f * h;
            if (p->vy < -55.0f) p->vy = -55.0f;
            if (in->jump && p->on_ground) { p->vy = 8.4f; p->on_ground = false; }
        }

        // fall tracking
        if (!p->on_ground && !p->flying && !p->in_water) {
            if (!p->was_airborne) { p->was_airborne = true; p->fall_start = (float)p->y; }
            if ((float)p->y > p->fall_start) p->fall_start = (float)p->y;
        }
        if (p->in_water || p->flying) p->was_airborne = false;

        bool guard = p->sneaking && p->on_ground && !p->flying && !p->in_water;

        double ox = p->x;
        if (move_axis(w, p, 0, p->vx * h)) p->vx = 0;
        if (guard && !player_box_collides(w, p->x, p->y - 0.06, p->z)) { p->x = ox; p->vx = 0; }

        double oz = p->z;
        if (move_axis(w, p, 2, p->vz * h)) p->vz = 0;
        if (guard && !player_box_collides(w, p->x, p->y - 0.06, p->z)) { p->z = oz; p->vz = 0; }

        bool by = move_axis(w, p, 1, p->vy * h);
        bool landed = false;
        if (by) {
            if (p->vy < 0) { p->on_ground = true; landed = true; }
            p->vy = 0;
        } else if (p->vy != 0.0f) {
            p->on_ground = false;
        }
        if (!by && p->vy == 0.0f)
            p->on_ground = player_box_collides(w, p->x, p->y - 0.02, p->z);

        if (landed && p->was_airborne) {
            fell = p->fall_start - (float)p->y;
            p->was_airborne = false;
        }
    }
    return fell;
}

V3 player_eye(const Player *p) {
    float eye_h = p->sneaking && !p->flying ? 1.50f : P_EYE;
    return v3((float)p->x, (float)p->y + eye_h, (float)p->z);
}

static int max_stack_of(uint16_t type) {
    const ItemInfo *it = item_info(type);
    return it ? it->max_stack : 64;
}

bool player_inv_add(Player *p, uint16_t type, int n) {
    if (type == 0 || n <= 0) return true;
    int ms = max_stack_of(type);
    int dur = 0;
    const ItemInfo *it = item_info(type);
    if (it && it->durability) dur = it->durability;
    // top up existing stacks first
    for (int i = 0; i < INV_SIZE && n > 0; i++) {
        Slot *s = &p->inv[i];
        if (s->type == type && s->count > 0 && s->count < ms && ms > 1) {
            int take = mini(ms - s->count, n);
            s->count = (int16_t)(s->count + take);
            n -= take;
        }
    }
    for (int i = 0; i < INV_SIZE && n > 0; i++) {
        Slot *s = &p->inv[i];
        if (s->type == 0 || s->count == 0) {
            int take = mini(ms, n);
            *s = (Slot){type, (int16_t)take, (uint16_t)dur};
            n -= take;
        }
    }
    return n == 0;
}

bool player_inv_consume(Player *p, int slot) {
    Slot *s = &p->inv[slot];
    if (s->type == 0) return false;
    if (s->count < 0) return true;   // infinite
    if (s->count == 0) return false;
    if (--s->count == 0) *s = (Slot){0, 0, 0};
    return true;
}

int player_inv_count(const Player *p, uint16_t type) {
    int n = 0;
    for (int i = 0; i < INV_SIZE; i++)
        if (p->inv[i].type == type && p->inv[i].count > 0) n += p->inv[i].count;
    return n;
}

void player_inv_take(Player *p, uint16_t type, int n) {
    for (int i = 0; i < INV_SIZE && n > 0; i++) {
        Slot *s = &p->inv[i];
        if (s->type != type || s->count <= 0) continue;
        int take = mini(s->count, n);
        s->count = (int16_t)(s->count - take);
        n -= take;
        if (s->count == 0) *s = (Slot){0, 0, 0};
    }
}
