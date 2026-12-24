# Extras file v2 (room for more switches)

- Date: 2026-12-22
- PR: this PR (`orchestrator/pokemon-5/extras-v2-switches`)

## Firmware size

`firmware.bin` 6,032,416 / 92.0% (`pio run -e pokemon-x4-pro` on the Mac; 521,184 bytes free; RAM 37.4%, unchanged; +304 over M5's `firmware.bin` 6,032,112)

## Native tests

All 43 Pokémon host tests pass (Apple clang), version 1 load tests included. Full host suite: 3 of 2,241 fail, none in extras (`LanguageCacheTest` and `AssetDownloadTest` do not compile with Apple clang; `I18nTranslationTest` finds Vietnamese missing strings). Simulator smoke test `--pokemon` passes

## Compat test

Pass on the fixture; main save v11, 437 bytes

## Simulator screenshots

Settings > Extras from a new throwaway save, same 8 rows (`qa-artifacts/extras-v2/`, ignored by git)

## On device since

Not recorded.

## Notes and gate

No new feature or visible switch. 16 switches; the extras file is version 2 (990 bytes; version 1 loads with every value kept, new switches On). Extras screen pages by swipe once the rows outgrow it, with the page number in the header. How to add a version: header of `lib/Pokemon/PokemonExtrasCodec.h`. **An extras build older than this one sees a version 2 file as newer: it runs on default switches and does not write the file**
