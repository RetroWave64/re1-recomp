package com.re1thor.hud;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;

/** The game's own files in the game folder. */
final class GameData {
    private GameData() { }

    /** A file under the game folder, whatever the case of its names (the game asks for them in
     *  lower case, the GOG copy has them in mixed case); null if it isn't there. */
    static File find(File dir, String... parts) {
        File f = dir;
        for (String p : parts) {
            File exact = new File(f, p);
            if (exact.exists()) { f = exact; continue; }
            String[] names = f.list();
            File hit = null;
            if (names != null) for (String n : names) if (n.equalsIgnoreCase(p)) { hit = new File(f, n); break; }
            if (hit == null) return null;
            f = hit;
        }
        return f;
    }

    static byte[] read(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            return Io.readAll(in);
        }
    }
}
