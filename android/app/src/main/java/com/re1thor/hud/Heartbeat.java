package com.re1thor.hud;

/**
 * The tracker's heartbeat for RE1, made here: RE2's and RE3's trackers draw the game's own
 * tables, but RE1's status screen draws its line another way, so this makes tables of the same
 * shape (HudView's monitor, 74 columns by 36 rows) with a beat of our own for each condition:
 * steady when fine, quicker and taller as the health drops, a wandering line when poisoned.
 *
 * Layout, as NativeState.heartbeat gives RE2's: 6 conditions x {r, g, b, fade r, fade g, fade b},
 * then 6 waveforms x 74 columns x {top row, height}.
 */
final class Heartbeat {
    private Heartbeat() { }

    private static final int COLUMNS = 74, ROWS = 36, BASE = 20;

    /** Colour and fade a column, per condition (GameState.FINE .. POISON, then a spare). The fade
     *  times 31 stays below the colour, so the trail darkens without wrapping. */
    private static final int[][] COLOURS = {
            {0x30, 0xE0, 0x40, 1, 6, 1},     // fine: green
            {0xE0, 0xD0, 0x30, 6, 6, 1},     // fine, yellow band
            {0xF0, 0x90, 0x20, 7, 4, 1},     // caution: orange
            {0xF0, 0x30, 0x30, 7, 1, 1},     // danger: red
            {0xB0, 0x70, 0xF0, 5, 3, 7},     // poison: purple
            {0x30, 0xE0, 0x40, 1, 6, 1},
    };

    /** One beat, as rows above (negative) or below the line, column by column. */
    private static final int[] BEAT = {0, -1, -2, -1, 0, 0, 2, -13, 6, 1, 0, 0, -2, -3, -3, -2, 0};

    /** Where the beats start (column) and how tall they are, per condition. */
    private static final int[][] STARTS = {{14, 50}, {10, 36, 62}, {6, 27, 46, 63}, {3, 18, 33, 47, 60}, {22, 56}, {14, 50}};
    private static final float[] SCALE = {1f, 1.15f, 1.3f, 1.45f, 0.8f, 1f};

    static byte[] make() {
        byte[] out = new byte[36 + 6 * COLUMNS * 2];
        for (int s = 0; s < 6; s++)
            for (int k = 0; k < 6; k++) out[s * 6 + k] = (byte) COLOURS[s][k];
        for (int s = 0; s < 6; s++) {
            float[] y = new float[COLUMNS];
            for (int i = 0; i < COLUMNS; i++)
                y[i] = s == 4 ? (float) (2.5 * Math.sin(i * 0.21) + 1.2 * Math.sin(i * 0.53)) : 0;
            for (int start : STARTS[s])
                for (int k = 0; k < BEAT.length && start + k < COLUMNS; k++)
                    y[start + k] += BEAT[k] * SCALE[s];
            int o = 36 + s * COLUMNS * 2, prev = row(y[0]);
            for (int i = 0; i < COLUMNS; i++) {
                int cur = row(y[i]);
                int top = Math.min(prev, cur), len = Math.abs(cur - prev);   // joins it to the last column
                out[o + i * 2] = (byte) top;
                out[o + i * 2 + 1] = (byte) len;
                prev = cur;
            }
        }
        return out;
    }

    private static int row(float v) {
        return Math.max(1, Math.min(ROWS - 2, Math.round(BASE + v)));
    }
}
