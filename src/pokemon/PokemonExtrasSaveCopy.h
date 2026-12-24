#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <cstdint>

namespace pokemon {

// A copy of the game on the card, made just before a firmware update
// (docs/extras/features/16-copy-before-update.md). It only reads
// /.crosspoint/pokemon-*.bin, and writes and deletes only inside this folder.
constexpr const char* SAVE_COPY_ROOT = "/.crosspoint-backups";
constexpr int SAVE_COPIES_KEPT = 5;

struct SaveCopyTime {
  uint16_t year = 0;
  uint8_t month = 0;
  uint8_t day = 0;
  uint8_t hour = 0;
  uint8_t minute = 0;
};

// Copies every pokemon-*.bin into SAVE_COPY_ROOT/<yyyymmdd-hhmm>-<version>/ and
// compares each copy with its source. The folder gets that name only once every
// file is right, so a folder with a date is always complete. Then deletes the
// oldest copies beyond SAVE_COPIES_KEPT.
//
// The number in front always goes up. Without a clock (`now` null), or when the
// clock is not past the newest copy, it is that copy's number plus one.
//
// True when the copy is good, or there is no game to copy. A failed clean-up of
// old copies is only logged.
bool copyPokemonSave(const SaveCopyTime* now, const char* version);

#if !defined(POKEMON_SERVICE_HOST_TEST)
// The same with this reader's clock and version. True without a copy when
// "Copy before update" is off.
bool copyPokemonSaveBeforeUpdate();
#endif

}  // namespace pokemon

#endif
