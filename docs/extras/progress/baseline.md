# Baseline (upstream `ace5fe0`)

- Date: 2026-11-13
- PR: n/a

## Firmware size

5,995,232 / 91.5% (upstream's published `xteink-pokemon-x4-pro-firmware-v2.1.0.bin`)

## Native tests

2229 of 2230 pass (Linux, GCC, cloud workspace)

## Compat test

n/a

## Simulator screenshots

n/a

## On device since

Not recorded.

## Notes and gate

`AssetCompanionStoreTest` does not compile here (`-Werror=restrict` in an snprintf call); unrelated to Pokémon. Run `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/` before CMake or nothing builds
