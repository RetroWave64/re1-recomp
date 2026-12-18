package com.re1thor.hud;

/**
 * Every room's name, by its id as the tracker shows it (stage and room, "106"). RE1 names no
 * room itself, so these are the names fans use, most of them from evilresource.com's maps
 * (https://www.evilresource.com/resident-evil/maps), matched to the game's rooms by their doors
 * (each room file's door commands against the site's room links), where each door lies, and
 * the rooms' own backgrounds. Stages 6 and 7 are the mansion again, later: the same rooms as
 * stages 1 and 2, under the same names, and a few of their own. The five rooms the site doesn't
 * list are named for what they are: the Fountain Stairway (310), the Guardhouse Corridor (405),
 * the Heliport Lift (50D), the Lab Elevator (515) and the Lab Stairway (503). A names.json in the
 * tracker folder still overrides them (GameMap).
 */
final class RoomNames {
    private RoomNames() { }

    private static final java.util.Map<String, String> NAMES = new java.util.HashMap<>();

    static {
        NAMES.put("100", "Mansion Save Room");
        NAMES.put("101", "West Stairway 1F");
        NAMES.put("102", "Vacant Room");
        NAMES.put("103", "Central Corridor");
        NAMES.put("104", "Tea Room");
        NAMES.put("105", "Dining Room");
        NAMES.put("106", "Main Hall");
        NAMES.put("107", "Art Room");
        NAMES.put("108", "'L' Passage");
        NAMES.put("109", "Winding Passage");
        NAMES.put("10A", "Back Passage");
        NAMES.put("10B", "East Stairway 1F");
        NAMES.put("10C", "Greenhouse");
        NAMES.put("10D", "Tiger Statue Room");
        NAMES.put("10E", "Keeper's Bedroom");
        NAMES.put("10F", "Bar");
        NAMES.put("111", "Dressing Room");
        NAMES.put("112", "Wardrobe");
        NAMES.put("113", "Bathroom");
        NAMES.put("114", "Outside Boiler");
        NAMES.put("115", "Trap Room");
        NAMES.put("116", "Living Room");
        NAMES.put("117", "Large Gallery");
        NAMES.put("118", "Mansion Storeroom");
        NAMES.put("11A", "Roofed Passage");
        NAMES.put("11B", "Store Room");
        NAMES.put("11C", "Wardrobe Closet");
        NAMES.put("201", "West Stairway 2F");
        NAMES.put("202", "Dining Room 2F");
        NAMES.put("203", "Main Hall 2F");
        NAMES.put("204", "'C' Passage");
        NAMES.put("205", "Armor Room");
        NAMES.put("206", "Small Library");
        NAMES.put("207", "East Stairway 2F");
        NAMES.put("208", "Deer Room");
        NAMES.put("209", "Bedroom");
        NAMES.put("20A", "Study");
        NAMES.put("20B", "Lesson Room Entry");
        NAMES.put("20D", "Pillar Passage");
        NAMES.put("20E", "Attic Entry");
        NAMES.put("20F", "Small Dining Room");
        NAMES.put("210", "Attic");
        NAMES.put("211", "Terrace Entry");
        NAMES.put("212", "Terrace");
        NAMES.put("300", "Courtyard Garden");
        NAMES.put("301", "Water Gate");
        NAMES.put("302", "Falls");
        NAMES.put("303", "Heliport");
        NAMES.put("304", "Guardhouse Gate");
        NAMES.put("305", "Fountain");
        NAMES.put("306", "Item Chamber");
        NAMES.put("307", "Underground Entry");
        NAMES.put("308", "Branched Passage");
        NAMES.put("309", "Generator Room");
        NAMES.put("30A", "Enrico Room");
        NAMES.put("30B", "Boulder Passage 1");
        NAMES.put("30C", "Black Tiger Room");
        NAMES.put("30D", "Straight Passage");
        NAMES.put("30E", "Underground Save Room");
        NAMES.put("30F", "Boulder Passage 2");
        NAMES.put("310", "Fountain Stairway");
        NAMES.put("400", "Guardhouse Entry");
        NAMES.put("401", "Room 001");
        NAMES.put("402", "Room 001 Bathroom");
        NAMES.put("403", "Guardhouse Save Room");
        NAMES.put("404", "Rec Room");
        NAMES.put("405", "Guardhouse Corridor");
        NAMES.put("406", "Room 002");
        NAMES.put("407", "Room 002 Bathroom");
        NAMES.put("408", "Beehive Passage");
        NAMES.put("409", "Drug Storeroom");
        NAMES.put("40A", "Room 003");
        NAMES.put("40B", "Room 003 Bathroom");
        NAMES.put("40C", "Plant 42 Room");
        NAMES.put("40D", "Water Tank Entry");
        NAMES.put("40E", "Water Tank");
        NAMES.put("40F", "Meeting Room");
        NAMES.put("410", "Arms Storage");
        NAMES.put("411", "Control Room");
        NAMES.put("500", "Laboratory Entry");
        NAMES.put("501", "Emergency Tunnel");
        NAMES.put("502", "Ladder Room");
        NAMES.put("503", "Lab Stairway");
        NAMES.put("504", "Visual Data Room");
        NAMES.put("505", "'O' Room");
        NAMES.put("506", "Small Lab");
        NAMES.put("507", "Morgue");
        NAMES.put("508", "Private Corridor");
        NAMES.put("509", "Private Room");
        NAMES.put("50A", "X-Ray Room");
        NAMES.put("50B", "Cell Entry");
        NAMES.put("50C", "Elevator Entry");
        NAMES.put("50D", "Heliport Lift");
        NAMES.put("50E", "Lab Save Room");
        NAMES.put("50F", "Power Maze 1");
        NAMES.put("510", "Power Maze 2");
        NAMES.put("511", "Power Room");
        NAMES.put("512", "Cell");
        NAMES.put("513", "Main Lab");
        NAMES.put("514", "Main Lab Entry");
        NAMES.put("515", "Lab Elevator");
        NAMES.put("600", "Mansion Save Room");
        NAMES.put("601", "West Stairway 1F");
        NAMES.put("602", "Vacant Room");
        NAMES.put("603", "Central Corridor");
        NAMES.put("604", "Tea Room");
        NAMES.put("605", "Dining Room");
        NAMES.put("606", "Main Hall");
        NAMES.put("607", "Art Room");
        NAMES.put("608", "'L' Passage");
        NAMES.put("609", "Winding Passage");
        NAMES.put("60A", "Back Passage");
        NAMES.put("60B", "East Stairway 1F");
        NAMES.put("60C", "Greenhouse");
        NAMES.put("60D", "Tiger Statue Room");
        NAMES.put("60E", "Keeper's Bedroom");
        NAMES.put("60F", "Bar");
        NAMES.put("610", "Elevator Stairway");
        NAMES.put("611", "Dressing Room");
        NAMES.put("612", "Wardrobe");
        NAMES.put("613", "Bathroom");
        NAMES.put("614", "Outside Boiler");
        NAMES.put("615", "Trap Room");
        NAMES.put("616", "Living Room");
        NAMES.put("617", "Large Gallery");
        NAMES.put("618", "Mansion Storeroom");
        NAMES.put("619", "Courtyard Study");
        NAMES.put("61A", "Roofed Passage");
        NAMES.put("61B", "Store Room");
        NAMES.put("61C", "Wardrobe Closet");
        NAMES.put("700", "Kitchen");
        NAMES.put("701", "West Stairway 2F");
        NAMES.put("702", "Dining Room 2F");
        NAMES.put("703", "Main Hall 2F");
        NAMES.put("704", "'C' Passage");
        NAMES.put("705", "Armor Room");
        NAMES.put("706", "Small Library");
        NAMES.put("707", "East Stairway 2F");
        NAMES.put("708", "Deer Room");
        NAMES.put("709", "Bedroom");
        NAMES.put("70A", "Study");
        NAMES.put("70B", "Lesson Room Entry");
        NAMES.put("70C", "Lesson Room");
        NAMES.put("70D", "Pillar Passage");
        NAMES.put("70E", "Attic Entry");
        NAMES.put("70F", "Small Dining Room");
        NAMES.put("710", "Attic");
        NAMES.put("711", "Terrace Entry");
        NAMES.put("712", "Terrace");
        NAMES.put("713", "Elevator 2F");
        NAMES.put("714", "Rough Passage");
        NAMES.put("715", "Trophy Room");
        NAMES.put("716", "Large Library");
        NAMES.put("717", "Private Library");
        NAMES.put("718", "Heliport Lookout");
        NAMES.put("719", "Closet");
        NAMES.put("71A", "Isolated Passage");
        NAMES.put("71B", "Underground Passage 1");
        NAMES.put("71C", "Underground Passage 2");
    }

    /** The room's name, or null for a room without one. */
    static String get(String id) {
        return id == null ? null : NAMES.get(id.toUpperCase(java.util.Locale.ROOT));
    }
}
