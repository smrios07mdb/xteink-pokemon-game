# Awards

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-13/awards`)

## Firmware size

`firmware.bin` 6,055,600 / 92.4% (`pio run -e pokemon-x4-pro` on the Mac; 498,000 bytes free; RAM 37.5%, unchanged; +5,152 over Safari Zone's `firmware.bin` 6,050,448)

## Native tests

All 51 Pokémon host tests pass (Apple clang), `PokemonExtrasAwardsTest` included. Simulator smoke test passes, default reader route and `--pokemon`

## Compat test

Pass on the fixture and on an in-memory copy of backup `x4pro-20261218-121442-pre-evolve`: all 12 awards earned, 9 items once each, a full bag waited, main save v11 / 437 bytes

## Simulator screenshots

Home, message, Trainer Card, both Awards pages, all 12 at once, Hall of Fame from the Champion tile, Awards off, from a throwaway save

## On device since

Not recorded.

## Notes and gate

Spec: `features/15-awards.md`. The extras file is version 6 (1,539 bytes; versions 1 to 5 load with every value kept). Flag-off simulator: 0 extras symbols
