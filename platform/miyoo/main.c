// Miyoo A30 main loop: ROM, 640x480 target, the async presenter, input and audio.
#include "port.h"
#include "frame.h"
#include "guest_if.h"
#include "present.h"
#include "gl3d.h"
#include "hostapi.h"
#include <GLES2/gl2.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include <execinfo.h>
#include <ucontext.h>
#include <string.h>
#include <time.h>

#define A30_W 640
#define A30_H 480
#define A30_ROM "rom.nds"
#define A30_SAVE "mkds.sav"

int miyoo_video_init(void);
GLuint miyoo_framebuffer(void);
void miyoo_video_begin(void);
void miyoo_present(void);
void miyoo_video_shutdown(void);
void miyoo_input_init(void);
void miyoo_input_poll(PortInput *in);
bool miyoo_quit_requested(void);
int miyoo_input_layout_event(void);
int miyoo_audio_start(void);
void miyoo_audio_stop(void);

extern bool g_gx3d_async, g_gx3d_gpu_vertices, g_gx3d_gpu_lists, g_gx3d_keep_hidden;
int GetCurrentSceneNumber(void);
extern void *gRaceHud;
int GetRaceHudSubScreenState(void); // RACE_HUD_SUB_SCREEN_GOAL_KARTS/TEAMS/NEW_RECORD = post-finish pages
unsigned int GetMenuScreenNumber(void);
static volatile sig_atomic_t s_term;

static void on_crash(int sig, siginfo_t *info, void *ctx) {
    ucontext_t *uc = (ucontext_t *) ctx;
    unsigned long pc = 0, lr = 0, sp = 0;
#if defined(__arm__)
    if (uc) {
        pc = (unsigned long) uc->uc_mcontext.arm_pc;
        lr = (unsigned long) uc->uc_mcontext.arm_lr;
        sp = (unsigned long) uc->uc_mcontext.arm_sp;
    }
#endif
    fprintf(stderr, "[a30] CRASH sig=%d addr=%p pc=%08lx lr=%08lx sp=%08lx\n", sig, info ? info->si_addr : NULL,
            pc, lr, sp);
    void *bt[32];
    int n = backtrace(bt, 32);
    backtrace_symbols_fd(bt, n, 2);
    fflush(stderr);
    _exit(128 + sig);
}

static void on_term(int sig) {
    (void) sig;
    s_term = 1;
}

static int s_layout[8];
static bool s_single, s_swapped, s_redraw = true;
static bool s_hud_active, s_hud_shown, s_shown_race, s_shown_dual;
// Menu presentation: 0 = top screen only, 1 = bottom screen full (selection menu), 2 = both (classic).
static int s_menu_stage;
static int s_last_scene = -1;
static int s_scene_age;
static int s_base_scale = 2; // A30_SCALE
static bool s_a_held, s_b_held, s_revealed, s_swallow_a, s_char_select, s_kart_select, s_result, s_track_select;
static bool s_goal;  // after the player finishes: CPU keeps driving on top, rankings on the bottom screen

typedef struct {
    uint8_t pad[0x30];
    int32_t state;             // SelectCupGridState
    uint8_t pad2[0x10];        // 0x34..0x43
    int32_t index;             // highlighted cup, 0..7
    int32_t cupsEnabled[8];    // 0x48
    int32_t highlightShown;    // 0x68
    int32_t indexChangeTimer;  // 0x6c: non-zero while the grid scrolls to a new row
} CupGridView;
extern CupGridView *gSelectCupGrid;
extern void *gMenuScene; // the menu scene object; NULL while the menu is released (GetMenuScreenNumber would fault)

// Character select: the number of racers and the grid shape depend on what is unlocked
// (SelectCharacter.mTableRowCount is 8..12; the game stores a per-row key map). Left/right alone must
// walk the whole roster, so the port reads the game's live row/key map and drives its own cursor one
// step at a time towards the next/previous racer.
typedef struct {
    uint8_t pad[0x60];
    int32_t tableIndex;
    int32_t previousIndex;
    int32_t stateFrames;
    int32_t state;
    int32_t scale;
    uint16_t angle;
    uint8_t unk076[2];
    int32_t entryIndex;
    int32_t rowCount;
    int32_t mode;
    int16_t byKey[4]; // up, down, right, left; 0xffff = stay
} SelectCharView;
extern SelectCharView *gSelectCharacter;
void SetupSelectCharacterRow(int32_t previousTableIndex);
unsigned int StartMenuSound(unsigned int seqIndex); // game's menu decide sound (sequence 5)
void ResetSelectCupGridShownCourse(void);
void StartCursorMoveSound(void);

static uint16_t s_nav_queue[8];
static int s_nav_qn, s_nav_qi, s_nav_on, s_nav_off;
static uint16_t s_nav_btn;
static bool s_nav_busy, s_prev_left, s_prev_right, s_swallow_lr;
static bool s_prev_cup_lr, s_swallow_cup_lr;
static int s_char_target = -1, s_nav_steps;
static const uint16_t s_nav_dir[4] = {PAD_UP, PAD_DOWN, PAD_RIGHT, PAD_LEFT};

static void nav_next_step(void) {
    if (s_nav_qi >= s_nav_qn) {
        s_nav_busy = false;
        s_nav_btn = 0;
        return;
    }
    s_nav_btn = s_nav_queue[s_nav_qi++];
    s_nav_on = 3;
    s_nav_off = 0;
}

static void nav_begin(void) {
    s_nav_qi = 0;
    s_nav_busy = true;
    nav_next_step();
}

static void nav_add(uint16_t b, int n) {
    while (n-- > 0 && s_nav_qn < (int) (sizeof(s_nav_queue) / sizeof(s_nav_queue[0]))) s_nav_queue[s_nav_qn++] = b;
}

static uint16_t nav_poll(void) {
    if (!s_nav_busy) return 0;
    if (s_nav_on > 0) {
        s_nav_on--;
        return s_nav_btn;
    }
    if (s_nav_off > 0) {
        s_nav_off--;
        if (s_nav_off == 0) nav_next_step();
        return 0;
    }
    s_nav_off = 3;
    return 0;
}

static void nav_pulse(uint16_t b) {
    s_nav_qn = 0;
    nav_add(b, 1);
    nav_begin();
}

static int nav_dist(int a, int b, int n) {
    int d = a - b;
    if (d < 0) d = -d;
    return d > n / 2 ? n - d : d;
}
static PresentHudLayout s_hud_layout;

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000u + (uint64_t) ts.tv_nsec / 1000u;
}

// The game asks whether it is being shown in the one-screen (HUD) presentation: the race camera
// and some HUD layout code follow this.
int port_one_screen(void) { return !s_single && !s_swapped; }

// v1 has no unlock-all toggle.
int port_unlock_all(void) { return 0; }

static void set_rect(int *r, int x, int y, int w, int h) { r[0] = x, r[1] = y, r[2] = w, r[3] = h; }

static void apply_screens_layout(void) {
    const int w = A30_W, h = A30_H;
    const int w43 = h * 4 / 3;
    int *top = s_layout, *bottom = s_layout + 4;
    memset(s_layout, 0, sizeof(s_layout));
    s_hud_shown = false;
    present_set_results_crop(false, 0, 0, 0, 0, 0, 0, 0, 0);
    s_shown_race = present_is_race();
    s_shown_dual = present_is_dual_3d();
    s_hud_active = !s_single && !s_swapped && s_shown_race;
    if (s_single) {
        if (s_shown_race != s_swapped) {
            top[2] = w, top[3] = h;
        } else {
            bottom[0] = (w - w43) / 2, bottom[2] = w43, bottom[3] = h;
        }
        return;
    }
    if (s_goal) { // post-race TOTAL POINTS page: only the racer list, without the results image
        top[0] = 0, top[1] = 0, top[2] = w, top[3] = h;
        present_set_results_crop(true, 0, 20, 252, 172, 0, 0, 252, 172);
        return;
    }
    if (s_hud_active) {
        // HUD tuning from hardware feedback: TIME 2x and shifted left; the position list 2x and
        // down; the pause screen 2x with Continue/Quit spread apart (drawn as two halves).
        const int m = 7;
        // Racer position list: 10% smaller than the 400x300 version, re-anchored so the visible rows keep the same
        // top-left under the item box (the source sprites start a little inside the 256x192 row).
        set_rect(s_hud_layout.list, 1, 98, 360, 270);
        set_rect(s_hud_layout.time, 120, 4, 272, 48);
        set_rect(s_hud_layout.side, w - 103 - m, h - 145 - m, 103, 145);
        set_rect(s_hud_layout.map, w - 193 - m, h - 145 - m, 193, 145);
        set_rect(s_hud_layout.round, w - m - 73 - 120, h - m - 73 - 97, 241, 181);
        set_rect(s_hud_layout.whole, w - 193 - m, h - 145 - m, 193, 145);
        set_rect(s_hud_layout.pause, (w - 580) / 2, 23, 580, 434);
        if (present_hud_usable()) {
            top[2] = w, top[3] = h;
            s_hud_shown = true;
            return;
        }
    }
    if (port_one_screen() && s_shown_dual) {
        top[2] = w, top[3] = h;
        return;
    }
    if (s_char_select) { // character select: the 3D racer preview on the top screen
        top[2] = w, top[3] = h;
        return;
    }
    if (s_result) { // race results/rankings: main screen with the 2nd screen inset at the top left
        top[2] = w, top[3] = h;
        bottom[0] = 0, bottom[1] = 0, bottom[2] = 256, bottom[3] = 192;
        return;
    }
    if (s_track_select) { // cup select: main screen only; the current cup row is drawn bottom-left
        top[2] = w, top[3] = h;
        return;
    }
    if (s_kart_select) { // kart select: main screen with the 2nd screen inset at the top right
        top[2] = w, top[3] = h;
        bottom[0] = w - 256, bottom[1] = 0, bottom[2] = 256, bottom[3] = 192;
        return;
    }
    if (s_menu_stage == 0) { // main menu: top screen only
        top[2] = w, top[3] = h;
        return;
    }
    if (s_menu_stage == 1) { // selection menu: bottom screen full
        bottom[2] = w, bottom[3] = h;
        return;
    }
    // Classic: the race fills the screen with the other screen inset at the top right.
    int ih = h * 40 / 100, side = (w - w43) / 2 * 3 / 4;
    if (side > ih) ih = side;
    int iw = ih * 4 / 3;
    int *main_rect = s_swapped ? bottom : top, *inset = s_swapped ? top : bottom;
    if (s_swapped) {
        main_rect[0] = (w - w43) / 2, main_rect[1] = 0, main_rect[2] = w43, main_rect[3] = h;
    } else {
        main_rect[0] = 0, main_rect[1] = 0, main_rect[2] = w, main_rect[3] = h;
    }
    inset[0] = w - iw, inset[1] = 0, inset[2] = iw, inset[3] = ih;
}

static void apply_screens(void) {
    s_redraw = true;
    apply_screens_layout();
    int bottom_area = s_layout[6] * s_layout[7];
    present_set_screen_areas(s_layout[2] * s_layout[3], s_hud_active && !s_hud_shown && !bottom_area ? 1 : bottom_area);
    present_set_hud(s_hud_active ? &s_hud_layout : NULL, s_hud_shown);
}

int main(int argc, char **argv) {
    (void) argc;
    (void) argv;
    if (!port_mem_init()) {
        port_log("cannot reserve the DS address space");
        return 1;
    }
    if (!port_rom_open(A30_ROM)) {
        port_log("put your own Mario Kart DS (Europe, AMCP) dump beside the executable as %s", A30_ROM);
        return 1;
    }
    port_save_set_path(A30_SAVE);
    if (miyoo_video_init()) return 1;
    miyoo_input_init();

    present_init();
    {
        GLenum e = glGetError();
        if (e) port_log("[a30] GL error after init: 0x%x", (unsigned) e);
    }
    present_set_target(miyoo_framebuffer());
    present_set_wide((float) A30_W / (float) A30_H);
    guest_set_aspect((int32_t) (((float) A30_W / (float) A30_H) * 4096.0f + 0.5f));
    int hz = getenv("A30_HZ") ? atoi(getenv("A30_HZ")) : 60000;
    if (hz < 50000 || hz > 70000) hz = 60000;
    guest_set_vblank_rate((uint32_t) hz);
    guest_set_language(1);
    int scale = getenv("A30_SCALE") ? atoi(getenv("A30_SCALE")) : 2;
    if (scale < 1) scale = 1;
    if (scale > 3) scale = 3;
    s_base_scale = scale;
    present_async_start(port_frame_take, port_frame_release, scale);
    g_frame_ready_hook = present_async_frame_ready;

    g_gx3d_async = true;
    g_gx3d_gpu_vertices = gl3d_gpu_vertices_supported();
    g_gx3d_gpu_lists = gl3d_meshes_supported();
    g_gx3d_keep_hidden = false;

    guest_start_game();
    miyoo_audio_start();
    apply_screens();

    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = on_crash;
        sa.sa_flags = SA_SIGINFO;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGABRT, &sa, NULL);
    }
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGHUP, on_term);
    uint64_t last_input = 0, last_save = 0;
    for (;;) {
        uint64_t frames = guest_frame_count();
        if (s_term) {
            port_log("[a30] quit: signal, saving");
            break;
        }
        if (miyoo_quit_requested()) {
            port_log("[a30] quit: SDL quit/Escape or Select+Start, saving");
            break;
        }
        uint64_t now = now_us();
        int scene = GetCurrentSceneNumber();
        if (scene != s_last_scene) {
            if (scene == 0) {
                s_menu_stage = 0; // title: top screen only
            } else if (scene == 9) {
                s_menu_stage = 0; // boot logo: hide the bottom screen
            } else if (scene == 1) {
                s_menu_stage = s_revealed ? 1 : 0; // keep the selection screen after the title reveal
            } else if (scene == 2) {
                s_revealed = false; // race: HUD layout
            } else {
                s_menu_stage = 2; // results/other menus: both screens
            }
            apply_screens();
            s_last_scene = scene;
            s_scene_age = 0;
        } else {
            s_scene_age++;
        }
        // GetMenuScreenNumber() dereferences the menu-scene object, which is not live until the scene has
        // initialised; calling it on the first frames of scene 1 crashes (addr 0xc).
        bool result = scene == 10; // SCENE_RESULT
        if (result != s_result) {
            s_result = result;
            apply_screens();
        }
        // 4 = goal karts, 5 = goal teams, 6 = new record: the pages shown after the player finishes.
        bool goal = scene == 2 && s_scene_age > 30 && gRaceHud && GetRaceHudSubScreenState() >= 4;
        if (goal != s_goal) {
            s_goal = goal;
            apply_screens();
        }
        if (scene == 1 && s_scene_age > 30 && gMenuScene) {
            unsigned int ms = GetMenuScreenNumber();
            bool cs = ms == 5 || ms == 8 || ms == 15 || ms == 21; // select character (GP/VS/Battle/TA)
            bool ks = ms == 6 || ms == 9 || ms == 22;              // select kart (GP/VS/TA)
            bool ts = ms == 7 || ms == 11 || ms == 23;              // cup grid (GP/VS/TA)
            bool changed = false;
            if (cs != s_char_select) {
                s_char_select = cs;
                if (cs && gSelectCharacter && gSelectCharacter->rowCount > 0) {
                    int prev = gSelectCharacter->tableIndex;
                    gSelectCharacter->tableIndex = 0; // start directly on the first racer
                    SetupSelectCharacterRow(prev);
                }
                changed = true;
            }
            if (ks != s_kart_select) {
                s_kart_select = ks;
                changed = true;
            }
            if (ts != s_track_select) {
                s_track_select = ts;
                s_prev_cup_lr = s_swallow_cup_lr = false;
                changed = true;
            }
            if (changed) apply_screens();
        } else if (s_char_select || s_kart_select || s_track_select) {
            s_char_select = false;
            s_kart_select = false;
            s_track_select = false;
            apply_screens();
        }
        if (s_track_select && gSelectCupGrid && gSelectCupGrid->index >= 0 && gSelectCupGrid->index < 8) {
            // The cup grid's icon rows: the NITRO row is inset to the left, the RETRO row to the right. Sampling the
            // live bottom screen keeps locked cups as "?" and unlocked ones with their real mark, and follows a new
            // row/selection as it moves. Freeze while the grid scrolls or the OK/BACK confirm panel covers the icons
            // so the strip holds a complete set.
            static const int rows[2][4] = {{3, 55, 107, 159}, {47, 99, 151, 203}};
            static const int rows_y[2] = {26, 107};
            CupGridView *cg = gSelectCupGrid;
            int row = (cg->index / 4) & 1;
            // Only sample once the grid has slid in and is not scrolling: WAIT_RETURN (idle), CHOOSE or WAIT_CHOSEN.
            bool settled = cg->indexChangeTimer == 0 && cg->state >= 2 && cg->state <= 4;
            present_set_cup_icons(true, rows[row], rows_y[row], cg->index & 3, settled);
        } else {
            present_set_cup_icons(false, NULL, 0, 0, false);
        }
        if (now - last_input >= 15000) {
            last_input = now;
            PortInput in;
            miyoo_input_poll(&in);
            bool a = (in.buttons & PAD_A) != 0;
            bool b = (in.buttons & PAD_B) != 0;
            bool menu_scene = scene == 0 || scene == 1; // boot logo: hidden bottom, but input not blocked
            if (menu_scene && s_menu_stage == 0) {
                // Hidden bottom screen: the game must not react to any input. A reveals the selection screen.
                if (a && !s_a_held) {
                    s_menu_stage = 1;
                    s_revealed = true;
                    s_swallow_a = true;
                    if (scene == 0) StartMenuSound(5); // menu decide sound on the title reveal
                    apply_screens();
                }
                memset(&in, 0, sizeof(in));
            } else if (scene == 0 && s_menu_stage == 1 && b && !s_b_held) {
                // B on the title's bottom screen goes back to the top-screen title.
                s_menu_stage = 0;
                s_revealed = false;
                apply_screens();
                memset(&in, 0, sizeof(in));
            }
            if (s_char_select && gSelectCharacter && gSelectCharacter->rowCount >= 2) {
                // Only left/right picks a racer here; up/down would move the grid cursor on its own.
                in.buttons &= (uint16_t) ~(PAD_UP | PAD_DOWN);
                // Select the racer directly: write the row index and let the game refresh the row
                // (character, kart, name, brackets). No generated d-pad sequences, so one press is
                // exactly one racer in table order, with wrap-around.
                SelectCharView *sc = gSelectCharacter;
                int n = sc->rowCount, cur = sc->tableIndex, target = -1;
                bool l = (in.buttons & PAD_LEFT) != 0, r = (in.buttons & PAD_RIGHT) != 0;
                if (r && !s_prev_right) target = (cur + 1) % n;
                else if (l && !s_prev_left) target = (cur - 1 + n) % n;
                if (target >= 0 && target != cur) {
                    sc->tableIndex = target;
                    StartCursorMoveSound();
                    SetupSelectCharacterRow(cur);
                    in.buttons = 0;
                    s_swallow_lr = true;
                }
                if (s_swallow_lr) {
                    // Keep the game from moving on the same held press (it would advance a second racer).
                    in.buttons &= (uint16_t) ~(PAD_LEFT | PAD_RIGHT);
                    if (!l && !r) s_swallow_lr = false;
                }
                s_prev_left = l;
                s_prev_right = r;
            }
            if (s_track_select && gSelectCupGrid) {
                // The game's own left/right stop at a row edge; walk all eight cups (both rows), skipping locked
                // ones, by writing the highlighted index directly. The game animates the row change itself.
                CupGridView *cg = gSelectCupGrid;
                bool l = (in.buttons & PAD_LEFT) != 0, r = (in.buttons & PAD_RIGHT) != 0;
                // Own left/right for the whole grid state (including the row-change animation and the settle after
                // Choose): never let the same hold reach the game's own navigation, or it advances a second time.
                if (cg->state >= 2 && cg->state <= 4) {
                    // Rows are reached with left/right, so up/down would only cause extra row jumps here.
                    in.buttons &= (uint16_t) ~(PAD_UP | PAD_DOWN);
                    if (!s_swallow_cup_lr && (l || r)) {
                        if (cg->state == 3 && cg->indexChangeTimer == 0) {
                            for (int step = 1; step <= 8; step++) {
                                int t = (cg->index + (r ? step : -step) + 16) & 7;
                                if (cg->cupsEnabled[t]) {
                                    if (t != cg->index) {
                                        cg->index = t;
                                        ResetSelectCupGridShownCourse();
                                        StartCursorMoveSound();
                                    }
                                    break;
                                }
                            }
                        }
                        s_swallow_cup_lr = true;
                    }
                    if (s_swallow_cup_lr) {
                        in.buttons &= (uint16_t) ~(PAD_LEFT | PAD_RIGHT);
                        if (!l && !r) s_swallow_cup_lr = false;
                    }
                }
                s_prev_cup_lr = l || r;
            }
            if (s_kart_select) {
                // The port walks the kart list with left/right; up/down have no use and can jump the cursor.
                in.buttons &= (uint16_t) ~(PAD_UP | PAD_DOWN);
            }
            if (s_swallow_a) {
                // The press that revealed the menu must not also pick an option: keep A from the
                // game until it is released.
                in.buttons &= (uint16_t) ~PAD_A;
                if (!a) s_swallow_a = false;
            }
            s_a_held = a;
            s_b_held = b;
            // The cup confirm panel opens with OK highlighted: accept it with the same selection, so picking a cup
            // once does not need a second A press on the popup. B still cancels (the panel handles it itself).
            if (s_track_select && gSelectCupGrid && gSelectCupGrid->state == 6 && !b) in.buttons |= PAD_A;
            guest_input_set(&in);
            int ev = miyoo_input_layout_event();
            if (ev) {
                if (ev == 1) {
                    s_swapped = !s_swapped;
                } else {
                    s_single = !s_single;
                    s_swapped = false;
                }
                apply_screens();
            }
        }
        bool fresh = present_async_commit();
        if (fresh) {
            if (present_is_race() != s_shown_race) {
                s_swapped = false;
                apply_screens();
            } else if ((s_hud_active && present_hud_usable() != s_hud_shown) ||
                       present_is_dual_3d() != s_shown_dual) {
                apply_screens();
            }
        }
        if (fresh || s_redraw) {
            s_redraw = false;
            miyoo_video_begin();
            present_draw(s_layout, A30_W, A30_H, 1.0f);
            miyoo_present();
            present_async_swapped();
        } else {
            struct timespec ts = {0, 1000000};
            nanosleep(&ts, NULL);
        }
        if (now - last_save >= 2000000) {
            last_save = now;
            guest_save_flush();
        }
    }
    guest_save_sync();
    hapi_log_flush();
    miyoo_audio_stop();
    miyoo_video_shutdown();
    return 0;
}
