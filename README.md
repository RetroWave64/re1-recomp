# re1-recomp

A static recompilation of the 1996 PC release of Resident Evil (the GOG version) to native ARM64
for Android, aimed at the AYN Thor. It's a sibling of re2-recomp and re3-recomp, and adds
Deadly Silence-style features: quick turn, a quick knife, tactical reload, skippable doors and
cutscenes, and the map and status on the second screen.

**Early work:** the exe lifts to C and compiles for arm64; nothing runs yet. See
[docs/feasibility.md](docs/feasibility.md).

This repository holds no part of the game. You need your own GOG copy; everything made from it
stays on your machine (`gen/`, `out/`, `build/` are git-ignored).

## Lift

```sh
python tools/lift.py "C:/Program Files/GOG Galaxy/Games/Resident Evil"
```

Needs pcrecomp in `~/dev-tools/pcrecomp` and a Python with capstone and pefile.

## License

MIT, see [LICENSE](LICENSE). Resident Evil is a trademark of Capcom; this project is not
affiliated with Capcom.
