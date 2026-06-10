#include "world.h"
#include "util.h"
#include "mathx.h"
#include "noise.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t bucket_of(int cx, int cz) {
    return (uint32_t)((uint32_t)cx * 73856093u ^ (uint32_t)cz * 19349663u) & (WORLD_BUCKETS - 1);
}

void world_init(World *w, uint64_t seed, const char *save_dir) {
    memset(w, 0, sizeof *w);
    w->seed = seed;
    if (save_dir && save_dir[0]) {
        snprintf(w->save_dir, sizeof w->save_dir, "%s", save_dir);
        mkdir_p(w->save_dir);
    }
}

Chunk *world_chunk(World *w, int cx, int cz) {
    for (Chunk *c = w->buckets[bucket_of(cx, cz)]; c; c = c->next)
        if (c->cx == cx && c->cz == cz) return c;
    return NULL;
}

// ---------------- persistence (RLE chunk files) ----------------

static void chunk_path(World *w, int cx, int cz, char *out, size_t n) {
    snprintf(out, n, "%s/c.%d.%d.dat", w->save_dir, cx, cz);
}

static bool chunk_load_file(World *w, Chunk *c) {
    if (!w->save_dir[0]) return false;
    char path[600];
    chunk_path(w, c->cx, c->cz, path, sizeof path);
    size_t n = 0;
    uint8_t *d = file_read(path, &n);
    if (!d) return false;
    bool ok = false;
    if (n >= 4 && d[0] == 1) {
        size_t i = 1, vi = 0;
        while (i + 3 <= n && vi < CHUNK_VOL) {
            uint32_t cnt = (uint32_t)d[i] | ((uint32_t)d[i + 1] << 8);
            uint8_t b = d[i + 2];
            i += 3;
            if (cnt == 0 || vi + cnt > CHUNK_VOL) { vi = 0; break; }
            memset(c->blocks + vi, b, cnt);
            vi += cnt;
        }
        ok = (vi == CHUNK_VOL);
    }
    free(d);
    if (ok) c->modified = true;   // file exists => player-touched, keep persisting
    return ok;
}

bool world_save_chunk(World *w, Chunk *c) {
    if (!w->save_dir[0] || !c->modified) return true;
    uint8_t *out = malloc((size_t)CHUNK_VOL * 3 + 1);
    if (!out) return false;
    size_t oi = 0;
    out[oi++] = 1;   // version
    int i = 0;
    while (i < CHUNK_VOL) {
        uint8_t b = c->blocks[i];
        int run = 1;
        while (i + run < CHUNK_VOL && c->blocks[i + run] == b && run < 65535) run++;
        out[oi++] = (uint8_t)(run & 0xFF);
        out[oi++] = (uint8_t)(run >> 8);
        out[oi++] = b;
        i += run;
    }
    char path[600];
    chunk_path(w, c->cx, c->cz, path, sizeof path);
    bool ok = file_write(path, out, oi);
    free(out);
    return ok;
}

void world_save_modified(World *w) {
    if (!w->save_dir[0]) return;
    for (int b = 0; b < WORLD_BUCKETS; b++)
        for (Chunk *c = w->buckets[b]; c; c = c->next)
            if (c->modified) world_save_chunk(w, c);
}

// ---------------- block access ----------------

uint8_t world_block(World *w, int wx, int wy, int wz) {
    if (wy < 0) return B_BEDROCK;
    if (wy >= CHUNK_Y) return B_AIR;
    Chunk *c = world_chunk(w, wx >> 4, wz >> 4);
    if (!c) return B_AIR;
    return c->blocks[CIDX(wx & 15, wy, wz & 15)];
}

uint8_t world_light_at(World *w, int wx, int wy, int wz) {
    if (wy >= CHUNK_Y) return 0x0F;
    if (wy < 0) return 0x00;
    Chunk *c = world_chunk(w, wx >> 4, wz >> 4);
    if (!c) return 0x0F;
    return c->light[CIDX(wx & 15, wy, wz & 15)];
}

// ---------------- lighting ----------------
// Relighting works on an area of up to 3x3 chunks at once: all light inside the
// area is recomputed from scratch, seeded only from outside the area. This keeps
// removed light sources from being re-imported via stale neighbor values (a
// source's reach is < 16 blocks, so stale light never survives beyond the ring).

#define LQ_CAP (CHUNK_VOL * 16)
#define LS_MAX 5
static int32_t lq[LQ_CAP];
static uint8_t ls_old[LS_MAX * LS_MAX][CHUNK_VOL];

typedef struct {
    int cx0, cz0, nx, nz;             // area origin and dims, max 5x5
    Chunk *grid[LS_MAX][LS_MAX];      // [czi][cxi], NULL if not loaded
} LightSet;

static const int DX6[6] = {1, -1, 0, 0, 0, 0};
static const int DY6[6] = {0, 0, 1, -1, 0, 0};
static const int DZ6[6] = {0, 0, 0, 0, 1, -1};

static inline int32_t ls_pack(int idx, int cxi, int czi) {
    return idx | (cxi << 15) | (czi << 18);
}

static void ls_bfs(LightSet *ls, int tail, int shift) {
    int head = 0;
    while (head < tail) {
        int32_t it = lq[head++];
        int idx = it & 0x7FFF;
        int cxi = (it >> 15) & 7, czi = (it >> 18) & 7;
        Chunk *c = ls->grid[czi][cxi];
        int lv = (c->light[idx] >> shift) & 0xF;
        if (lv < 2) continue;
        int x = idx & 15, z = (idx >> 4) & 15, y = idx >> 8;
        for (int d = 0; d < 6; d++) {
            int nx = x + DX6[d], ny = y + DY6[d], nz = z + DZ6[d];
            if (ny < 0 || ny >= CHUNK_Y) continue;
            int ncxi = cxi, nczi = czi;
            if (nx < 0) { ncxi--; nx = 15; } else if (nx > 15) { ncxi++; nx = 0; }
            if (nz < 0) { nczi--; nz = 15; } else if (nz > 15) { nczi++; nz = 0; }
            if (ncxi < 0 || ncxi >= ls->nx || nczi < 0 || nczi >= ls->nz) continue;
            Chunk *nc = ls->grid[nczi][ncxi];
            if (!nc) continue;
            int j = CIDX(nx, ny, nz);
            int cand = lv - 1 - BLOCKS[nc->blocks[j]].opacity;
            if (cand <= 0) continue;
            int cur = (nc->light[j] >> shift) & 0xF;
            if (cand > cur) {
                nc->light[j] = (uint8_t)((nc->light[j] & ~(0xF << shift)) | (cand << shift));
                if (tail < LQ_CAP) lq[tail++] = ls_pack(j, ncxi, nczi);
            }
        }
    }
}

// seed a border cell from a chunk outside the area
static inline int ls_seed_cell(Chunk *c, int idx, int incoming, int shift, int cxi, int czi,
                               int tail) {
    int cand = incoming - 1 - BLOCKS[c->blocks[idx]].opacity;
    if (cand > ((c->light[idx] >> shift) & 0xF)) {
        c->light[idx] = (uint8_t)((c->light[idx] & ~(0xF << shift)) | (cand << shift));
        if (tail < LQ_CAP) lq[tail++] = ls_pack(idx, cxi, czi);
    }
    return tail;
}

static void world_relight_area(World *w, int cx0, int cz0, int cx1, int cz1) {
    LightSet ls;
    ls.cx0 = cx0; ls.cz0 = cz0;
    ls.nx = cx1 - cx0 + 1; ls.nz = cz1 - cz0 + 1;
    if (ls.nx > LS_MAX) ls.nx = LS_MAX;
    if (ls.nz > LS_MAX) ls.nz = LS_MAX;
    bool any = false;
    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            ls.grid[czi][cxi] = world_chunk(w, cx0 + cxi, cz0 + czi);
            if (ls.grid[czi][cxi]) any = true;
        }
    if (!any) return;

    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            Chunk *c = ls.grid[czi][cxi];
            if (!c) continue;
            memcpy(ls_old[czi * LS_MAX + cxi], c->light, CHUNK_VOL);
            memset(c->light, 0, CHUNK_VOL);
        }

    // ---- sky light: vertical seeding ----
    int tail = 0;
    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            Chunk *c = ls.grid[czi][cxi];
            if (!c) continue;
            for (int z = 0; z < CHUNK_Z; z++)
                for (int x = 0; x < CHUNK_X; x++) {
                    int level = 15;
                    for (int y = CHUNK_Y - 1; y >= 0; y--) {
                        int op = BLOCKS[c->blocks[CIDX(x, y, z)]].opacity;
                        if (op) { level -= op; if (level <= 0) break; }
                        c->light[CIDX(x, y, z)] |= (uint8_t)level;
                    }
                }
            for (int i = 0; i < CHUNK_VOL; i++)
                if ((c->light[i] & 0xF) >= 2 && tail < LQ_CAP)
                    lq[tail++] = ls_pack(i, cxi, czi);
        }

    // ---- sky light: seeds from loaded chunks outside the area ----
    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            Chunk *c = ls.grid[czi][cxi];
            if (!c) continue;
            Chunk *west  = (cxi == 0) ? world_chunk(w, cx0 - 1, cz0 + czi) : NULL;
            Chunk *east  = (cxi == ls.nx - 1) ? world_chunk(w, cx0 + ls.nx, cz0 + czi) : NULL;
            Chunk *north = (czi == 0) ? world_chunk(w, cx0 + cxi, cz0 - 1) : NULL;
            Chunk *south = (czi == ls.nz - 1) ? world_chunk(w, cx0 + cxi, cz0 + ls.nz) : NULL;
            for (int y = 0; y < CHUNK_Y; y++) {
                if (west)
                    for (int z = 0; z < CHUNK_Z; z++)
                        tail = ls_seed_cell(c, CIDX(0, y, z), west->light[CIDX(15, y, z)] & 0xF, 0, cxi, czi, tail);
                if (east)
                    for (int z = 0; z < CHUNK_Z; z++)
                        tail = ls_seed_cell(c, CIDX(15, y, z), east->light[CIDX(0, y, z)] & 0xF, 0, cxi, czi, tail);
                if (north)
                    for (int x = 0; x < CHUNK_X; x++)
                        tail = ls_seed_cell(c, CIDX(x, y, 0), north->light[CIDX(x, y, 15)] & 0xF, 0, cxi, czi, tail);
                if (south)
                    for (int x = 0; x < CHUNK_X; x++)
                        tail = ls_seed_cell(c, CIDX(x, y, 15), south->light[CIDX(x, y, 0)] & 0xF, 0, cxi, czi, tail);
            }
        }
    ls_bfs(&ls, tail, 0);

    // ---- block light: emitters + outside seeds ----
    tail = 0;
    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            Chunk *c = ls.grid[czi][cxi];
            if (!c) continue;
            for (int i = 0; i < CHUNK_VOL; i++) {
                uint8_t e = BLOCKS[c->blocks[i]].emit;
                if (e) {
                    c->light[i] = (uint8_t)((c->light[i] & 0x0F) | (e << 4));
                    if (tail < LQ_CAP) lq[tail++] = ls_pack(i, cxi, czi);
                }
            }
            Chunk *west  = (cxi == 0) ? world_chunk(w, cx0 - 1, cz0 + czi) : NULL;
            Chunk *east  = (cxi == ls.nx - 1) ? world_chunk(w, cx0 + ls.nx, cz0 + czi) : NULL;
            Chunk *north = (czi == 0) ? world_chunk(w, cx0 + cxi, cz0 - 1) : NULL;
            Chunk *south = (czi == ls.nz - 1) ? world_chunk(w, cx0 + cxi, cz0 + ls.nz) : NULL;
            for (int y = 0; y < CHUNK_Y; y++) {
                if (west)
                    for (int z = 0; z < CHUNK_Z; z++)
                        tail = ls_seed_cell(c, CIDX(0, y, z), west->light[CIDX(15, y, z)] >> 4, 4, cxi, czi, tail);
                if (east)
                    for (int z = 0; z < CHUNK_Z; z++)
                        tail = ls_seed_cell(c, CIDX(15, y, z), east->light[CIDX(0, y, z)] >> 4, 4, cxi, czi, tail);
                if (north)
                    for (int x = 0; x < CHUNK_X; x++)
                        tail = ls_seed_cell(c, CIDX(x, y, 0), north->light[CIDX(x, y, 15)] >> 4, 4, cxi, czi, tail);
                if (south)
                    for (int x = 0; x < CHUNK_X; x++)
                        tail = ls_seed_cell(c, CIDX(x, y, 15), south->light[CIDX(x, y, 0)] >> 4, 4, cxi, czi, tail);
            }
        }
    ls_bfs(&ls, tail, 4);

    for (int czi = 0; czi < ls.nz; czi++)
        for (int cxi = 0; cxi < ls.nx; cxi++) {
            Chunk *c = ls.grid[czi][cxi];
            if (!c) continue;
            c->lit = true;
            c->light_dirty = false;
            if (memcmp(ls_old[czi * LS_MAX + cxi], c->light, CHUNK_VOL) != 0) c->mesh_dirty = true;
        }
}

void world_relight_chunk(World *w, Chunk *c) {
    world_relight_area(w, c->cx, c->cz, c->cx, c->cz);
}

// ---------------- chunk lifecycle ----------------

Chunk *world_ensure_chunk(World *w, int cx, int cz) {
    Chunk *c = world_chunk(w, cx, cz);
    if (c) return c;
    c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->cx = cx; c->cz = cz;
    if (!chunk_load_file(w, c)) {
        gen_chunk(w, c);
        c->fresh = true;
    }
    uint32_t b = bucket_of(cx, cz);
    c->next = w->buckets[b];
    w->buckets[b] = c;
    w->chunk_count++;
    world_relight_chunk(w, c);
    c->mesh_dirty = true;
    // neighbors may now receive light from us and must hide border faces
    static const int D4[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int k = 0; k < 4; k++) {
        Chunk *n = world_chunk(w, cx + D4[k][0], cz + D4[k][1]);
        if (n) { n->light_dirty = true; n->mesh_dirty = true; }
    }
    return c;
}

void world_set_block(World *w, int wx, int wy, int wz, uint8_t b) {
    if (wy < 0 || wy >= CHUNK_Y) return;
    int cx = wx >> 4, cz = wz >> 4;
    Chunk *c = world_ensure_chunk(w, cx, cz);
    if (!c) return;
    int lx = wx & 15, lz = wz & 15;
    int i = CIDX(lx, wy, lz);
    if (c->blocks[i] == b) return;
    c->blocks[i] = b;
    c->modified = true;
    c->mesh_dirty = true;
    // border face culling in adjacent meshes
    if (lx == 0)  { Chunk *n = world_chunk(w, cx - 1, cz); if (n) n->mesh_dirty = true; }
    if (lx == 15) { Chunk *n = world_chunk(w, cx + 1, cz); if (n) n->mesh_dirty = true; }
    if (lz == 0)  { Chunk *n = world_chunk(w, cx, cz - 1); if (n) n->mesh_dirty = true; }
    if (lz == 15) { Chunk *n = world_chunk(w, cx, cz + 1); if (n) n->mesh_dirty = true; }
    // joint relight of the 3x3 neighborhood (seeded only from outside it)
    world_relight_area(w, cx - 1, cz - 1, cx + 1, cz + 1);
}

void world_unload_far(World *w, int pcx, int pcz, int keep_r) {
    for (int b = 0; b < WORLD_BUCKETS; b++) {
        Chunk **pp = &w->buckets[b];
        while (*pp) {
            Chunk *c = *pp;
            int dx = c->cx - pcx, dz = c->cz - pcz;
            if (dx < 0) dx = -dx;
            if (dz < 0) dz = -dz;
            if (dx > keep_r || dz > keep_r) {
                *pp = c->next;
                if (c->modified) world_save_chunk(w, c);
                if (w->unload_cb) w->unload_cb(c);
                free(c);
                w->chunk_count--;
            } else {
                pp = &c->next;
            }
        }
    }
}

void world_destroy(World *w) {
    for (int b = 0; b < WORLD_BUCKETS; b++) {
        Chunk *c = w->buckets[b];
        while (c) {
            Chunk *nx = c->next;
            if (c->modified) world_save_chunk(w, c);
            if (w->unload_cb) w->unload_cb(c);
            free(c);
            c = nx;
        }
        w->buckets[b] = NULL;
    }
    w->chunk_count = 0;
}

// ---------------- explosions ----------------

int world_explode(World *w, float ex, float ey, float ez, float radius) {
    int n = 0;
    int r = (int)ceilf(radius);
    int cx0 = (floori(ex) - r) >> 4, cx1 = (floori(ex) + r) >> 4;
    int cz0 = (floori(ez) - r) >> 4, cz1 = (floori(ez) + r) >> 4;
    for (int by = floori(ey) - r; by <= floori(ey) + r; by++) {
        if (by < 1 || by >= CHUNK_Y) continue;
        for (int bz = floori(ez) - r; bz <= floori(ez) + r; bz++)
            for (int bx = floori(ex) - r; bx <= floori(ex) + r; bx++) {
                float dx = (float)bx + 0.5f - ex;
                float dy = (float)by + 0.5f - ey;
                float dz = (float)bz + 0.5f - ez;
                // ragged edge so craters don't look like perfect spheres
                float rr = radius - hash3f(bx, by, bz, 0xB0011u) * 1.2f;
                if (dx * dx + dy * dy + dz * dz > rr * rr) continue;
                Chunk *c = world_chunk(w, bx >> 4, bz >> 4);
                if (!c) continue;
                int i = CIDX(bx & 15, by, bz & 15);
                uint8_t b = c->blocks[i];
                if (b == B_AIR || b == B_WATER || b == B_BEDROCK) continue;
                c->blocks[i] = B_AIR;
                c->modified = true;
                c->mesh_dirty = true;
                n++;
            }
    }
    if (n) {
        world_relight_area(w, cx0 - 1, cz0 - 1, cx1 + 1, cz1 + 1);
        // neighbors of edited chunks need their border faces refreshed too
        for (int cz = cz0 - 1; cz <= cz1 + 1; cz++)
            for (int cx = cx0 - 1; cx <= cx1 + 1; cx++) {
                Chunk *c = world_chunk(w, cx, cz);
                if (c) c->mesh_dirty = true;
            }
    }
    return n;
}

// ---------------- raycast (voxel DDA) ----------------

RayHit world_raycast(World *w, float ox, float oy, float oz,
                     float dx, float dy, float dz, float max_dist) {
    RayHit r = {0};
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len < 1e-6f) return r;
    dx /= len; dy /= len; dz /= len;
    int x = floori(ox), y = floori(oy), z = floori(oz);
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
    float tdx = dx != 0 ? fabsf(1.0f / dx) : 1e30f;
    float tdy = dy != 0 ? fabsf(1.0f / dy) : 1e30f;
    float tdz = dz != 0 ? fabsf(1.0f / dz) : 1e30f;
    float tmx = dx != 0 ? (dx > 0 ? ((float)(x + 1) - ox) : (ox - (float)x)) * tdx : 1e30f;
    float tmy = dy != 0 ? (dy > 0 ? ((float)(y + 1) - oy) : (oy - (float)y)) * tdy : 1e30f;
    float tmz = dz != 0 ? (dz > 0 ? ((float)(z + 1) - oz) : (oz - (float)z)) * tdz : 1e30f;
    float t = 0;
    int face = -1;
    for (int it = 0; it < 512; it++) {
        uint8_t b = world_block(w, x, y, z);
        if (BLOCKS[b].solid && face >= 0) {
            r.hit = true;
            r.x = x; r.y = y; r.z = z;
            r.dist = t;
            r.block = b;
            r.nx = face == 0 ? -sx : 0;
            r.ny = face == 1 ? -sy : 0;
            r.nz = face == 2 ? -sz : 0;
            return r;
        }
        if (BLOCKS[b].solid && face < 0 && it > 0) return r;   // started inside solid
        if (tmx < tmy && tmx < tmz)      { x += sx; t = tmx; tmx += tdx; face = 0; }
        else if (tmy < tmz)              { y += sy; t = tmy; tmy += tdy; face = 1; }
        else                             { z += sz; t = tmz; tmz += tdz; face = 2; }
        if (t > max_dist) break;
        if (y < -2 || y > CHUNK_Y + 2) break;
    }
    return r;
}
