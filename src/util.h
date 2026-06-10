#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

double time_now(void);   // monotonic seconds

// PNG (8-bit RGBA in, written as RGB; alpha ignored). flip_y for GL readbacks.
bool png_write_rgba(const char *path, const uint8_t *rgba, int w, int h, bool flip_y);

bool file_write(const char *path, const void *data, size_t n);
uint8_t *file_read(const char *path, size_t *out_n);   // malloc'd, NULL on failure
bool file_exists(const char *path);
void mkdir_p(const char *path);

static inline uint64_t splitmix64(uint64_t *s) {
    uint64_t z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
