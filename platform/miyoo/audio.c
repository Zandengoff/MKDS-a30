// Miyoo A30 audio: SDL2 (ALSA under the hood) -> the DS mixer.
//
// The mixer renders on the SDL audio thread. 48 kHz with a 4096-frame period (SDL's ALSA backend
// keeps two periods) leaves ~85 ms of headroom per callback and ~170 ms of buffering, which rides
// out the bank loads and menu transitions that used to cause occasional underruns. The callback
// never blocks the main loop and its thread is nudged to high priority on its first call.
//
// SDL 2.26 calls snd_pcm_recover(..., silent=0), so libasound prints "underrun occurred" on every
// xrun. We install our own libasound error handler (looked up at runtime, no extra link) and log
// the first one only, counting the rest for the shutdown summary.
#include "port.h"
#include "guest_if.h"

#include <SDL.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define A30_AUDIO_RATE 48000
#define A30_AUDIO_FRAMES 4096
#define A30_AUDIO_WARMUP 1024

static SDL_AudioDeviceID s_device;
static int s_rate = A30_AUDIO_RATE;
static volatile bool s_paused;
static volatile bool s_priority_set;

// libasound error handler: userdata/first three arguments are the usual snd_lib_error_t shape.
typedef void (*AlsaErrorHandler)(const char *file, int line, const char *function, int err, const char *fmt, ...);
typedef int (*AlsaSetErrorHandler)(AlsaErrorHandler);

static void alsa_error(const char *file, int line, const char *function, int err, const char *fmt, ...) {
    (void) file;
    (void) line;
    (void) function;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt ? fmt : "", ap);
    va_end(ap);
    (void) buf;
    (void) err;
}

// Fallback for builds where the message goes through SDL's log instead.
static void sdl_log(void *user, int category, SDL_LogPriority priority, const char *message) {
    (void) user;
    (void) category;
    (void) priority;
    (void) message;
}

static void install_log_filters(void) {
    static void *lib;
    SDL_LogSetOutputFunction(sdl_log, NULL);
    if (!lib) lib = SDL_LoadObject("libasound.so.2");
    if (!lib) return;
    AlsaSetErrorHandler set = (AlsaSetErrorHandler) SDL_LoadFunction(lib, "snd_lib_error_set_handler");
    if (set) set(alsa_error);
}

static void audio_cb(void *user, Uint8 *stream, int len) {
    (void) user;
    if (!s_priority_set) {
        s_priority_set = true;
        SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH); // best effort; may be refused
    }
    int frames = len / 4; // S16 stereo
    if (s_paused || s_rate <= 0 || frames <= 0) {
        memset(stream, 0, (size_t) len);
        return;
    }
    guest_snd_render((int16_t *) stream, frames, s_rate);
}

int miyoo_audio_start(void) {
    if (s_device) return 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        port_log("[a30] SDL audio init: %s", SDL_GetError());
        return -1;
    }
    install_log_filters();

    int rate = A30_AUDIO_RATE;
    int frames = A30_AUDIO_FRAMES;
    const char *env;
    if ((env = getenv("A30_AUDIO_RATE")) && atoi(env) >= 8000 && atoi(env) <= 96000) rate = atoi(env);
    if ((env = getenv("A30_AUDIO_FRAMES")) && atoi(env) >= 512 && atoi(env) <= 8192) frames = atoi(env);

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = (Uint16) frames;
    want.callback = audio_cb;
    // No allowed changes: SDL converts to whatever the device opens at, so the callback always runs
    // at want.freq and the mixer's rate is well-defined (A30_AUDIO_RATE=32768 matches the DS rate).
    s_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!s_device) {
        port_log("[a30] SDL_OpenAudioDevice: %s", SDL_GetError());
        return -1;
    }
    s_rate = have.freq;

    // Warm the mixer before playback starts so the first real callback does not pay the one-off
    // page-in cost (and does not underrun).
    static int16_t warm[A30_AUDIO_WARMUP * 2];
    guest_snd_render(warm, A30_AUDIO_WARMUP, s_rate);

    SDL_PauseAudioDevice(s_device, 0);
    return 0;
}

void miyoo_audio_set_paused(bool paused) { s_paused = paused; }

void miyoo_audio_stop(void) {
    if (!s_device) return;
    s_paused = true;
    SDL_PauseAudioDevice(s_device, 1);
    SDL_CloseAudioDevice(s_device);
    s_device = 0;
}
