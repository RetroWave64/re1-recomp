package com.re1thor.game;

import android.app.Activity;
import android.app.Dialog;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.libsdl.app.SDLActivity;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Supplier;

/**
 * The game's pause panel: Back (the device's Back key or gesture), or Select + Start held. RE1 has
 * no start screen of its own, so the panel holds the settings too:
 *
 *   KEEP PLAYING   (chosen first; B or Back does the same)
 *   OPTIONS        the settings, a page of their own (as RE2's and RE3's start screens have them)
 *   QUIT           ends the game (BACK TO THE MENU in a collection, which has a menu to go to)
 *
 * The game is paused while the panel is up. Up and down (or a tap) choose, A takes the choice,
 * left and right change a setting. The settings are kept in SharedPreferences (GameActivity
 * reads them); when the panel closes, GameActivity applies what changed.
 */
final class GameMenu extends Dialog {
    private static final int RED = 0xFFC0141C, GLOW = 0xFFE0101A, DIM = 0xFF7E7A76, PALE = 0xFFD2CEC8;
    private static final Typeface SERIF = Typeface.create(Typeface.SERIF, Typeface.BOLD);

    /** What the panel tells its game. */
    interface Host {
        /** QUIT (or BACK TO THE MENU) was taken. */
        void leave();
        /** The panel closed; the settings may have changed. */
        void settingsClosed();
        /** QUIT, or BACK TO THE MENU in a collection. */
        String leaveLabel();
    }

    private final Activity owner;
    private final Host host;
    private final SharedPreferences prefs;
    private final float dp;
    private final FrameLayout screen;
    /** The keys pressed while the panel is up (only their releases are the panel's). */
    private final java.util.Set<Integer> pressed = new java.util.HashSet<>();

    // the page shown: its choices, what each does, its help line
    private final List<TextView> items = new ArrayList<>();
    private final List<Runnable> takes = new ArrayList<>();
    private final List<Supplier<String>> helps = new ArrayList<>();
    private final java.util.Map<TextView, java.util.function.IntConsumer> sides = new java.util.HashMap<>();
    private TextView help;
    private Runnable back;
    private int sel;
    private long lastMove;

    GameMenu(Activity a, Host host, SharedPreferences prefs) {
        super(a, android.R.style.Theme_Translucent_NoTitleBar_Fullscreen);
        this.owner = a;
        this.host = host;
        this.prefs = prefs;
        this.dp = a.getResources().getDisplayMetrics().density;
        // The whole screen, darkened, with the panel in the middle; a tap beside it keeps playing.
        screen = new FrameLayout(a);
        screen.setBackgroundColor(0x8C000000);
        screen.setOnClickListener(v -> { if (back != null) back.run(); });
        screen.setFocusable(false);
        screen.setDefaultFocusHighlightEnabled(false);
        setContentView(screen);
        if (getWindow() != null) {
            getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            getWindow().setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT);
            // over the bars' places too, as the game is
            getWindow().setDecorFitsSystemWindows(false);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
            getWindow().getAttributes().layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        }
        setOnShowListener(d -> {
            if (getWindow() != null && getWindow().getInsetsController() != null)
                getWindow().getInsetsController().hide(WindowInsets.Type.systemBars());
        });
        showMain(0);
    }

    // ---------------------------------------------------------------- pages

    private LinearLayout page(String titleText, String note) {
        items.clear();
        takes.clear();
        helps.clear();
        sides.clear();
        help = null;
        LinearLayout panel = new LinearLayout(owner);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER_HORIZONTAL);
        panel.setPadding((int) (40 * dp), (int) (22 * dp), (int) (40 * dp), (int) (18 * dp));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(0xEE101114);
        bg.setCornerRadius(10 * dp);
        bg.setStroke(Math.max(1, (int) dp), 0x55FFFFFF);
        panel.setBackground(bg);
        panel.setClickable(true);
        panel.setFocusable(false);
        TextView title = text(22, RED);
        title.setTypeface(SERIF);
        title.setLetterSpacing(0.22f);
        title.setText(titleText);
        panel.addView(title);
        if (note != null) {
            TextView n = text(13, PALE);
            n.setText(note);
            n.setPadding(0, (int) (6 * dp), 0, (int) (12 * dp));
            panel.addView(n);
        } else {
            // the space under the title is its own padding: a spacer view would set the panel's
            // width (one of its own) or fill the screen (one that fills the panel)
            title.setPadding(0, 0, 0, (int) (12 * dp));
        }
        screen.removeAllViews();
        screen.addView(panel, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        return panel;
    }

    /** KEEP PLAYING, OPTIONS, QUIT. */
    private void showMain(int chosen) {
        LinearLayout panel = page("PAUSED", null);
        Runnable keep = this::close;
        panel.addView(choice("KEEP PLAYING", keep, null));
        panel.addView(choice("OPTIONS", this::showOptions, null));
        panel.addView(choice(host.leaveLabel(), this::showLeave, null));
        back = keep;
        select(chosen);
    }

    /** Leaving, asked once more: anything since the last save is lost. */
    private void showLeave() {
        LinearLayout panel = page(host.leaveLabel() + "?", "Anything since your last save is lost.");
        panel.addView(choice(host.leaveLabel(), () -> { dismiss(); host.leave(); }, null));
        panel.addView(choice("KEEP PLAYING", this::close, null));
        back = () -> showMain(2);
        select(1);
    }

    /** The settings, names on the left and values lined up on the right. */
    private void showOptions() {
        LinearLayout panel = page("OPTIONS", null);
        TextView[] rows = {
            setting("PICTURE", GameActivity.PREF_ASPECT, GameActivity.ASPECTS,
                    new String[] { "STRETCH", "4 : 3", "ZOOM" }, new String[] {
                            "The whole picture, stretched to fill the screen.",
                            "The whole picture at its own shape, with bars at the sides.",
                            "Fills the screen at its own shape: the top and bottom are cut off." }),
            setting("SCALING", GameActivity.PREF_SCALE, GameActivity.SCALES,
                    new String[] { "SHARP", "SMOOTH", "CRT" }, new String[] {
                            "Crisp pixels, evenly sized.",
                            "Softened, without visible pixels.",
                            "Crisp, with the lines of an old television." }),
            setting("RESOLUTION", GameActivity.PREF_RESOLUTION, GameActivity.RESOLUTIONS,
                    new String[] { "ORIGINAL", "2×  1280 × 960", "3×  1920 × 1440" }, new String[] {
                            "Models and effects drawn at the game's own 640 × 480.",
                            "Models and effects drawn at twice the size: smoother edges and finer detail. "
                                    + "From the next start.",
                            "Models and effects at three times the size: the smoothest edges. "
                                    + "From the next start." }),
            setting("TRACKER", GameActivity.PREF_TRACKER, GameActivity.TRACKERS,
                    new String[] { "MAP", "STATUS", "OFF" }, new String[] {
                            "The map, your condition and your items on the bottom screen.",
                            "The bottom screen as the status screen: your condition, weapon and items.",
                            "The bottom screen stays black." }),
            setting("MINI MAP", GameActivity.PREF_MINIMAP, GameActivity.MINIMAPS,
                    new String[] { "AUTO", "ON", "OFF" }, new String[] {
                            "The map over the game when the device has no second screen.",
                            "The map in the top-left corner of the game. Tap it to make it bigger.",
                            "No map over the game." }),
            setting("TOUCH", TouchPad.PREF_MODE, TouchPad.MODES,
                    new String[] { "AUTO", "ON", "OFF" }, new String[] {
                            "On-screen controls when no controller is connected.",
                            "On-screen controls always. The gear at the top changes their layout.",
                            "No on-screen controls." }),
            setting("QUICK TURN", GameActivity.PREF_QUICKTURN, GameActivity.QUICKTURNS,
                    new String[] { "ON", "OFF" }, new String[] {
                            "Back and run together turn you round.",
                            "No quick turn: back and run walk you backwards, as in the original game." }),
            setting("CONTROLS", GameActivity.PREF_CONTROLS, GameActivity.CONTROLS,
                    new String[] { "CLASSIC", "MODERN" }, new String[] {
                            "Tank controls, as in the original game: up walks the way you face, left and right turn.",
                            "The left stick moves you the way it points on screen. The d-pad stays classic." }),
            setting("PERFORMANCE", GameActivity.PREF_PERF, GameActivity.PERFS,
                    new String[] { "OFF", "ON" }, new String[] {
                            "No frame counter over the game.",
                            "Frames a second and frame times in the top-right corner. The game runs at 30 (33 ms a frame)." }),
        };
        int w = 0;
        for (TextView t : rows) w = Math.max(w, ((OptionRow) t).need(48 * dp));
        for (TextView t : rows) panel.addView(t, new LinearLayout.LayoutParams(w, -2));
        Runnable done = () -> showMain(1);
        TextView b = choice("BACK", done, () -> "Back to the game's menu.");
        LinearLayout.LayoutParams g = new LinearLayout.LayoutParams(-2, -2);
        g.topMargin = (int) (8 * dp);
        panel.addView(b, g);
        help = text(13, PALE);
        help.setPadding(0, (int) (10 * dp), 0, (int) (2 * dp));
        help.setSingleLine(false);
        help.setMaxWidth(w);
        help.setMinLines(2);
        panel.addView(help);
        TextView keys = text(11, DIM);
        keys.setLetterSpacing(0.15f);
        keys.setText("▲ ▼  MOVE      ◀ ▶  CHANGE      Ⓑ  BACK");
        panel.addView(keys);
        back = done;
        select(0);
    }

    private TextView choice(String label, Runnable take, Supplier<String> helpText) {
        TextView t = text(18, DIM);
        t.setTypeface(SERIF);
        t.setLetterSpacing(0.2f);
        t.setText(label);
        t.setPadding((int) (20 * dp), (int) (4 * dp), (int) (20 * dp), (int) (4 * dp));
        return add(t, take, helpText);
    }

    private TextView add(TextView t, Runnable take, Supplier<String> helpText) {
        int i = items.size();
        t.setOnClickListener(v -> { select(i); take.run(); });
        t.setFocusable(false);
        t.setDefaultFocusHighlightEnabled(false);
        items.add(t);
        takes.add(take);
        helps.add(helpText);
        return t;
    }

    /** A setting: left, right, A or a tap steps through its values (kept in prefs). */
    private TextView setting(String name, String pref, String[] values, String[] shown, String[] helpTexts) {
        java.util.function.IntSupplier at = () -> {
            String v = prefs.getString(pref, values[0]);
            for (int i = 0; i < values.length; i++) if (values[i].equals(v)) return i;
            return 0;
        };
        java.util.function.IntConsumer step = d -> {
            prefs.edit().putString(pref, values[(at.getAsInt() + d + values.length) % values.length]).apply();
            refresh();
        };
        OptionRow t = new OptionRow(owner, name, () -> shown[at.getAsInt()], shown, PALE, 0x48C0141C);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
        t.setTextColor(DIM);
        t.setTypeface(SERIF);
        t.setLetterSpacing(0.12f);
        t.setPadding((int) (18 * dp), (int) (2 * dp), (int) (18 * dp), (int) (2 * dp));
        add(t, () -> step.accept(1), () -> helpTexts[at.getAsInt()]);
        sides.put(t, step);
        return t;
    }

    private TextView text(int sp, int color) {
        TextView t = new TextView(owner);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        t.setSingleLine(true);
        return t;
    }

    private void select(int i) {
        if (i < 0 || i >= items.size()) return;
        sel = i;
        refresh();
    }

    private void refresh() {
        for (int j = 0; j < items.size(); j++) {
            TextView t = items.get(j);
            boolean on = j == sel;
            t.setTextColor(on ? Color.WHITE : DIM);
            t.setShadowLayer(on ? 14 * dp : 4 * dp, 0, 0, on ? GLOW : 0xFF000000);
            if (t instanceof OptionRow) ((OptionRow) t).setChosen(on);
            else t.invalidate();
        }
        if (help != null) help.setText(helps.get(sel) != null ? helps.get(sel).get() : "");
    }

    private void move(int d) {
        int n = items.size();
        if (n > 0) select((sel + d + n) % n);
    }

    private void close() {
        dismiss();
        host.settingsClosed();
    }

    /** Pauses the game (as when the app goes to the background) and shows the panel. */
    @Override
    public void show() {
        SDLActivity.mNextNativeState = SDLActivity.NativeState.PAUSED;
        SDLActivity.handleNativeState();
        super.show();
    }

    /** The game carries on once its window has the focus again (SDLActivity does that). */
    @Override
    public void dismiss() {
        super.dismiss();
        SDLActivity.mNextNativeState = SDLActivity.NativeState.RESUMED;
        SDLActivity.handleNativeState();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        boolean up = e.getAction() == KeyEvent.ACTION_UP;
        int k = e.getKeyCode();
        // A button held as the panel came up (Select + Start bring it up) is let go here: that
        // release is the game's, so it doesn't stay held there, and it doesn't choose anything.
        if (!isDpad(k)) {
            if (!up) { if (e.getRepeatCount() == 0) pressed.add(k); }   // a held key repeats: not a new press
            else if (!pressed.remove(k)) { owner.dispatchKeyEvent(e); return true; }
        }
        switch (k) {
            case KeyEvent.KEYCODE_DPAD_UP:
                if (!up) move(-1);
                return true;
            case KeyEvent.KEYCODE_DPAD_DOWN:
                if (!up) move(1);
                return true;
            case KeyEvent.KEYCODE_DPAD_LEFT:
            case KeyEvent.KEYCODE_DPAD_RIGHT: {
                java.util.function.IntConsumer st = sel < items.size() ? sides.get(items.get(sel)) : null;
                if (!up && st != null) st.accept(k == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1);
                return true;
            }
            case KeyEvent.KEYCODE_BUTTON_A:
            case KeyEvent.KEYCODE_BUTTON_START:
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_DPAD_CENTER:
                if (up && sel < takes.size()) takes.get(sel).run();
                return true;
            case KeyEvent.KEYCODE_BUTTON_B:
            case KeyEvent.KEYCODE_BACK:
            case KeyEvent.KEYCODE_ESCAPE:
                if (up && back != null) back.run();
                return true;
            default:
                return true;                 // nothing else reaches the paused game
        }
    }

    private static boolean isDpad(int k) {
        return k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN
                || k == KeyEvent.KEYCODE_DPAD_LEFT || k == KeyEvent.KEYCODE_DPAD_RIGHT;
    }

    /** A stick or a hat (a controller whose d-pad isn't keys) moves the choice, and changes a
     *  setting sideways. */
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK)
            return super.dispatchGenericMotionEvent(e);
        float y = e.getAxisValue(MotionEvent.AXIS_HAT_Y), x = e.getAxisValue(MotionEvent.AXIS_HAT_X);
        if (Math.abs(y) < 0.5f) y = e.getAxisValue(MotionEvent.AXIS_Y);
        if (Math.abs(x) < 0.5f) x = e.getAxisValue(MotionEvent.AXIS_X);
        long now = android.os.SystemClock.uptimeMillis();
        if (now - lastMove > 220) {
            if (Math.abs(y) >= 0.5f) { lastMove = now; move(y < 0 ? -1 : 1); }
            else if (Math.abs(x) >= 0.5f) {
                java.util.function.IntConsumer st = sel < items.size() ? sides.get(items.get(sel)) : null;
                if (st != null) { lastMove = now; st.accept(x < 0 ? -1 : 1); }
            }
        }
        return true;
    }
}
