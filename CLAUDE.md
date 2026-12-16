# CLAUDE.md — handoff notes

## This fork: Extras (read first)

This is a personal fork for one Xteink X4 Pro. It adds eight game features called "Extras".
Before changing anything, read [docs/extras/PLAN.md](docs/extras/PLAN.md) and
[docs/extras/SAVE-SAFETY.md](docs/extras/SAVE-SAFETY.md). The safety rules there are hard limits:
no changes to existing save or stats formats, reading stats are read-only, all extras code sits
behind `CROSSINK_POKEMON_EXTRAS`, and all extras state lives in `/.crosspoint/pokemon-extras-{a,b}.bin`.
Work happens on `extras`; `main` mirrors upstream.

## Every session (this fork)

- GitHub is the source of truth; Sergio works this repo from two Claude accounts, so progress goes in
  `docs/extras/PROGRESS.md`, not only in a chat. Work on a branch off `extras`, one concern per PR.
- Upstream's handoff notes (freeink-sdk subtree, building and testing, machine setup, where things stand)
  are in [docs/extras/UPSTREAM-HANDOFF.md](docs/extras/UPSTREAM-HANDOFF.md): read them by section, only
  when the task touches them. Mac build notes for this fork: `docs/extras/PROGRESS.md`.
- Edit files with targeted edits; rewrite a whole file only when creating it. Read `CHANGELOG.md` (150 KB)
  by section only.
- Upstream sync: when a merge from `main` changes upstream's `CLAUDE.md`, keep this file and copy
  upstream's new text into `docs/extras/UPSTREAM-HANDOFF.md`.

## Handing off to the other account
Memory and chats do not cross accounts; only GitHub does. Hand off before switching accounts, when a usage limit is close (not after), and at the end of any session that leaves a branch open.
1. Commit and push the branch, half-done work included (`wip: <what>`; never to `extras` or `main`). If there is no PR yet, open a draft one.
2. In `docs/extras/PROGRESS.md` on that branch, write an "In flight" section at the top: Next, Model at effort, and Where (the other account); branch and draft PR; what is done and checked; what is half done; any decision made only in chat. Five lines or fewer.
3. End the reply with the prompt Sergio pastes on the other account:

       Run in: <surface, other account> · Model: <model> at <effort>
       Resume smrios07mdb/xteink-pokemon-game on branch <branch>: read "In flight" in `docs/extras/PROGRESS.md` there and continue from it.

After the push, the handing account leaves the branch alone. A session switches branch only when its prompt names one. Chat without a shell writes the file through the repos connector. When the work is done, delete "In flight", and have Sergio click "Ready for review" on the draft PR on github.com (the repos connector can't).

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
