package com.re1thor.game;

import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import com.re1thor.hud.HudPresentation;
import com.re1thor.hud.MiniMap;
import com.re1thor.hud.Tracker;

import org.libsdl.app.SDLActivity;

/**
 * Runs the lifted game (libre1.so) on SDL2. The game files are the user's own GOG copy, copied to
 * this app's external files folder. RE1 opens straight into the game (it has no start screen of
 * its own): its settings are on the pause panel (GameMenu), behind Back or Select + Start held.
 */
public class GameActivity extends SDLActivity implements GameMenu.Host {
    /** How long Select + Start are held to bring up the pause panel. */
    private static final long MENU_HOLD_MS = 1000;
    /** How long the window gets to draw its first frame, and how many restarts that may take. */
    private static final long FIRST_FRAME_MS = 5000;
    private static final int FIRST_FRAME_TRIES = 2;
    static final String EXTRA_TRIES = "tries";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable holdMenu = this::askMenu;
    private final Runnable drawCheck = this::checkDrawn;
    private final Window.OnFrameMetricsAvailableListener frames = (w, metrics, dropped) -> ui.post(this::firstFrame);
    private boolean selectDown, startDown, menuArmed, drewFrame, started;
    private HudPresentation hud;
    private Tracker tracker;
    private android.view.View miniMap, perf;
    private TouchPad touch;
    private GameMenu menu;
    /** The settings as the game last took them (settingsClosed() compares with these). */
    private String[] taken;

    // ---------------------------------------------------------------- the settings

    /** The settings (SharedPreferences "start", as in RE2 and RE3). */
    public static final String PREFS = "start", PREF_ASPECT = "aspect", PREF_SCALE = "scale";
    public static final String[] ASPECTS = { "stretch", "4:3", "zoom" }, SCALES = { "sharp", "smooth", "crt" };
    /** TRACKER: the map page ("on"), the status page, or off (the bottom screen black). */
    public static final String PREF_TRACKER = "tracker", TRACKER_STATUS = "status", TRACKER_OFF = "off";
    public static final String[] TRACKERS = { "on", TRACKER_STATUS, TRACKER_OFF };
    /** RESOLUTION: Direct3D drawn 1 to 3 times the game's 640x480 on the GPU (re1_gles.c). */
    public static final String PREF_RESOLUTION = "resolution";
    public static final String[] RESOLUTIONS = { "1", "2", "3" };
    /** QUICK TURN: back and run together turn the player round (re1_features.c). On by default. */
    public static final String PREF_QUICKTURN = "quickturn";
    public static final String[] QUICKTURNS = { "on", "off" };
    /** CONTROLS: CLASSIC (tank) or MODERN (the left stick moves the player the way it points). */
    public static final String PREF_CONTROLS = "controls";
    public static final String[] CONTROLS = { "classic", "modern" };
    /** MINI MAP: the tracker's map over the game. AUTO when there is no bottom screen. */
    public static final String PREF_MINIMAP = "minimap", MINIMAP_AUTO = "auto", MINIMAP_ON = "on", MINIMAP_OFF = "off";
    public static final String[] MINIMAPS = { MINIMAP_AUTO, MINIMAP_ON, MINIMAP_OFF };
    /** PERFORMANCE: the frame rate over the game (PerfOverlay). Off by default. */
    public static final String PREF_PERF = "perf";
    public static final String[] PERFS = { "off", "on" };

    private SharedPreferences prefs() { return getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE); }

    private String pref(String key, String[] values) {
        String v = prefs().getString(key, values[0]);
        for (String s : values) if (s.equals(v)) return s;
        return values[0];
    }

    /** The settings the native side reads, as RE1_* variables (re1.env still has the last word). */
    private String[] settings() {
        return new String[] {
                "RE1_ASPECT=" + pref(PREF_ASPECT, ASPECTS),
                "RE1_SCALE=" + pref(PREF_SCALE, SCALES),
                "RE1_RESOLUTION=" + pref(PREF_RESOLUTION, RESOLUTIONS),
                "RE1_QUICKTURN=" + ("off".equals(pref(PREF_QUICKTURN, QUICKTURNS)) ? "0" : "1"),
                "RE1_CONTROLS=" + pref(PREF_CONTROLS, CONTROLS) };
    }

    /** Sets one RE1_* setting in the running game (re1_main.c): picture, scaling, quick turn and
     *  controls change at once. Returns 0 when taken. */
    private static native int nativeSetting(String keyValue);

    @Override
    protected String[] getArguments() {
        taken = settings();
        return taken.clone();
    }

    public static boolean perfShown(android.content.Context c) {
        return "on".equals(c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getString(PREF_PERF, "off"));
    }

    static boolean trackerStatus(android.content.Context c) {
        return TRACKER_STATUS.equals(c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE)
                .getString(PREF_TRACKER, TRACKERS[0]));
    }

    public static boolean trackerShown(android.content.Context c) {
        return !TRACKER_OFF.equals(c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE)
                .getString(PREF_TRACKER, TRACKERS[0]));
    }

    public static String miniMapMode(android.content.Context c) {
        String m = c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getString(PREF_MINIMAP, MINIMAP_AUTO);
        for (String s : MINIMAPS) if (s.equals(m)) return s;
        return MINIMAP_AUTO;
    }

    // ---------------------------------------------------------------- keys

    /** Watches for Select + Start held together (the game still gets every key), and Back. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (touch != null && fromController(e.getSource())) touch.controllerUsed();
        int k = e.getKeyCode();
        // Back (the device's key or gesture, never the controller's B): the pause panel. Taken
        // when it is let go, so the panel doesn't see the same press.
        if (k == KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) askMenu();
            return true;
        }
        if (k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BUTTON_START) {
            boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
            if (k == KeyEvent.KEYCODE_BUTTON_SELECT) selectDown = down; else startDown = down;
            if (selectDown && startDown) {
                if (!menuArmed) { menuArmed = true; ui.postDelayed(holdMenu, MENU_HOLD_MS); }
            } else if (menuArmed) {
                menuArmed = false;
                ui.removeCallbacks(holdMenu);
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent e) {
        if (touch != null && fromController(e.getSource())) touch.controllerUsed();
        return super.dispatchGenericMotionEvent(e);
    }

    private static boolean fromController(int source) {
        return (source & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                || (source & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK;
    }

    /**
     * The touch controls, laid out for RE1's buttons (re1_pad.c): A action and fire, B run and
     * cancel, RB draw (aim) the weapon, Start the status screen, Y the map, Back skip, LB the
     * quick knife. AIM FIRE aims, then fires while held. Back and run together turn round.
     */
    private static TouchPad.Control[] touchControls() {
        int aim = TouchPad.bit(TouchPad.RB), fire = TouchPad.bit(TouchPad.A);
        return new TouchPad.Control[] {
            TouchPad.Control.stick(0.13f, 0.66f, 0.38f),
            TouchPad.Control.button("action", "ACTION", fire, 0.90f, 0.70f, 0.19f),
            TouchPad.Control.button("run", "RUN", TouchPad.bit(TouchPad.B), 0.77f, 0.84f, 0.17f),
            TouchPad.Control.button("aim", "AIM", aim, 0.78f, 0.55f, 0.17f),
            TouchPad.Control.combo("aimfire", "AIM\nFIRE", aim, fire, 0.90f, 0.44f, 0.17f),
            TouchPad.Control.button("knife", "KNIFE", TouchPad.bit(TouchPad.LB), 0.66f, 0.62f, 0.14f),
            TouchPad.Control.button("items", "ITEMS", TouchPad.bit(TouchPad.START), 0.94f, 0.10f, 0.12f),
            TouchPad.Control.button("map", "MAP", TouchPad.bit(TouchPad.Y), 0.82f, 0.10f, 0.12f),
            TouchPad.Control.button("skip", "SKIP", TouchPad.bit(TouchPad.BACK), 0.66f, 0.10f, 0.12f),
        };
    }

    // ---------------------------------------------------------------- the pause panel

    /** The pause panel: Back, or Select + Start held. The panel takes the keys from here on, so
     *  the held pair is forgotten (their releases still reach the game, through the panel). */
    private void askMenu() {
        menuArmed = selectDown = startDown = false;
        if (!drewFrame || (menu != null && menu.isShowing())) return;
        menu = new GameMenu(this, this, prefs());
        menu.show();
    }

    /** A collection (several games in one app) has a menu to go back to; this app has only the game. */
    private boolean inCollection() { return !BuildConfig.GAME_SUBDIR.isEmpty(); }

    @Override
    public String leaveLabel() { return inCollection() ? "BACK TO THE MENU" : "QUIT"; }

    /** QUIT: the game's process ends. In a collection, RestartActivity opens its menu once the
     *  game is gone. */
    @Override
    public void leave() {
        Log.i("re1", inCollection() ? "back to the menu" : "quit");
        closeHud();
        if (inCollection())
            startActivity(new Intent(this, RestartActivity.class)
                    .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                    .putExtra(RestartActivity.EXTRA_MENU, true)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        else finishAndRemoveTask();
        Process.killProcess(Process.myPid());
    }

    /** The panel closed: what changed in OPTIONS is applied. The picture, scaling, quick turn and
     *  controls go to the running game; the tracker, mini-map, touch controls and frame counter
     *  are this activity's own views, made again. RESOLUTION waits for the next start. */
    @Override
    public void settingsClosed() {
        String[] now = settings();
        if (taken != null)
            for (int i = 0; i < now.length; i++)
                if (!now[i].equals(taken[i]) && !now[i].startsWith("RE1_RESOLUTION=") && nativeSetting(now[i]) == 0)
                    taken[i] = now[i];
        setTouch();
        setPerf();
        if (started && drewFrame) { closeHud(); showHud(); }
    }

    // ---------------------------------------------------------------- the window

    private void restart(int tries) {
        closeHud();
        startActivity(new Intent(this, RestartActivity.class)
                .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                .putExtra(EXTRA_TRIES, tries)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        Process.killProcess(Process.myPid());
    }

    /**
     * Now and then the window's first frame fails to draw (the graphics driver can't map its
     * buffer); Android then keeps the game's picture hidden for as long as the app runs. Nothing
     * brings that window back, so the app starts again.
     */
    private void checkDrawn() {
        if (drewFrame) return;
        if (!hasWindowFocus()) { ui.postDelayed(drawCheck, FIRST_FRAME_MS); return; }
        int tries = getIntent().getIntExtra(EXTRA_TRIES, 0);
        if (tries >= FIRST_FRAME_TRIES) { Log.w("re1", "the window has not drawn; giving up restarting"); showHud(); return; }
        Log.w("re1", "the window has not drawn: restarting");
        restart(tries + 1);
    }

    private void firstFrame() {
        if (drewFrame) return;
        drewFrame = true;
        ui.removeCallbacks(drawCheck);
        getWindow().removeOnFrameMetricsAvailableListener(frames);
        if (started) showHud();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "re1" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The game's folder, for the native side: set before SDL starts the game's thread.
        try {
            android.system.Os.setenv(GameFiles.ENV_DIR, String.valueOf(GameFiles.dir(this)), true);
        } catch (android.system.ErrnoException e) {
            Log.w("game", "cannot set " + GameFiles.ENV_DIR, e);
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        // Only frames the window really drew are reported.
        getWindow().addOnFrameMetricsAvailableListener(frames, ui);
        hideBars();
        setTouch();
        setPerf();
    }

    /** The touch controls, as TOUCH asks (TouchPad shows and hides itself in AUTO). */
    private void setTouch() {
        boolean want = !TouchPad.MODE_OFF.equals(TouchPad.mode(this));
        if (want && touch == null) {
            touch = new TouchPad(this, touchControls());
            addContentView(touch, new android.view.ViewGroup.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        } else if (!want && touch != null) {
            ((android.view.ViewGroup) touch.getParent()).removeView(touch);
            touch = null;
        }
    }

    /** The frame counter, as PERFORMANCE asks. */
    private void setPerf() {
        boolean want = perfShown(this);
        if (want && perf == null) {
            perf = new PerfOverlay(this);
            addContentView(perf, new android.widget.FrameLayout.LayoutParams(
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                    android.view.Gravity.TOP | android.view.Gravity.END));
        } else if (!want && perf != null) {
            ((android.view.ViewGroup) perf.getParent()).removeView(perf);
            perf = null;
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        started = true;
        // The tracker opens once the game's window has drawn, so the two don't start together.
        if (drewFrame) showHud();
    }

    @Override
    protected void onStop() {
        started = false;
        closeHud();
        super.onStop();
    }

    private void closeHud() {
        if (hud != null) hud.dismiss();
        hud = null;
        if (miniMap != null) {
            MiniMap.release(tracker, miniMap);
            ((android.view.ViewGroup) miniMap.getParent()).removeView(miniMap);
            miniMap = null;
        }
        if (tracker != null) tracker.stop();
    }

    /** The tracker (com.re1thor.hud): on the bottom screen when there is one, and as the
     *  mini-map over the game when MINI MAP asks for it. Both are fed by one Tracker. */
    private void showHud() {
        if (hud != null || miniMap != null) return;
        Display bottom = HudPresentation.findDisplay(this, getDisplay());
        String mm = miniMapMode(this);
        boolean mini = MINIMAP_ON.equals(mm) || (MINIMAP_AUTO.equals(mm) && bottom == null);
        if (bottom == null && !mini) { Log.i("re1", "no second screen and no mini-map: no tracker"); return; }
        if (tracker == null) tracker = new Tracker(GameFiles.dir(this));
        tracker.start();
        if (bottom != null) {
            try {
                hud = new HudPresentation(this, bottom, tracker, trackerStatus(this));
                hud.setOnDismissListener(d -> { if (hud == d) hud = null; });
                hud.show();
                if (!trackerShown(this)) hide(hud);
            } catch (WindowManager.InvalidDisplayException e) {
                Log.w("re1", "tracker could not open on display " + bottom.getDisplayId(), e);
                hud = null;
            }
        }
        if (mini) {
            miniMap = MiniMap.create(this, tracker);
            android.view.ViewGroup content = findViewById(android.R.id.content);
            // over the touch controls (clear of them): a tap on the panel is the map's, the rest goes through
            content.addView(miniMap, new android.view.ViewGroup.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        }
    }

    /** The tracker unseen: a black screen. It still follows the game, as when it is shown. */
    private static void hide(android.app.Presentation p) {
        p.getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(android.graphics.Color.BLACK));
        android.view.ViewGroup content = p.findViewById(android.R.id.content);
        if (content != null) for (int i = 0; i < content.getChildCount(); i++)
            content.getChildAt(i).setVisibility(android.view.View.INVISIBLE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!drewFrame) { ui.removeCallbacks(drawCheck); ui.postDelayed(drawCheck, FIRST_FRAME_MS); }
    }

    @Override
    protected void onPause() {
        ui.removeCallbacks(drawCheck);
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideBars();
    }

    /** Full screen: the status and navigation bars away, back for a swipe from the edge. */
    private void hideBars() {
        getWindow().setDecorFitsSystemWindows(false);
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }
}
