package com.re1thor.hud;

import android.graphics.Bitmap;
import android.graphics.Rect;

import java.io.File;
import java.util.List;

/**
 * RE1's floor maps, from the game's own pictures (USA/Item_m2/MAPnn.TIM in the player's game
 * folder, read where they are and never copied). The map screen (0x487430 in ResidentEvil.exe)
 * draws a floor as one picture in which every room has its own six colour-table entries, from
 * 13 + 6 x the room's number: 0 its doors, 1 its stairs and inner lines, 3 its floor; the walls
 * between rooms are entry 7. It shows a room by setting its entries, from the game's bits of
 * rooms seen (0xBE98D0: bit area start + room) and of floor maps found (bit 0x7C + map).
 *
 * The tracker does the same with its own colours: a room seen in the colour of an explored room,
 * the player's room highlighted, one not yet seen but on a map the player has found in grey, the
 * rest left out, and the walls only beside rooms shown.
 */
final class Re1Map {
    /** The floors in the map screen's order (its picture names at 0x4D3050). */
    private static final String[] FILES = {"01", "02", "03", "04", "05", "0A", "0B", "06", "07", "08", "09"};
    /** Each floor's area (0x4D3210): the bits of its rooms start at AREA_START[area]. */
    private static final int[] AREA = {0, 1, 1, 2, 2, 3, 3, 4, 4, 4, 4};
    private static final int[] AREA_START = {0x00, 0x20, 0x3F, 0x52, 0x64};
    /** The floor map item that shows each floor (0x4885C0), -1 for none. */
    private static final int[] MAP_ITEM = {0, 1, -1, 2, 3, 4, 4, -1, 5, 5, -1};
    static final String[] NAMES = {"Mansion 1F", "Mansion 2F", "Mansion B1", "Courtyard", "Caves",
            "Guardhouse 1F", "Guardhouse B1", "Lab B1", "Lab B2", "Lab B3", "Lab B4"};
    /** The area of each stage (the game's stage from 0); 5 and 6 are the mansion again. */
    private static final int[] STAGE_AREA = {0, 1, 2, 3, 4, 0, 1};

    private static final int FIRST = 13, PER_ROOM = 6, ROOMS = 32, WALL = 7;

    static final class Floor {
        final int index, width, height;
        final byte[] px;                       // colour-table index per pixel
        final Rect[] rooms = new Rect[ROOMS];  // each room's box on the picture, null if not on it
        final Rect bounds = new Rect();
        private Bitmap drawn, mask;
        private String drawnKey;
        private int maskRoom = -1;

        Floor(int index, Tim t) {
            this.index = index;
            width = t.width;
            height = t.height;
            px = new byte[width * height];
            for (int y = 0; y < height; y++)
                for (int x = 0; x < width; x++) {
                    int v = t.index(x, y);
                    px[y * width + x] = (byte) v;
                    int r = room(v);
                    if (r < 0) continue;
                    if (rooms[r] == null) rooms[r] = new Rect(x, y, x + 1, y + 1);
                    else rooms[r].union(x, y, x + 1, y + 1);
                }
            boolean any = false;
            for (Rect r : rooms)
                if (r != null) {
                    if (any) bounds.union(r);
                    else { bounds.set(r); any = true; }
                }
        }
    }

    private final Floor[] floors;

    private Re1Map(Floor[] floors) { this.floors = floors; }

    /** The floors from the game folder, or null when its pictures can't be read. */
    static Re1Map load(File gameDir) {
        Floor[] fs = new Floor[FILES.length];
        try {
            for (int i = 0; i < fs.length; i++) {
                File f = GameData.find(gameDir, "USA", "Item_m2", "MAP" + FILES[i] + ".TIM");
                List<Tim> t = f == null ? null : Tim.readAll(f);
                if (t == null || t.isEmpty()) return null;
                fs[i] = new Floor(i, t.get(0));
            }
        } catch (Exception e) {
            return null;
        }
        return new Re1Map(fs);
    }

    private static int room(int v) {
        return v >= FIRST && v < FIRST + PER_ROOM * ROOMS ? (v - FIRST) / PER_ROOM : -1;
    }

    /** The floor the room is drawn on (stage from 0), or null when no floor has it. */
    Floor floorOf(int stage, int room) {
        if (stage < 0 || stage >= STAGE_AREA.length || room < 0 || room >= ROOMS) return null;
        for (Floor f : floors)
            if (AREA[f.index] == STAGE_AREA[stage] && f.rooms[room] != null) return f;
        return null;
    }

    private static boolean seen(GameState s, Floor f, int room) {
        return s.seen(AREA_START[AREA[f.index]] + room);
    }

    private static boolean known(GameState s, Floor f) {
        int m = MAP_ITEM[f.index];
        return m >= 0 && s.seen(0x7C + m);
    }

    /** The floor in the tracker's colours: explored rooms in `explored`, the player's room
     *  (current, or -1) in `here`, rooms on a found map not yet seen in `unseen`, walls in
     *  `wall` beside rooms shown. Remade only when what it shows changes. */
    Bitmap draw(Floor f, GameState s, int current, int explored, int here, int unseen, int wall) {
        boolean known = known(s, f);
        boolean[] shown = new boolean[ROOMS], visited = new boolean[ROOMS];
        StringBuilder key = new StringBuilder().append(current).append(known ? 'k' : '-');
        for (int r = 0; r < ROOMS; r++) {
            if (f.rooms[r] == null) continue;
            visited[r] = seen(s, f, r) || r == current;
            shown[r] = visited[r] || known;
            key.append(visited[r] ? '1' : shown[r] ? '2' : '0');
        }
        String k = key.toString();
        if (f.drawn != null && k.equals(f.drawnKey)) return f.drawn;

        int w = f.width, h = f.height;
        int[] out = new int[w * h];
        for (int i = 0; i < out.length; i++) {
            int v = f.px[i] & 0xFF, r = room(v);
            if (r >= 0) {
                if (!shown[r]) continue;
                int base = r == current ? here : visited[r] ? explored : unseen;
                switch ((v - FIRST) % PER_ROOM) {
                    case 0: out[i] = visited[r] ? 0xFFF0C040 : 0xFF707070; break;   // doors
                    case 1: out[i] = shade(base, 0.55f); break;                       // stairs, lines
                    default: out[i] = base; break;
                }
            } else if (v == WALL) {
                // a wall beside a room shown, the brighter for a room seen
                int best = -1;
                for (int dy = -2; dy <= 2 && best < 1; dy++)
                    for (int dx = -2; dx <= 2 && best < 1; dx++) {
                        int x = i % w + dx, y = i / w + dy;
                        if (x < 0 || y < 0 || x >= w || y >= h) continue;
                        int n = room(f.px[y * w + x] & 0xFF);
                        if (n >= 0 && shown[n]) best = Math.max(best, visited[n] ? 1 : 0);
                    }
                if (best >= 0) out[i] = best == 1 ? wall : shade(wall, 0.5f);
            }
        }
        Bitmap b = Bitmap.createBitmap(out, w, h, Bitmap.Config.ARGB_8888);
        if (f.drawn != null) f.drawn.recycle();
        f.drawn = b;
        f.drawnKey = k;
        return b;
    }

    /** White over the room's floor (not its doors), see-through elsewhere: the highlight. */
    Bitmap mask(Floor f, int room) {
        if (f.mask != null && f.maskRoom == room) return f.mask;
        int[] out = new int[f.width * f.height];
        for (int i = 0; i < out.length; i++) {
            int v = f.px[i] & 0xFF;
            if (room(v) == room && (v - FIRST) % PER_ROOM != 0) out[i] = 0xFFFFFFFF;
        }
        if (f.mask != null) f.mask.recycle();
        f.mask = Bitmap.createBitmap(out, f.width, f.height, Bitmap.Config.ARGB_8888);
        f.maskRoom = room;
        return f.mask;
    }

    private static int shade(int c, float k) {
        int r = (int) (((c >> 16) & 0xFF) * k), g = (int) (((c >> 8) & 0xFF) * k), b = (int) ((c & 0xFF) * k);
        return 0xFF000000 | r << 16 | g << 8 | b;
    }
}
