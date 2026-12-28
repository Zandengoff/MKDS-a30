// Miyoo A30 input: SDL joystick (the A30 pad) and keyboard fallback -> DS KEYINPUT bits.
//
// The stock A30 pad daemon (miyoo282_xpad_inputd / the spruceOS equivalent) exposes an
// Xbox-360-shaped device: 11 buttons, 6 axes, 1 hat, name "Xbox 360 Controller". It numbers the
// face buttons by Xbox POSITION, not by the A30's labels; hardware testing confirms:
//   js0 = physical B (bottom)   js1 = physical A (right)
//   js2 = physical Y (left)     js3 = physical X (top)
// L = js4, R = js5, SELECT = js6 (Back), START = js7, Function = js8 (Guide); the d-pad is on
// the hat (buttons 11..14 on some builds). The defaults below therefore map js0 -> DS B,
// js1 -> DS A, js2 -> DS Y, js3 -> DS X. A30_SWAP_AB=1 and/or A30_SWAP_XY=1 flip those pairs
// back for a unit that reports them differently.
#include "port.h"

#include <SDL.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// SELECT+START held this long quits to the launcher (after the save is synced).
#define A30_QUIT_HOLD_MS 1000

static SDL_Joystick *s_stick;
static bool s_quit;
static bool s_swap_ab, s_swap_xy;
static int s_layout_event;
static uint32_t s_prev;
static Uint64 s_combo_since;
static bool s_combo_held;

void miyoo_input_init(void) {
    s_swap_ab = getenv("A30_SWAP_AB") && atoi(getenv("A30_SWAP_AB")) != 0;
    s_swap_xy = getenv("A30_SWAP_XY") && atoi(getenv("A30_SWAP_XY")) != 0;
    SDL_JoystickEventState(SDL_ENABLE);
    if (SDL_NumJoysticks() > 0) s_stick = SDL_JoystickOpen(0);
}

bool miyoo_quit_requested(void) { return s_quit; }

// 0 none, 1 swap screens, 2 single screen (consumed once).
int miyoo_input_layout_event(void) {
    int e = s_layout_event;
    s_layout_event = 0;
    return e;
}

void miyoo_input_poll(PortInput *in) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) s_quit = true;
        if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) s_quit = true;
    }
    memset(in, 0, sizeof(*in));
    uint32_t b = 0;
    bool s_r2_down = false;

    // Keyboard fallback only when no pad is present. On the A30 the keypad mirrors every button as a keyboard
    // scancode (R1 = Backspace), so reading it alongside the joystick made R1 also press Select: Select+R then
    // swapped the screens and the R press never reached the game as hop/drift.
    const Uint8 *k = s_stick ? NULL : SDL_GetKeyboardState(NULL);
    if (k) {
        if (k[SDL_SCANCODE_Z]) b |= PAD_A;
        if (k[SDL_SCANCODE_X]) b |= PAD_B;
        if (k[SDL_SCANCODE_S]) b |= PAD_X;
        if (k[SDL_SCANCODE_A]) b |= PAD_Y;
        if (k[SDL_SCANCODE_Q]) b |= PAD_L;
        if (k[SDL_SCANCODE_E]) b |= PAD_R;
        if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_KP_ENTER]) b |= PAD_START;
        if (k[SDL_SCANCODE_BACKSPACE]) b |= PAD_SELECT;
        if (k[SDL_SCANCODE_UP]) b |= PAD_UP;
        if (k[SDL_SCANCODE_DOWN]) b |= PAD_DOWN;
        if (k[SDL_SCANCODE_LEFT]) b |= PAD_LEFT;
        if (k[SDL_SCANCODE_RIGHT]) b |= PAD_RIGHT;
    }

    if (s_stick) {
        int nb = SDL_JoystickNumButtons(s_stick);
        // js0 = B (bottom), js1 = A (right), js2 = Y (left), js3 = X (top): see the file comment.
        bool js0 = nb > 0 && SDL_JoystickGetButton(s_stick, 0);
        bool js1 = nb > 1 && SDL_JoystickGetButton(s_stick, 1);
        bool js2 = nb > 2 && SDL_JoystickGetButton(s_stick, 2);
        bool js3 = nb > 3 && SDL_JoystickGetButton(s_stick, 3);
        if (s_swap_ab) { bool t = js0; js0 = js1; js1 = t; }
        if (s_swap_xy) { bool t = js2; js2 = js3; js3 = t; }
        if (js0) b |= PAD_B;
        if (js1) b |= PAD_A;
        if (js2) b |= PAD_Y;
        if (js3) b |= PAD_X;
        if (nb > 4 && SDL_JoystickGetButton(s_stick, 4)) b |= PAD_L;
        if (nb > 5 && SDL_JoystickGetButton(s_stick, 5)) b |= PAD_R; // R1: hop/drift
        if (nb > 6 && SDL_JoystickGetButton(s_stick, 6)) b |= PAD_SELECT;
        if (nb > 7 && SDL_JoystickGetButton(s_stick, 7)) b |= PAD_START;
        if (nb > 11 && SDL_JoystickGetButton(s_stick, 11)) b |= PAD_UP;
        if (nb > 12 && SDL_JoystickGetButton(s_stick, 12)) b |= PAD_DOWN;
        if (nb > 13 && SDL_JoystickGetButton(s_stick, 13)) b |= PAD_LEFT;
        if (nb > 14 && SDL_JoystickGetButton(s_stick, 14)) b |= PAD_RIGHT;
        if (SDL_JoystickNumHats(s_stick) > 0) {
            Uint8 hat = SDL_JoystickGetHat(s_stick, 0);
            if (hat & SDL_HAT_UP) b |= PAD_UP;
            if (hat & SDL_HAT_DOWN) b |= PAD_DOWN;
            if (hat & SDL_HAT_LEFT) b |= PAD_LEFT;
            if (hat & SDL_HAT_RIGHT) b |= PAD_RIGHT;
        }
        if (SDL_JoystickNumAxes(s_stick) > 1) {
            int x = SDL_JoystickGetAxis(s_stick, 0), y = SDL_JoystickGetAxis(s_stick, 1);
            if (x < -12000) b |= PAD_LEFT;
            if (x > 12000) b |= PAD_RIGHT;
            if (y < -12000) b |= PAD_UP;
            if (y > 12000) b |= PAD_DOWN;
        }
        if (SDL_JoystickNumAxes(s_stick) > 5) {
            // L2 is axis 2 and is deliberately unused; R2 is axis 5 and swaps the screens.
            if (SDL_JoystickGetAxis(s_stick, 5) > 8000) s_r2_down = true; // R2: swap screens (edge below)
        }
    }

    static bool s_r2_prev;
    if (s_r2_down && !s_r2_prev) s_layout_event = 1;
    s_r2_prev = s_r2_down;

    uint32_t raw = b;
    bool sel = (raw & PAD_SELECT) != 0;
    bool start = (raw & PAD_START) != 0;

    // Select + R swaps the screens, Select + L toggles one screen. Keep this edge-triggered: the
    // buttons are withheld from the guest while Select is held (also blocks the DS Start+Select+L+R
    // soft reset), so comparing against the raw state avoids repeating the event every poll.
    uint32_t pressed = raw & ~s_prev;
    s_prev = raw;
    if (sel && (pressed & PAD_R)) s_layout_event = 1;
    if (sel && (pressed & PAD_L)) s_layout_event = 2;
    if (sel) b &= ~(PAD_L | PAD_R);

    // Quit: hold SELECT+START for a second. Both are withheld from the guest while held so a slow
    // press cannot reach the DS as a Start+Select soft reset (or pause the race).
    if (sel && start) {
        Uint64 now = SDL_GetTicks64();
        if (!s_combo_held) {
            s_combo_held = true;
            s_combo_since = now;
        } else if (!s_quit && now - s_combo_since >= A30_QUIT_HOLD_MS) {
            s_quit = true;
            port_log("[a30] quit: Select+Start held for %d ms", A30_QUIT_HOLD_MS);
        }
        b &= ~(PAD_SELECT | PAD_START);
    }
    if (!(sel && start)) s_combo_held = false;

    in->buttons = (uint16_t) b;
    in->touching = false;
}
