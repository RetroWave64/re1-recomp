# Resident Evil (1996 PC, GOG) static recompilation for Android: feasibility

Goal: like re2-recomp and re3-recomp, turn the user's own `ResidentEvil.exe` into native ARM64
code in an Android app for the AYN Thor, then add features in the spirit of Deadly Silence (the
2006 DS version): quick 180° turn, a dedicated quick knife on a shoulder button (the knife no
longer takes an inventory slot), tactical reload, skippable doors and cutscenes, updated visuals,
the map and status on the bottom screen, and later a Rebirth-style remix mode of our own.

No game code or data is ever shipped: everything generated from the user's files stays in
`gen/`, `out/` and `build/` (git-ignored) and on their own devices. Nothing from Deadly Silence
(its graphics, sounds, data or level layouts) goes into this repository or an APK.

Checked 2026-12-08 against the GOG release (build 59172465945261369, game id 1580232252).

## The GOG install

| Item | What it is |
|---|---|
| `ResidentEvil.exe` | The game: the 1997 Virgin Interactive PC release, US data |
| `ddraw.dll`, `dinput.dll`, `dxcfg.exe`, `dxcfg.ini`, `goginput.ini` | GOG's wrappers and their settings. Not needed: the game only imports the standard APIs |
| `USA/` | The game data as loose files, no archive (595 MB) |
| `SAVE/` | Saves, `savedat<n>.dat` |

`USA/`: `Stage1`-`Stage7` (rooms, `.RDT`, and background `.pak`s), `Enemy` (`.emd`), `Players`,
`Item_m1`/`Item_m2`, `Objspr`, `Effspr`, `Data` (menus, fonts, title), `Sound` and `Voice`
(`.wav`, 181 MB), `Movie` (27 `.avi`, 241 MB).

## The executable

| Item | ResidentEvil.exe |
|---|---|
| Format | PE32, i386, image base 0x400000, not packed, MSVC 4.2 linker, built 1997-08-22 |
| SizeOfImage | 0x49B2000 |
| `.text` | 0x401000, 0xAE000 (696 KB of code: RE2's Leon has 1.11 MB, RE3 1.06 MB) |
| `.data` | 0x4B1000, 0x8E2000 (9 MB, 0x25400 in the file) |
| `.data2` | 0x9B2000, 0x4000000: 64 MB reserved, nothing in the file |
| Entry | 0x49D6B0 |
| SHA-256 | 205bd6fe…ee4a78 |

The renderer is an early version of Capcom's "MarniSystem" (classes Direct3D, Direct3DObject,
Direct3DSurface, Direct3DTMD, DirectDrawSurface, DirectSound, MarniBits), the same family as
RE2's; the game logic is the PS1 C code.

### The first lift (2026-12-08)

`tools/lift.py` with pcrecomp c15bbe6 and patches 0001-0005 (taken from re2-recomp): **6,018
functions in 75 s** (2,746 from the call scan, 2,453 reached only through data pointers), 7 C
files (76 MB) and a dispatch table. **No untranslated instructions.** All of it compiles for
arm64 with the NDK's clang at -O2 in about 77 s. Not linked or run yet.

## What it calls into

| Area | API | Plan |
|---|---|---|
| Graphics | DirectDraw (`DirectDrawCreate`, IDirectDraw2, IDirectDrawSurface2) + Direct3D **1** (DirectX 3): IDirect3D, IDirect3DTexture, **IDirect3DExecuteBuffer**, IDirect3DViewport | win32hle has DirectX 6 (IDirect3D3), and re2-recomp's patch 0006 adds DirectX 5. **DirectX 3 is new**: draws go through execute buffers (D3DOP_* opcode lists of vertices, states and triangles), which need an interpreter on the same software rasteriser. The main new work for a first picture |
| Movies | **MCI** (`mciSendCommandA`, `mciGetDeviceIDA`, device type `avivideo`) | the AVIs are **Cinepak** with PCM sound: a small, simple decoder of our own, answering the MCI open/play/close commands. Much less work than RE2's Indeo 5 |
| Sound | DirectSound (`DirectSoundCreate`), `.wav` files through `mmio*`; WINMM `waveOut*` for volume | win32hle's DirectSound and mmio |
| Input | `GetAsyncKeyState` and WINMM joystick (`joyGetPosEx`), no DirectInput | the Thor's pad as key presses, as in re2/re3 |
| Settings | Registry (`Display Driver`, `Display Mode`, `Play Number`) and `GetPrivateProfileStringA` | seed it in the game folder, as re2-recomp does |
| Windows basics | 85 KERNEL32, 44 USER32, 2 GDI32 functions | win32hle; not yet covered: `OpenFileMappingA`, `DebugBreak`, `SystemParametersInfoA`, `acmMetrics` (small stubs) |

## Differences from RE2 and RE3

- DirectX 3 execute buffers instead of DirectX 5/6 draw calls.
- Movies through MCI and Cinepak instead of DirectShow (MPEG-1 in RE3, Indeo 5 in RE2).
- No DirectInput: keys and the WINMM joystick only.
- Loose files like RE2 (no `Rofs*.dat`), one exe for both characters (Chris and Jill).
- A smaller program: finding the code for the new features should be quicker.

## First boot on the Thor (2026-12-08)

The title screen ("PRESS ANY BUTTON") shows on the Thor. What it took:

- Registry values the game checks before it starts (`X Size`, `Y Size`, `Bit Depth`,
  `FullScreen?`; `Joy Def` and `Side Def` exactly 128 bytes), or it asks to run Setup again.
- `patches/pcrecomp-0007-direct3d1.patch`: IDirect3D, IDirect3DDevice, execute buffers,
  materials and version 1 textures on win32hle's rasteriser.
- `patches/pcrecomp-0008-texture-video-memory.patch`: a texture says it is in video memory.
  The renderer drops textures and tries again while its test texture is "not on VRAM", then
  gives up the 3D device ("Failed to initialize the Graphic Hardware Device.(3)").
- `patches/pcrecomp-0009-push-jmp-call.patch`: `push x; jmp y` into a `__finally` block is a
  call. The C runtime's vector constructor does it, and lifted as a jump its `ret` left the
  function early with the caller's frame broken.
- `runtime/host/re1_task.c`: the game runs its logic as cooperative tasks that swap guest stacks
  (0x47575C start, 0x47579C resume, 0x47577C yield, 0x4757A8 exit). Each task now runs on a
  host stack of its own and the four routines swap host stacks too. `tools/lift.py` renames the
  lifted versions so the host's get every call.
- `patches/pcrecomp-0010-direct3d1-colorkey.patch`: under DirectX 3 a colour-keyed texture is
  always transparent where it matches (DX5 made that render state 41). Without it, the room masks
  and the shadows drew as black blocks.
- With pad input (2026-12-09): title -> New Game -> character select (Chris) -> the intro's
  subtitles (the movie is stubbed) -> the main hall, in 3D with the cast, masks and shadows right.
- Movies (2026-12-09): `runtime/host/re1_movie.c` answers the game's MCI calls (open
  "avivideo", open a file with a parent window, ask for its window, play with notify, close).
  A thread plays the AVI on the host clock: Cinepak decoded by its own decoder, shown over the
  game's screen through `hle_dd_frame_hook`, and the PCM sound (8-bit or 16-bit) fed to the
  mixer. At the end it posts MM_MCINOTIFY, which the game waits for. The Capcom logo, the title
  movie and the intro (PU.avi, 2,259 frames) play on the Thor. Built on a desktop with
  `-DRE1_CVID_TEST`, the file is a decoder test that writes one frame as a PPM.
- Quick turn (2026-12-11): `runtime/host/re1_features.c` takes the player's update (0x494D90,
  renamed `sub_00494D90_lifted` by tools/lift.py) and runs first each game frame. Holding back
  (game key 0x04 in 0xBE9840) and pressing run (0x200, new in 0xBE9842; the walk tests it at 0x495B07. 0x40 is A, which the first build used by mistake) while the player is under
  control (0xBE6368 = 1, 0xBE6369 = 0, move 0xBE636A <= 8, not aiming 0x100) turns the facing
  (0xBE6358, 4096 a turn) by 0x100 a frame for 8 frames, standing still; back is then ignored
  until let go. The player block 0xBE62E4 is the same for Chris and Jill. Addresses were read
  from the exe and checked live on the Thor (Jill standing: facing 0x071F, routines 01 00 00).
  RE1_QUICKTURN=0 turns it off. Built; not yet tried on the Thor.
- Tactical reload (2026-12-11), also in re1_features.c: aiming a gun (0xBE6369 = 3) and
  pressing run tops the gun up from its ammunition in the inventory. Inventory 0xBE9944, 2 bytes
  a slot (item, count), 8 slots for Jill (0xBE62E5 & 3 = 1) and 6 for Chris; equipped slot
  0xBE9849 counted from 1 (the fire code takes rounds from that slot's count, 0x45815D); the
  item table 0x4BD81C (4 bytes an item, byte 0 the most it holds); guns 2-9 take item gun + 9.
  An emptied ammunition slot is cleared and the game's own 0x451510 packs the inventory and
  keeps the equipped slot. Instant, with no animation or sound yet. RE1_RELOAD=0 turns it off.
  The game already lets doors be skipped, so that item is dropped from the list.
  `tools/peek_thor.sh VA COUNT` reads the running game's memory on the Thor.
- Quick knife (2026-12-11), re1_features.c: LB (no longer a second map button; re1_pad.c
  reports it as re1_quick_knife_held) takes the knife out and slashes once, whatever is
  equipped and whether or not the knife is carried, so it can stay in the item box; A slashes
  again while LB is held; letting go puts it away and gives the weapon back. The weapon in hand
  is 0xBE62E6; equipping loads its sounds with 0x47ED30(w, 0xCF22AC) and its model
  (players/wCW.emw) with 0x462620(w, 0x0E, 0xC0B9C0, 0xC133C0), which the host calls the same
  way. The knife's states (routine 1 = 4; routine 2 0x12 raise, 0x13 ready, 0x14 slash, 0x15
  lower) never read the inventory. RE1_QUICKKNIFE=0 turns it off. Tried on the Thor: with the
  Beretta equipped, LB brings the knife out and slashes; letting go gives the Beretta back with
  its rounds.
  A swap in the middle of play needs three more things than the status screen's equip (which
  happens behind the menu): 0x48B700(0, [0xBE6374], [0xBE6378], 0x400) to start the player's
  animation again from the new model (it works on the object at 0xBEBCD4, so that is pointed at
  the player for the call), or the body breaks up; and two frame waits taken out, or the player
  vanishes for a frame at each swap: 0x4202A0 hands the texture work to the scheduler and waits
  a frame while 0x4BA0B8 is set (cleared for the swap), and the model file is read a step a frame
  while 0x4B399C is set, which 0x411E00 sets (replaced: it leaves it clear during the swap).
  Checked with a screen recording, frame by frame, empty-handed and with the Beretta. At the
  end of the swap the player's state is reset as the status screen's exit does (0x463B96):
  0xBE6370, 0xBE63A2, 0xBE63A3 and 0xBE636E cleared, the animation index 0xBE63A1 = 0 and
  routine 0 = 1; without it the knife's animation flickered on as the Beretta came back.
- Tracker on the bottom screen (2026-12-11): RE2's tracker (re2-recomp, com.re2thor.hud) brought
  over as it is, so the games' trackers look alike: android/.../com/re1thor/hud, fed by
  runtime/host/re1_hud.c, which sends RE2's snapshot shape (stage from 0, room, x/z 0xBE6350/54,
  facing 0xBE6358, hp, hpmax, pflags bit 0 = Jill, equip [slot from 0, item], slots). What is
  RE1's own: Weapons (its item ids), the item pictures, the faces (USA/Data/Statface.tim: four of
  32 x 32, Chris top left, Jill top right) and the condition bands, read off the game's status
  screen with Chris's health set by hand: above 3/4 green Fine, above 1/2 yellow Fine, above 1/4
  orange Caution, else Danger (Jill's assumed the same fractions of 96; not checked).
- Tracker map, room names, face and heartbeat (2026-12-17), checked on the Thor with a save in the
  Main Hall. The map is the game's own: USA/Item_m2/MAP01-0B.TIM, one picture a floor, in which
  each room has six colour-table entries from 13 + 6 x its room number (0 doors, 1 stairs and
  lines, 3 floor; 7 the walls). The map screen (0x487430) names the floors at 0x4D3050 (01 02 03
  04 05 0A 0B 06 07 08 09), their areas at 0x4D3210, each area's first bit at 0x4D31E0 (0x00 0x20
  0x3F 0x52 0x64) in the bits at 0xBE98D0 (rooms seen; bit n is 0x80000000 >> (n & 31) of dword
  n >> 5), and the map item of each floor at 0x4885C0 (bit 0x7C + map). Stages 1-7 are areas 0 1 2
  3 4 0 1 (4 the guardhouse, 5 the lab). Re1Map.java recolours the picture; re1_hud.c sends the
  16 bytes as "visited". RE1's map screen has no player arrow, so the tracker has none either.
  Room names: RoomNames.java, matched to evilresource.com's map pages by doors
  (tools/room_doors.py), door directions and the rooms' backgrounds. The face beside the condition
  is Statface.tim's 30 x 30 (each face has a 2-pixel white frame). The heartbeat is our own
  (Heartbeat.java): RE1's status screen draws its line another way, without RE2's tables. Not
  there yet: using, combining and sorting from the tracker (the natives return -1), items left in
  a room, and poison.
  Before that, my own status page, whose data it still uses: the health (0xBE636C; 140 Chris, 96
  Jill), the weapon in hand with its rounds, the inventory with the game's own pictures and
  names, and the room (stage 0xBE9820 + 1, room 0xBE9821, as in ROOM<s><rr><p>.RDT). Item pictures: 72
  of 40 x 30, 8 bits, back to back in USA/Data/ITEM_ALL.PIX, coloured by STAITEM.TIM's palette;
  an item's picture is byte 1 of its entry in 0x4BD81C. Names are in another order: item i's
  name is at MEM32(0x4BF0A0 + 4 * (i - 1)) (as 0x455140 finds it; 0x4D items), into the list
  at 0x4BECC8: letters as ASCII - 36, 0x00 space, 0x79 dot, 0x3B dash, 0x07 end. Seen on the
  Thor with the game's own status screen to compare; before a game is loaded it shows a title.
- Tried on the Thor (2026-12-11) with Chris's save: tactical reload took a Beretta at 5 to 15
  from 15 clips, and with too few clips (3 + 5) to 8, the empty clip slot removed, the item
  count (0xBE9827) back down and the Beretta still equipped. For tests, tools/poke_thor.sh
  writes items into the inventory; raise 0xBE9827 too, or the game ignores the new slot.

Debug aids: a crash prints the guest address, function and stack to `re1.log`.
`RECOMP_TRACE=1 tools/run_thor.sh ...` builds with the function-entry hook
(`runtime/compat/re1_trace.c`): `RE1_TRACEARGS="--poison ADDR"`, `--argtrace VA` and `--history VA`.
`RE1_TASKTRACE=1` logs task switches.

## Next steps

1. Play on from the hall: doors, the first rooms, the status screen, saving.
2. Listen to the movies' sound on the device (not checked by ear yet).
3. Then the Deadly Silence-style features, smallest first: quick turn, tactical reload, quick knife and
   the bottom-screen tracker (done, RE2's design, with its map, room names and heartbeat), then its item actions; updated visuals; the remix mode
   last.

## Build layout

- `tools/pcrecomp.sh` makes this project's own copy of pcrecomp in `build/pcrecomp`: the
  checkout's committed source with `patches/` applied. The shared checkout in `dev-tools` is
  never changed.
- `tools/lift.py` lifts `ResidentEvil.exe` into `gen/re1` (run it with a Python that has capstone
  and pefile; re2-recomp's `.venv` works).
