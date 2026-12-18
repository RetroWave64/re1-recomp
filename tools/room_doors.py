"""Every room's doors, from the game's own room files: how the tracker's room names were matched.

RE1 names no room itself, so the names in the app (android/.../hud/RoomNames.java) are the ones
fans use, most of them from evilresource.com's maps (https://www.evilresource.com/resident-evil/maps),
matched to the game's rooms by their doors: each room file's door commands (where they lead and
where they lie) against the site's room links, checked against the rooms' own backgrounds and the
map screen's pictures (Re1Map.java). This prints what that matching starts from, to check a name
or name a room again:

  python tools/room_doors.py "C:/Program Files/GOG Galaxy/Games/Resident Evil"

Room files: USA/StageN/ROOMsrr0.RDT. At 0x48 the header has 19 offsets; [6] and [7] are the
room's scripts (the first run on entering, the second every frame), [8] its events. A door is
command 0x0C, 26 bytes: +2 s16 x, +4 s16 z, +6 u16 width, +8 u16 depth, +15 the room it leads to
(room = b & 0x1F, stage = b >> 5: 0 the same stage, else stage number), +16/+18/+20 where the
player arrives (x, y, z). x runs east and z north. Stages 6 and 7 are the mansion again, later:
the same rooms as 1 and 2, and a few of their own. Files of 4 bytes are rooms the game doesn't use.
"""
import os
import struct
import sys


def doors(d):
    """The door commands in a room file's scripts: (x, z, w, d, stage or 0, room)."""
    offs = struct.unpack_from('<19I', d, 0x48)
    out = []
    for lo, hi in ((offs[6], offs[7]), (offs[7], offs[8])):
        if not 0 < lo < hi <= len(d):
            continue
        for i in range(lo, hi - 25):
            if d[i] != 0x0C:
                continue
            x, z, w, h = struct.unpack_from('<hhHH', d, i + 2)
            if 0 < w < 30000 and 0 < h < 30000:
                out.append((x, z, w, h, d[i + 15] >> 5, d[i + 15] & 0x1F))
    return out


def main(game):
    usa = os.path.join(game, 'USA')
    for s in range(1, 8):
        folder = next((os.path.join(usa, f) for f in os.listdir(usa) if f.upper() == f'STAGE{s}'), None)
        if folder is None:
            continue
        for f in sorted(os.listdir(folder), key=str.upper):
            u = f.upper()
            if not (u.startswith('ROOM') and u.endswith('0.RDT')):
                continue
            d = open(os.path.join(folder, f), 'rb').read()
            if len(d) <= 0x200:
                continue
            room = int(u[5:7], 16)
            links = sorted({(ts or s, tr, x, z) for x, z, w, h, ts, tr in doors(d)})
            print(f'{s}{room:02X}', ' '.join(f'{ts}{tr:02X}@{x},{z}' for ts, tr, x, z in links))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
