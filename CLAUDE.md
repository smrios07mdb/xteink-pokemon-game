# CLAUDE.md — handoff notes

## This fork: Extras (read first)

This is a personal fork for one Xteink X4 Pro. It adds 13 game features called "Extras".
Before changing anything, read [docs/extras/PLAN.md](docs/extras/PLAN.md) and
[docs/extras/SAVE-SAFETY.md](docs/extras/SAVE-SAFETY.md). The safety rules there are hard limits:
no changes to existing save or stats formats, reading stats are read-only, all extras code sits
behind `CROSSINK_POKEMON_EXTRAS`, and all extras state lives in `/.crosspoint/pokemon-extras-{a,b}.bin`.
Work happens on `extras`; `main` mirrors upstream.

## Rules

- **Never merge.** Sergio merges.
- **Pull requests go to `extras` only**, from a branch off `extras`, one concern each. Never commit to
  `extras` or `main`.
- **Never flash the device.** Sergio flashes, with [docs/extras/FLASH-LIST.md](docs/extras/FLASH-LIST.md).
- **A pull request that changes a screen** runs `scripts/extras/screens.py --update`, commits the new
  pictures in `test/extras_screens/golden/`, and shows before and after in its description. A picture
  that changed without being meant to is a bug. A new extras screen gets a picture there too.
- **Shared notes:** a feature pull request does not edit `docs/extras/PROGRESS.md`. Its row goes in the
  pull request description under "Notes for the tidy pass", and a tidy pass folds rows in.
- The repo is public: put nothing private in files, commits or pull requests.

## Commands

From the repo root. These run on the Mac or Linux:

```sh
python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/         # i18n headers, first
cmake -S test -B build/extras-tests -DCMAKE_BUILD_TYPE=Release      # configure host tests
cmake --build build/extras-tests -j 8 --target PokemonServiceTest   # build one test
scripts/extras/check.sh    # the three steps, then build and run every Pokémon test, as CI does
```

The full suite (`cmake --build build/extras-tests -j 8 -- -k`, then `ctest --test-dir build/extras-tests`)
has 3 known Mac failures: `LanguageCacheTest` and `AssetDownloadTest` do not compile,
`I18nTranslationTest` finds missing Vietnamese strings.

These need the Mac (or GitHub CI): cloud workspaces cannot reach the PlatformIO registry.

```sh
PLATFORMIO_BUILD_FLAGS=-Wno-c++11-narrowing pio run -e pokemon-x4-pro-simulator   # flag: Mac only
python3 scripts/run_simulator_smoke_test.py --no-build --env pokemon-x4-pro-simulator            # reader
python3 scripts/run_simulator_smoke_test.py --no-build --env pokemon-x4-pro-simulator --pokemon  # game
python3 scripts/extras/screens.py --check    # every extras screen against its picture (builds first)
python3 scripts/extras/screens.py --update   # rewrite the pictures after a meant change
pio run -e pokemon-x4-pro     # firmware: .pio/build/pokemon-x4-pro/firmware-x4-pro.bin
```

- `screens.py` makes its own throwaway saves with a fixed clock. Never point it at a real save. A mismatch
  leaves `build/extras-screens/<screen>.diff.png`: before, after, changes in red. `--no-build` skips the build.
- `screens.py` and `--pokemon` need art in `fs_/pokemon`: unzip the pack pinned in `.github/workflows/extras-checks.yml`
  into `fs_/`, once.
- A firmware build deletes the simulator build: rebuild it before a smoke test.
- Setup and fixes: [docs/extras/BUILD-NOTES.md](docs/extras/BUILD-NOTES.md).

## Working notes

- [docs/extras/UPSTREAM-HANDOFF.md](docs/extras/UPSTREAM-HANDOFF.md) has upstream's notes (freeink-sdk
  subtree, machine setup): read by section, only when the task needs it. Its conventions are upstream's;
  the rules above win.
- Edit files with targeted edits. Read `CHANGELOG.md` (150 KB) by section only.
- Upstream sync: when a merge from `main` changes upstream's `CLAUDE.md`, keep this file and copy
  upstream's new text into `docs/extras/UPSTREAM-HANDOFF.md`.

## Constraints that still bite

- **Lua app memory**: the X3 simulator caps a Lua app at 75 KB (76800 B); kept as the limit until someone
  measures a real X3/X4. Peaks are logged to `/.crosspoint/apps-memory.txt` when an app exits cleanly.
  What made the big games fit: one screen module in memory at a time (load on demand, drop and
  `collectgarbage` before loading the next), AI/generators loaded per use, data as strings rather than
  tables (Cult Ledger's cards, Sea Battle's grids), integers for moves, no closures in hot loops, capped
  recursion. Tide & Paper even splits its table screen into a drawing half and an input half loaded in
  turn. Apps are compiled to a bytecode cache at launch, so mid-run `dofile` is cheap.
- Lua on the device is `LUA_32BITS`: integers wrap at 2^31 (take typed numbers as floats), floats have ~7
  digits, hand-rolled LCGs overflow (use `math.random`).
- `PokemonState` may only be appended to after byte 115; `PokemonRecord` stays 48 bytes (battle data lives
  in the side files); move/item names are plain C strings, not i18n.
- After editing `lib/I18n/translations/*.yaml`, an incremental build may not regenerate i18n: rebuild
  clean before trusting it.

## Where to read first

- Game mechanics: [docs/development/pokemon-mechanics.md](docs/development/pokemon-mechanics.md).
- Lua apps and their API: [apps/README.md](apps/README.md), [docs/applications.md](docs/applications.md).
- Release steps: [docs/release-checklist.md](docs/release-checklist.md).
