package com.re1thor.hud;

/**
 * RE1's weapons and their ammo, by the game's item ids (its own names, re1_hud.c): 0x01 combat
 * knife, 0x02 Beretta, 0x03 shotgun, 0x04/0x05 Colt Python (with dumdum or magnum rounds in it),
 * 0x06 flamethrower, 0x07-0x09 bazooka (explosive, acid, flame rounds in it), 0x0A rocket
 * launcher. A gun's ammo is its id + 9: 0x0B clip, 0x0C shells, 0x0D dumdum rounds, 0x0E magnum
 * rounds, 0x0F fuel, 0x10-0x12 explosive, acid and flame rounds. The same calls as RE2's tracker.
 */
final class Weapons {
    private Weapons() { }

    static boolean isWeapon(int id) {
        return id >= 0x01 && id <= 0x0A;
    }

    static String name(int id) {
        switch (id) {
            case 0x01: return "Combat knife";
            case 0x02: return "Beretta";
            case 0x03: return "Shotgun";
            case 0x04: case 0x05: return "Colt Python";
            case 0x06: return "Flamethrower";
            case 0x07: case 0x08: case 0x09: return "Bazooka";
            case 0x0A: return "Rocket launcher";
            default: return "Weapon";
        }
    }

    /** Ammo item id for a weapon, or -1 when it takes none (knife, rocket launcher). */
    static int ammoFor(int id) {
        return id >= 0x02 && id <= 0x09 ? id + 9 : -1;
    }

    /** The knife has no count. */
    static boolean showsCount(int id) {
        return id != 0x01;
    }

    /** Ammo items: their count always shows. */
    static boolean isAmmo(int id) {
        return id >= 0x0B && id <= 0x12;
    }

    /** Healing items the player can use: first aid spray, green and blue herbs and the mixes
     *  (a red herb only works mixed). */
    static boolean isHealing(int id) {
        return id == 0x41 || id == 0x44 || id == 0x45 || (id >= 0x46 && id <= 0x4B);
    }
}
