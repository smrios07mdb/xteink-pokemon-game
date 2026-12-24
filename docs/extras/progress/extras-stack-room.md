# Extras stack room

- Date: 2026-12-23
- PR: #26

## Firmware size

`firmware-x4-pro.bin` 6,055,744 / 92.40% (`pio run -e pokemon-x4-pro` on the Mac; 497,856 bytes free; RAM 37.5%, unchanged; +112 over the previous `extras` build at `3ccd1b43`, 6,055,632 on GitHub)

## Native tests

All 53 Pokémon tests pass (Apple clang), `PokemonExtrasInPlaceTest` and `PokemonExtrasHealthTest` included. Simulator smoke test passes, default reader route and `--pokemon`

## Compat test

Pass on the fixture

## Simulator screenshots

n/a

## On device since

not flashed

## Notes and gate

No game change. Largest stack frame in the extras rules and codec that held a state copy: 1,744 bytes before, 112 after. **Device numbers, to fill in after a day of use (lowest in `extras-health.txt`, FLASH-LIST section 4):** loop task stack free: ____ of 16,384; screen task stack free: ____ of 24,576; internal heap low: ____
