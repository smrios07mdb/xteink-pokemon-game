#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasSaveCopy.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#if !defined(POKEMON_SERVICE_HOST_TEST)
#include <AppVersion.h>

#include "PokemonExtrasStore.h"
#include "activities/reader/ReadingStatsUtils.h"
#endif

namespace pokemon {
namespace {

constexpr const char* SAVE_DIRECTORY = "/.crosspoint";
// Holds a copy while it is being made, and an old one while it is deleted. A
// power cut can leave it behind; the next copy clears it.
constexpr const char* UNFINISHED_PATH = "/.crosspoint-backups/unfinished";
// Notes in SAVE_COPY_ROOT, from before a restore writes its first file until
// one succeeds. In between the game's files may be a mix.
// The copy of the game from before the first try, or NO_GAME.
constexpr const char* BEFORE_NOTE = "restoring.txt";
constexpr const char* NO_GAME = "none";
// The copies of what the files were at later tries, when they had changed since
// the last, one to a note. A note is written once, so none replaces another.
constexpr int LATER_NOTES = 8;
// The fingerprint of the files as a failed try left them.
constexpr const char* MIX_NOTE = "restoring-mix.txt";
constexpr size_t CHUNK_BYTES = 512;
constexpr size_t NAME_BYTES = 256;
constexpr size_t VERSION_MAX_CHARS = 48;
constexpr size_t STAMP_CHARS = 13;  // yyyymmdd-hhmm
constexpr uint64_t STAMP_MAX = 999999999999ULL;

std::string pathIn(const char* directory, const char* name) { return std::string(directory) + "/" + name; }

bool isSaveFileName(const char* name) {
  const size_t length = std::strlen(name);
  return length > 12 && std::strncmp(name, "pokemon-", 8) == 0 && std::strcmp(name + length - 4, ".bin") == 0;
}

// The number in front of a finished copy's folder name, 0 for any other name.
uint64_t stampOf(const char* name) {
  if (std::strlen(name) < STAMP_CHARS + 2 || name[8] != '-' || name[STAMP_CHARS] != '-') return 0;
  uint64_t stamp = 0;
  for (size_t index = 0; index < STAMP_CHARS; ++index) {
    if (index == 8) continue;
    if (name[index] < '0' || name[index] > '9') return 0;
    stamp = stamp * 10 + static_cast<uint64_t>(name[index] - '0');
  }
  return stamp;
}

// Calls visit(name, isDirectory) for every entry until it returns false. False
// when the folder could not be read to its end, or visit stopped it. The name is
// empty when it could not be read.
template <typename Visit>
bool forEachEntry(const char* path, Visit&& visit) {
  FsFile directory = Storage.open(path);
  if (!directory || !directory.isDirectory()) return false;
  char name[NAME_BYTES];
  while (true) {
    FsFile entry = directory.openNextFile();
    if (!entry) return !entry.allocationFailed() && !directory.iterationFailed();
    const bool isDirectory = entry.isDirectory();
    if (entry.getName(name, sizeof(name)) == 0) name[0] = '\0';
    entry.close();
    if (!visit(static_cast<const char*>(name), isDirectory)) return false;
  }
}

bool readExact(FsFile& file, uint8_t* output, const size_t size) {
  return file.read(output, size) == static_cast<int>(size);
}

bool writeCopy(const std::string& from, const std::string& to, uint8_t* chunk) {
  FsFile source = Storage.open(from.c_str(), O_RDONLY);
  if (!source) return false;
  FsFile copy = Storage.open(to.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
  if (!copy) return false;
  for (uint64_t left = source.fileSize64(); left > 0;) {
    const size_t count = static_cast<size_t>(std::min<uint64_t>(left, CHUNK_BYTES));
    if (!readExact(source, chunk, count) || copy.write(chunk, count) != count) return false;
    left -= count;
  }
  return copy.sync() && copy.close();
}

bool sameContents(const std::string& from, const std::string& to, uint8_t* chunk, uint8_t* otherChunk) {
  FsFile source = Storage.open(from.c_str(), O_RDONLY);
  FsFile copy = Storage.open(to.c_str(), O_RDONLY);
  if (!source || !copy || source.fileSize64() != copy.fileSize64()) return false;
  for (uint64_t left = source.fileSize64(); left > 0;) {
    const size_t count = static_cast<size_t>(std::min<uint64_t>(left, CHUNK_BYTES));
    if (!readExact(source, chunk, count) || !readExact(copy, otherChunk, count) ||
        std::memcmp(chunk, otherChunk, count) != 0) {
      return false;
    }
    left -= count;
  }
  return true;
}

// The names of the game's files in `directory`. False when one may be missing.
bool listSaveFiles(const char* directory, std::vector<std::string>& names) {
  return forEachEntry(directory, [&](const char* name, const bool isDirectory) {
    if (name[0] == '\0') {
      // It may be one of the game's files.
      LOG_ERR("PokemonSaveCopy", "Could not read a name in %s", directory);
      return false;
    }
    if (!isDirectory && isSaveFileName(name)) names.emplace_back(name);
    return true;
  });
}

// Copies the files over those in `toDirectory` and compares each with its source.
// Stops at the first that is not right and puts its name in `failed`.
bool copyFiles(const char* fromDirectory, const char* toDirectory, const std::vector<std::string>& names,
               std::string& failed) {
  const std::unique_ptr<uint8_t[]> chunks(new (std::nothrow) uint8_t[CHUNK_BYTES * 2]);
  if (!chunks) LOG_ERR("PokemonSaveCopy", "Out of memory");
  for (const std::string& name : names) {
    const std::string from = pathIn(fromDirectory, name.c_str());
    const std::string to = pathIn(toDirectory, name.c_str());
    if (!chunks || !writeCopy(from, to, chunks.get()) ||
        !sameContents(from, to, chunks.get(), chunks.get() + CHUNK_BYTES)) {
      LOG_ERR("PokemonSaveCopy", "Could not copy %s to %s", name.c_str(), toDirectory);
      failed = name;
      return false;
    }
  }
  return true;
}

// Without a main save the game would start over.
bool hasMainSave(const std::vector<std::string>& names) {
  return std::any_of(names.begin(), names.end(),
                     [](const std::string& name) { return name == "pokemon-a.bin" || name == "pokemon-b.bin"; });
}

bool listUsableCopy(const std::string& folder, std::vector<std::string>& names) {
  names.clear();
  return stampOf(folder.c_str()) != 0 && listSaveFiles(pathIn(SAVE_COPY_ROOT, folder.c_str()).c_str(), names) &&
         hasMainSave(names);
}

// One number for the names and contents of the files (64-bit FNV-1a). False when
// one cannot be read to its end.
bool fingerprint(const std::string& directory, std::vector<std::string> names, uint64_t& print) {
  const std::unique_ptr<uint8_t[]> chunk(new (std::nothrow) uint8_t[CHUNK_BYTES]);
  if (!chunk) return false;
  print = 0xCBF29CE484222325ULL;
  const auto add = [&print](const uint8_t byte) { print = (print ^ byte) * 0x100000001B3ULL; };
  std::sort(names.begin(), names.end());
  for (const std::string& name : names) {
    FsFile file = Storage.open(pathIn(directory.c_str(), name.c_str()).c_str(), O_RDONLY);
    if (!file) return false;
    uint64_t left = file.fileSize64();
    for (const char c : name) add(static_cast<uint8_t>(c));
    for (int shift = 0; shift < 64; shift += 8) add(static_cast<uint8_t>(left >> shift));
    while (left > 0) {
      const size_t count = static_cast<size_t>(std::min<uint64_t>(left, CHUNK_BYTES));
      if (!readExact(file, chunk.get(), count)) return false;
      std::for_each(chunk.get(), chunk.get() + count, add);
      left -= count;
    }
  }
  return true;
}

std::string printText(const uint64_t print) {
  char text[24];
  std::snprintf(text, sizeof(text), "%08lx%08lx", static_cast<unsigned long>(print >> 32),
                static_cast<unsigned long>(print & 0xFFFFFFFFULL));
  return text;
}

// Unreadable is never the same as None: what a note protects may still be there.
enum class NoteState : uint8_t { None, Found, Unreadable };

struct CopyNote {
  NoteState state = NoteState::None;
  std::string folder;  // empty for NO_GAME
};

// Looks through the whole folder, because exists() cannot report a read error.
NoteState findInCopyRoot(const char* wanted, const bool wantDirectory) {
  if (!Storage.exists(SAVE_COPY_ROOT)) return NoteState::None;
  bool found = false;
  bool nameless = false;
  if (!forEachEntry(SAVE_COPY_ROOT, [&](const char* name, const bool isDirectory) {
        if (isDirectory != wantDirectory) return true;
        found = found || std::strcmp(name, wanted) == 0;
        nameless = nameless || name[0] == '\0';
        return true;
      })) {
    return NoteState::Unreadable;
  }
  if (found) return NoteState::Found;
  return nameless ? NoteState::Unreadable : NoteState::None;
}

NoteState readNoteText(const char* note, std::string& text) {
  text.clear();
  const NoteState state = findInCopyRoot(note, false);
  if (state != NoteState::Found) return state;
  FsFile file = Storage.open(pathIn(SAVE_COPY_ROOT, note).c_str(), O_RDONLY);
  if (!file) return NoteState::Unreadable;
  const uint64_t size = file.fileSize64();
  if (size == 0 || size >= NAME_BYTES) return NoteState::None;  // a power cut while it was written
  char buffer[NAME_BYTES];
  if (!readExact(file, reinterpret_cast<uint8_t*>(buffer), static_cast<size_t>(size))) return NoteState::Unreadable;
  text.assign(buffer, static_cast<size_t>(size));
  return NoteState::Found;
}

// BEFORE_NOTE or a later note. None when it names no copy that is still there.
CopyNote readCopyNote(const char* note) {
  std::string text;
  NoteState state = readNoteText(note, text);
  if (state != NoteState::Found) return {state, {}};
  if (text == NO_GAME) return {NoteState::Found, {}};
  if (stampOf(text.c_str()) == 0) return {};
  state = findInCopyRoot(text.c_str(), true);
  if (state != NoteState::Found) return {state, {}};
  std::vector<std::string> names;
  if (!listSaveFiles(pathIn(SAVE_COPY_ROOT, text.c_str()).c_str(), names)) return {NoteState::Unreadable, {}};
  if (!hasMainSave(names)) return {};
  return {NoteState::Found, text};
}

bool writeNote(const char* note, const std::string& text) {
  {
    FsFile file = Storage.open(pathIn(SAVE_COPY_ROOT, note).c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file || file.write(text.data(), text.size()) != text.size() || !file.sync() || !file.close()) return false;
  }
  std::string written;
  return readNoteText(note, written) == NoteState::Found && written == text;
}

bool removeNote(const char* note) {
  const std::string path = pathIn(SAVE_COPY_ROOT, note);
  if (!Storage.exists(path.c_str()) || Storage.remove(path.c_str())) return true;
  LOG_ERR("PokemonSaveCopy", "Could not delete %s", note);
  return false;
}

// "restoring-later.txt", then "restoring-later-2.txt" and on.
std::string laterNote(const int slot) {
  return slot == 0 ? "restoring-later.txt" : "restoring-later-" + std::to_string(slot + 1) + ".txt";
}

using LaterNotes = std::array<CopyNote, LATER_NOTES>;

// False when one of them cannot be read.
bool readLaterNotes(LaterNotes& later) {
  for (int slot = 0; slot < LATER_NOTES; ++slot) {
    later[slot] = readCopyNote(laterNote(slot).c_str());
    if (later[slot].state == NoteState::Unreadable) return false;
  }
  return true;
}

bool removeLaterNotes() {
  bool removed = true;
  for (int slot = 0; slot < LATER_NOTES; ++slot) removed = removeNote(laterNote(slot).c_str()) && removed;
  return removed;
}

enum class Noted : uint8_t { Done, WriteFailed, NoNoteLeft };

// Adds `saved` to the later copies, leaving those already noted as they are.
Noted noteLater(const std::string& saved, LaterNotes& later) {
  CopyNote* unused = nullptr;
  for (CopyNote& note : later) {
    if (note.folder == saved) return Noted::Done;
    if (unused == nullptr && note.state == NoteState::None) unused = &note;
  }
  if (unused == nullptr) return Noted::NoNoteLeft;
  if (!writeNote(laterNote(static_cast<int>(unused - later.data())).c_str(), saved)) return Noted::WriteFailed;
  *unused = {NoteState::Found, saved};
  return Noted::Done;
}

bool clearUnfinished() { return !Storage.exists(UNFINISHED_PATH) || Storage.removeDir(UNFINISHED_PATH); }

// "<yyyymmdd-hhmm>-<version>", with a higher number than every copy on the card.
bool nextFolderName(const SaveCopyTime* now, const char* version, std::string& output) {
  uint64_t newest = 0;
  if (!forEachEntry(SAVE_COPY_ROOT, [&](const char* name, const bool isDirectory) {
        if (isDirectory) newest = std::max(newest, stampOf(name));
        return true;
      })) {
    return false;
  }
  uint64_t stamp = newest + 1;
  if (now != nullptr) {
    const uint64_t date = now->year * 10000ULL + now->month * 100ULL + now->day;
    stamp = std::max<uint64_t>(stamp, date * 10000ULL + now->hour * 100ULL + now->minute);
  }
  if (stamp > STAMP_MAX) return false;

  char text[32];
  std::snprintf(text, sizeof(text), "%08lu-%04lu-", static_cast<unsigned long>(stamp / 10000),
                static_cast<unsigned long>(stamp % 10000));
  output = text;
  // A branch name in a development version may hold a slash.
  for (size_t index = 0; version[index] != '\0' && index < VERSION_MAX_CHARS; ++index) {
    const char c = version[index];
    const bool plain =
        (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '+' || c == '.' || c == '_';
    output += plain ? c : '-';
  }
  // FAT drops a dot at the end of a name.
  while (output.back() == '.') output.pop_back();
  return true;
}

// Never deletes the copy just made, the folder `keep`, which may be null, or a
// copy named in a note. So there can be more than SAVE_COPIES_KEPT.
void deleteOldCopies(const char* keep, const std::string& made) {
  const CopyNote before = readCopyNote(BEFORE_NOTE);
  LaterNotes later;
  if (before.state == NoteState::Unreadable || !readLaterNotes(later)) {
    LOG_ERR("PokemonSaveCopy", "Could not read which copies to keep; none deleted");
    return;
  }
  while (true) {
    int count = 0;
    uint64_t oldest = 0;
    std::string oldestName;
    if (!forEachEntry(SAVE_COPY_ROOT, [&](const char* name, const bool isDirectory) {
          const uint64_t stamp = isDirectory ? stampOf(name) : 0;
          if (stamp == 0) return true;
          ++count;
          if (made == name || (keep != nullptr && std::strcmp(name, keep) == 0) || before.folder == name ||
              std::any_of(later.begin(), later.end(), [name](const CopyNote& note) { return note.folder == name; })) {
            return true;
          }
          if (oldestName.empty() || stamp < oldest) {
            oldest = stamp;
            oldestName = name;
          }
          return true;
        })) {
      LOG_ERR("PokemonSaveCopy", "Could not list the old copies");
      return;
    }
    if (count <= SAVE_COPIES_KEPT || oldestName.empty()) return;
    // Loses its dated name first: a delete that stops partway then leaves no
    // dated folder with files missing, and the next copy clears the rest.
    if (!Storage.rename(pathIn(SAVE_COPY_ROOT, oldestName.c_str()).c_str(), UNFINISHED_PATH) || !clearUnfinished()) {
      LOG_ERR("PokemonSaveCopy", "Could not delete the old copy %s", oldestName.c_str());
      return;
    }
  }
}

// copyPokemonSave() that never deletes the folder `keep`. `made` is the new
// folder's name, or empty when there is no game to copy.
bool makeCopy(const SaveCopyTime* now, const char* version, const char* keep, std::string& made) {
  made.clear();
  if (!Storage.exists(SAVE_DIRECTORY)) return true;
  if (!Storage.ensureDirectoryExists(SAVE_COPY_ROOT) || !clearUnfinished() ||
      !Storage.ensureDirectoryExists(UNFINISHED_PATH)) {
    LOG_ERR("PokemonSaveCopy", "Could not make %s", UNFINISHED_PATH);
    return false;
  }
  std::vector<std::string> files;
  std::string failed;
  std::string name;
  const bool filled = listSaveFiles(SAVE_DIRECTORY, files) && copyFiles(SAVE_DIRECTORY, UNFINISHED_PATH, files, failed);
  if (filled && files.empty()) {
    clearUnfinished();
    return true;
  }
  if (!filled || !nextFolderName(now, version, name) ||
      !Storage.rename(UNFINISHED_PATH, pathIn(SAVE_COPY_ROOT, name.c_str()).c_str())) {
    LOG_ERR("PokemonSaveCopy", "No copy of the game was made");
    clearUnfinished();
    return false;
  }
  LOG_INF("PokemonSaveCopy", "Copied %u files to %s", static_cast<unsigned>(files.size()), name.c_str());
  deleteOldCopies(keep, name);
  made = std::move(name);
  return true;
}

SaveCopy describeCopy(const char* folder, const uint64_t stamp) {
  SaveCopy copy;
  copy.folder = folder;
  copy.version = folder + STAMP_CHARS + 1;
  copy.number = stamp;
  const auto date = static_cast<uint32_t>(stamp / 10000);
  const auto month = static_cast<uint8_t>(date / 100 % 100);
  const auto day = static_cast<uint8_t>(date % 100);
  copy.dated = date >= 20000000 && month >= 1 && month <= 12 && day >= 1 && day <= 31;
  if (!copy.dated) return copy;
  // The number may have been counted up past the last minute of an hour.
  const auto clock = static_cast<uint32_t>(stamp % 10000);
  const uint32_t minutes = std::min<uint32_t>(clock / 100 * 60 + clock % 100, 24 * 60 - 1);
  copy.time = {static_cast<uint16_t>(date / 10000), month, day, static_cast<uint8_t>(minutes / 60),
               static_cast<uint8_t>(minutes % 60)};
  return copy;
}

// The newest copy, when the game's files are the same as in it. Restoring again
// after a failure then takes no new place among the copies.
std::string copyOfCurrentGame() {
  std::vector<SaveCopy> copies;
  std::vector<std::string> files;
  std::vector<std::string> copied;
  if (!listPokemonSaveCopies(copies) || copies.empty() || !Storage.exists(SAVE_DIRECTORY) ||
      !listSaveFiles(SAVE_DIRECTORY, files) || files.empty() ||
      !listSaveFiles(pathIn(SAVE_COPY_ROOT, copies.front().folder.c_str()).c_str(), copied)) {
    return {};
  }
  std::sort(files.begin(), files.end());
  std::sort(copied.begin(), copied.end());
  const std::unique_ptr<uint8_t[]> chunks(new (std::nothrow) uint8_t[CHUNK_BYTES * 2]);
  if (!chunks || files != copied) return {};
  const std::string directory = pathIn(SAVE_COPY_ROOT, copies.front().folder.c_str());
  for (const std::string& name : files) {
    if (!sameContents(pathIn(SAVE_DIRECTORY, name.c_str()), pathIn(directory.c_str(), name.c_str()), chunks.get(),
                      chunks.get() + CHUNK_BYTES)) {
      return {};
    }
  }
  return copies.front().folder;
}

// Writes down, before the first file is written, which copies hold the player's
// files. `saved` is the copy of the current ones, empty when they have no main
// save. On Done, `before` and `later` are the copies to name if this try fails.
// On anything else, no game file may be written.
Noted noteCopiesToKeep(const std::string& saved, const std::vector<std::string>& current, CopyNote& before,
                       LaterNotes& later) {
  std::string mix;
  uint64_t print = 0;
  const bool sameMix = readNoteText(MIX_NOTE, mix) == NoteState::Found && fingerprint(SAVE_DIRECTORY, current, print) &&
                       printText(print) == mix;

  if (before.state == NoteState::None) {
    // The later notes go first: they mean nothing without this one.
    if (!removeLaterNotes() || !writeNote(BEFORE_NOTE, saved.empty() ? NO_GAME : saved)) return Noted::WriteFailed;
    before = {NoteState::Found, saved};
    later = {};
  } else if (!sameMix && !saved.empty() && saved != before.folder) {
    // The files changed since the last try, or a power cut left no fingerprint
    // to tell. Playing changes them, but so can just opening the game, so the
    // copy is noted next to any other. With NO_GAME it may be only what a failed
    // try left, so it never becomes the game from before.
    const Noted noted = noteLater(saved, later);
    if (noted != Noted::Done) return noted;  // MIX_NOTE stays: nothing is written
  }
  return removeNote(MIX_NOTE) ? Noted::Done : Noted::WriteFailed;
}

void noteMix() {
  std::vector<std::string> files;
  uint64_t print = 0;
  if (!listSaveFiles(SAVE_DIRECTORY, files) || !fingerprint(SAVE_DIRECTORY, files, print) ||
      !writeNote(MIX_NOTE, printText(print))) {
    LOG_ERR("PokemonSaveCopy", "Could not write %s", MIX_NOTE);
    removeNote(MIX_NOTE);
  }
}

// Writes the files of the copy `source` over the game's own and removes the others.
bool replaceGame(const std::string& source, const std::vector<std::string>& files,
                 const std::vector<std::string>& current, std::string& failed) {
  if (!copyFiles(source.c_str(), SAVE_DIRECTORY, files, failed)) return false;
  // The game loads the newer of each A and B file, so one that is not in the
  // copy could win over it. All of these are in the copy made before.
  for (const std::string& name : current) {
    if (std::find(files.begin(), files.end(), name) != files.end()) continue;
    if (!Storage.remove(pathIn(SAVE_DIRECTORY, name.c_str()).c_str())) {
      LOG_ERR("PokemonSaveCopy", "Could not take away %s", name.c_str());
      failed = name;
      return false;
    }
  }
  return true;
}

SaveCopy describeNoted(const CopyNote& note) {
  return note.folder.empty() ? SaveCopy{} : describeCopy(note.folder.c_str(), stampOf(note.folder.c_str()));
}

}  // namespace

bool copyPokemonSave(const SaveCopyTime* now, const char* version) {
  std::string made;
  return makeCopy(now, version, nullptr, made);
}

bool listPokemonSaveCopies(std::vector<SaveCopy>& copies) {
  copies.clear();
  if (!Storage.exists(SAVE_COPY_ROOT)) return true;
  if (!forEachEntry(SAVE_COPY_ROOT, [&](const char* name, const bool isDirectory) {
        const uint64_t stamp = isDirectory ? stampOf(name) : 0;
        if (stamp != 0) copies.push_back(describeCopy(name, stamp));
        return true;
      })) {
    LOG_ERR("PokemonSaveCopy", "Could not list the copies");
    copies.clear();
    return false;
  }
  std::sort(copies.begin(), copies.end(), [](const SaveCopy& a, const SaveCopy& b) { return a.number > b.number; });
  return true;
}

SaveRestoreReport restorePokemonSave(const std::string& folder, const SaveCopyTime* now, const char* version) {
  SaveRestoreReport report;
  const std::string source = pathIn(SAVE_COPY_ROOT, folder.c_str());
  std::vector<std::string> files;
  uint64_t ignored = 0;
  if (!listUsableCopy(folder, files) || !fingerprint(source, files, ignored)) {
    LOG_ERR("PokemonSaveCopy", "Cannot restore %s", folder.c_str());
    report.result = SaveRestoreResult::CopyUnusable;
    return report;
  }
  CopyNote before = readCopyNote(BEFORE_NOTE);
  LaterNotes later;
  if (before.state == NoteState::Unreadable || !readLaterNotes(later)) {
    LOG_ERR("PokemonSaveCopy", "Could not read the notes of an earlier restore");
    report.result = SaveRestoreResult::CardUnreadable;
    return report;
  }

  std::vector<std::string> current;
  std::string saved = copyOfCurrentGame();
  if ((saved.empty() && !makeCopy(now, version, folder.c_str(), saved)) ||
      !Storage.ensureDirectoryExists(SAVE_DIRECTORY) || !listSaveFiles(SAVE_DIRECTORY, current)) {
    report.result = SaveRestoreResult::CurrentGameNotSaved;
    return report;
  }
  if (!hasMainSave(current)) saved.clear();  // copied, but not a game to go back to
  const Noted noted = noteCopiesToKeep(saved, current, before, later);
  if (noted != Noted::Done) {
    LOG_ERR("PokemonSaveCopy", "Could not note which copies to keep");
    report.result = noted == Noted::NoNoteLeft ? SaveRestoreResult::NoNoteLeft : SaveRestoreResult::CurrentGameNotSaved;
    return report;
  }

  report.gameBefore = describeNoted(before);
  for (const CopyNote& note : later) {
    if (!note.folder.empty()) report.gameLater.push_back(describeNoted(note));
  }
  std::sort(report.gameLater.begin(), report.gameLater.end(),
            [](const SaveCopy& a, const SaveCopy& b) { return a.number < b.number; });
  if (!replaceGame(source, files, current, report.failedFile)) {
    noteMix();
    report.result = SaveRestoreResult::FileFailed;
    return report;
  }
  // BEFORE_NOTE goes last: the others mean nothing without it.
  removeNote(MIX_NOTE);
  if (removeLaterNotes()) removeNote(BEFORE_NOTE);
  LOG_INF("PokemonSaveCopy", "Restored %u files from %s", static_cast<unsigned>(files.size()), folder.c_str());
  report.result = SaveRestoreResult::Restored;
  return report;
}

#if !defined(POKEMON_SERVICE_HOST_TEST)
namespace {
bool localTime(SaveCopyTime& now) {
  ReadingStatsDateTime clock{};
  if (!getCurrentLocalReadingStatsDateTime(clock)) return false;
  now = {clock.date.year, clock.date.month, clock.date.day, clock.hour, clock.minute};
  return true;
}
}  // namespace

bool copyPokemonSaveBeforeUpdate() {
  if (!devicePokemonExtrasStore().isFeatureEnabled(extras::Feature::CopyBeforeUpdate)) return true;
  SaveCopyTime now{};
  return copyPokemonSave(localTime(now) ? &now : nullptr, AppVersion::version());
}

SaveRestoreReport restorePokemonSave(const std::string& folder) {
  SaveCopyTime now{};
  return restorePokemonSave(folder, localTime(now) ? &now : nullptr, AppVersion::version());
}
#endif

}  // namespace pokemon

#endif
