/* re1_pad.c - the Thor's built-in controller (any SDL game controller) as the keyboard the
 * game reads (GetAsyncKeyState; it has no DirectInput).
 *
 * GOG's default "Key Def" (re1_main.c) binds the arrows, C, X, V, Z, A, Ctrl, Enter, Space
 * and Esc. Laid out as on the PlayStation, as in re2-recomp:
 *
 *   d-pad / left stick  arrows      move
 *   A                   C           action, fire, pick
 *   B, X                V           run, cancel
 *   Y                   A           map
 *   LB                  -           quick knife (re1_features.c reads re1_quick_knife_held)
 *   RB, R2, L2          X           draw (aim) the weapon
 *   Start               Z           status screen
 *   Back (Select)       Esc         skip, back
 *   right stick click   Ctrl        options
 *
 * RE1_PADMAP in re1.env overrides it: a comma list of up to 16 virtual-key codes
 * (hex, 0 for none) for A B X Y LB RB Back Start LS RS L2 R2 Up Down Left Right.
 * RE1_PADTRACE=1 logs the keys.
 *
 * The on-screen touch controls (TouchPad.java, for a device without a controller) hold the same
 * pad buttons, through the same map.
 *
 * CONTROLS MODERN (RE1_CONTROLS=modern, OPTIONS), as in re2-recomp and RE3: the left stick moves
 * the player the way it points on screen. While the player is free (re1_player_free) and the
 * d-pad is not held, a pushed stick does not press the arrows: the player's facing (4096 a turn)
 * is set to the stick's direction in the room and only Up is pressed, so the game walks (or,
 * with run held, runs) the player that way with its own collision and animation. Up on the
 * stick is the camera's eye-to-aim line on the floor (re1_camera), right that turned a quarter;
 * the angle is -atan2(dz, dx), as in RE2. When the camera cuts with the stick held, the old
 * camera's directions stay until the stick is let go or turned more than 45 degrees, so the
 * player keeps their line through the cut. The d-pad stays tank controls, as does the stick
 * while aiming, in menus and in events.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "recomp_types.h"

enum { B_A, B_B, B_X, B_Y, B_LB, B_RB, B_BACK, B_START, B_LS, B_RS, B_L2, B_R2, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_N };

static const struct { uint8_t vk, scan; } k_keys[] = {
    { 0x26, 0x48 }, { 0x28, 0x50 }, { 0x25, 0x4B }, { 0x27, 0x4D },   /* arrows */
    { 0x11, 0x1D }, { 0x58, 0x2D }, { 0x43, 0x2E }, { 0x5A, 0x2C },   /* Ctrl X C Z */
    { 0x56, 0x2F }, { 0x41, 0x1E }, { 0x20, 0x39 },                   /* V A Space */
    { 0x0D, 0x1C }, { 0x1B, 0x01 },                                   /* Enter Esc */
};
static uint8_t g_map[B_N] = {
    [B_A] = 0x43, [B_B] = 0x56, [B_X] = 0x56, [B_Y] = 0x41, [B_LB] = 0, [B_RB] = 0x58,
    [B_BACK] = 0x1B, [B_START] = 0x5A, [B_LS] = 0, [B_RS] = 0x11, [B_L2] = 0x58, [B_R2] = 0x58,
    [B_UP] = 0x26, [B_DOWN] = 0x28, [B_LEFT] = 0x25, [B_RIGHT] = 0x27,
};

/* LB held, for the quick knife (re1_features.c); the game thread reads it each frame */
volatile int re1_quick_knife_held;

static uint8_t scan_of_vk(uint8_t vk) {
    for (size_t i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (k_keys[i].vk == vk) return k_keys[i].scan;
    return 0;
}

#define MAX_PADS 4
static SDL_GameController *g_pads[MAX_PADS];
static uint8_t g_down[256];
static unsigned g_polls;
static int g_trace;

static void open_pads(void) {
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        int have = 0, slot = -1;
        for (int j = 0; j < MAX_PADS; j++) {
            if (g_pads[j] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[j])) == id) have = 1;
            if (g_pads[j] && !SDL_GameControllerGetAttached(g_pads[j])) { SDL_GameControllerClose(g_pads[j]); g_pads[j] = NULL; }
            if (!g_pads[j] && slot < 0) slot = j;
        }
        if (have || slot < 0) continue;
        g_pads[slot] = SDL_GameControllerOpen(i);
        if (g_pads[slot]) fprintf(stderr, "[pad] opened %s\n", SDL_GameControllerName(g_pads[slot]));
    }
}

int re1_player_free(void);                              /* re1_features.c */
uint32_t re1_facing(void);
int re1_camera(int *room, int *cam, double *dx, double *dz);

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define STICK_GO   14000       /* the stick moves the player past this (of 32767) */
#define STICK_LET  7000        /* and lets go of the camera it keeps below this */

static volatile int g_modern;
static struct {
    int held;                  /* the stick is pushed: the fields below are in use */
    int room, camera;          /* where the kept directions came from */
    double fx, fz;             /* the kept camera's up on the stick, in the room (unit) */
    int cut;                   /* the camera changed while held */
    double cut_angle;          /* the stick's angle then */
} g_stick;

/* OPTIONS > CONTROLS while the game runs. */
void re1_pad_set_modern(int on) { g_modern = on ? 1 : 0; }

static int camera_ahead(int *room, int *cam, double *fx, double *fz) {
    double dx, dz;
    if (!re1_camera(room, cam, &dx, &dz)) return 0;
    double len = sqrt(dx * dx + dz * dz);
    if (len < 1.0) return 0;
    *fx = dx / len, *fz = dz / len;
    return 1;
}

static double angle_apart(double a, double b) {
    double d = fmod(fabs(a - b), 2 * M_PI);
    return d > M_PI ? 2 * M_PI - d : d;
}

/* The stick (SDL axes, y down) while the player is free: sets the facing and returns 1 if the
 * player should walk; 0 leaves the stick to the arrows as before. */
static int modern_stick(int x, int y) {
    double mag = sqrt((double)x * x + (double)y * y);
    if (mag < STICK_LET) g_stick.held = 0;
    if (mag < STICK_GO) return 0;
    double sx = x / mag, sy = -y / mag, angle = atan2(sy, sx);
    int room = 0, cam = -1;
    double fx = 0, fz = 0;
    int got = camera_ahead(&room, &cam, &fx, &fz);
    if (!g_stick.held || g_stick.room != room) {
        if (!got) return 0;
        g_stick.held = 1, g_stick.room = room, g_stick.camera = cam, g_stick.fx = fx, g_stick.fz = fz, g_stick.cut = 0;
        if (g_trace) fprintf(stderr, "[pad] modern: camera %d ahead (%.2f, %.2f)\n", cam, fx, fz);
    } else if (cam == g_stick.camera) {
        g_stick.cut = 0;
    } else if (!g_stick.cut) {
        g_stick.cut = 1, g_stick.cut_angle = angle;
    } else if (angle_apart(angle, g_stick.cut_angle) > M_PI / 4 && got) {
        g_stick.camera = cam, g_stick.fx = fx, g_stick.fz = fz, g_stick.cut = 0;
        if (g_trace) fprintf(stderr, "[pad] modern: new line, camera %d (%.2f, %.2f)\n", cam, fx, fz);
    }
    /* up = the camera's line, right = it turned a quarter: (fz, -fx) with y down */
    double wx = sy * g_stick.fx + sx * g_stick.fz, wz = sy * g_stick.fz - sx * g_stick.fx;
    int facing = (int)lround(-atan2(wz, wx) * 4096.0 / (2 * M_PI)) & 0xFFF;
    MEM16(re1_facing()) = (uint16_t)facing;
    return 1;
}

/* The touch controls' buttons, 1 << B_*. */
static volatile int g_touch;

__attribute__((visibility("default")))
void Java_com_re1thor_game_TouchPad_nativeHold(void *env, void *cls, int bits) {
    (void)env, (void)cls;
    __atomic_store_n(&g_touch, bits, __ATOMIC_RELAXED);
}

static void pad_poll(void) {
    if ((g_polls++ % 60) == 0) open_pads();
    static const SDL_GameControllerButton k_btn[B_N] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
        SDL_CONTROLLER_BUTTON_INVALID, SDL_CONTROLLER_BUTTON_INVALID,
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
        SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    };
    uint8_t want[256] = { 0 };
    int knife = 0, free_now = g_modern && re1_player_free(), walk = 0;
    if (!free_now) g_stick.held = 0;
    for (int j = 0; j < MAX_PADS; j++) {
        SDL_GameController *c = g_pads[j];
        if (!c) continue;
        int held[B_N] = { 0 };
        for (int b = 0; b < B_N; b++)
            if (k_btn[b] != SDL_CONTROLLER_BUTTON_INVALID) held[b] = SDL_GameControllerGetButton(c, k_btn[b]);
        held[B_L2] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000;
        held[B_R2] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
        int x = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
        int y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
        int dpad = held[B_UP] | held[B_DOWN] | held[B_LEFT] | held[B_RIGHT];
        if (free_now && !dpad && !walk && modern_stick(x, y)) {
            walk = held[B_UP] = 1;                     /* facing set: just walk */
        } else {
            held[B_LEFT] |= x < -16000, held[B_RIGHT] |= x > 16000;
            held[B_UP] |= y < -16000, held[B_DOWN] |= y > 16000;
        }
        for (int b = 0; b < B_N; b++)
            if (held[b] && g_map[b]) want[g_map[b]] = 1;
        knife |= held[B_LB];
    }
    int touch = __atomic_load_n(&g_touch, __ATOMIC_RELAXED);
    for (int b = 0; b < B_N; b++)
        if ((touch >> b & 1) && g_map[b]) want[g_map[b]] = 1;
    knife |= touch >> B_LB & 1;
    if (g_trace && knife != re1_quick_knife_held) fprintf(stderr, "[pad] quick knife %s\n", knife ? "down" : "up");
    re1_quick_knife_held = knife;
    for (int vk = 1; vk < 256; vk++) {
        if (want[vk] == g_down[vk]) continue;
        g_down[vk] = want[vk];
        hle_input_key(want[vk], (uint32_t)vk, scan_of_vk((uint8_t)vk));
        if (g_trace) fprintf(stderr, "[pad] vk %02X %s\n", vk, want[vk] ? "down" : "up");
    }
}

void re1_pad_init(void) {
    const char *m = getenv("RE1_PADMAP");
    if (m && *m) {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", m);
        int b = 0;
        for (char *t = strtok(buf, ","); t && b < B_N; t = strtok(NULL, ","), b++) g_map[b] = (uint8_t)strtoul(t, NULL, 16);
    }
    g_trace = getenv("RE1_PADTRACE") != NULL;
    const char *ct = getenv("RE1_CONTROLS");
    g_modern = ct && !strcmp(ct, "modern");
    fprintf(stderr, "[pad] controls %s\n", g_modern ? "modern" : "classic");
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "[pad] SDL: %s\n", SDL_GetError()); return; }
    open_pads();
    hle_screen_poll_hook = pad_poll;
    fprintf(stderr, "[pad] %d joystick(s)\n", SDL_NumJoysticks());
}
