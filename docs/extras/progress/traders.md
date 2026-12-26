# Traders

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-11/traders`)

## Firmware size

`firmware.bin` 6,043,424 / 92.2% (`pio run -e pokemon-x4-pro` on the Mac; 510,176 bytes free; RAM 37.4%, unchanged; +6,368 over Rival's `firmware.bin` 6,037,056)

## Native tests

All 49 Pokémon host tests pass (Apple clang), `PokemonExtrasTradeTest` included. Simulator smoke test passes, default reader route and `--pokemon`

## Compat test

Pass on the fixture (2,803 power cuts, one per byte written) and on an in-memory copy of backup `x4pro-20261218-121442-pre-evolve` (8,793 cuts): always exactly one of the two Pokémon, never the new one with old moves, battle state or hidden stats

## Simulator screenshots

Home, menu, offer, question, result, No and Back, a long nickname, Extras page 2, from a throwaway save (`qa-artifacts/traders/`, ignored by git)

## On device since

Not recorded.

## Notes and gate

Spec: `features/13-traders.md`. The one extra that may replace a Pokémon (exception under R3 and R7). The extras file is version 4 (1,005 bytes; versions 1 to 3 load with every value kept). Flag-off simulator: 0 extras symbols
