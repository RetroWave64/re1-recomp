/* re1_main.c - the Android (and any SDL2) host for the lifted Resident Evil (1996 PC) exe.
 *
 * The game files are the user's own GOG copy, copied to the device (never in the
 * APK): on Android the app's external files folder, elsewhere argv[1]. Guest
 * drive C: is that folder, and the game runs from C:\ResidentEvil.exe on pcrecomp's
 * win32hle (the Win32/DirectX layer on SDL2).
 *
 * re1.env in the game folder: KEY=VALUE lines set as environment variables at
 * start (the runtime's HLE_*TRACE switches, RE1_WATCH=1, RE1_ARGS=...).
 */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <jni.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "host.h"
#ifdef __ANDROID__
#include <android/log.h>
#endif

extern const win32hle_shim re1_shims[], re1_early_shims[], re1_diag_shims[];   /* re1_shims.c */
void re1_pad_init(void);                                     /* re1_pad.c */
extern volatile int g_re1_booted;                            /* re1_hud.c */
extern const win32hle_shim re1_movie_shims[];                /* re1_movie.c */
void re1_movie_init(void);
int re1_gles_start(void);                                    /* re1_gles.c */
void re1_quick_turn_set(int on);                             /* re1_features.c */
void re1_pad_set_modern(int on);                             /* re1_pad.c */
/* pcrecomp's bring-up trace (recomp_trace.c), linked only in a RECOMP_TRACE=1 build */
int recomp_trace_arg(int argc, char **argv, int i) __attribute__((weak));
void recomp_dump_trace(const char *why) __attribute__((weak));

static char g_dir[1024];
static char g_reg[1100];
static int  g_rc;

/* A crash in the game's code: the fault as a guest address, the game function running, the
 * guest stack's code addresses (where it was called from), into re1.log; then the crash goes
 * on to Android as usual. */
static void on_crash(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    uintptr_t base = (uintptr_t)hle_ptr(0x400000) - 0x400000, at = (uintptr_t)si->si_addr;
    fprintf(stderr, "[crash] signal %d at host %p", sig, si->si_addr);
    if (at >= base && at - base < 0x100000000ull) fprintf(stderr, " = guest %08X", (uint32_t)(at - base));
    fprintf(stderr, "; in %06X, import %s, esp %08X, eax %08X ecx %08X edx %08X\n[crash] stack:",
            g_cur_func, g_cur_import ? g_cur_import : "-", g_esp, g_eax, g_ecx, g_edx);
    for (uint32_t i = 0, n = 0; i < 512 && n < 24; i++) {
        uint32_t v = MEM32(g_esp + 4 * i);
        if (v >= 0x401000 && v < 0x4AF000) fprintf(stderr, " %06X", v), n++;
    }
    fprintf(stderr, "\n");
    if (recomp_dump_trace) recomp_dump_trace("crash");
    fflush(stderr);
    signal(sig, SIG_DFL);
}

static void catch_crashes(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
}

/* What GOG's installer writes to HKCU\SOFTWARE\CAPCOM\RESIDENT EVIL (its install
 * script), with the install path at the game folder (guest C:\). The game keeps its
 * own changes there too; re1.reg in the game folder holds them between runs. */
#define RE1_KEY "HKEY_CURRENT_USER\\SOFTWARE\\CAPCOM\\RESIDENT EVIL\\"
static const char *const k_reg_defaults[] = {
    RE1_KEY "Install Path=sz:C:\\",
    RE1_KEY "Create Directory=sz:",
    RE1_KEY "Play Number=dword:0x0",
    RE1_KEY "Clear Number=dword:0x0",
    RE1_KEY "Display Driver=dword:0x1",
    RE1_KEY "Install Flag=dword:0x3B",
    RE1_KEY "Display Mode=dword:0x0",
    /* GOG writes 2560x1920 at 32 bits for its own ddraw.dll; the game itself draws 640x480 */
    RE1_KEY "X Size=dword:0x280",
    RE1_KEY "Y Size=dword:0x1E0",
    RE1_KEY "Bit Depth=dword:0x10",
    RE1_KEY "FullScreen?=dword:0x1",
    RE1_KEY "Key Def=hex:262825270056000000005843005a0000000000000000000000000041110d201b",
    RE1_KEY "Joy Def=hex:001000000040000000800000002000000000000000000000000000000000000080000000000000004000"
            "000000080000000000000000000000000000080000000009000000000000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "0000",
    RE1_KEY "Side Def=hex:001000000040000000800000002000000000000000000000000000000000000080000000400000000008"
            "000000090000000000000000000000000000080000000000000000000000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "0000",
};

static void load_registry(void) {
    snprintf(g_reg, sizeof g_reg, "%s/re1.reg", g_dir);
    if (access(g_reg, R_OK) != 0) {
        FILE *f = fopen(g_reg, "w");
        for (size_t i = 0; f && i < sizeof k_reg_defaults / sizeof k_reg_defaults[0]; i++) fprintf(f, "%s\n", k_reg_defaults[i]);
        if (f) fclose(f);
        fprintf(stderr, "[re1] registry: GOG's defaults written to re1.reg\n");
    }
    hle_reg_load(g_reg);   /* and the game's own changes are saved back to it */
}

static void *game_thread(void *arg) {
    (void)arg;
    char exe[1100], cmd[200];
    snprintf(exe, sizeof exe, "%s/ResidentEvil.exe", g_dir);
    const char *args = getenv("RE1_ARGS");
    snprintf(cmd, sizeof cmd, "C:\\ResidentEvil.exe%s%s", args ? " " : "", args ? args : "");
    if (getenv("RE1_MSGTRACE")) win32hle_register(re1_diag_shims);   /* first registered wins */
    win32hle_register(re1_early_shims);
    recomp_host_init();
    win32hle_register(re1_shims);
    win32hle_register(re1_movie_shims);
    re1_movie_init();
    hle_set_drive('c', g_dir);
    hle_set_command_line(cmd);
    load_registry();
    if (hle_screen_open("Resident Evil", 1, 0) != 0) fprintf(stderr, "[re1] no screen\n");
    /* The game draws 4:3; the Thor's top screen is 16:9. RE1_ASPECT (OPTIONS > PICTURE, or
     * re1.env): stretch (default), zoom (fill the screen at 4:3, top and bottom cut off), 4:3
     * (bars at the sides). RE1_SCALE (SCALING): sharp (the default), smooth, crt. */
    {
        const char *a = getenv("RE1_ASPECT");
        hle_screen_fit(a && !strcmp(a, "4:3") ? 0 : a && !strcmp(a, "zoom") ? 2 : 1);
        const char *sc = getenv("RE1_SCALE");
        if (sc && *sc && !hle_screen_scale(sc)) fprintf(stderr, "[re1] RE1_SCALE=%s: no such scaling\n", sc);
    }
    re1_gles_start();                                  /* Direct3D on the GPU (OpenGL ES 3), unless RE1_GPU=0 */
    re1_pad_init();
    if (recomp_host_boot_permissive(exe)) { fprintf(stderr, "[re1] boot failed: %s\n", exe); g_rc = 2; return NULL; }
    g_re1_booted = 1;                                  /* the status page may read guest memory now */
    g_rc = (int)recomp_host_run();
    fprintf(stderr, "[re1] game returned %d\n", g_rc);
    return NULL;
}

/* A setting from the pause panel's OPTIONS (GameActivity.settingsClosed), KEY=VALUE, while the
 * game runs: PICTURE and SCALING go to the presenter, QUICK TURN and CONTROLS to the pad. The
 * rest (RESOLUTION) waits for the next start. Returns 0 when taken. */
JNIEXPORT jint JNICALL Java_com_re1thor_game_GameActivity_nativeSetting(JNIEnv *env, jclass cls, jstring kv) {
    (void)cls;
    const char *s = (*env)->GetStringUTFChars(env, kv, NULL);
    if (!s) return -1;
    char key[64], *eq;
    snprintf(key, sizeof key, "%s", s);
    const char *v = (eq = strchr(key, '=')) ? s + (eq - key) + 1 : "";
    if (eq) *eq = 0;
    int rc = 0;
    if (!strcmp(key, "RE1_ASPECT")) hle_screen_fit(!strcmp(v, "4:3") ? 0 : !strcmp(v, "zoom") ? 2 : 1);
    else if (!strcmp(key, "RE1_SCALE")) rc = hle_screen_scale(v) ? 0 : -1;
    else if (!strcmp(key, "RE1_QUICKTURN")) re1_quick_turn_set(v[0] != '0');
    else if (!strcmp(key, "RE1_CONTROLS")) re1_pad_set_modern(!strcmp(v, "modern"));
    else rc = -1;
    fprintf(stderr, "[re1] setting %s=%s%s\n", key, v, rc ? ": not now" : "");
    (*env)->ReleaseStringUTFChars(env, kv, s);
    return rc;
}

static void load_env(void) {
    char path[1100], line[512];
    snprintf(path, sizeof path, "%s/re1.env", g_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
        fprintf(stderr, "[re1] env %s=%s\n", line, eq + 1);
    }
    fclose(f);
}

/* Every 2 s: a log past 64 MB (a message the game repeats for ever) ends the game, so it
 * can't fill the device. RE1_WATCH=1: also the import and game function running now. */
static void *watchdog(void *arg) {
    (void)arg;
    for (;;) {
        sleep(2);
        if (ftell(stderr) > (64L << 20)) {
            fprintf(stderr, "[re1] the log passed 64 MB: stopping\n");
            fflush(stderr);
            _exit(3);
        }
        if (!getenv("RE1_WATCH")) continue;
        fprintf(stderr, "[watch] import %s, func %06X, esp %08X\n",
                g_cur_import ? g_cur_import : "-", g_cur_func, g_esp);
    }
    return NULL;
}

int main(int argc, char **argv) {
#ifdef __ANDROID__
    /* landscape only: the runtime makes a resizable window, which SDL otherwise lets turn to
       portrait on a phone held upright (the Thor is landscape anyway) */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    const char *ext = getenv("RE1_DIR");
    if (!ext || !*ext) ext = SDL_AndroidGetExternalStoragePath();
    snprintf(g_dir, sizeof g_dir, "%s", ext ? ext : ".");
    /* the app's settings (OPTIONS), KEY=VALUE (re1.env, read next, can override them) */
    for (int i = 1; i < argc; i++) {
        char kv[256], *eq;
        snprintf(kv, sizeof kv, "%s", argv[i]);
        if ((eq = strchr(kv, '=')) && eq != kv && !strncmp(kv, "RE1_", 4)) { *eq = 0; setenv(kv, eq + 1, 1); }
    }
#else
    snprintf(g_dir, sizeof g_dir, "%s", argc > 1 ? argv[1] : ".");
#endif
    char log[1100];
    snprintf(log, sizeof log, "%s/re1.log", g_dir);
    freopen(log, "w", stderr);
    setvbuf(stderr, NULL, _IOLBF, 0);
    load_env();
    if (chdir(g_dir) != 0) fprintf(stderr, "[re1] cannot enter %s\n", g_dir);
    fprintf(stderr, "[re1] game folder %s\n", g_dir);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "re1", "game folder %s, log in %s", g_dir, log);
#endif
    catch_crashes();
    if (getenv("RE1_TRACE")) win32hle_trace = 1;
    /* RE1_TRACEARGS: recomp_trace.c's options, e.g. "--poison 1040847C" (RECOMP_TRACE=1 builds) */
    const char *ta = getenv("RE1_TRACEARGS");
    if (ta && *ta && !recomp_trace_arg) fprintf(stderr, "[re1] RE1_TRACEARGS needs a RECOMP_TRACE=1 build\n");
    else if (ta && *ta) {
        static char buf[512];
        char *av[32];
        int ac = 0;
        snprintf(buf, sizeof buf, "re1 %s", ta);
        for (char *tok = strtok(buf, " "); tok && ac < 32; tok = strtok(NULL, " ")) av[ac++] = tok;
        for (int i = 1; i < ac; i++) { int n = recomp_trace_arg(ac, av, i); if (n) i += n - 1; }
    }
    /* Lifted code nests deeply on the host stack: give it a big one. */
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256u << 20);
    pthread_t t;
    if (pthread_create(&t, &a, game_thread, NULL) != 0) { fprintf(stderr, "[re1] no game thread\n"); return 1; }
    { pthread_t w; pthread_create(&w, NULL, watchdog, NULL); }
    pthread_join(t, NULL);
    fflush(stderr);
    return g_rc;
}
