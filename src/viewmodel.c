// First-person view model: arm, held block, extruded item sprites, animations.
#include "viewmodel.h"
#include "render.h"
#include "items.h"
#include "textures.h"
#include "mesher.h"
#include "mathx.h"
#include <stdlib.h>
#include <string.h>

static inline V3 vrot_x(V3 p, float a) {
    float c = cosf(a), s = sinf(a);
    return v3(p.x, p.y * c - p.z * s, p.y * s + p.z * c);
}
static inline V3 vrot_y(V3 p, float a) {
    float c = cosf(a), s = sinf(a);
    return v3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c);
}
static inline V3 vrot_z(V3 p, float a) {
    float c = cosf(a), s = sinf(a);
    return v3(p.x * c - p.y * s, p.x * s + p.y * c, p.z);
}

typedef struct {
    float scale;
    float rx, ry, rz;   // rotations applied x, then y, then z
    V3 pos;
} XForm;

static V3 xform(const XForm *t, V3 p) {
    p = v3_scale(p, t->scale);
    p = vrot_x(p, t->rx);
    p = vrot_y(p, t->ry);
    p = vrot_z(p, t->rz);
    return v3_add(p, t->pos);
}

#define VM_MAX_FLOATS 16384
static float vmbuf[VM_MAX_FLOATS];
static int vm_n;

static void vm_quad(const XForm *t, V3 a, V3 b, V3 c, V3 d,
                    float u0, float v0, float u1, float v1, float br,
                    float sky, float blk) {
    if (vm_n + 6 * VERT_FLOATS > VM_MAX_FLOATS) return;
    V3 P[4] = {xform(t, a), xform(t, b), xform(t, c), xform(t, d)};
    float uv[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
    int idx[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        float *o = &vmbuf[vm_n];
        int k = idx[i];
        o[0] = P[k].x; o[1] = P[k].y; o[2] = P[k].z;
        o[3] = uv[k][0]; o[4] = uv[k][1];
        o[5] = sky; o[6] = blk; o[7] = br;
        vm_n += VERT_FLOATS;
    }
}

// textured box centered on origin in xz, base at y=0
static void vm_box(const XForm *t, float w, float h, float d, int tile,
                   float sky, float blk) {
    float u0, v0, u1, v1;
    atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
    float hw = w * 0.5f, hd = d * 0.5f;
    // sides
    vm_quad(t, v3(-hw, 0, hd), v3(hw, 0, hd), v3(hw, h, hd), v3(-hw, h, hd), u0, v0, u1, v1, 0.85f, sky, blk);
    vm_quad(t, v3(hw, 0, -hd), v3(-hw, 0, -hd), v3(-hw, h, -hd), v3(hw, h, -hd), u0, v0, u1, v1, 0.78f, sky, blk);
    vm_quad(t, v3(hw, 0, hd), v3(hw, 0, -hd), v3(hw, h, -hd), v3(hw, h, hd), u0, v0, u1, v1, 0.68f, sky, blk);
    vm_quad(t, v3(-hw, 0, -hd), v3(-hw, 0, hd), v3(-hw, h, hd), v3(-hw, h, -hd), u0, v0, u1, v1, 0.68f, sky, blk);
    // top & bottom
    vm_quad(t, v3(-hw, h, hd), v3(hw, h, hd), v3(hw, h, -hd), v3(-hw, h, -hd), u0, v0, u1, v1, 1.0f, sky, blk);
    vm_quad(t, v3(-hw, 0, -hd), v3(hw, 0, -hd), v3(hw, 0, hd), v3(-hw, 0, hd), u0, v0, u1, v1, 0.55f, sky, blk);
}

// held block: unit cube centered at origin with block face tiles
static void vm_block(const XForm *t, uint8_t block, float sky, float blk) {
    const BlockInfo *bi = &BLOCKS[block];
    float u0, v0, u1, v1;
    float s = 0.5f;
    // top
    atlas_tile_uv(bi->tile_top, &u0, &v0, &u1, &v1);
    vm_quad(t, v3(-s, s, s), v3(s, s, s), v3(s, s, -s), v3(-s, s, -s), u0, v0, u1, v1, 1.0f, sky, blk);
    // bottom
    atlas_tile_uv(bi->tile_bottom, &u0, &v0, &u1, &v1);
    vm_quad(t, v3(-s, -s, -s), v3(s, -s, -s), v3(s, -s, s), v3(-s, -s, s), u0, v0, u1, v1, 0.55f, sky, blk);
    // sides
    atlas_tile_uv(bi->tile_side, &u0, &v0, &u1, &v1);
    vm_quad(t, v3(-s, -s, s), v3(s, -s, s), v3(s, s, s), v3(-s, s, s), u0, v0, u1, v1, 0.85f, sky, blk);
    vm_quad(t, v3(s, -s, -s), v3(-s, -s, -s), v3(-s, s, -s), v3(s, s, -s), u0, v0, u1, v1, 0.78f, sky, blk);
    vm_quad(t, v3(s, -s, s), v3(s, -s, -s), v3(s, s, -s), v3(s, s, s), u0, v0, u1, v1, 0.68f, sky, blk);
    vm_quad(t, v3(-s, -s, -s), v3(-s, -s, s), v3(-s, s, s), v3(-s, s, -s), u0, v0, u1, v1, 0.68f, sky, blk);
}

// ---------------- extruded item sprites (cached per item) ----------------

typedef struct {
    float *v;   // local-space mesh, VERT_FLOATS layout with br baked, light = 1
    int n;
} SpriteMesh;

static SpriteMesh sprite_cache[N_ITEMS + 1];   // +1: held torch uses its block tile
#define SPRITE_TORCH_SLOT N_ITEMS

// local space: sprite spans x 0..1 (left->right), y 0..1 (bottom->top), thickness z
static void sprite_emit_quad(SpriteMesh *m, V3 a, V3 b, V3 c, V3 d,
                             float u0, float v0, float u1, float v1, float br) {
    m->v = realloc(m->v, (size_t)(m->n + 6 * VERT_FLOATS) * sizeof(float));
    V3 P[4] = {a, b, c, d};
    float uv[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
    int idx[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        float *o = &m->v[m->n];
        int k = idx[i];
        o[0] = P[k].x; o[1] = P[k].y; o[2] = P[k].z;
        o[3] = uv[k][0]; o[4] = uv[k][1];
        o[5] = 1.0f; o[6] = 0.0f; o[7] = br;
        m->n += VERT_FLOATS;
    }
}

static const SpriteMesh *sprite_mesh(uint16_t item_id) {
    int slot, tile;
    if (item_id == B_TORCH) {
        slot = SPRITE_TORCH_SLOT;
        tile = T_TORCH;
    } else {
        slot = item_id - I_FIRST;
        if (slot < 0 || slot >= N_ITEMS) return NULL;
        tile = id_icon_sprite(item_id);
        if (tile < 0) return NULL;
    }
    SpriteMesh *m = &sprite_cache[slot];
    if (m->v) return m;
    float u0, v0, u1, v1;
    atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
    float th = 1.0f / 16.0f;
    // front and back as single alpha-tested quads
    sprite_emit_quad(m, v3(0, 0, th / 2), v3(1, 0, th / 2), v3(1, 1, th / 2), v3(0, 1, th / 2),
                     u0, v0, u1, v1, 1.0f);
    sprite_emit_quad(m, v3(1, 0, -th / 2), v3(0, 0, -th / 2), v3(0, 1, -th / 2), v3(1, 1, -th / 2),
                     u1, v0, u0, v1, 0.8f);
    // edge strips where a pixel borders a transparent one
    float du = (u1 - u0) / 16.0f, dv = (v1 - v0) / 16.0f;
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            if (!atlas_px_opaque(tile, x, y)) continue;
            // pixel rect in local space; sprite v axis is inverted (y up)
            float x0 = (float)x / 16, x1 = (float)(x + 1) / 16;
            float y0 = 1.0f - (float)(y + 1) / 16, y1 = 1.0f - (float)y / 16;
            float pu0 = u0 + (x + 0.35f) * du, pu1 = u0 + (x + 0.65f) * du;
            float pv0 = v0 + (y + 0.35f) * dv, pv1 = v0 + (y + 0.65f) * dv;
            if (x == 0 || !atlas_px_opaque(tile, x - 1, y))
                sprite_emit_quad(m, v3(x0, y0, -th / 2), v3(x0, y0, th / 2), v3(x0, y1, th / 2),
                                 v3(x0, y1, -th / 2), pu0, pv0, pu1, pv1, 0.68f);
            if (x == 15 || !atlas_px_opaque(tile, x + 1, y))
                sprite_emit_quad(m, v3(x1, y0, th / 2), v3(x1, y0, -th / 2), v3(x1, y1, -th / 2),
                                 v3(x1, y1, th / 2), pu0, pv0, pu1, pv1, 0.68f);
            if (y == 0 || !atlas_px_opaque(tile, x, y - 1))
                sprite_emit_quad(m, v3(x0, y1, th / 2), v3(x1, y1, th / 2), v3(x1, y1, -th / 2),
                                 v3(x0, y1, -th / 2), pu0, pv0, pu1, pv1, 1.0f);
            if (y == 15 || !atlas_px_opaque(tile, x, y + 1))
                sprite_emit_quad(m, v3(x0, y0, -th / 2), v3(x1, y0, -th / 2), v3(x1, y0, th / 2),
                                 v3(x0, y0, th / 2), pu0, pv0, pu1, pv1, 0.55f);
        }
    }
    return m;
}

static void vm_sprite(const XForm *t, const SpriteMesh *m, float sky, float blk) {
    for (int i = 0; i < m->n && vm_n + VERT_FLOATS <= VM_MAX_FLOATS; i += VERT_FLOATS) {
        V3 p = xform(t, v3(m->v[i], m->v[i + 1], m->v[i + 2]));
        float *o = &vmbuf[vm_n];
        o[0] = p.x; o[1] = p.y; o[2] = p.z;
        o[3] = m->v[i + 3]; o[4] = m->v[i + 4];
        o[5] = sky; o[6] = blk;
        o[7] = m->v[i + 7];
        vm_n += VERT_FLOATS;
    }
}

// ---------------- main render ----------------

void viewmodel_render(const ViewModelState *vm) {
    vm_n = 0;
    float sky = vm->sky, blk = vm->blk;

    // swing progress: 0..1 arc
    float s = clamp01(1.0f - vm->swing);
    float arc = sinf(s * PI_F);
    float equip_drop = vm->equip * vm->equip * 0.6f;
    float bobx = cosf(vm->bob_phase * PI_F) * 0.022f;
    float boby = fabsf(sinf(vm->bob_phase * PI_F)) * 0.026f;

    uint16_t id = vm->held_id;
    if (id == B_TORCH) {
        const SpriteMesh *m = sprite_mesh(id);
        if (m) {
            XForm t;
            t.scale = 0.55f;
            t.rx = -0.12f + arc * -1.0f;
            t.ry = 0.30f + arc * 0.3f;
            t.rz = 0.05f;
            t.pos = v3(0.40f + bobx - arc * 0.12f,
                       -0.58f + boby - equip_drop - arc * 0.15f,
                       -0.66f + arc * -0.12f);
            vm_sprite(&t, m, sky, fmaxf(blk, 0.85f));   // torch lights itself
        }
    } else if (IS_BLOCK_ID(id)) {
        XForm t;
        t.scale = 0.30f;
        t.rx = -0.10f + arc * -0.9f;
        t.ry = 0.62f + arc * 0.35f;
        t.rz = 0.0f;
        t.pos = v3(0.43f + bobx - arc * 0.10f,
                   -0.46f + boby - equip_drop - arc * 0.16f,
                   -0.74f + arc * -0.12f);
        vm_block(&t, (uint8_t)id, sky, blk);
    } else if (IS_ITEM_ID(id)) {
        const SpriteMesh *m = sprite_mesh(id);
        if (m) {
            XForm t;
            t.scale = 0.62f;
            t.rx = -0.35f + arc * -1.25f;
            t.ry = 0.55f + arc * 0.30f;
            t.rz = -0.15f;
            t.pos = v3(0.38f + bobx - arc * 0.14f,
                       -0.64f + boby - equip_drop - arc * 0.18f,
                       -0.72f + arc * -0.14f);
            vm_sprite(&t, m, sky, blk);
        }
    } else {
        // bare arm: base at the bottom right, reaching up-forward into view
        XForm t;
        t.scale = 1.0f;
        t.rx = -1.05f + arc * -0.9f;
        t.ry = -0.28f + arc * 0.5f;
        t.rz = 0.0f;
        t.pos = v3(0.46f + bobx - arc * 0.16f,
                   -0.68f + boby - equip_drop - arc * 0.05f,
                   -0.50f + arc * -0.14f);
        vm_box(&t, 0.14f, 0.66f, 0.14f, SPR_ARM, sky, blk);
    }

    r_viewmodel_begin(vm->fb_w, vm->fb_h, vm->sun);
    r_entity_draw(vmbuf, vm_n, 1, 1, 1);
    r_entity_end();
}
