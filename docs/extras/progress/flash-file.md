# Flash file: everything merged

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-14/flash-list`); steps in [FLASH-LIST.md](../FLASH-LIST.md)

## Firmware size

`extras-quick-1d4f4380.bin`, commit `1d4f4380`, SHA-256 `8cb43878c515ecd47cd7f85fde4bcfc238ea149b87edcc9abbcfcbc14ebea8d3`, 6,055,552 bytes / 92.40% (`pio run -e pokemon-x4-pro` on the Mac, clean clone on branch `extras`: version `2.1.0-dev+extras`)

## Native tests

Pass: all Pokémon tests (51 C++ host tests, the Python tests under `test/pokemon_*`, simulator smoke test `--pokemon`)

## Compat test

Pass: fixture, and a temporary copy of the newest backup in `~/x4pro-backups`

## Simulator screenshots

n/a

## On device since

not flashed

## Notes and gate

No game code changed. File is in the artifacts of session `pokemon-14`, not in git
