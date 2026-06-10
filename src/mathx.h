#pragma once
#include <math.h>
#include <stdbool.h>

#define PI_F 3.14159265358979f
#define DEG2RAD (PI_F / 180.0f)

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float clamp01(float v) { return clampf(v, 0.0f, 1.0f); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
static inline int floori(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }
static inline int floorid(double x) { int i = (int)x; return (x < (double)i) ? i - 1 : i; }
static inline int maxi(int a, int b) { return a > b ? a : b; }
static inline int mini(int a, int b) { return a < b ? a : b; }

typedef struct { float x, y, z; } V3;

static inline V3 v3(float x, float y, float z) { return (V3){x, y, z}; }
static inline V3 v3_add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 v3_sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 v3_scale(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3_dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 v3_cross(V3 a, V3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3_len(V3 a) { return sqrtf(v3_dot(a, a)); }
static inline V3 v3_norm(V3 a) {
    float l = v3_len(a);
    return l > 1e-8f ? v3_scale(a, 1.0f / l) : v3(0, 1, 0);
}
static inline V3 v3_lerp(V3 a, V3 b, float t) {
    return v3(lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.z, b.z, t));
}

// column-major 4x4: element(row r, col c) = m[c*4 + r]
typedef struct { float m[16]; } M4;

static inline M4 m4_ident(void) {
    M4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

static inline M4 m4_mul(M4 a, M4 b) {
    M4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

static inline M4 m4_persp(float fovy_rad, float aspect, float zn, float zf) {
    M4 r = {{0}};
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zf + zn) / (zn - zf);
    r.m[11] = -1.0f;
    r.m[14] = 2.0f * zf * zn / (zn - zf);
    return r;
}

static inline M4 m4_lookat(V3 eye, V3 at, V3 up) {
    V3 f = v3_norm(v3_sub(at, eye));
    V3 s = v3_norm(v3_cross(f, up));
    V3 u = v3_cross(s, f);
    M4 r = {{0}};
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -v3_dot(s, eye);
    r.m[13] = -v3_dot(u, eye);
    r.m[14] = v3_dot(f, eye);
    r.m[15] = 1.0f;
    return r;
}

typedef struct { float p[6][4]; } Frustum;

static inline Frustum frustum_from_vp(M4 vp) {
    Frustum fr;
    float r0[4], r1[4], r2[4], r3[4];
    for (int i = 0; i < 4; i++) {
        r0[i] = vp.m[i * 4 + 0];
        r1[i] = vp.m[i * 4 + 1];
        r2[i] = vp.m[i * 4 + 2];
        r3[i] = vp.m[i * 4 + 3];
    }
    for (int i = 0; i < 4; i++) {
        fr.p[0][i] = r3[i] + r0[i];   // left
        fr.p[1][i] = r3[i] - r0[i];   // right
        fr.p[2][i] = r3[i] + r1[i];   // bottom
        fr.p[3][i] = r3[i] - r1[i];   // top
        fr.p[4][i] = r3[i] + r2[i];   // near
        fr.p[5][i] = r3[i] - r2[i];   // far
    }
    for (int k = 0; k < 6; k++) {
        float l = sqrtf(fr.p[k][0] * fr.p[k][0] + fr.p[k][1] * fr.p[k][1] + fr.p[k][2] * fr.p[k][2]);
        if (l > 1e-8f)
            for (int i = 0; i < 4; i++) fr.p[k][i] /= l;
    }
    return fr;
}

static inline bool frustum_aabb(const Frustum *f, float x0, float y0, float z0,
                                float x1, float y1, float z1) {
    for (int k = 0; k < 6; k++) {
        const float *p = f->p[k];
        float px = p[0] > 0 ? x1 : x0;
        float py = p[1] > 0 ? y1 : y0;
        float pz = p[2] > 0 ? z1 : z0;
        if (p[0] * px + p[1] * py + p[2] * pz + p[3] < 0) return false;
    }
    return true;
}
