#pragma once
#include <stdbool.h>
#include <stdint.h>

// macOS virtual keycodes (ANSI layout positions)
enum {
    KC_A = 0, KC_S = 1, KC_D = 2, KC_F = 3, KC_H = 4, KC_G = 5, KC_Z = 6, KC_X = 7,
    KC_C = 8, KC_V = 9, KC_B = 11, KC_Q = 12, KC_W = 13, KC_E = 14, KC_R = 15,
    KC_Y = 16, KC_T = 17,
    KC_1 = 18, KC_2 = 19, KC_3 = 20, KC_4 = 21, KC_6 = 22, KC_5 = 23, KC_EQUAL = 24,
    KC_9 = 25, KC_7 = 26, KC_MINUS = 27, KC_8 = 28, KC_0 = 29,
    KC_O = 31, KC_U = 32, KC_I = 34, KC_P = 35, KC_RETURN = 36, KC_L = 37, KC_J = 38,
    KC_K = 40, KC_N = 45, KC_M = 46, KC_TAB = 48, KC_SPACE = 49, KC_ESC = 53,
    KC_F1 = 122, KC_F2 = 120, KC_F3 = 99, KC_F4 = 118, KC_F5 = 96,
    KC_LEFT = 123, KC_RIGHT = 124, KC_DOWN = 125, KC_UP = 126,
    KC_COUNT = 256
};

typedef struct {
    bool keys[KC_COUNT];
    bool pressed[KC_COUNT];      // edge: key went down this frame
    float mouse_dx, mouse_dy;    // accumulated mouse deltas this frame
    float mouse_x, mouse_y;      // cursor pos in framebuffer pixels, origin top-left
    float wheel;                 // scroll accumulated this frame, + = up
    bool mdown[3], mpressed[3], mreleased[3];   // 0=left 1=right 2=middle
    bool shift, ctrl, alt, cmd;
    bool focus_lost;             // app deactivated this frame
} Input;

// ---- provided by the platform layer ----
void platform_set_mouse_captured(bool captured);
bool platform_mouse_captured(void);
void platform_request_quit(void);

// set by the platform when running with --smoke: the game auto-starts a
// throwaway creative world to exercise the full pipeline
extern bool g_smoke_auto;

// ---- screenshot options (offscreen verification renders) ----
enum { SHOT_PLAY = 0, SHOT_TITLE = 1, SHOT_PICKER = 2, SHOT_INV = 3 };

typedef struct {
    uint64_t seed;
    double px, py, pz; bool has_pos;
    float yaw, pitch;            // degrees
    float day_t;                 // 0..1: 0=dawn, 0.25=noon, 0.5=dusk, 0.75=midnight
    int mode;                    // 0=creative 1=survival
    bool hud;
    int state;                   // SHOT_*
    float health;                // for HUD verification
    int view_dist;               // chunks
    bool find_cave;              // teleport into a cave before rendering
    bool underwater;             // teleport under the sea surface
    bool find_peak;              // frame the nearest mountain peak
    bool demo;                   // place showcase blocks (torches etc.) in view
    bool mobs;                   // spawn one of each mob in view
    bool give;                   // prefill survival inventory with tools/materials
    float swing;                 // hand swing pose 0..1 for view-model shots
    int w, h;
} ShotOpts;

// ---- game entry points (called by platform layer) ----
void game_init(int fb_w, int fb_h, float px_scale, const char *save_root);
void game_resize(int fb_w, int fb_h, float px_scale);
bool game_frame(Input *in, float dt);   // returns false to quit
void game_shutdown(void);

int  game_run_selftest(void);                                   // headless, no GL
int  game_render_screenshot(const ShotOpts *o, const char *path); // GL context must be current
