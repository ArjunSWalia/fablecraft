// Procedural sound effects synthesized on the fly through an AudioQueue.
#include "sound.h"
#include <AudioToolbox/AudioToolbox.h>
#include <pthread.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define SRATE 22050.0f
#define NVOICES 16

typedef struct {
    bool active;
    int kind;
    float t;          // seconds since start
    float dur;
    float vol;
    float pitch;      // frequency multiplier
    uint32_t rng;
    float lp;         // one-pole lowpass state
} Voice;

static struct {
    bool ok;
    bool mute;
    AudioQueueRef q;
    Voice voices[NVOICES];
    pthread_mutex_t mtx;
} S;

static inline float frand(uint32_t *st) {   // [-1, 1)
    *st = *st * 1664525u + 1013904223u;
    return (float)(int32_t)*st * (1.0f / 2147483648.0f);
}

static float voice_sample(Voice *v) {
    float t = v->t;
    float k = t / v->dur;            // 0..1 progress
    if (k >= 1.0f) { v->active = false; return 0; }
    float env, out = 0;
    switch (v->kind) {
        case SND_DIG_STONE: {
            env = (1.0f - k) * (1.0f - k);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.28f * v->pitch;   // ~1.3 kHz
            out = v->lp * 2.4f * env;
            break;
        }
        case SND_DIG_DIRT: {
            env = (1.0f - k) * (1.0f - k);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.13f * v->pitch;
            out = v->lp * 2.8f * env;
            break;
        }
        case SND_DIG_SAND: {
            env = (1.0f - k);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.45f * v->pitch;
            out = (n - v->lp) * 1.2f * env;            // bandpass-ish hiss
            break;
        }
        case SND_DIG_WOOD: {
            env = (1.0f - k) * (1.0f - k);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.10f;
            float knock = sinf(2.0f * (float)M_PI * 170.0f * v->pitch * t) * expf(-k * 9.0f);
            out = (v->lp * 1.6f + knock * 0.8f) * env;
            break;
        }
        case SND_DIG_LEAVES: {
            env = (1.0f - k);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.5f;
            out = (n - v->lp) * 0.9f * env;
            break;
        }
        case SND_GLASS: {
            env = expf(-k * 7.0f);
            float n = frand(&v->rng);
            float ring = sinf(2.0f * (float)M_PI * (1900.0f + 700.0f * k) * t) * 0.5f
                       + sinf(2.0f * (float)M_PI * 2670.0f * t) * 0.3f;
            out = (n * 0.5f + ring) * env;
            break;
        }
        case SND_PLACE: {
            env = expf(-k * 10.0f);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.2f;
            float thump = sinf(2.0f * (float)M_PI * 140.0f * v->pitch * t) * expf(-k * 14.0f);
            out = (v->lp * 1.2f + thump * 1.1f) * env;
            break;
        }
        case SND_HURT: {
            env = (1.0f - k);
            float f = (390.0f - 210.0f * k) * v->pitch;
            float s = sinf(2.0f * (float)M_PI * f * t);
            out = (s > 0 ? 0.6f : -0.6f) * env * (0.7f + 0.3f * sinf(t * 60.0f));
            break;
        }
        case SND_SPLASH: {
            env = sinf((float)M_PI * fminf(k * 1.6f, 1.0f));
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * (0.32f - 0.22f * k);
            out = (n - v->lp) * 1.5f * env;
            break;
        }
        case SND_POP: {
            env = (1.0f - k);
            float f = (520.0f + 480.0f * k) * v->pitch;
            out = sinf(2.0f * (float)M_PI * f * t) * env * 0.8f;
            break;
        }
        case SND_EAT: {
            env = (1.0f - k) * fabsf(sinf(k * 9.42f));
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.18f;
            out = v->lp * 2.4f * env;
            break;
        }
        case SND_EXPLODE: {
            env = expf(-k * 4.5f);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * (0.08f + 0.05f * (1.0f - k));
            float boom = sinf(2.0f * (float)M_PI * (54.0f + 30.0f * expf(-k * 8.0f)) * t);
            out = (v->lp * 2.6f + boom * 0.9f) * env;
            break;
        }
        case SND_HISS: {
            env = 0.4f + 0.6f * k;   // builds up
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.55f;
            out = (n - v->lp) * 1.1f * env;
            break;
        }
        case SND_GROAN: {
            env = sinf((float)M_PI * fminf(k * 1.3f, 1.0f));
            float f = (96.0f + 24.0f * sinf(t * 9.0f)) * v->pitch;
            float s = sinf(2.0f * (float)M_PI * f * t);
            out = (s > 0 ? 0.5f : -0.5f) * env;
            break;
        }
        case SND_OINK: {
            env = sinf((float)M_PI * fminf(k * 1.2f, 1.0f));
            float f = (240.0f + 140.0f * sinf(k * 12.0f)) * v->pitch;
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.3f;
            out = (sinf(2.0f * (float)M_PI * f * t) * 0.6f + v->lp * 0.8f) * env;
            break;
        }
        case SND_BAA: {
            env = sinf((float)M_PI * fminf(k * 1.1f, 1.0f));
            float f = (300.0f + 50.0f * sinf(t * 38.0f)) * v->pitch;
            float s = sinf(2.0f * (float)M_PI * f * t);
            out = (s > 0 ? 0.45f : -0.45f) * env;
            break;
        }
        case SND_THUD: {
            env = expf(-k * 12.0f);
            float n = frand(&v->rng);
            v->lp += (n - v->lp) * 0.1f;
            float th = sinf(2.0f * (float)M_PI * 110.0f * v->pitch * t);
            out = (v->lp * 1.3f + th * 1.0f) * env;
            break;
        }
        default:
            v->active = false;
            return 0;
    }
    v->t += 1.0f / SRATE;
    return out * v->vol;
}

static void aq_callback(void *user, AudioQueueRef q, AudioQueueBufferRef buf) {
    (void)user;
    float *out = (float *)buf->mAudioData;
    int frames = (int)(buf->mAudioDataBytesCapacity / sizeof(float));
    pthread_mutex_lock(&S.mtx);
    bool mute = S.mute;
    for (int i = 0; i < frames; i++) {
        float s = 0;
        for (int vi = 0; vi < NVOICES; vi++)
            if (S.voices[vi].active) s += voice_sample(&S.voices[vi]);
        if (mute) s = 0;
        s *= 0.45f;
        if (s > 1) s = 1;
        if (s < -1) s = -1;
        out[i] = s;
    }
    pthread_mutex_unlock(&S.mtx);
    buf->mAudioDataByteSize = (UInt32)(frames * sizeof(float));
    AudioQueueEnqueueBuffer(q, buf, 0, NULL);
}

bool snd_init(void) {
    if (S.ok) return true;
    pthread_mutex_init(&S.mtx, NULL);
    AudioStreamBasicDescription fmt = {0};
    fmt.mSampleRate = SRATE;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    fmt.mFramesPerPacket = 1;
    fmt.mChannelsPerFrame = 1;
    fmt.mBytesPerFrame = sizeof(float);
    fmt.mBytesPerPacket = sizeof(float);
    fmt.mBitsPerChannel = 32;
    if (AudioQueueNewOutput(&fmt, aq_callback, NULL, NULL, NULL, 0, &S.q) != noErr)
        return false;
    for (int i = 0; i < 3; i++) {
        AudioQueueBufferRef buf;
        if (AudioQueueAllocateBuffer(S.q, 1024 * sizeof(float), &buf) != noErr) return false;
        memset(buf->mAudioData, 0, buf->mAudioDataBytesCapacity);
        buf->mAudioDataByteSize = buf->mAudioDataBytesCapacity;
        AudioQueueEnqueueBuffer(S.q, buf, 0, NULL);
    }
    if (AudioQueueStart(S.q, NULL) != noErr) return false;
    S.ok = true;
    return true;
}

void snd_play(int kind, float vol, float pitch) {
    if (!S.ok || S.mute) return;
    static const float DUR[] = {
        [SND_DIG_STONE] = 0.14f, [SND_DIG_DIRT] = 0.14f, [SND_DIG_SAND] = 0.16f,
        [SND_DIG_WOOD] = 0.13f,  [SND_DIG_LEAVES] = 0.12f, [SND_GLASS] = 0.28f,
        [SND_PLACE] = 0.10f,     [SND_HURT] = 0.30f,     [SND_SPLASH] = 0.40f,
        [SND_POP] = 0.07f,       [SND_EAT] = 0.5f,       [SND_EXPLODE] = 0.9f,
        [SND_HISS] = 1.4f,       [SND_GROAN] = 0.5f,     [SND_OINK] = 0.22f,
        [SND_BAA] = 0.45f,       [SND_THUD] = 0.12f,
    };
    pthread_mutex_lock(&S.mtx);
    Voice *v = NULL;
    for (int i = 0; i < NVOICES; i++)
        if (!S.voices[i].active) { v = &S.voices[i]; break; }
    if (v) {
        v->active = true;
        v->kind = kind;
        v->t = 0;
        v->dur = DUR[kind];
        v->vol = vol;
        v->pitch = pitch;
        v->rng = (uint32_t)(kind * 2654435761u) ^ 0xC0FFEEu;
        v->lp = 0;
    }
    pthread_mutex_unlock(&S.mtx);
}

void snd_toggle_mute(void) { S.mute = !S.mute; }
bool snd_muted(void) { return S.mute; }
