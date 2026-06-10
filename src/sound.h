#pragma once
#include <stdbool.h>

enum {
    SND_DIG_STONE, SND_DIG_DIRT, SND_DIG_SAND, SND_DIG_WOOD, SND_DIG_LEAVES,
    SND_GLASS, SND_PLACE, SND_HURT, SND_SPLASH, SND_POP,
    SND_EAT, SND_EXPLODE, SND_HISS, SND_GROAN, SND_OINK, SND_BAA, SND_THUD,
};

bool snd_init(void);            // safe to call once; failure leaves sound disabled
void snd_play(int kind, float vol, float pitch);
void snd_toggle_mute(void);
bool snd_muted(void);
