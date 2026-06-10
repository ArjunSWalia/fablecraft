#pragma once
#include <stdint.h>

static inline uint32_t ihash(uint32_t x) {
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
static inline uint32_t hash2u(int x, int y, uint32_t seed) {
    return ihash((uint32_t)x * 0x8DA6B343u ^ (uint32_t)y * 0xD8163841u ^ seed * 0x9E3779B9u);
}
static inline uint32_t hash3u(int x, int y, int z, uint32_t seed) {
    return ihash((uint32_t)x * 0x8DA6B343u ^ (uint32_t)y * 0xD8163841u ^
                 (uint32_t)z * 0xCB1AB31Fu ^ seed * 0x9E3779B9u);
}
// uniform [0,1)
static inline float hash2f(int x, int y, uint32_t seed) {
    return (float)hash2u(x, y, seed) * (1.0f / 4294967296.0f);
}
static inline float hash3f(int x, int y, int z, uint32_t seed) {
    return (float)hash3u(x, y, z, seed) * (1.0f / 4294967296.0f);
}

// gradient (Perlin-style) noise, output approx [-1, 1]
float perlin2(float x, float y, uint32_t seed);
float perlin3(float x, float y, float z, uint32_t seed);

// fractal sums, output approx [-1, 1]
float fbm2(float x, float y, int octaves, uint32_t seed);
float fbm3(float x, float y, float z, int octaves, uint32_t seed);

// ridged fractal, output [0, 1], peaks sharp
float ridged2(float x, float y, int octaves, uint32_t seed);
