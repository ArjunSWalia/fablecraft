#include "world.h"
#include "noise.h"
#include "mathx.h"
#include <string.h>
#include <stdlib.h>

static inline uint32_t s32(uint64_t seed, uint32_t salt) {
    return (uint32_t)(seed ^ (seed >> 32)) ^ salt;
}

int gen_surface_height(uint64_t seed, int wx, int wz) {
    uint32_t s = s32(seed, 0);
    float x = (float)wx, z = (float)wz;
    float cont  = fbm2(x * 0.0021f, z * 0.0021f, 4, s ^ 0x11111111u) * 1.5f;
    float hill  = fbm2((x + 523.0f) * 0.0085f, (z + 201.0f) * 0.0085f, 4, s ^ 0x22222222u);
    float mmask = fbm2((x + 1713.0f) * 0.0014f, (z - 913.0f) * 0.0014f, 3, s ^ 0x33333333u);
    float mm    = smoothstepf(0.12f, 0.50f, mmask);
    float ridge = ridged2(x * 0.0052f, z * 0.0052f, 4, s ^ 0x44444444u);
    float hf = 60.0f + cont * 16.0f + hill * 7.5f + mm * (ridge * 52.0f + 6.0f);
    hf += 8.0f * (smoothstepf(50.0f, 66.0f, hf) - 0.5f);   // steeper shorelines
    int h = (int)hf;
    if (h < 4) h = 4;
    if (h > 122) h = 122;
    return h;
}

// trunk height (0 = no tree at this column)
static int tree_at(uint64_t seed, int wx, int wz, int h) {
    if (h <= SEA_LEVEL + 1 || h > 83) return 0;
    uint32_t s = s32(seed, 0x7EEE0000u);
    float forest = fbm2((float)wx * 0.004f, (float)wz * 0.004f, 2, s);
    float chance = lerpf(0.0015f, 0.022f, clamp01(forest * 0.5f + 0.5f));
    uint32_t hsh = hash2u(wx, wz, s ^ 0xABCD1234u);
    if ((float)(hsh & 0xFFFFu) / 65536.0f >= chance) return 0;
    return 4 + (int)((hsh >> 16) % 3u);
}

static inline void stamp(Chunk *c, int lx, int y, int lz, uint8_t b, bool only_air) {
    if (lx < 0 || lx >= CHUNK_X || lz < 0 || lz >= CHUNK_Z || y < 0 || y >= CHUNK_Y) return;
    int i = CIDX(lx, y, lz);
    if (only_air && c->blocks[i] != B_AIR) return;
    c->blocks[i] = b;
}

// cave noise lattice: arr[y/4][z/4][x/4], y 0..128 step 4, x/z 0..16 step 4
static inline float trilerp_cave(const float arr[33][5][5], int x, int y, int z) {
    int x0 = x >> 2, y0 = y >> 2, z0 = z >> 2;
    float fx = (float)(x & 3) * 0.25f, fy = (float)(y & 3) * 0.25f, fz = (float)(z & 3) * 0.25f;
    float c00 = lerpf(arr[y0][z0][x0],     arr[y0][z0][x0 + 1],     fx);
    float c10 = lerpf(arr[y0][z0 + 1][x0], arr[y0][z0 + 1][x0 + 1], fx);
    float c01 = lerpf(arr[y0 + 1][z0][x0],     arr[y0 + 1][z0][x0 + 1],     fx);
    float c11 = lerpf(arr[y0 + 1][z0 + 1][x0], arr[y0 + 1][z0 + 1][x0 + 1], fx);
    return lerpf(lerpf(c00, c10, fz), lerpf(c01, c11, fz), fy);
}

void gen_chunk(World *w, Chunk *c) {
    memset(c->blocks, 0, sizeof c->blocks);
    uint64_t seed = w->seed;
    uint32_t s = s32(seed, 0);
    int bx = c->cx * CHUNK_X, bz = c->cz * CHUNK_Z;

    // column heights including margin for trees rooted outside this chunk
    int hgt[24][24];   // [z+4][x+4], coords -4..19
    for (int z = -4; z < 20; z++)
        for (int x = -4; x < 20; x++)
            hgt[z + 4][x + 4] = gen_surface_height(seed, bx + x, bz + z);

    // coarse cave noise lattice (trilinearly interpolated per block)
    static float cav1[33][5][5], cav2[33][5][5];
    for (int ly = 0; ly <= 32; ly++)
        for (int lz = 0; lz <= 4; lz++)
            for (int lx = 0; lx <= 4; lx++) {
                float X = (float)(bx + lx * 4), Y = (float)(ly * 4), Z = (float)(bz + lz * 4);
                cav1[ly][lz][lx] = fbm3(X * 0.017f, Y * 0.028f, Z * 0.017f, 3, s ^ 0xCAFE0000u);
                cav2[ly][lz][lx] = fbm3((X + 713.0f) * 0.012f, Y * 0.016f, (Z - 291.0f) * 0.012f, 3,
                                        s ^ 0xBEEF0000u);
            }

    for (int z = 0; z < CHUNK_Z; z++) {
        for (int x = 0; x < CHUNK_X; x++) {
            int wx = bx + x, wz = bz + z;
            int h = hgt[z + 4][x + 4];
            bool snowy = h >= 95;
            bool rocky = !snowy && h >= 84;
            bool beach = h >= SEA_LEVEL - 1 && h <= SEA_LEVEL + 2;
            bool underwater = h < SEA_LEVEL - 1;
            bool sandy_floor = underwater && h >= SEA_LEVEL - 6;

            for (int y = 0; y <= h && y < CHUNK_Y; y++) {
                uint8_t b;
                if (y == 0) b = B_BEDROCK;
                else if (y <= 2 && (hash3u(wx, y, wz, s ^ 0x0BED0000u) & 1u) == 0) b = B_BEDROCK;
                else if (y == h) {
                    if (snowy) b = B_SNOWGRASS;
                    else if (rocky) b = B_STONE;
                    else if (beach || sandy_floor) b = B_SAND;
                    else if (underwater)
                        b = (hash2u(wx, wz, s ^ 0x05EA0000u) % 3u == 0) ? B_GRAVEL : B_DIRT;
                    else b = B_GRASS;
                } else if (y >= h - 3) {
                    if (rocky) b = B_STONE;
                    else if (beach || sandy_floor) b = B_SAND;
                    else b = B_DIRT;
                } else {
                    b = B_STONE;
                }
                c->blocks[CIDX(x, y, z)] = b;
            }

            // ocean / lake water
            for (int y = h + 1; y <= SEA_LEVEL; y++)
                c->blocks[CIDX(x, y, z)] = B_WATER;

            // caves: tunnels where two noise fields both pass near zero, plus rare deep rooms
            int carve_top = (h <= SEA_LEVEL + 1) ? h - 12 : h - 5;
            for (int y = 3; y <= carve_top && y < CHUNK_Y; y++) {
                float d1 = trilerp_cave((const float (*)[5][5])cav1, x, y, z);
                float d2 = trilerp_cave((const float (*)[5][5])cav2, x, y, z);
                float tt = 0.042f + 0.016f * clamp01(1.0f - (float)y / 70.0f);
                if ((fabsf(d1) < tt && fabsf(d2) < tt) || (d1 > 0.64f && y < 36))
                    c->blocks[CIDX(x, y, z)] = B_AIR;
            }

            // ore veins (4x4x4 cells, consistent across chunk borders)
            for (int y = 1; y < h - 3 && y < CHUNK_Y; y++) {
                if (c->blocks[CIDX(x, y, z)] != B_STONE) continue;
                uint32_t ch = hash3u(wx >> 2, y >> 2, wz >> 2, s ^ 0x00BE5000u);
                float cf = (float)(ch & 0xFFFFu) / 65536.0f;
                uint8_t ore = 0; float fill = 0;
                if (y < 14 && cf < 0.013f)      { ore = B_DIAMOND_ORE; fill = 0.14f; }
                else if (y < 26 && cf < 0.030f) { ore = B_GOLD_ORE;    fill = 0.16f; }
                else if (y < 52 && cf < 0.065f) { ore = B_IRON_ORE;    fill = 0.20f; }
                else if (y < 84 && cf < 0.115f) { ore = B_COAL_ORE;    fill = 0.30f; }
                else if (y < 64 && cf < 0.135f) { ore = B_GRAVEL;      fill = 0.50f; }
                else if (y < 84 && cf < 0.160f) { ore = B_DIRT;        fill = 0.50f; }
                if (ore && hash3f(wx, y, wz, s ^ 0x09E20000u) < fill)
                    c->blocks[CIDX(x, y, z)] = ore;
            }
        }
    }

    // trees (rooted in this chunk or the margin, stamped deterministically)
    for (int tz = -4; tz < 20; tz++) {
        for (int tx = -4; tx < 20; tx++) {
            int h = hgt[tz + 4][tx + 4];
            int th = tree_at(seed, bx + tx, bz + tz, h);
            if (!th) continue;
            for (int dy = 1; dy <= th; dy++)
                stamp(c, tx, h + dy, tz, B_LOG, false);
            for (int dy = th - 1; dy <= th; dy++)
                for (int ox = -2; ox <= 2; ox++)
                    for (int oz = -2; oz <= 2; oz++) {
                        if (ox == 0 && oz == 0) continue;   // trunk
                        if (abs(ox) == 2 && abs(oz) == 2 &&
                            (hash3u(bx + tx + ox, h + dy, bz + tz + oz, s ^ 0x1EAF0000u) & 1u))
                            continue;
                        stamp(c, tx + ox, h + dy, tz + oz, B_LEAVES, true);
                    }
            for (int ox = -1; ox <= 1; ox++)
                for (int oz = -1; oz <= 1; oz++)
                    stamp(c, tx + ox, h + th + 1, tz + oz, B_LEAVES, true);
            stamp(c, tx, h + th + 2, tz, B_LEAVES, true);
            stamp(c, tx + 1, h + th + 2, tz, B_LEAVES, true);
            stamp(c, tx - 1, h + th + 2, tz, B_LEAVES, true);
            stamp(c, tx, h + th + 2, tz + 1, B_LEAVES, true);
            stamp(c, tx, h + th + 2, tz - 1, B_LEAVES, true);
        }
    }
}

void gen_find_spawn(uint64_t seed, double *sx, double *sy, double *sz) {
    for (int r = 0; r <= 60; r++) {
        int d = r * 5;
        int cand[8][2] = {{d, 0}, {-d, 0}, {0, d}, {0, -d}, {d, d}, {d, -d}, {-d, d}, {-d, -d}};
        int n = (r == 0) ? 1 : 8;
        for (int k = 0; k < n; k++) {
            int x = cand[k][0], z = cand[k][1];
            int h = gen_surface_height(seed, x, z);
            if (h > SEA_LEVEL + 1 && h < 88 && tree_at(seed, x, z, h) == 0) {
                *sx = x + 0.5; *sy = h + 1.05; *sz = z + 0.5;
                return;
            }
        }
    }
    *sx = 0.5; *sy = 90.0; *sz = 0.5;
}
