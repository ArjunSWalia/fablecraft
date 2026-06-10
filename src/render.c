#include "render.h"
#include "mesher.h"
#include "textures.h"
#include <OpenGL/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------- shaders ----------------

static const char *WORLD_VS =
    "#version 410 core\n"
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "layout(location=2) in vec2 a_light;\n"
    "layout(location=3) in float a_br;\n"
    "uniform mat4 u_vp;\n"
    "uniform vec3 u_origin;\n"
    "uniform vec3 u_eye;\n"
    "uniform float u_time;\n"
    "uniform int u_wave;\n"
    "uniform vec2 u_uvshift;\n"
    "out vec2 v_uv; out vec2 v_light; out float v_br; out float v_dist;\n"
    "void main(){\n"
    "  vec3 wp = a_pos + u_origin;\n"
    "  if (u_wave == 1) wp.y += sin(u_time*1.7 + wp.x*0.9 + wp.z*1.1)*0.03 - 0.02;\n"
    "  v_uv = a_uv + u_uvshift; v_light = a_light; v_br = a_br;\n"
    "  v_dist = distance(wp, u_eye);\n"
    "  gl_Position = u_vp * vec4(wp, 1.0);\n"
    "}\n";

static const char *WORLD_FS =
    "#version 410 core\n"
    "in vec2 v_uv; in vec2 v_light; in float v_br; in float v_dist;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_sun;\n"
    "uniform vec3 u_fog;\n"
    "uniform float u_fog0, u_fog1;\n"
    "uniform int u_pass;\n"
    "uniform float u_alpha;\n"
    "uniform vec3 u_tint;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  vec4 t = texture(u_tex, v_uv);\n"
    "  if (u_pass == 0 && t.a < 0.5) discard;\n"
    "  float lt = max(v_light.x * u_sun, v_light.y);\n"
    "  lt = 0.045 + 0.955 * lt * lt * 0.8 + 0.2 * lt * 0.955;\n"
    "  vec3 c = t.rgb * lt * v_br * u_tint;\n"
    "  float f = smoothstep(u_fog0, u_fog1, v_dist);\n"
    "  c = mix(c, u_fog, f);\n"
    "  o = vec4(c, u_pass == 0 ? 1.0 : t.a * u_alpha);\n"
    "}\n";

static const char *SKY_VS =
    "#version 410 core\n"
    "layout(location=0) in vec2 a_pos;\n"
    "out vec2 v_ndc;\n"
    "void main(){ v_ndc = a_pos; gl_Position = vec4(a_pos, 0.9999, 1.0); }\n";

static const char *SKY_FS =
    "#version 410 core\n"
    "in vec2 v_ndc;\n"
    "uniform vec3 u_fwd, u_right, u_up;\n"
    "uniform float u_tanh, u_aspect;\n"
    "uniform vec3 u_sundir;\n"
    "uniform float u_day;\n"
    "uniform int u_under;\n"
    "uniform vec3 u_fog;\n"
    "out vec4 o;\n"
    "float h3(vec3 p){ return fract(sin(dot(p, vec3(12.9898,78.233,37.719)))*43758.5453); }\n"
    "void main(){\n"
    "  if (u_under == 1) { o = vec4(u_fog, 1.0); return; }\n"
    "  vec3 dir = normalize(u_fwd + u_right*(v_ndc.x*u_tanh*u_aspect) + u_up*(v_ndc.y*u_tanh));\n"
    "  float el = dir.y;\n"
    "  vec3 zen = mix(vec3(0.010,0.013,0.044), vec3(0.30,0.54,0.94), u_day);\n"
    "  vec3 hor = mix(vec3(0.034,0.040,0.085), vec3(0.69,0.81,0.93), u_day);\n"
    "  float sunlow = 1.0 - smoothstep(0.0, 0.38, abs(u_sundir.y));\n"
    "  vec3 flatdir = normalize(vec3(dir.x, 0.0, dir.z) + 1e-5);\n"
    "  vec3 flatsun = normalize(vec3(u_sundir.x, 0.0, u_sundir.z) + 1e-5);\n"
    "  float toward = pow(max(dot(flatdir, flatsun), 0.0), 2.5);\n"
    "  hor = mix(hor, vec3(0.99,0.44,0.20), sunlow * toward * 0.8);\n"
    "  vec3 c = mix(hor, zen, smoothstep(0.02, 0.45, el));\n"
    "  if (el < 0.0) c = mix(hor, hor*0.32, smoothstep(0.0, -0.35, el));\n"
    "  float d = dot(dir, u_sundir);\n"
    "  float disc = smoothstep(0.99935, 0.99965, d);\n"
    "  float glow = pow(max(d, 0.0), 28.0) * 0.20 * (0.25 + 0.75*u_day);\n"
    "  c += vec3(1.0, 0.93, 0.70) * (disc * 1.6 + glow);\n"
    "  float md = dot(dir, -u_sundir);\n"
    "  float moon = smoothstep(0.99950, 0.99980, md) * (1.0 - u_day);\n"
    "  c += vec3(0.86, 0.89, 0.95) * moon;\n"
    "  if (u_day < 0.5 && el > -0.1) {\n"
    "    vec3 sd = dir * 230.0;\n"
    "    vec3 id = floor(sd);\n"
    "    float h = h3(id);\n"
    "    if (h > 0.9972) {\n"
    "      float d2 = length(fract(sd) - 0.5);\n"
    "      c += vec3(1.0) * smoothstep(0.32, 0.05, d2) * (1.0 - u_day*2.0) * (0.4 + 0.6*h3(id+7.0));\n"
    "    }\n"
    "  }\n"
    "  o = vec4(c, 1.0);\n"
    "}\n";

static const char *UI_VS =
    "#version 410 core\n"
    "layout(location=0) in vec2 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "layout(location=2) in vec4 a_col;\n"
    "uniform vec2 u_screen;\n"
    "out vec2 v_uv; out vec4 v_col;\n"
    "void main(){\n"
    "  v_uv = a_uv; v_col = a_col;\n"
    "  gl_Position = vec4(a_pos.x/u_screen.x*2.0-1.0, 1.0-a_pos.y/u_screen.y*2.0, 0.0, 1.0);\n"
    "}\n";

static const char *UI_FS =
    "#version 410 core\n"
    "in vec2 v_uv; in vec4 v_col;\n"
    "uniform sampler2D u_tex;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  vec4 t = (v_uv.x < -0.5) ? vec4(1.0) : texture(u_tex, v_uv);\n"
    "  o = t * v_col;\n"
    "}\n";

static const char *LINE_VS =
    "#version 410 core\n"
    "layout(location=0) in vec3 a_pos;\n"
    "uniform mat4 u_vp;\n"
    "uniform vec3 u_origin;\n"
    "void main(){ gl_Position = u_vp * vec4(a_pos + u_origin, 1.0); }\n";

static const char *LINE_FS =
    "#version 410 core\n"
    "uniform vec4 u_color;\n"
    "out vec4 o;\n"
    "void main(){ o = u_color; }\n";

static const char *CLOUD_VS =
    "#version 410 core\n"
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "uniform mat4 u_vp;\n"
    "uniform vec3 u_eye;\n"
    "out vec2 v_uv; out float v_dist;\n"
    "void main(){ v_uv = a_uv; v_dist = distance(a_pos.xz, u_eye.xz);\n"
    "  gl_Position = u_vp * vec4(a_pos, 1.0); }\n";

static const char *CLOUD_FS =
    "#version 410 core\n"
    "in vec2 v_uv; in float v_dist;\n"
    "uniform sampler2D u_tex;\n"
    "uniform vec3 u_color;\n"
    "uniform float u_fade0, u_fade1;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  float a = texture(u_tex, v_uv).a;\n"
    "  if (a < 0.1) discard;\n"
    "  a *= 0.62 * (1.0 - smoothstep(u_fade0, u_fade1, v_dist));\n"
    "  o = vec4(u_color, a);\n"
    "}\n";

// ---------------- state ----------------

static struct {
    GLuint p_world, p_sky, p_ui, p_line, p_cloud;
    // world uniforms
    GLint w_vp, w_origin, w_eye, w_time, w_wave, w_uvshift, w_tex, w_sun, w_fog, w_fog0, w_fog1, w_pass, w_alpha, w_tint;
    GLuint vao_ent, vbo_ent;
    // sky uniforms
    GLint s_fwd, s_right, s_up, s_tanh, s_aspect, s_sun, s_day, s_under, s_fog;
    // ui uniforms
    GLint u_screen, u_tex;
    // line uniforms
    GLint l_vp, l_origin, l_color;
    // cloud uniforms
    GLint c_vp, c_eye, c_tex, c_color, c_fade0, c_fade1;

    GLuint tex_atlas, tex_cloud;
    GLuint vao_sky, vbo_sky;
    GLuint vao_lines, vbo_lines;
    GLuint vao_crack, vbo_crack; int crack_verts;
    GLuint vao_ui, vbo_ui;
    GLuint vao_part, vbo_part;
    GLuint vao_cloud, vbo_cloud;

    float *ui; int ui_n, ui_cap;   // floats
    int ui_w, ui_h;

    Chunk **vis; int vis_n, vis_cap;
    int stat_chunks, stat_verts;
    MeshOut mesh_tmp;
    float *part_buf; int part_cap;
} R;

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "shader compile error:\n%s\n", log);
        return 0;
    }
    return s;
}

static GLuint make_prog(const char *vs, const char *fs) {
    GLuint v = compile(GL_VERTEX_SHADER, vs);
    GLuint f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "program link error:\n%s\n", log);
        return 0;
    }
    return p;
}

// vertex layout used by world meshes / particles / crack cube
static void world_attribs(void) {
    GLsizei st = VERT_FLOATS * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, st, (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void *)(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, st, (void *)(7 * sizeof(float)));
}

static GLuint make_tex(const uint8_t *pixels, int w, int h, bool repeat) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return t;
}

// crack overlay cube (slightly inflated), uv = crack tile 0; shifted by uniform
static void build_crack_cube(void) {
    static const int FN[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    static const int FC[6][4][3] = {
        {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, {{0,0,0},{0,0,1},{0,1,1},{0,1,0}},
        {{0,1,1},{1,1,1},{1,1,0},{0,1,0}}, {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},
        {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, {{1,0,0},{0,0,0},{0,1,0},{1,1,0}},
    };
    (void)FN;
    float u0, v0, u1, v1;
    atlas_tile_uv(T_CRACK0, &u0, &v0, &u1, &v1);
    float e = 0.0025f;
    float verts[6 * 6 * VERT_FLOATS];
    int n = 0;
    for (int f = 0; f < 6; f++) {
        float q[4][VERT_FLOATS];
        for (int k = 0; k < 4; k++) {
            q[k][0] = FC[f][k][0] ? 1.0f + e : -e;
            q[k][1] = FC[f][k][1] ? 1.0f + e : -e;
            q[k][2] = FC[f][k][2] ? 1.0f + e : -e;
            q[k][3] = (k == 1 || k == 2) ? u1 : u0;
            q[k][4] = (k >= 2) ? v0 : v1;
            q[k][5] = 1.0f; q[k][6] = 1.0f; q[k][7] = 1.0f;
        }
        int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; i++) {
            memcpy(&verts[n], q[idx[i]], VERT_FLOATS * sizeof(float));
            n += VERT_FLOATS;
        }
    }
    glGenVertexArrays(1, &R.vao_crack);
    glGenBuffers(1, &R.vbo_crack);
    glBindVertexArray(R.vao_crack);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_crack);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STATIC_DRAW);
    world_attribs();
    R.crack_verts = 36;
}

bool r_init(void) {
    R.p_world = make_prog(WORLD_VS, WORLD_FS);
    R.p_sky = make_prog(SKY_VS, SKY_FS);
    R.p_ui = make_prog(UI_VS, UI_FS);
    R.p_line = make_prog(LINE_VS, LINE_FS);
    R.p_cloud = make_prog(CLOUD_VS, CLOUD_FS);
    if (!R.p_world || !R.p_sky || !R.p_ui || !R.p_line || !R.p_cloud) return false;

    R.w_vp = glGetUniformLocation(R.p_world, "u_vp");
    R.w_origin = glGetUniformLocation(R.p_world, "u_origin");
    R.w_eye = glGetUniformLocation(R.p_world, "u_eye");
    R.w_time = glGetUniformLocation(R.p_world, "u_time");
    R.w_wave = glGetUniformLocation(R.p_world, "u_wave");
    R.w_uvshift = glGetUniformLocation(R.p_world, "u_uvshift");
    R.w_tex = glGetUniformLocation(R.p_world, "u_tex");
    R.w_sun = glGetUniformLocation(R.p_world, "u_sun");
    R.w_fog = glGetUniformLocation(R.p_world, "u_fog");
    R.w_fog0 = glGetUniformLocation(R.p_world, "u_fog0");
    R.w_fog1 = glGetUniformLocation(R.p_world, "u_fog1");
    R.w_pass = glGetUniformLocation(R.p_world, "u_pass");
    R.w_alpha = glGetUniformLocation(R.p_world, "u_alpha");
    R.w_tint = glGetUniformLocation(R.p_world, "u_tint");

    R.s_fwd = glGetUniformLocation(R.p_sky, "u_fwd");
    R.s_right = glGetUniformLocation(R.p_sky, "u_right");
    R.s_up = glGetUniformLocation(R.p_sky, "u_up");
    R.s_tanh = glGetUniformLocation(R.p_sky, "u_tanh");
    R.s_aspect = glGetUniformLocation(R.p_sky, "u_aspect");
    R.s_sun = glGetUniformLocation(R.p_sky, "u_sundir");
    R.s_day = glGetUniformLocation(R.p_sky, "u_day");
    R.s_under = glGetUniformLocation(R.p_sky, "u_under");
    R.s_fog = glGetUniformLocation(R.p_sky, "u_fog");

    R.u_screen = glGetUniformLocation(R.p_ui, "u_screen");
    R.u_tex = glGetUniformLocation(R.p_ui, "u_tex");

    R.l_vp = glGetUniformLocation(R.p_line, "u_vp");
    R.l_origin = glGetUniformLocation(R.p_line, "u_origin");
    R.l_color = glGetUniformLocation(R.p_line, "u_color");

    R.c_vp = glGetUniformLocation(R.p_cloud, "u_vp");
    R.c_eye = glGetUniformLocation(R.p_cloud, "u_eye");
    R.c_tex = glGetUniformLocation(R.p_cloud, "u_tex");
    R.c_color = glGetUniformLocation(R.p_cloud, "u_color");
    R.c_fade0 = glGetUniformLocation(R.p_cloud, "u_fade0");
    R.c_fade1 = glGetUniformLocation(R.p_cloud, "u_fade1");

    R.tex_atlas = make_tex(atlas_build(), ATLAS_W, ATLAS_H, false);
    R.tex_cloud = make_tex(cloudtex_build(), CLOUD_W, CLOUD_W, true);

    // sky fullscreen triangle
    float skyv[6] = {-1, -3, 3, 1, -1, 1};
    glGenVertexArrays(1, &R.vao_sky);
    glGenBuffers(1, &R.vbo_sky);
    glBindVertexArray(R.vao_sky);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_sky);
    glBufferData(GL_ARRAY_BUFFER, sizeof skyv, skyv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, (void *)0);

    // outline cube lines (slightly inflated)
    float a = -0.0025f, b = 1.0025f;
    float lv[] = {
        a,a,a, b,a,a,  b,a,a, b,a,b,  b,a,b, a,a,b,  a,a,b, a,a,a,
        a,b,a, b,b,a,  b,b,a, b,b,b,  b,b,b, a,b,b,  a,b,b, a,b,a,
        a,a,a, a,b,a,  b,a,a, b,b,a,  b,a,b, b,b,b,  a,a,b, a,b,b,
    };
    glGenVertexArrays(1, &R.vao_lines);
    glGenBuffers(1, &R.vbo_lines);
    glBindVertexArray(R.vao_lines);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_lines);
    glBufferData(GL_ARRAY_BUFFER, sizeof lv, lv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, (void *)0);

    build_crack_cube();

    // dynamic buffers
    glGenVertexArrays(1, &R.vao_ui);
    glGenBuffers(1, &R.vbo_ui);
    glBindVertexArray(R.vao_ui);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_ui);
    GLsizei ust = 8 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, ust, (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, ust, (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, ust, (void *)(4 * sizeof(float)));

    glGenVertexArrays(1, &R.vao_part);
    glGenBuffers(1, &R.vbo_part);
    glBindVertexArray(R.vao_part);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_part);
    world_attribs();

    glGenVertexArrays(1, &R.vao_ent);
    glGenBuffers(1, &R.vbo_ent);
    glBindVertexArray(R.vao_ent);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_ent);
    world_attribs();

    // cloud quad (dynamic, rebuilt per frame around the camera)
    glGenVertexArrays(1, &R.vao_cloud);
    glGenBuffers(1, &R.vbo_cloud);
    glBindVertexArray(R.vao_cloud);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_cloud);
    GLsizei cst = 5 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, cst, (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, cst, (void *)(3 * sizeof(float)));

    glBindVertexArray(0);
    return glGetError() == GL_NO_ERROR;
}

Cam r_make_cam(V3 eye, float yaw, float pitch, float fovy, int fb_w, int fb_h) {
    Cam c;
    c.eye = eye;
    c.fwd = v3(cosf(pitch) * sinf(yaw), sinf(pitch), -cosf(pitch) * cosf(yaw));
    c.right = v3_norm(v3_cross(c.fwd, v3(0, 1, 0)));
    c.up = v3_cross(c.right, c.fwd);
    c.fovy = fovy;
    c.aspect = (float)fb_w / (float)(fb_h ? fb_h : 1);
    M4 proj = m4_persp(fovy, c.aspect, 0.08f, 1200.0f);
    M4 view = m4_lookat(eye, v3_add(eye, c.fwd), v3(0, 1, 0));
    c.vp = m4_mul(proj, view);
    c.fr = frustum_from_vp(c.vp);
    c.cx = floori(eye.x) >> 4;
    c.cz = floori(eye.z) >> 4;
    return c;
}

// ---------------- chunk meshes ----------------

void r_chunk_update_mesh(World *w, Chunk *c) {
    mesh_chunk(w, c, &R.mesh_tmp);
    if (!c->vao_o) {
        GLuint vao, vbo;
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        world_attribs();
        c->vao_o = vao; c->vbo_o = vbo;
    }
    glBindVertexArray(c->vao_o);
    glBindBuffer(GL_ARRAY_BUFFER, c->vbo_o);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(R.mesh_tmp.opq.count * sizeof(float)),
                 R.mesh_tmp.opq.v, GL_STATIC_DRAW);
    c->verts_o = R.mesh_tmp.opq.count / VERT_FLOATS;

    if (!c->vao_t) {
        GLuint vao, vbo;
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        world_attribs();
        c->vao_t = vao; c->vbo_t = vbo;
    }
    glBindVertexArray(c->vao_t);
    glBindBuffer(GL_ARRAY_BUFFER, c->vbo_t);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(R.mesh_tmp.trn.count * sizeof(float)),
                 R.mesh_tmp.trn.v, GL_STATIC_DRAW);
    c->verts_t = R.mesh_tmp.trn.count / VERT_FLOATS;

    glBindVertexArray(0);
    c->mesh_dirty = false;
}

void r_chunk_free(Chunk *c) {
    if (c->vao_o) { glDeleteVertexArrays(1, (GLuint[]){c->vao_o}); glDeleteBuffers(1, (GLuint[]){c->vbo_o}); }
    if (c->vao_t) { glDeleteVertexArrays(1, (GLuint[]){c->vao_t}); glDeleteBuffers(1, (GLuint[]){c->vbo_t}); }
    c->vao_o = c->vbo_o = c->vao_t = c->vbo_t = 0;
    c->verts_o = c->verts_t = 0;
}

// ---------------- frame ----------------

void r_frame_begin(int fb_w, int fb_h, const Env *env) {
    glViewport(0, 0, fb_w, fb_h);
    glClearColor(env->fog_color.x, env->fog_color.y, env->fog_color.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
}

void r_sky(const Cam *cam, const Env *env) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(R.p_sky);
    glUniform3f(R.s_fwd, cam->fwd.x, cam->fwd.y, cam->fwd.z);
    glUniform3f(R.s_right, cam->right.x, cam->right.y, cam->right.z);
    glUniform3f(R.s_up, cam->up.x, cam->up.y, cam->up.z);
    glUniform1f(R.s_tanh, tanf(cam->fovy * 0.5f));
    glUniform1f(R.s_aspect, cam->aspect);
    glUniform3f(R.s_sun, env->sun_dir.x, env->sun_dir.y, env->sun_dir.z);
    glUniform1f(R.s_day, env->daylight);
    glUniform1i(R.s_under, env->underwater ? 1 : 0);
    glUniform3f(R.s_fog, env->fog_color.x, env->fog_color.y, env->fog_color.z);
    glBindVertexArray(R.vao_sky);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

static int vis_cmp_near(const void *a, const void *b) {
    const Chunk *ca = *(Chunk *const *)a, *cb = *(Chunk *const *)b;
    return ca->verts_o == cb->verts_o ? 0 : 0;   // placeholder, replaced by dist sort below
}

static int g_sort_cx, g_sort_cz;
static int vis_dist(const Chunk *c) {
    int dx = c->cx - g_sort_cx, dz = c->cz - g_sort_cz;
    return dx * dx + dz * dz;
}
static int vis_cmp(const void *a, const void *b) {
    return vis_dist(*(Chunk *const *)a) - vis_dist(*(Chunk *const *)b);
}

static void gather_visible(World *w, const Cam *cam, const Env *env) {
    R.vis_n = 0;
    for (int b = 0; b < WORLD_BUCKETS; b++)
        for (Chunk *c = w->buckets[b]; c; c = c->next) {
            int dx = c->cx - cam->cx, dz = c->cz - cam->cz;
            if (dx < 0) dx = -dx;
            if (dz < 0) dz = -dz;
            if (dx > env->view_dist || dz > env->view_dist) continue;
            float x0 = (float)(c->cx * CHUNK_X), z0 = (float)(c->cz * CHUNK_Z);
            if (!frustum_aabb(&cam->fr, x0, 0, z0, x0 + CHUNK_X, (float)CHUNK_Y, z0 + CHUNK_Z))
                continue;
            if (R.vis_n >= R.vis_cap) {
                R.vis_cap = R.vis_cap ? R.vis_cap * 2 : 256;
                R.vis = realloc(R.vis, (size_t)R.vis_cap * sizeof(Chunk *));
            }
            R.vis[R.vis_n++] = c;
        }
    g_sort_cx = cam->cx;
    g_sort_cz = cam->cz;
    qsort(R.vis, (size_t)R.vis_n, sizeof(Chunk *), vis_cmp);
    (void)vis_cmp_near;
}

static void world_common_uniforms(const Cam *cam, const Env *env) {
    glUseProgram(R.p_world);
    glUniformMatrix4fv(R.w_vp, 1, GL_FALSE, cam->vp.m);
    glUniform3f(R.w_eye, cam->eye.x, cam->eye.y, cam->eye.z);
    glUniform1f(R.w_time, env->time);
    glUniform2f(R.w_uvshift, 0, 0);
    glUniform1i(R.w_tex, 0);
    glUniform1f(R.w_sun, env->sun);
    glUniform3f(R.w_fog, env->fog_color.x, env->fog_color.y, env->fog_color.z);
    glUniform1f(R.w_fog0, env->fog0);
    glUniform1f(R.w_fog1, env->fog1);
    glUniform3f(R.w_tint, 1, 1, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_atlas);
}

// ---------------- entities ----------------

void r_entity_begin(const Cam *cam, const Env *env) {
    world_common_uniforms(cam, env);
    glUniform1i(R.w_pass, 0);
    glUniform1i(R.w_wave, 0);
    glUniform1f(R.w_alpha, 1.0f);
    glUniform3f(R.w_origin, 0, 0, 0);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(R.vao_ent);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_ent);
}

void r_entity_draw(const float *verts, int n_floats, float tr, float tg, float tb) {
    if (n_floats <= 0) return;
    glUniform3f(R.w_tint, tr, tg, tb);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n_floats * sizeof(float)), verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, n_floats / VERT_FLOATS);
}

void r_entity_end(void) {
    glUniform3f(R.w_tint, 1, 1, 1);
    glEnable(GL_CULL_FACE);
}

// view model: own projection, drawn over a cleared depth buffer
void r_viewmodel_begin(int fb_w, int fb_h, float sun) {
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(R.p_world);
    M4 proj = m4_persp(1.22f, (float)fb_w / (float)(fb_h ? fb_h : 1), 0.03f, 8.0f);
    glUniformMatrix4fv(R.w_vp, 1, GL_FALSE, proj.m);
    glUniform3f(R.w_origin, 0, 0, 0);
    glUniform3f(R.w_eye, 0, 0, 0);
    glUniform1f(R.w_sun, sun);
    glUniform1f(R.w_fog0, 50.0f);
    glUniform1f(R.w_fog1, 100.0f);
    glUniform1i(R.w_pass, 0);
    glUniform1i(R.w_wave, 0);
    glUniform2f(R.w_uvshift, 0, 0);
    glUniform3f(R.w_tint, 1, 1, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_atlas);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(R.vao_ent);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_ent);
}

void r_world_opaque(World *w, const Cam *cam, const Env *env) {
    gather_visible(w, cam, env);
    world_common_uniforms(cam, env);
    glUniform1i(R.w_pass, 0);
    glUniform1i(R.w_wave, 0);
    glUniform1f(R.w_alpha, 1.0f);
    R.stat_chunks = 0;
    R.stat_verts = 0;
    for (int i = 0; i < R.vis_n; i++) {
        Chunk *c = R.vis[i];
        if (!c->verts_o) continue;
        glUniform3f(R.w_origin, (float)(c->cx * CHUNK_X), 0, (float)(c->cz * CHUNK_Z));
        glBindVertexArray(c->vao_o);
        glDrawArrays(GL_TRIANGLES, 0, c->verts_o);
        R.stat_chunks++;
        R.stat_verts += c->verts_o;
    }
}

void r_world_translucent(World *w, const Cam *cam, const Env *env) {
    (void)w;
    glUseProgram(R.p_world);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_atlas);
    glUniform1i(R.w_pass, 1);
    glUniform1i(R.w_wave, 1);
    glUniform1f(R.w_alpha, 1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    for (int i = R.vis_n - 1; i >= 0; i--) {   // far to near
        Chunk *c = R.vis[i];
        if (!c->verts_t) continue;
        glUniform3f(R.w_origin, (float)(c->cx * CHUNK_X), 0, (float)(c->cz * CHUNK_Z));
        glBindVertexArray(c->vao_t);
        glDrawArrays(GL_TRIANGLES, 0, c->verts_t);
        R.stat_verts += c->verts_t;
    }
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void r_outline(const Cam *cam, int x, int y, int z) {
    glUseProgram(R.p_line);
    glUniformMatrix4fv(R.l_vp, 1, GL_FALSE, cam->vp.m);
    glUniform3f(R.l_origin, (float)x, (float)y, (float)z);
    glUniform4f(R.l_color, 0.02f, 0.02f, 0.02f, 0.75f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(R.vao_lines);
    glDrawArrays(GL_LINES, 0, 24);
    glDisable(GL_BLEND);
}

void r_crack(const Cam *cam, int x, int y, int z, int stage) {
    if (stage < 0) return;
    if (stage > 3) stage = 3;
    glUseProgram(R.p_world);
    glUniform3f(R.w_origin, (float)x, (float)y, (float)z);
    glUniform1i(R.w_pass, 1);
    glUniform1i(R.w_wave, 0);
    glUniform1f(R.w_alpha, 0.9f);
    glUniform2f(R.w_uvshift, (float)stage * ((float)ATLAS_TILE / ATLAS_W), 0.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glBindVertexArray(R.vao_crack);
    glDrawArrays(GL_TRIANGLES, 0, R.crack_verts);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glUniform2f(R.w_uvshift, 0, 0);
}

void r_clouds(const Cam *cam, const Env *env) {
    float y = 130.0f;
    float ext = (env->fog1 + 80.0f) * 1.8f;
    float cx = cam->eye.x, cz = cam->eye.z;
    float scroll = env->time * 0.8f;
    float cell = 12.0f;   // blocks per cloud texel
    float span = cell * CLOUD_W;
    float u0 = (cx - ext + scroll) / span, u1 = (cx + ext + scroll) / span;
    float w0 = (cz - ext) / span, w1 = (cz + ext) / span;
    float q[] = {
        cx - ext, y, cz - ext, u0, w0,
        cx + ext, y, cz - ext, u1, w0,
        cx + ext, y, cz + ext, u1, w1,
        cx - ext, y, cz - ext, u0, w0,
        cx + ext, y, cz + ext, u1, w1,
        cx - ext, y, cz + ext, u0, w1,
    };
    glUseProgram(R.p_cloud);
    glUniformMatrix4fv(R.c_vp, 1, GL_FALSE, cam->vp.m);
    glUniform3f(R.c_eye, cam->eye.x, cam->eye.y, cam->eye.z);
    glUniform1i(R.c_tex, 0);
    float cb = 0.30f + 0.70f * env->daylight;
    glUniform3f(R.c_color, cb, cb, cb * 1.02f);
    glUniform1f(R.c_fade0, env->fog1 * 0.9f);
    glUniform1f(R.c_fade1, ext * 0.95f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_cloud);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(R.vao_cloud);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_cloud);
    glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void r_particles(const Cam *cam, const Env *env, const Particle *p, int n) {
    if (n <= 0) return;
    int floats = n * 6 * VERT_FLOATS;
    if (floats > R.part_cap) {
        R.part_cap = floats * 2;
        R.part_buf = realloc(R.part_buf, (size_t)R.part_cap * sizeof(float));
    }
    int m = 0;
    float ts = (float)ATLAS_TILE / ATLAS_W;
    for (int i = 0; i < n; i++) {
        const Particle *q = &p[i];
        float s = q->size;
        V3 r0 = v3_scale(cam->right, s), u0v = v3_scale(cam->up, s);
        V3 c00 = v3_sub(v3_sub(q->pos, r0), u0v);
        V3 c10 = v3_sub(v3_add(q->pos, r0), u0v);
        V3 c11 = v3_add(v3_add(q->pos, r0), u0v);
        V3 c01 = v3_add(v3_sub(q->pos, r0), u0v);
        float us = ts * 0.22f;
        float corners[4][5] = {
            {c00.x, c00.y, c00.z, q->u0, q->v0 + us},
            {c10.x, c10.y, c10.z, q->u0 + us, q->v0 + us},
            {c11.x, c11.y, c11.z, q->u0 + us, q->v0},
            {c01.x, c01.y, c01.z, q->u0, q->v0},
        };
        int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) {
            float *v = &R.part_buf[m];
            memcpy(v, corners[idx[k]], 5 * sizeof(float));
            v[5] = q->sky;
            v[6] = q->blk;
            v[7] = 1.0f;
            m += VERT_FLOATS;
        }
    }
    glUseProgram(R.p_world);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_atlas);
    glUniform3f(R.w_origin, 0, 0, 0);
    glUniform1i(R.w_pass, 0);
    glUniform1i(R.w_wave, 0);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(R.vao_part);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_part);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(m * sizeof(float)), R.part_buf, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, m / VERT_FLOATS);
    glEnable(GL_CULL_FACE);
    (void)env;
}

// ---------------- ui ----------------

static void ui_push(const float *vals, int n) {
    if (R.ui_n + n > R.ui_cap) {
        R.ui_cap = R.ui_cap ? R.ui_cap * 2 : 16384;
        while (R.ui_cap < R.ui_n + n) R.ui_cap *= 2;
        R.ui = realloc(R.ui, (size_t)R.ui_cap * sizeof(float));
    }
    memcpy(R.ui + R.ui_n, vals, (size_t)n * sizeof(float));
    R.ui_n += n;
}

void r_ui_begin(int fb_w, int fb_h) {
    R.ui_w = fb_w;
    R.ui_h = fb_h;
    R.ui_n = 0;
}

static void ui_quad(float x0, float y0, float x1, float y1,
                    float u0, float v0, float u1, float v1, uint32_t rgba) {
    float r = (float)((rgba >> 24) & 0xFF) / 255.0f;
    float g = (float)((rgba >> 16) & 0xFF) / 255.0f;
    float b = (float)((rgba >> 8) & 0xFF) / 255.0f;
    float a = (float)(rgba & 0xFF) / 255.0f;
    float q[6][8] = {
        {x0, y0, u0, v0, r, g, b, a},
        {x1, y0, u1, v0, r, g, b, a},
        {x1, y1, u1, v1, r, g, b, a},
        {x0, y0, u0, v0, r, g, b, a},
        {x1, y1, u1, v1, r, g, b, a},
        {x0, y1, u0, v1, r, g, b, a},
    };
    ui_push(&q[0][0], 48);
}

void r_ui_rect(float x, float y, float w, float h, uint32_t rgba) {
    ui_quad(x, y, x + w, y + h, -1, -1, -1, -1, rgba);
}

void r_ui_tile(float x, float y, float size, int tile, uint32_t rgba) {
    float u0, v0, u1, v1;
    atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
    ui_quad(x, y, x + size, y + size, u0, v0, u1, v1, rgba);
}

void r_ui_quad4(const float pos[8], const float uv[8], uint32_t rgba) {
    float r = (float)((rgba >> 24) & 0xFF) / 255.0f;
    float g = (float)((rgba >> 16) & 0xFF) / 255.0f;
    float b = (float)((rgba >> 8) & 0xFF) / 255.0f;
    float a = (float)(rgba & 0xFF) / 255.0f;
    int idx[6] = {0, 1, 2, 0, 2, 3};
    float q[6][8];
    for (int k = 0; k < 6; k++) {
        q[k][0] = pos[idx[k] * 2];
        q[k][1] = pos[idx[k] * 2 + 1];
        q[k][2] = uv[idx[k] * 2];
        q[k][3] = uv[idx[k] * 2 + 1];
        q[k][4] = r; q[k][5] = g; q[k][6] = b; q[k][7] = a;
    }
    ui_push(&q[0][0], 48);
}

float r_ui_text(float x, float y, float s, uint32_t rgba, const char *str) {
    float cx = x;
    for (const char *p = str; *p; p++) {
        if (*p == '\n') { cx = x; y += (FONT_GH + 2) * s; continue; }
        if (*p != ' ') {
            float u0, v0, u1, v1;
            atlas_glyph_uv(*p, &u0, &v0, &u1, &v1);
            ui_quad(cx, y, cx + FONT_GW * s, y + FONT_GH * s, u0, v0, u1, v1, rgba);
        }
        cx += FONT_GW * s;
    }
    return cx - x;
}

float r_ui_text_sh(float x, float y, float s, uint32_t rgba, const char *str) {
    r_ui_text(x + s, y + s, s, 0x000000B0, str);
    return r_ui_text(x, y, s, rgba, str);
}

float r_ui_text_width(float s, const char *str) {
    float w = 0, line = 0;
    for (const char *p = str; *p; p++) {
        if (*p == '\n') { line = 0; continue; }
        line += FONT_GW * s;
        if (line > w) w = line;
    }
    return w;
}

void r_ui_block_icon(float x, float y, float size, uint8_t block) {
    if (block == B_AIR || block >= B_COUNT) return;
    const BlockInfo *bi = &BLOCKS[block];
    float u0, v0, u1, v1;
    // flat icon for liquids
    if (bi->liquid) {
        atlas_tile_uv(bi->tile_top, &u0, &v0, &u1, &v1);
        ui_quad(x + size * 0.1f, y + size * 0.1f, x + size * 0.9f, y + size * 0.9f, u0, v0, u1, v1, 0xFFFFFFFF);
        return;
    }
    float cxm = x + size * 0.5f;
    float topy = y + size * 0.03f;
    float midy = y + size * 0.52f;
    float boty = y + size * 0.97f;
    float lx = x + size * 0.04f, rx = x + size * 0.96f;
    float qy = y + size * 0.275f, ry = y + size * 0.745f;
    // top face
    atlas_tile_uv(bi->tile_top, &u0, &v0, &u1, &v1);
    float ptop[8] = {cxm, topy, rx, qy, cxm, midy, lx, qy};
    float uvt[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
    r_ui_quad4(ptop, uvt, 0xFFFFFFFF);
    // left face
    atlas_tile_uv(bi->tile_side, &u0, &v0, &u1, &v1);
    float pl[8] = {lx, qy, cxm, midy, cxm, boty, lx, ry};
    float uvl[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
    r_ui_quad4(pl, uvl, 0xB8B8B8FF);
    // right face
    float pr[8] = {cxm, midy, rx, qy, rx, ry, cxm, boty};
    float uvr[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
    r_ui_quad4(pr, uvr, 0x909090FF);
}

void r_ui_flush(void) {
    if (!R.ui_n) return;
    glUseProgram(R.p_ui);
    glUniform2f(R.u_screen, (float)R.ui_w, (float)R.ui_h);
    glUniform1i(R.u_tex, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, R.tex_atlas);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(R.vao_ui);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo_ui);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(R.ui_n * sizeof(float)), R.ui, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, R.ui_n / 8);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    R.ui_n = 0;
}

void r_stats(int *chunks_drawn, int *verts_drawn) {
    if (chunks_drawn) *chunks_drawn = R.stat_chunks;
    if (verts_drawn) *verts_drawn = R.stat_verts;
}
