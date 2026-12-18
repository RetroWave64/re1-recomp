/* re1_hud.c - what the bottom-screen status page shows, read straight from the game's
 * memory (com.re1thor.hud.NativeState asks a few times a second).
 *
 * The lifted game keeps the GOG exe's layout, so its variables are at their addresses in
 * the exe (found in docs/feasibility.md):
 *   0xBE41C0 & 0x800000  the character is Jill (also 0xBE62E5 & 3 = 1)
 *   0xBE9820, 0xBE9821   stage (0-based) and room, as in ROOM<stage+1><room>0.RDT
 *   0xBE636C             s16 health (Chris 140, Jill 96 at most)
 *   0xBE6368             routine 0 (1 in play, 2 hit, 3 dying)
 *   0xBE6350, 0xBE6354   s16 x and z; 0xBE6358 the facing (4096 a turn)
 *   0xBE9944             the inventory, 2 bytes a slot: item, count (8 slots Jill, 6 Chris)
 *   0xBE9849             the equipped slot, from 1 (0 none)
 *   0xBE98D0             16 bytes of bits (0x80000000 >> (n & 31) in dword n >> 5): rooms seen,
 *                        bit area start + room (the map screen's table at 0x4D31E0), and from
 *                        bit 0x7C the floor maps found
 *   0x4BD81C             4 bytes an item: byte 0 the most it holds, byte 1 its picture
 *                        (from 1: the icons in Data/ITEM_ALL.PIX)
 *   0x4BF0A0             a pointer to each item's name (item 1 first, 0x4D items), into
 *   0x4BECC8             the item names: letters as ASCII - 36, 0x00 a space, 0x79 a dot,
 *                        0x07 the end of each. Pictures and names are not in the same order
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <jni.h>
#include "recomp_types.h"

volatile int g_re1_booted;                /* re1_main.c sets it once the exe is mapped */

#define JILL_FLAGS  0xBE41C0u
#define STAGE       0xBE9820u
#define ROOM        0xBE9821u
#define HEALTH      0xBE636Cu
#define ROUTINE0    0xBE6368u
#define INVENTORY   0xBE9944u
#define EQUIPPED    0xBE9849u
#define ITEM_INFO   0x4BD81Cu
#define ITEM_NAMES  0x4BECC8u
#define POS_X       0xBE6350u
#define POS_Z       0xBE6354u
#define FACING      0xBE6358u
#define SEEN        0xBE98D0u
#define N_PICTURES  72
#define NAME_PTRS   0x4BF0A0u             /* a pointer to each item's name, from item 1 */
#define N_NAMED     0x4D

static int jill(void) { return (MEM32(JILL_FLAGS) & 0x800000u) != 0; }

/* One JSON line in the shape of RE2's tracker (com.re2thor.hud.GameState), so the trackers are
 * one design: stage from 0, room, position and facing, health and its most, pflags bit 0 for
 * Jill (where RE2 has Claire), equip as [slot from 0, item] ([-1, 0] for none), the slots, and
 * the bits of rooms seen and maps found as hex ("visited"). The floor maps are the app's to place
 * (Re1Map), so map stays -1. */
static int snapshot(char *out, int cap) {
    if (!g_re1_booted) return snprintf(out, cap, "{\"game\":false}");
    int slots = jill() ? 8 : 6, any = MEM8(ROUTINE0) != 0;
    for (int i = 0; i < slots; i++) any |= MEM8(INVENTORY + 2u * i) != 0;
    if (!any) return snprintf(out, cap, "{\"game\":true,\"stage\":0,\"room\":0,\"x\":0,\"z\":0,"
                                        "\"facing\":0,\"hp\":0,\"slots\":[]}");   /* the title */
    int eq = MEM8(EQUIPPED) - 1, eqid = eq >= 0 && eq < slots ? MEM8(INVENTORY + 2u * eq) : 0;
    if (!eqid) eq = -1;
    int n = snprintf(out, cap,
        "{\"game\":true,\"stage\":%d,\"room\":%d,\"x\":%d,\"z\":%d,\"facing\":%d,\"hp\":%d,"
        "\"hpmax\":%d,\"poison\":0,\"pflags\":%d,\"map\":-1,\"equip\":[%d,%d],\"slots\":[",
        MEM8(STAGE), MEM8(ROOM), (int16_t)MEM16(POS_X), (int16_t)MEM16(POS_Z), MEM16(FACING) & 0xFFF,
        (int16_t)MEM16(HEALTH), jill() ? 96 : 140, jill(), eq, eqid);
    for (int i = 0; i < slots && n < cap; i++)
        n += snprintf(out + n, cap - n, "%s[%d,%d]", i ? "," : "", MEM8(INVENTORY + 2u * i), MEM8(INVENTORY + 2u * i + 1));
    if (n < cap) n += snprintf(out + n, cap - n, "],\"visited\":\"");
    for (int i = 0; i < 16 && n < cap; i++) n += snprintf(out + n, cap - n, "%02x", MEM8(SEEN + (uint32_t)i));
    if (n < cap) n += snprintf(out + n, cap - n, "\"}");
    return n;
}

/* The item's picture and name number (from 1), 0 for none. */
static int picture_of(int item) {
    if (item <= 0 || item > 0x7F) return 0;
    int p = MEM8(ITEM_INFO + 4u * (uint32_t)item + 1);
    return p > 0 && p <= N_PICTURES ? p : 0;
}

static void name_of(int item, char *out, int cap) {
    out[0] = 0;
    if (item <= 0 || item > N_NAMED) return;
    uint32_t a = MEM32(NAME_PTRS + 4u * (uint32_t)(item - 1));   /* as 0x455140 finds it */
    if (a < ITEM_NAMES || a >= ITEM_NAMES + 0x400) return;
    int n = 0;
    for (int guard = 0; guard < 40 && n < cap - 1; guard++, a++) {
        uint8_t c = MEM8(a);
        if (c == 0x07) break;
        out[n++] = c == 0x00 ? ' ' : c == 0x79 ? '.' : c == 0x3B ? '-' : (char)(c + 36);
    }
    out[n] = 0;
}

JNIEXPORT jstring JNICALL Java_com_re1thor_hud_NativeState_snapshot(JNIEnv *env, jclass cls) {
    (void)cls;
    char buf[512];
    snapshot(buf, sizeof buf);
    return (*env)->NewStringUTF(env, buf);
}

/* The game's own name for an item, as its status screen writes it, or null. */
JNIEXPORT jstring JNICALL Java_com_re1thor_hud_NativeState_itemName(JNIEnv *env, jclass cls, jint item) {
    (void)cls;
    if (!g_re1_booted) return NULL;
    char name[48];
    name_of(item, name, sizeof name);
    return name[0] ? (*env)->NewStringUTF(env, name) : NULL;
}

/* An item's picture number in Data/ITEM_ALL.PIX (from 1), 0 for none. */
JNIEXPORT jint JNICALL Java_com_re1thor_hud_NativeState_picture(JNIEnv *env, jclass cls, jint item) {
    (void)env, (void)cls;
    return g_re1_booted ? picture_of(item) : 0;
}

/* Not there yet for RE1: the heartbeat tables, and using, combining and sorting items from the
 * tracker. null / -1 tell the tracker so. */
JNIEXPORT jbyteArray JNICALL Java_com_re1thor_hud_NativeState_heartbeat(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    return NULL;
}
JNIEXPORT jint JNICALL Java_com_re1thor_hud_NativeState_use(JNIEnv *env, jclass cls, jint slot) {
    (void)env, (void)cls, (void)slot;
    return -1;
}
JNIEXPORT jint JNICALL Java_com_re1thor_hud_NativeState_combine(JNIEnv *env, jclass cls, jint a, jint b, jint c) {
    (void)env, (void)cls, (void)a, (void)b, (void)c;
    return -1;
}
JNIEXPORT jint JNICALL Java_com_re1thor_hud_NativeState_sort(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    return -1;
}
