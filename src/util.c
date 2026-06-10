#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <errno.h>

double time_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// ---------------- files ----------------

bool file_write(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    size_t w = fwrite(data, 1, n, f);
    fclose(f);
    return w == n;
}

uint8_t *file_read(const char *path, size_t *out_n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    uint8_t *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t r = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (r != (size_t)n) { free(buf); return NULL; }
    buf[n] = 0;
    if (out_n) *out_n = (size_t)n;
    return buf;
}

bool file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

void mkdir_p(const char *path) {
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    size_t len = strlen(tmp);
    if (len && tmp[len - 1] == '/') tmp[len - 1] = 0;
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

// ---------------- PNG writer ----------------

static uint32_t crc_table[256];
static bool crc_ready = false;

static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
    crc_ready = true;
}

// running CRC: start with 0xFFFFFFFF, finalize with ~crc
static uint32_t crc32_feed(uint32_t crc, const uint8_t *d, size_t n) {
    if (!crc_ready) crc_init();
    for (size_t i = 0; i < n; i++)
        crc = crc_table[(crc ^ d[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

static uint32_t adler32(const uint8_t *d, size_t n) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) {
        a = (a + d[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

static bool png_chunk(FILE *f, const char *type, const uint8_t *data, size_t n) {
    uint8_t hdr[8];
    put_be32(hdr, (uint32_t)n);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return false;
    if (n && fwrite(data, 1, n, f) != n) return false;
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_feed(crc, (const uint8_t *)type, 4);
    if (n) crc = crc32_feed(crc, data, n);
    uint8_t crcb[4];
    put_be32(crcb, ~crc);
    return fwrite(crcb, 1, 4, f) == 4;
}

bool png_write_rgba(const char *path, const uint8_t *rgba, int w, int h, bool flip_y) {
    if (w <= 0 || h <= 0) return false;
    size_t stride = 1 + (size_t)w * 3;
    size_t rawn = stride * (size_t)h;
    uint8_t *raw = malloc(rawn);
    if (!raw) return false;
    for (int y = 0; y < h; y++) {
        int sy = flip_y ? (h - 1 - y) : y;
        uint8_t *row = raw + stride * (size_t)y;
        row[0] = 0; // filter: none
        const uint8_t *src = rgba + (size_t)sy * (size_t)w * 4;
        for (int x = 0; x < w; x++) {
            row[1 + x * 3 + 0] = src[x * 4 + 0];
            row[1 + x * 3 + 1] = src[x * 4 + 1];
            row[1 + x * 3 + 2] = src[x * 4 + 2];
        }
    }
    // zlib stream with stored deflate blocks
    size_t nblocks = (rawn + 65534) / 65535;
    size_t zn = 2 + rawn + nblocks * 5 + 4;
    uint8_t *z = malloc(zn);
    if (!z) { free(raw); return false; }
    size_t zi = 0;
    z[zi++] = 0x78; z[zi++] = 0x01;
    size_t off = 0;
    while (off < rawn) {
        size_t blk = rawn - off;
        if (blk > 65535) blk = 65535;
        bool final = (off + blk == rawn);
        z[zi++] = final ? 1 : 0;
        z[zi++] = (uint8_t)(blk & 0xFF);
        z[zi++] = (uint8_t)(blk >> 8);
        z[zi++] = (uint8_t)(~blk & 0xFF);
        z[zi++] = (uint8_t)((~blk >> 8) & 0xFF);
        memcpy(z + zi, raw + off, blk);
        zi += blk;
        off += blk;
    }
    put_be32(z + zi, adler32(raw, rawn));
    zi += 4;
    free(raw);

    FILE *f = fopen(path, "wb");
    if (!f) { free(z); return false; }
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    bool ok = fwrite(sig, 1, 8, f) == 8;
    uint8_t ihdr[13];
    put_be32(ihdr, (uint32_t)w);
    put_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8;   // bit depth
    ihdr[9] = 2;   // color type RGB
    ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    ok = ok && png_chunk(f, "IHDR", ihdr, 13);
    ok = ok && png_chunk(f, "IDAT", z, zi);
    ok = ok && png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(z);
    return ok;
}
