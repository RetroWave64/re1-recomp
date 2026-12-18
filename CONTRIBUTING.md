# Contributing

Bug reports, fixes and testing are welcome.

## The one rule: nothing from the game

This project only works because it ships no part of Resident Evil. Never commit, attach to an
issue or pull request, or upload anywhere:

- anything in `gen/`, `out/` or `build/` (the lifted C code, the built libraries, APKs)
- files from the game folder or made from it: the exes, the `USA` data,
  movies, saves, memory or texture dumps

`.gitignore` keeps the build folders out, but check `git status` before you commit. Screenshots
of the game running are fine in issues.

Nothing from Deadly Silence (the DS version) either: no graphics, sounds, data or level layouts.

Keep pull requests to one change and say what you tested on. By sending a pull request you agree
to license your change under the MIT license, like the rest of the project.
