#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t held_id;   // 0 = bare hand
    float swing;        // 1 -> 0 while swinging
    float equip;        // 1 -> 0 while raising after a slot switch
    float bob_phase;
    float sky, blk;     // light at the player
    float sun;
    int fb_w, fb_h;
} ViewModelState;

void viewmodel_render(const ViewModelState *vm);
