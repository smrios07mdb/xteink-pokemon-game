#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasSaveCopy.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>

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

// Fills UNFINISHED_PATH. `copied` is the number of files that are in it and right.
bool copyFiles(int& copied) {
  const std::unique_ptr<uint8_t[]> chunks(new (std::nothrow) uint8_t[CHUNK_BYTES * 2]);
  if (!chunks) {
    LOG_ERR("PokemonSaveCopy", "Out of memory");
    return false;
  }
  return forEachEntry(SAVE_DIRECTORY, [&](const char* name, const bool isDirectory) {
    if (name[0] == '\0') {
      // It may be one of the game's files.
      LOG_ERR("PokemonSaveCopy", "Could not read a name in %s", SAVE_DIRECTORY);
      return false;
    }
    if (isDirectory || !isSaveFileName(name)) return true;
    const std::string from = pathIn(SAVE_DIRECTORY, name);
    const std::string to = pathIn(UNFINISHED_PATH, name);
    if (!writeCopy(from, to, chunks.get()) || !sameContents(from, to, chunks.get(), chunks.get() + CHUNK_BYTES)) {
      LOG_ERR("PokemonSaveCopy", "Could not copy %s", name);
      return false;
    }
    ++copied;
    return true;
  });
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

void deleteOldCopies() {
  while (true) {
    int count = 0;
    uint64_t oldest = 0;
    std::string oldestName;
    if (!forEachEntry(SAVE_COPY_ROOT, [&](const char* name, const bool isDirectory) {
          const uint64_t stamp = isDirectory ? stampOf(name) : 0;
          if (stamp == 0) return true;
          ++count;
          if (oldestName.empty() || stamp < oldest) {
            oldest = stamp;
            oldestName = name;
          }
          return true;
        })) {
      LOG_ERR("PokemonSaveCopy", "Could not list the old copies");
      return;
    }
    if (count <= SAVE_COPIES_KEPT) return;
    // Loses its dated name first: a delete that stops partway then leaves no
    // dated folder with files missing, and the next copy clears the rest.
    if (!Storage.rename(pathIn(SAVE_COPY_ROOT, oldestName.c_str()).c_str(), UNFINISHED_PATH) || !clearUnfinished()) {
      LOG_ERR("PokemonSaveCopy", "Could not delete the old copy %s", oldestName.c_str());
      return;
    }
  }
}

}  // namespace

bool copyPokemonSave(const SaveCopyTime* now, const char* version) {
  if (!Storage.exists(SAVE_DIRECTORY)) return true;
  if (!Storage.ensureDirectoryExists(SAVE_COPY_ROOT) || !clearUnfinished() ||
      !Storage.ensureDirectoryExists(UNFINISHED_PATH)) {
    LOG_ERR("PokemonSaveCopy", "Could not make %s", UNFINISHED_PATH);
    return false;
  }
  int copied = 0;
  std::string name;
  const bool filled = copyFiles(copied);
  if (filled && copied == 0) {
    clearUnfinished();
    return true;
  }
  if (!filled || !nextFolderName(now, version, name) ||
      !Storage.rename(UNFINISHED_PATH, pathIn(SAVE_COPY_ROOT, name.c_str()).c_str())) {
    LOG_ERR("PokemonSaveCopy", "No copy of the game was made");
    clearUnfinished();
    return false;
  }
  LOG_INF("PokemonSaveCopy", "Copied %d files to %s", copied, name.c_str());
  deleteOldCopies();
  return true;
}

#if !defined(POKEMON_SERVICE_HOST_TEST)
bool copyPokemonSaveBeforeUpdate() {
  if (!devicePokemonExtrasStore().isFeatureEnabled(extras::Feature::CopyBeforeUpdate)) return true;
  ReadingStatsDateTime clock{};
  SaveCopyTime now{};
  const bool clockValid = getCurrentLocalReadingStatsDateTime(clock);
  if (clockValid) now = {clock.date.year, clock.date.month, clock.date.day, clock.hour, clock.minute};
  return copyPokemonSave(clockValid ? &now : nullptr, AppVersion::version());
}
#endif

}  // namespace pokemon

#endif
