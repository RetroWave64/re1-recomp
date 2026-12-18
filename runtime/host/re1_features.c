/*
 * re1_features.c - additions to the game's own play, in the spirit of Deadly Silence.
 *
 * Quick turn: hold back and press run, and Chris or Jill turns round in a quarter of a
 * second.
 *
 * Tactical reload: while aiming a gun, press run and the gun is topped up from the matching
 * ammunition in the inventory, as combining them in the status screen would, without
 * opening it.
 *
 * Quick knife: hold LB and the knife comes out and slashes once, whatever is equipped and
 * whether or not the knife is in the inventory (so it can live in the item box); A slashes
 * again while LB is held. Let go and the knife goes away and the gun comes back. The weapon
 * in hand is 0xBE62E6; its sounds are loaded by 0x47ED30(weapon, 0xCF22AC) and its model by
 * 0x462620(weapon, 0x0E, 0xC0B9C0, 0xC133C0), as equipping in the status screen does. The knife's own states (routine 1 = 4;
 * routine 2 0x12 raise, 0x13 ready: action 0x40 slashes, aim let go lowers) never look at
 * the inventory.
 *
 * The host takes the player's update (0x494D90, lifted as sub_00494D90_lifted by
 * tools/lift.py) and runs this first, every game frame.
 *
 * What the game keeps, as read from the exe (docs/feasibility.md has the list):
 *   0xBEBCC0 bit 0   the player is updated this frame
 *   0xBE62E4         the player's block (the same for Chris and Jill)
 *     +0x74  0xBE6358  facing, 4096 to a turn
 *     +0x84  0xBE6368  routine 0: 1 = in play
 *     +0x85  0xBE6369  routine 1: 0 = under control (1 = an action, 3/4 = aiming)
 *     +0x86  0xBE636A  routine 2: the move (0 stand, 1 walk, 2/3 walk turning,
 *                      4/5 turn, 6/7 back turning, 8 back)
 *     +0x87  0xBE636B  routine 3: the move's own step (0 = start it)
 *   0xBE9840         the buttons held, in the game's terms: 1 up, 2 right, 4 down, 8 left,
 *                    0x40 and 0x80 action (A), 0x100 aim, 0x200 run
 *   0xBE9842         the buttons pressed this frame
 *   0xBE62E5 & 3     the character: 1 = Jill (8 slots), else Chris (6)
 *   0xBE9944         the inventory: 2 bytes a slot, item and count
 *   0xBE9849         the equipped slot, counted from 1 (the fire code takes a round from
 *                    its count, 0x45815D)
 *   0x4BD81C         4 bytes an item; byte 0 is the most it holds (Beretta 15, shotgun 7,
 *                    the Colts and the bazooka 6, the flamethrower 240). Guns 2-9 take
 *                    ammunition item gun + 9 (clips 0x0B ... flame rounds 0x12).
 *   0x451510         packs the inventory after a slot empties, keeping the equipped slot
 *
 *   0xBE9820, 0xBE9821  stage (from 0) and room; 0xBE9822 the camera (the background file's
 *                    name is made from the three, 0x462A06)
 *   0xC26DC0         the room file (ROOM<s><rr>0.RDT) as loaded: byte 1 the number of cameras,
 *                    then from +0x94 a record of 0x2C bytes a camera, its eye (from) at +8 and
 *                    the point it looks at (aim) at +0x14, x y z as int32
 *
 * RE1_QUICKTURN=0, RE1_RELOAD=0 and RE1_QUICKKNIFE=0 turn them off. Quick turn can also be
 * changed while the game runs (re1_quick_turn_set, from OPTIONS).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"

void sub_00494D90_lifted(void);
void sub_00451510(void);
void sub_00462620(void);
void sub_0047ED30(void);
void sub_0048B700(void);
extern volatile int re1_quick_knife_held;   /* re1_pad.c: LB */

#define PLAYER_ON   0xBEBCC0u
#define FACING      0xBE6358u
#define ROUTINE0    0xBE6368u
#define ROUTINE1    0xBE6369u
#define ROUTINE2    0xBE636Au
#define ROUTINE3    0xBE636Bu
#define KEYS        0xBE9840u
#define KEYS_NEW    0xBE9842u
#define CHARACTER   0xBE62E5u
#define INVENTORY   0xBE9944u
#define EQUIPPED    0xBE9849u
#define ITEM_INFO   0x4BD81Cu
#define WEAPON      0xBE62E6u
#define K_ACTION    0x0040u
#define KNIFE       1

#define K_DOWN  0x0004u
#define K_RUN   0x0200u                   /* the walk tests it at 0x495B07; 0x40 and 0x80 come from A */
#define K_AIM   0x0100u

#define TURN_FRAMES 8                     /* 8 x 0x100 = half a turn */
#define STAGE       0xBE9820u
#define ROOM        0xBE9821u
#define CAMERA      0xBE9822u
#define ROOM_FILE   0xC26DC0u

static volatile int g_enabled = -1;
static int g_turning;                     /* frames of the turn still to go */
static int g_hold_down;                   /* back stays held after the turn: keep it from stepping back */

static void quick_turn(void) {
    if (g_enabled < 0) {
        const char *e = getenv("RE1_QUICKTURN");
        g_enabled = !(e && e[0] == '0');
    }
    if (!g_enabled) return;
    if (!(MEM8(PLAYER_ON) & 1) || MEM8(ROUTINE0) != 1 || MEM8(ROUTINE1) != 0) {
        g_turning = 0;                    /* hit, an event, a door: the turn ends */
        g_hold_down = 0;
        return;
    }
    uint16_t keys = MEM16(KEYS), fresh = MEM16(KEYS_NEW);
    if (!g_turning && (keys & K_DOWN) && (fresh & K_RUN) && !(keys & K_AIM) && MEM8(ROUTINE2) <= 8) {
        g_turning = TURN_FRAMES;
        MEM8(ROUTINE2) = 0;               /* stand while turning */
        MEM8(ROUTINE3) = 0;
    }
    if (g_turning) {
        MEM16(FACING) = (uint16_t)((MEM16(FACING) + 0x800 / TURN_FRAMES) & 0xFFF);
        MEM16(KEYS) = 0;
        MEM16(KEYS_NEW) = 0;
        if (--g_turning == 0) g_hold_down = 1;
        return;
    }
    if (g_hold_down) {
        if (!(keys & K_DOWN)) g_hold_down = 0;
        else {
            MEM16(KEYS) = keys & ~K_DOWN;
            MEM16(KEYS_NEW) = fresh & ~K_DOWN;
        }
    }
}

/* OPTIONS > QUICK TURN while the game runs. */
void re1_quick_turn_set(int on) { g_enabled = on ? 1 : 0; }

/* The player stands, walks, runs or steps back under control (not aiming, not in an action, an
 * event or a door, not quick-turning): MODERN controls may steer (re1_pad.c). */
int re1_player_free(void) {
    return (MEM8(PLAYER_ON) & 1) && MEM8(ROUTINE0) == 1 && MEM8(ROUTINE1) == 0 && MEM8(ROUTINE2) <= 8
           && !g_turning && !(MEM16(KEYS) & K_AIM);
}

/* Where the player's facing is kept (4096 a turn). */
uint32_t re1_facing(void) { return FACING; }

/* The camera on screen: the room (stage << 8 | room), its number, and its eye-to-aim line on
 * the floor (x, z). 0 when there is none to read. */
int re1_camera(int *room, int *cam, double *dx, double *dz) {
    int c = MEM8(CAMERA);
    if (c >= MEM8(ROOM_FILE + 1)) return 0;
    uint32_t r = ROOM_FILE + 0x94u + 0x2Cu * (uint32_t)c;
    *room = MEM8(STAGE) << 8 | MEM8(ROOM);
    *cam = c;
    *dx = (double)(int32_t)MEM32(r + 0x14u) - (double)(int32_t)MEM32(r + 0x08u);
    *dz = (double)(int32_t)MEM32(r + 0x1Cu) - (double)(int32_t)MEM32(r + 0x10u);
    return 1;
}

static int g_reload = -1;

/* Call a lifted cdecl routine from here, as a call instruction would: n arguments, first
 * one first. The caller's eax, ecx and edx are kept. */
static void guest_call_n(void (*fn)(void), int n, const uint32_t *arg) {
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx;
    for (int i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = arg[i]; }
    g_esp -= 4;
    MEM32(g_esp) = RECOMP_RETADDR;        /* its ret takes this off again */
    fn();
    g_esp += 4u * (uint32_t)n;            /* cdecl: the caller drops the arguments */
    g_eax = eax, g_ecx = ecx, g_edx = edx;
}

static void guest_call(void (*fn)(void)) { guest_call_n(fn, 0, NULL); }

/* Put weapon w in the player's hand in the middle of play, as the game's scripts do (0x44CFD6):
 * 0x47ED30(w, 0xCF22AC) loads its sounds, 0x462620 its model, and 0x48B700 then starts the
 * player's animation again from the new model's data (0xBE6374, 0xBE6378); it works on the
 * object at 0xBEBCD4, which at this point is another one, so the player is put there for it.
 * Without that last step the body keeps animating from the old weapon's data and breaks up.
 * The model's texture is built through 0x4202A0, which, while the scheduler runs tasks (0x4BA0B8
 * set), hands the work to the scheduler's stack and waits a frame for it: the player's update
 * stops half done and that frame is drawn without the player (a blink at each swap). Clearing
 * the flag for the swap makes 0x4202A0 call it at once, as it does outside the tasks; the work
 * (0x483910) needs little stack, so the task's own does. And the model file itself is read
 * with 0x4B399C set (0x411E00), which makes the read loop yield a frame while it reads, so the
 * game runs on while a room loads; here it would leave a frame without the player again, so
 * 0x411E00 (replaced below) leaves the flag alone during the swap. */
#define IN_TASKS 0x4BA0B8u
#define READ_IN_STEPS 0x4B399Cu
static int g_load_now;

void sub_00411E00_lifted(void);
/* 0x411E00: read the next file a step a frame */
void sub_00411E00(void) {
    sub_00411E00_lifted();
    if (g_load_now) MEM32(READ_IN_STEPS) = 0;
}
static void hold_weapon(uint8_t w) {
    uint32_t snd[2] = { w, 0xCF22AC };
    uint32_t arg[4] = { w, 0x0E, 0xC0B9C0, 0xC133C0 };
    MEM8(WEAPON) = w;
    uint8_t in_tasks = MEM8(IN_TASKS);
    MEM8(IN_TASKS) = 0;                   /* load now, not a frame later (see above) */
    g_load_now = 1;
    guest_call_n(sub_0047ED30, 2, snd);
    guest_call_n(sub_00462620, 4, arg);
    MEM8(IN_TASKS) = in_tasks;
    g_load_now = 0;
    uint32_t anim[4] = { 0, MEM32(0xBE6374u), MEM32(0xBE6378u), 0x400 };
    if (!anim[1] || !anim[2]) return;
    /* as leaving the status screen does (0x463B96..0x463C21): stand, animation 0, its frame
     * counters cleared (0xBE63A3 above 1 would make 0x48B700 only count down) */
    MEM8(0xBE6370u) = 0; MEM8(0xBE63A2u) = 0; MEM8(0xBE63A3u) = 0; MEM8(0xBE636Eu) = 0;
    MEM8(0xBE63A1u) = 0;
    MEM32(ROUTINE0) = 1;                  /* in play, under control, standing */
    uint32_t cur = MEM32(0xBEBCD4u);      /* 0x48B700 works on this object: make it the player */
    MEM32(0xBEBCD4u) = 0xBE62E4u;
    guest_call_n(sub_0048B700, 4, anim);
    MEM32(0xBEBCD4u) = cur;
}

static void tactical_reload(void) {
    if (g_reload < 0) {
        const char *e = getenv("RE1_RELOAD");
        g_reload = !(e && e[0] == '0');
    }
    if (!g_reload) return;
    if (!(MEM8(PLAYER_ON) & 1) || MEM8(ROUTINE0) != 1 || MEM8(ROUTINE1) != 3) return;
    if (!(MEM16(KEYS_NEW) & K_RUN)) return;
    int slots = (MEM8(CHARACTER) & 3) == 1 ? 8 : 6;
    int eq = MEM8(EQUIPPED);
    if (eq < 1 || eq > slots) return;
    uint32_t gun = INVENTORY + 2u * (uint32_t)(eq - 1);
    uint8_t id = MEM8(gun);
    if (id < 2 || id > 9) return;         /* the knife and the rocket launcher take none */
    int most = MEM8(ITEM_INFO + 4u * id);
    for (int i = 0; i < slots && MEM8(gun + 1) < most; i++) {
        uint32_t ammo = INVENTORY + 2u * (uint32_t)i;
        if (MEM8(ammo) != id + 9 || MEM8(ammo + 1) == 0) continue;
        int take = most - MEM8(gun + 1);
        if (take > MEM8(ammo + 1)) take = MEM8(ammo + 1);
        MEM8(gun + 1) = (uint8_t)(MEM8(gun + 1) + take);
        MEM8(ammo + 1) = (uint8_t)(MEM8(ammo + 1) - take);
        if (MEM8(ammo + 1) == 0) {
            MEM8(ammo) = 0;
            guest_call(sub_00451510);
            gun = INVENTORY + 2u * (uint32_t)(MEM8(EQUIPPED) - 1);
            i = -1;                       /* the slots moved: look again */
        }
    }
}

static int g_knife_on = -1;
static int g_knife;                       /* 0 idle, 1 out (LB held), 2 going away */
static uint8_t g_knife_was;               /* the weapon to give back */
static int g_knife_slashed;

static void quick_knife(void) {
    if (g_knife_on < 0) {
        const char *e = getenv("RE1_QUICKKNIFE");
        g_knife_on = !(e && e[0] == '0');
    }
    if (!g_knife_on) return;
    int held = re1_quick_knife_held;
    int in_play = (MEM8(PLAYER_ON) & 1) && MEM8(ROUTINE0) == 1;
    switch (g_knife) {
    case 0:
        if (!held || !in_play || MEM8(ROUTINE1) != 0 || MEM8(ROUTINE2) > 8) return;
        g_knife_was = MEM8(WEAPON);
        if (g_knife_was != KNIFE) hold_weapon(KNIFE);
        g_knife = 1;
        g_knife_slashed = 0;
        /* fall through: draw it this frame */
    case 1:
        if (!held) { g_knife = 2; return; }
        if (!in_play) return;
        MEM16(KEYS) |= K_AIM;
        if (MEM8(ROUTINE1) == 4 && MEM8(ROUTINE2) == 0x13 && !g_knife_slashed) {
            MEM16(KEYS) |= K_ACTION;
            MEM16(KEYS_NEW) |= K_ACTION;
            g_knife_slashed = 1;
        }
        return;
    case 2:                               /* the game lowers the knife once aim is let go */
        if (!in_play || MEM8(ROUTINE1) != 0) return;
        if (g_knife_was != KNIFE && MEM8(WEAPON) == KNIFE) hold_weapon(g_knife_was);
        g_knife = 0;
        return;
    }
}

/* 0x494D90: the player's update */
void sub_00494D90(void) {
    quick_knife();
    quick_turn();
    tactical_reload();
    sub_00494D90_lifted();
}
