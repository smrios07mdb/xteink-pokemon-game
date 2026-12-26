# Open from books, waiting words

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-in-books/open-from-books`)

## Firmware size

`firmware.bin` 6,034,528 / 92.1% (`pio run -e pokemon-x4-pro` on the Mac; 519,072 bytes free; RAM 37.4%, unchanged; +2,112 over extras v2's `firmware.bin` 6,032,416)

## Native tests

All 44 Pokémon host tests pass (Apple clang), `PokemonExtrasWaitingTest` included; `PokemonDrawerButtonTest` and `ReaderDrawerModelTest` pass. `run_simulator_smoke_test.py --env pokemon-x4-pro-simulator` passes, default reader route and `--pokemon` (both with Open from books switched off by the test, which addresses menu rows by position)

## Compat test

Pass on the fixture

## Simulator screenshots

Reader menus, same page before and after, Home band and Cover Grid tile, from a throwaway save (`qa-artifacts/open-from-books/`, ignored by git)

## On device since

Not recorded.

## Notes and gate

Spec: `features/11-open-from-books.md`. The new switch is a spare bit, so the extras file stays version 2. Flag-off simulator: 0 extras symbols
