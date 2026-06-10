#include "mesher.h"
#include "textures.h"
#include "mathx.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    Chunk *grid[3][3];   // [zi][xi], center at [1][1]
} MeshCtx;

static inline uint8_t blk_at(MeshCtx *m, int x, int y, int z) {
    if (y < 0) return B_BEDROCK;
    if (y >= CHUNK_Y) return B_AIR;
    Chunk *ch = m->grid[(z + 16) >> 4][(x + 16) >> 4];
    if (!ch) return B_AIR;
    return ch->blocks[CIDX(x & 15, y, z & 15)];
}

static inline uint8_t light_at(MeshCtx *m, int x, int y, int z) {
    if (y >= CHUNK_Y) return 0x0F;
    if (y < 0) return 0x00;
    Chunk *ch = m->grid[(z + 16) >> 4][(x + 16) >> 4];
    if (!ch) return 0x0F;
    return ch->light[CIDX(x & 15, y, z & 15)];
}

static void buf_push(MeshBuf *b, const float *vals, int n) {
    if (b->count + n > b->cap) {
        int nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->count + n) nc *= 2;
        b->v = realloc(b->v, (size_t)nc * sizeof(float));
        b->cap = nc;
    }
    memcpy(b->v + b->count, vals, (size_t)n * sizeof(float));
    b->count += n;
}

// faces: +x, -x, +y, -y, +z, -z; corners CCW seen from outside
static const int FNORM[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
static const int FCORN[6][4][3] = {
    {{1,0,1},{1,0,0},{1,1,0},{1,1,1}},   // +x
    {{0,0,0},{0,0,1},{0,1,1},{0,1,0}},   // -x
    {{0,1,1},{1,1,1},{1,1,0},{0,1,0}},   // +y
    {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},   // -y
    {{0,0,1},{1,0,1},{1,1,1},{0,1,1}},   // +z
    {{1,0,0},{0,0,0},{0,1,0},{1,1,0}},   // -z
};
static const float FBRIGHT[6] = {0.65f, 0.65f, 1.0f, 0.55f, 0.82f, 0.82f};
static const float AO_TAB[4] = {0.50f, 0.68f, 0.85f, 1.0f};

static inline bool face_visible(uint8_t b, uint8_t nb) {
    if (nb == B_AIR) return true;
    if (BLOCKS[nb].opaque) return false;
    if (b == nb && (b == B_WATER || b == B_GLASS)) return false;
    if (BLOCKS[nb].shape == SHAPE_TORCH) return true;
    return true;
}

// 4 corners (CCW from outside), per-corner uv, flat light
static void push_quad(MeshBuf *out, const float p[4][3], const float uv[4][2],
                      float sky, float blk, float br) {
    float vert[4][VERT_FLOATS];
    for (int k = 0; k < 4; k++) {
        vert[k][0] = p[k][0]; vert[k][1] = p[k][1]; vert[k][2] = p[k][2];
        vert[k][3] = uv[k][0]; vert[k][4] = uv[k][1];
        vert[k][5] = sky; vert[k][6] = blk; vert[k][7] = br;
    }
    buf_push(out, vert[0], VERT_FLOATS); buf_push(out, vert[1], VERT_FLOATS); buf_push(out, vert[2], VERT_FLOATS);
    buf_push(out, vert[0], VERT_FLOATS); buf_push(out, vert[2], VERT_FLOATS); buf_push(out, vert[3], VERT_FLOATS);
}

static void emit_torch(MeshBuf *out, MeshCtx *ctx, int x, int y, int z) {
    float u0, v0, u1, v1;
    atlas_tile_uv(T_TORCH, &u0, &v0, &u1, &v1);
    float du = (u1 - u0) / 16.0f, dv = (v1 - v0) / 16.0f;
    uint8_t l = light_at(ctx, x, y, z);
    float sky = (float)(l & 0xF) / 15.0f, blk = (float)(l >> 4) / 15.0f;
    float x0 = x + 7.0f / 16, x1 = x + 9.0f / 16;
    float z0 = z + 7.0f / 16, z1 = z + 9.0f / 16;
    float yb = (float)y, yt = y + 10.0f / 16;
    float su0 = u0 + 7 * du, su1 = u0 + 9 * du;
    float sv0 = v0 + 6 * dv, sv1 = v0 + 16 * dv;
    float side_uv[4][2] = {{su0, sv1}, {su1, sv1}, {su1, sv0}, {su0, sv0}};

    float px_[4][3] = {{x1, yb, z1}, {x1, yb, z0}, {x1, yt, z0}, {x1, yt, z1}};
    push_quad(out, px_, side_uv, sky, blk, 0.78f);
    float nx_[4][3] = {{x0, yb, z0}, {x0, yb, z1}, {x0, yt, z1}, {x0, yt, z0}};
    push_quad(out, nx_, side_uv, sky, blk, 0.78f);
    float pz_[4][3] = {{x0, yb, z1}, {x1, yb, z1}, {x1, yt, z1}, {x0, yt, z1}};
    push_quad(out, pz_, side_uv, sky, blk, 0.88f);
    float nz_[4][3] = {{x1, yb, z0}, {x0, yb, z0}, {x0, yt, z0}, {x1, yt, z0}};
    push_quad(out, nz_, side_uv, sky, blk, 0.88f);
    float tu0 = u0 + 7 * du, tu1 = u0 + 9 * du, tv0 = v0 + 3 * dv, tv1 = v0 + 5 * dv;
    float top_uv[4][2] = {{tu0, tv1}, {tu1, tv1}, {tu1, tv0}, {tu0, tv0}};
    float py_[4][3] = {{x0, yt, z1}, {x1, yt, z1}, {x1, yt, z0}, {x0, yt, z0}};
    push_quad(out, py_, top_uv, sky, blk, 1.0f);
}

void mesh_chunk(World *w, Chunk *c, MeshOut *m) {
    m->opq.count = 0;
    m->trn.count = 0;

    MeshCtx ctx;
    for (int zi = 0; zi < 3; zi++)
        for (int xi = 0; xi < 3; xi++)
            ctx.grid[zi][xi] = world_chunk(w, c->cx + xi - 1, c->cz + zi - 1);
    ctx.grid[1][1] = c;

    for (int y = 0; y < CHUNK_Y; y++)
    for (int z = 0; z < CHUNK_Z; z++)
    for (int x = 0; x < CHUNK_X; x++) {
        uint8_t b = c->blocks[CIDX(x, y, z)];
        if (b == B_AIR) continue;
        const BlockInfo *BI = &BLOCKS[b];
        if (BI->shape == SHAPE_TORCH) {
            emit_torch(&m->opq, &ctx, x, y, z);
            continue;
        }
        bool is_water = (b == B_WATER);
        float ytop = 1.0f;
        if (is_water && blk_at(&ctx, x, y + 1, z) != B_WATER) ytop = 0.875f;

        for (int f = 0; f < 6; f++) {
            int nx = x + FNORM[f][0], ny = y + FNORM[f][1], nz = z + FNORM[f][2];
            uint8_t nb = blk_at(&ctx, nx, ny, nz);
            if (!face_visible(b, nb)) continue;

            // tile and uv rect
            int tile = (f == 2) ? BI->tile_top : (f == 3) ? BI->tile_bottom : BI->tile_side;
            float u0, v0, u1, v1;
            atlas_tile_uv(tile, &u0, &v0, &u1, &v1);

            // tangent axes (the two non-normal axes)
            int axn = FNORM[f][0] ? 0 : FNORM[f][1] ? 1 : 2;
            int axu = (axn == 0) ? 1 : 0;
            int axv = (axn == 2) ? 1 : 2;

            float corner_pos[4][3], corner_uv[4][2], corner_sky[4], corner_blk[4];
            int ao_lvl[4];

            for (int k = 0; k < 4; k++) {
                const int *cc = FCORN[f][k];
                float fx = (float)cc[0], fy = (float)cc[1], fz = (float)cc[2];
                if (is_water && cc[1] == 1) fy = ytop;
                corner_pos[k][0] = (float)x + fx;
                corner_pos[k][1] = (float)y + fy;
                corner_pos[k][2] = (float)z + fz;

                // uv: keep side textures upright, top/bottom by x/z
                float uu, vv;
                switch (f) {
                    case 0: uu = 1.0f - fz; vv = 1.0f - fy; break;   // +x
                    case 1: uu = fz;        vv = 1.0f - fy; break;   // -x
                    case 2: uu = fx;        vv = fz;        break;   // +y
                    case 3: uu = fx;        vv = 1.0f - fz; break;   // -y
                    case 4: uu = fx;        vv = 1.0f - fy; break;   // +z
                    default: uu = 1.0f - fx; vv = 1.0f - fy; break;  // -z
                }
                corner_uv[k][0] = lerpf(u0, u1, uu);
                corner_uv[k][1] = lerpf(v0, v1, vv);

                // AO + smooth light from the 4 cells beyond the face at this corner
                int cint[3] = {cc[0], cc[1], cc[2]};
                int su = cint[axu] ? 1 : -1;
                int sv = cint[axv] ? 1 : -1;
                int fcell[3] = {x + FNORM[f][0], y + FNORM[f][1], z + FNORM[f][2]};
                int cu[3] = {fcell[0], fcell[1], fcell[2]}; cu[axu] += su;
                int cv[3] = {fcell[0], fcell[1], fcell[2]}; cv[axv] += sv;
                int cd[3] = {cu[0], cu[1], cu[2]}; cd[axv] += sv;

                uint8_t bu = blk_at(&ctx, cu[0], cu[1], cu[2]);
                uint8_t bv = blk_at(&ctx, cv[0], cv[1], cv[2]);
                uint8_t bd = blk_at(&ctx, cd[0], cd[1], cd[2]);
                int s1 = BLOCKS[bu].opaque ? 1 : 0;
                int s2 = BLOCKS[bv].opaque ? 1 : 0;
                int sc = BLOCKS[bd].opaque ? 1 : 0;
                ao_lvl[k] = (s1 && s2) ? 0 : 3 - (s1 + s2 + sc);

                int sky = 0, blkl = 0, cnt = 0;
                uint8_t lf = light_at(&ctx, fcell[0], fcell[1], fcell[2]);
                sky += lf & 0xF; blkl += lf >> 4; cnt++;
                if (!s1) { uint8_t l = light_at(&ctx, cu[0], cu[1], cu[2]); sky += l & 0xF; blkl += l >> 4; cnt++; }
                if (!s2) { uint8_t l = light_at(&ctx, cv[0], cv[1], cv[2]); sky += l & 0xF; blkl += l >> 4; cnt++; }
                if (!(s1 && s2) && !sc) { uint8_t l = light_at(&ctx, cd[0], cd[1], cd[2]); sky += l & 0xF; blkl += l >> 4; cnt++; }
                corner_sky[k] = (float)sky / (float)(cnt * 15);
                corner_blk[k] = (float)blkl / (float)(cnt * 15);
            }

            float fb = FBRIGHT[f];
            float vert[4][VERT_FLOATS];
            for (int k = 0; k < 4; k++) {
                vert[k][0] = corner_pos[k][0];
                vert[k][1] = corner_pos[k][1];
                vert[k][2] = corner_pos[k][2];
                vert[k][3] = corner_uv[k][0];
                vert[k][4] = corner_uv[k][1];
                vert[k][5] = corner_sky[k];
                vert[k][6] = corner_blk[k];
                vert[k][7] = fb * AO_TAB[ao_lvl[k]];
            }

            MeshBuf *out = is_water ? &m->trn : &m->opq;
            // flip the quad diagonal to avoid AO seams
            if (ao_lvl[0] + ao_lvl[2] >= ao_lvl[1] + ao_lvl[3]) {
                buf_push(out, vert[0], VERT_FLOATS); buf_push(out, vert[1], VERT_FLOATS); buf_push(out, vert[2], VERT_FLOATS);
                buf_push(out, vert[0], VERT_FLOATS); buf_push(out, vert[2], VERT_FLOATS); buf_push(out, vert[3], VERT_FLOATS);
            } else {
                buf_push(out, vert[1], VERT_FLOATS); buf_push(out, vert[2], VERT_FLOATS); buf_push(out, vert[3], VERT_FLOATS);
                buf_push(out, vert[1], VERT_FLOATS); buf_push(out, vert[3], VERT_FLOATS); buf_push(out, vert[0], VERT_FLOATS);
            }
        }
    }
    (void)w;
}

void mesh_free(MeshOut *m) {
    free(m->opq.v);
    free(m->trn.v);
    memset(m, 0, sizeof *m);
}
