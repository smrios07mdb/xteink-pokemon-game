# Rival (Blue)

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-10/rival-blue`)

## Firmware size

`firmware.bin` 6,037,056 / 92.1% (`pio run -e pokemon-x4-pro` on the Mac; 516,544 bytes free; RAM 37.4%, unchanged; +2,528 over Open from books' `firmware.bin` 6,034,528)

## Native tests

All 48 Pokémon host tests pass (Apple clang), `PokemonExtrasRivalTest` included. Simulator smoke test passes, default reader route and `--pokemon`

## Compat test

Pass on the fixture and on backup `x4pro-20261218-121442-pre-evolve`: five rival wins, one item each, a second win at a point pays nothing, badges and Hall of Fame unchanged

## Simulator screenshots

Home, menu, battle, win and loss messages, last battle, Rival off, from a throwaway save (`qa-artifacts/rival/`, ignored by git)

## On device since

Not recorded.

## Notes and gate

Spec: `features/12-rival.md`. The extras file is version 3 (991 bytes; versions 1 and 2 load with every value kept)
