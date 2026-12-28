// Miyoo A30 video: an SDL2 OpenGL ES 2 window, a 640x480 offscreen target for the game,
// and a rotated present (the A30 panel is 480x640 portrait).
#include "port.h"

#include <SDL.h>
#include <GLES2/gl2.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef GL_DEPTH24_STENCIL8
#define GL_DEPTH24_STENCIL8 0x88F0
#endif
#ifndef GL_DEPTH_STENCIL_ATTACHMENT
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#endif

#define A30_W 640
#define A30_H 480

static SDL_Window *s_window;
static SDL_GLContext s_context;
static int s_win_w, s_win_h;
static int s_portrait;
static GLuint s_fbo, s_color, s_depth;
static GLuint s_prog, s_vbo;
static bool s_ready;
static uint64_t s_next_present_us;
static int s_hz = 60000;

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000u + (uint64_t) ts.tv_nsec / 1000u;
}

static GLuint compile(GLenum type, const char *src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetShaderInfoLog(sh, sizeof log, &n, log);
        port_log("[a30] shader error: %.*s", (int) n, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static int fbo_init(void) {
    glGenTextures(1, &s_color);
    glBindTexture(GL_TEXTURE_2D, s_color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, A30_W, A30_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenRenderbuffers(1, &s_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, s_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, A30_W, A30_H);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &s_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s_depth);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        // The Mali-400 path: one packed depth/stencil renderbuffer (the 3D shadows need the stencil).
        port_log("[a30] separate depth unsupported (0x%x); using packed depth/stencil", (unsigned) status);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        glDeleteRenderbuffers(1, &s_depth);
        s_depth = 0;
        glGenRenderbuffers(1, &s_depth);
        glBindRenderbuffer(GL_RENDERBUFFER, s_depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, A30_W, A30_H);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s_depth);
        status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        port_log("[a30] framebuffer incomplete (0x%x)", (unsigned) status);
        return -1;
    }
    return 0;
}

static int present_init(void) {
    static const char *vs = "attribute vec2 pos;\n"
                            "attribute vec2 uv;\n"
                            "varying vec2 v_uv;\n"
                            "void main() { v_uv = uv; gl_Position = vec4(pos, 0.0, 1.0); }\n";
    static const char *fs = "precision mediump float;\n"
                            "varying vec2 v_uv;\n"
                            "uniform sampler2D tex;\n"
                            "void main() { gl_FragColor = vec4(texture2D(tex, v_uv).rgb, 1.0); }\n";
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return -1;
    s_prog = glCreateProgram();
    glAttachShader(s_prog, v);
    glAttachShader(s_prog, f);
    glBindAttribLocation(s_prog, 0, "pos");
    glBindAttribLocation(s_prog, 1, "uv");
    glLinkProgram(s_prog);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(s_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetProgramInfoLog(s_prog, sizeof log, &n, log);
        port_log("[a30] present link error: %.*s", (int) n, log);
        return -1;
    }
    glUseProgram(s_prog);
    glUniform1i(glGetUniformLocation(s_prog, "tex"), 0);
    glGenBuffers(1, &s_vbo);
    return 0;
}

int miyoo_video_init(void) {
    if (s_ready) return 0;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_TIMER) < 0) {
        port_log("[a30] SDL_Init: %s", SDL_GetError());
        return -1;
    }
    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) != 0) {
        mode.w = 480;
        mode.h = 640;
    }
    s_portrait = mode.h > mode.w;
    // The A30 panel is 480x640 portrait; request exactly that and rotate the 640x480 target in present.
    s_win_w = s_portrait ? 480 : 640;
    s_win_h = s_portrait ? 640 : 480;

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN;
    if (getenv("A30_WINDOWED")) flags &= ~SDL_WINDOW_FULLSCREEN;
    s_window = SDL_CreateWindow("Mario Kart DS", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, s_win_w, s_win_h,
                                flags);
    if (!s_window) {
        port_log("[a30] SDL_CreateWindow: %s", SDL_GetError());
        return -1;
    }
    s_context = SDL_GL_CreateContext(s_window);
    if (!s_context) {
        port_log("[a30] SDL_GL_CreateContext: %s", SDL_GetError());
        return -1;
    }
    // Vsync by default (A30_VSYNC=0 disables it). The frame pacing below stays as a fallback for
    // drivers that ignore eglSwapInterval, and costs nothing when the swap blocks on vblank.
    const char *vsync_env = getenv("A30_VSYNC");
    int vsync = !(vsync_env && vsync_env[0] == '0');
    if (SDL_GL_SetSwapInterval(vsync) != 0) {
        port_log("[a30] vsync request failed: %s", SDL_GetError());
    }
    if (fbo_init() || present_init()) return -1;
    if (getenv("A30_HZ")) s_hz = atoi(getenv("A30_HZ"));
    if (s_hz < 50000 || s_hz > 70000) s_hz = 60000;
    s_next_present_us = now_us();
    s_ready = true;
    return 0;
}

GLuint miyoo_framebuffer(void) { return s_fbo; }

void miyoo_video_begin(void) {
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glViewport(0, 0, A30_W, A30_H);
    glDisable(GL_SCISSOR_TEST);
}

void miyoo_present(void) {
    if (!s_ready) return;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, s_win_w, s_win_h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glStencilMask(0xff);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // Rotate the 640x480 target into the 480x640 panel.
    static const float uv_rot[8] = {0, 1, 0, 0, 1, 1, 1, 0};
    static const float uv_flat[8] = {0, 0, 1, 0, 0, 1, 1, 1};
    static const float pos[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    const float *uv = s_portrait ? uv_rot : uv_flat;
    float verts[16];
    for (int i = 0; i < 4; i++) {
        verts[i * 4 + 0] = pos[i * 2 + 0];
        verts[i * 4 + 1] = pos[i * 2 + 1];
        verts[i * 4 + 2] = uv[i * 2 + 0];
        verts[i * 4 + 3] = uv[i * 2 + 1];
    }
    glUseProgram(s_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_color);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (void *) 0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (void *) 8);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    SDL_GL_SwapWindow(s_window);
    s_next_present_us += (uint64_t) (1000000 / s_hz);
    uint64_t now = now_us();
    if (s_next_present_us < now) s_next_present_us = now;
    if (s_next_present_us > now) {
        struct timespec ts = {(time_t) ((s_next_present_us - now) / 1000000u),
                              (long) (((s_next_present_us - now) % 1000000u) * 1000u)};
        while (nanosleep(&ts, &ts) && errno == EINTR) {
        }
    }
}

void miyoo_video_shutdown(void) {
    if (s_context) {
        SDL_GL_DeleteContext(s_context);
        s_context = NULL;
    }
    if (s_window) {
        SDL_DestroyWindow(s_window);
        s_window = NULL;
    }
    SDL_Quit();
    s_ready = false;
}
