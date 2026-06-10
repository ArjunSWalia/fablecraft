#include "noise.h"
#include <math.h>

static inline int nfloor(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }
static inline float nfade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
static inline float nlerp(float a, float b, float t) { return a + (b - a) * t; }

static const float G2X[8] = {1, -1, 0, 0, 0.70710678f, -0.70710678f, 0.70710678f, -0.70710678f};
static const float G2Y[8] = {0, 0, 1, -1, 0.70710678f, 0.70710678f, -0.70710678f, -0.70710678f};

static inline float grad2(int ix, int iy, float dx, float dy, uint32_t seed) {
    uint32_t h = hash2u(ix, iy, seed) & 7u;
    return G2X[h] * dx + G2Y[h] * dy;
}

float perlin2(float x, float y, uint32_t seed) {
    int x0 = nfloor(x), y0 = nfloor(y);
    float fx = x - (float)x0, fy = y - (float)y0;
    float u = nfade(fx), v = nfade(fy);
    float n00 = grad2(x0, y0, fx, fy, seed);
    float n10 = grad2(x0 + 1, y0, fx - 1, fy, seed);
    float n01 = grad2(x0, y0 + 1, fx, fy - 1, seed);
    float n11 = grad2(x0 + 1, y0 + 1, fx - 1, fy - 1, seed);
    float n = nlerp(nlerp(n00, n10, u), nlerp(n01, n11, u), v);
    return n * 1.41421356f;
}

// 12 cube-edge gradients
static const float G3[12][3] = {
    {1, 1, 0}, {-1, 1, 0}, {1, -1, 0}, {-1, -1, 0},
    {1, 0, 1}, {-1, 0, 1}, {1, 0, -1}, {-1, 0, -1},
    {0, 1, 1}, {0, -1, 1}, {0, 1, -1}, {0, -1, -1},
};

static inline float grad3(int ix, int iy, int iz, float dx, float dy, float dz, uint32_t seed) {
    uint32_t h = hash3u(ix, iy, iz, seed) % 12u;
    return G3[h][0] * dx + G3[h][1] * dy + G3[h][2] * dz;
}

float perlin3(float x, float y, float z, uint32_t seed) {
    int x0 = nfloor(x), y0 = nfloor(y), z0 = nfloor(z);
    float fx = x - (float)x0, fy = y - (float)y0, fz = z - (float)z0;
    float u = nfade(fx), v = nfade(fy), w = nfade(fz);
    float n000 = grad3(x0, y0, z0, fx, fy, fz, seed);
    float n100 = grad3(x0 + 1, y0, z0, fx - 1, fy, fz, seed);
    float n010 = grad3(x0, y0 + 1, z0, fx, fy - 1, fz, seed);
    float n110 = grad3(x0 + 1, y0 + 1, z0, fx - 1, fy - 1, fz, seed);
    float n001 = grad3(x0, y0, z0 + 1, fx, fy, fz - 1, seed);
    float n101 = grad3(x0 + 1, y0, z0 + 1, fx - 1, fy, fz - 1, seed);
    float n011 = grad3(x0, y0 + 1, z0 + 1, fx, fy - 1, fz - 1, seed);
    float n111 = grad3(x0 + 1, y0 + 1, z0 + 1, fx - 1, fy - 1, fz - 1, seed);
    float nx00 = nlerp(n000, n100, u), nx10 = nlerp(n010, n110, u);
    float nx01 = nlerp(n001, n101, u), nx11 = nlerp(n011, n111, u);
    float n = nlerp(nlerp(nx00, nx10, v), nlerp(nx01, nx11, v), w);
    return n * 0.93f;   // ~[-1,1] for edge gradients
}

float fbm2(float x, float y, int octaves, uint32_t seed) {
    float sum = 0, amp = 1, norm = 0, freq = 1;
    for (int o = 0; o < octaves; o++) {
        sum += amp * perlin2(x * freq + (float)(o * 13), y * freq - (float)(o * 7), seed + (uint32_t)o * 0x9E3779B9u);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.02f;
    }
    return sum / norm;
}

float fbm3(float x, float y, float z, int octaves, uint32_t seed) {
    float sum = 0, amp = 1, norm = 0, freq = 1;
    for (int o = 0; o < octaves; o++) {
        sum += amp * perlin3(x * freq + (float)(o * 13), y * freq, z * freq - (float)(o * 7),
                             seed + (uint32_t)o * 0x9E3779B9u);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.02f;
    }
    return sum / norm;
}

float ridged2(float x, float y, int octaves, uint32_t seed) {
    float n = fbm2(x, y, octaves, seed ^ 0xABCD1234u);
    float r = 1.0f - fabsf(n) * 2.2f;   // sharp crest where the fbm crosses zero
    if (r < 0) r = 0;
    return r * r;
}
