# Safari Zone

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-12/safari-zone`)

## Firmware size

`firmware.bin` 6,050,448 / 92.3% (`pio run -e pokemon-x4-pro` on the Mac; 503,152 bytes free; RAM 37.5%; +7,024 over Traders' `firmware.bin` 6,043,424)

## Native tests

All 50 Pokémon host tests pass (Apple clang), `PokemonExtrasSafariTest` included. Simulator smoke test passes, default reader route and `--pokemon`

## Compat test

Pass on the fixture (3,954 power cuts during a catch) and on backup `x4pro-20261218-121442-pre-evolve` (9,548): none doubled, none lost

## Simulator screenshots

Home, menu, ticket question, visit, bait, rock, restart, leave, catch, Party, full Box and switch, from a throwaway save (`qa-artifacts/safari/`, ignored by git)

## On device since

Not recorded.

## Notes and gate

Spec: `features/14-safari-zone.md`. The extras file is version 5 (1,533 bytes; versions 1 to 4 load with every value kept)
