#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <cstdint>
#include <string>
#include <vector>

namespace pokemon {

// Copies of the game on the card, made just before a firmware update and before
// a restore (docs/extras/features/16-copy-before-update.md). Making one only
// reads /.crosspoint/pokemon-*.bin, and writes and deletes only inside this
// folder. restorePokemonSave() is the one that writes the game's files.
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
// oldest copies beyond SAVE_COPIES_KEPT, but never the one just made or one a
// failed restore noted.
//
// The number in front always goes up. Without a clock (`now` null), or when the
// clock is not past the newest copy, it is that copy's number plus one.
//
// True when the copy is good, or there is no game to copy. A failed clean-up of
// old copies is only logged.
bool copyPokemonSave(const SaveCopyTime* now, const char* version);

// One finished copy.
struct SaveCopy {
  std::string folder;   // inside SAVE_COPY_ROOT
  std::string version;  // the firmware that made it
  uint64_t number = 0;  // in front of the folder name: higher is newer
  bool dated = false;   // false when it was made without a clock: `time` is empty
  SaveCopyTime time;
};

// The copies on the card, newest first. False when they could not be read.
bool listPokemonSaveCopies(std::vector<SaveCopy>& copies);

enum class SaveRestoreResult : uint8_t {
  Restored,
  CopyUnusable,         // it cannot be read or has no main save; the game is as it was
  CurrentGameNotSaved,  // the game is as it was
  CardUnreadable,       // the notes of an earlier try cannot be read; the game is as it was
  NoNoteLeft,           // no note is free to protect the current files; the game is as it was
  FileFailed,           // the game's files are a mix of old and restored
};

struct SaveRestoreReport {
  SaveRestoreResult result = SaveRestoreResult::CopyUnusable;
  std::string failedFile;  // for FileFailed
  // The copy of the game from before, for Restored and FileFailed. After failed
  // tries it is the one from before the first of them. No folder: there was no game.
  SaveCopy gameBefore;
  // The copies of the files at later tries, oldest first, each made when they had
  // changed since the failed one. After a try with no game they may hold only
  // what a failed try left.
  std::vector<SaveCopy> gameLater;
};

// Puts the game back as it is in the copy `folder`. Copies the current game first,
// as copyPokemonSave() does but without ever deleting `folder`. Then writes each
// file of the copy over the game's own, compares it, and removes the game's other
// pokemon-*.bin files. Stops at the first file that fails.
//
// Stops before it writes when the current files need a note and every one is in
// use: they would be overwritten with no protected copy. Files that are still as
// the last failed try left them need none.
//
// After a failure the game's files are a mix. Notes on the card then name the
// copies in `gameBefore` and `gameLater`, and no copy routine deletes those until a
// restore succeeds, or anything at all while a note cannot be read. No new copy is
// made when the newest one already has the same files.
//
// The running game still holds the old save in memory and would write it back:
// restart after Restored and after FileFailed.
SaveRestoreReport restorePokemonSave(const std::string& folder, const SaveCopyTime* now, const char* version);

#if !defined(POKEMON_SERVICE_HOST_TEST)
// The same with this reader's clock and version. True without a copy when
// "Copy before update" is off.
bool copyPokemonSaveBeforeUpdate();

SaveRestoreReport restorePokemonSave(const std::string& folder);
#endif

}  // namespace pokemon

#endif
