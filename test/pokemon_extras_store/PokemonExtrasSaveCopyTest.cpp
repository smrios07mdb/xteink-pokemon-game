// The copy of the game made before a firmware update: complete and identical or
// reported, the newest five kept, and nothing outside its own folder written.

#include <HalStorage.h>

#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "pokemon/PokemonExtrasSaveCopy.h"

namespace {

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

using pokemon::copyPokemonSave;
using pokemon::SaveCopyTime;

const std::string ROOT = "/.crosspoint-backups/";
constexpr const char* VERSION = "2.1.0-dev+extras";
constexpr SaveCopyTime NOW{2026, 12, 23, 9, 5};
const std::string NOW_FOLDER = "20261223-0905-2.1.0-dev+extras";

const std::vector<std::string> SAVE_FILES = {"pokemon-a.bin",       "pokemon-b.bin",        "pokemon-moves-a.bin",
                                             "pokemon-moves-b.bin", "pokemon-battle-a.bin", "pokemon-battle-b.bin",
                                             "pokemon-ivev-a.bin",  "pokemon-ivev-b.bin",   "pokemon-hof-a.bin",
                                             "pokemon-hof-b.bin",   "pokemon-extras-a.bin", "pokemon-extras-b.bin"};
const std::vector<std::string> OTHER_FILES = {"/.crosspoint/global_stats.bin",
                                              "/.crosspoint/global_stats.bin.bak",
                                              "/.crosspoint/sync_state.bin",
                                              "/.crosspoint/koreader.json",
                                              "/.crosspoint/._pokemon-a.bin",
                                              "/.crosspoint/pokemon-transfer.part",
                                              "/.crosspoint/reading_sessions/1.bin",
                                              "/.crosspoint/pokemon-backup/pokemon-a.bin",
                                              "/books/one.epub"};

using Bytes = std::vector<uint8_t>;

void put(const std::string& path, const Bytes& bytes) {
  FsFile file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
  CHECK(file.write(bytes.data(), bytes.size()) == bytes.size());
}

Bytes contentsFor(const size_t seed) {
  // Sizes around the 512-byte chunk, and one file over several chunks.
  const size_t sizes[] = {437, 512, 513, 1539, 1, 0};
  Bytes bytes(sizes[seed % 6]);
  for (size_t index = 0; index < bytes.size(); ++index) bytes[index] = static_cast<uint8_t>(index * 7 + seed);
  return bytes;
}

void setUpCard() {
  Storage.clear();
  for (size_t index = 0; index < SAVE_FILES.size(); ++index) {
    put("/.crosspoint/" + SAVE_FILES[index], contentsFor(index));
  }
  for (const std::string& path : OTHER_FILES) put(path, {1, 2, 3});
}

std::map<std::string, Bytes> filesOutsideTheCopies() {
  std::map<std::string, Bytes> files = Storage.files();
  std::erase_if(files, [](const auto& file) { return file.first.rfind(ROOT, 0) == 0; });
  return files;
}

std::set<std::string> copyFolders() {
  std::set<std::string> folders;
  FsFile root = Storage.open("/.crosspoint-backups");
  while (FsFile entry = root.openNextFile()) {
    char name[128];
    if (entry.isDirectory() && entry.getName(name, sizeof(name)) != 0) folders.insert(name);
  }
  return folders;
}

size_t filesIn(const std::string& folder) {
  size_t count = 0;
  for (const auto& file : Storage.files()) count += file.first.rfind(ROOT + folder + "/", 0) == 0 ? 1 : 0;
  return count;
}

void everyFileIsCopiedAndIdentical() {
  setUpCard();
  const auto before = filesOutsideTheCopies();
  CHECK(copyPokemonSave(&NOW, VERSION));
  CHECK(copyFolders() == std::set<std::string>{NOW_FOLDER});
  CHECK(filesIn(NOW_FOLDER) == SAVE_FILES.size());
  for (size_t index = 0; index < SAVE_FILES.size(); ++index) {
    const auto copy = Storage.files().find(ROOT + NOW_FOLDER + "/" + SAVE_FILES[index]);
    CHECK(copy != Storage.files().end() && copy->second == contentsFor(index));
  }
  CHECK(filesOutsideTheCopies() == before);
}

void missingFilesAreFine() {
  setUpCard();
  CHECK(Storage.remove("/.crosspoint/pokemon-extras-a.bin"));
  CHECK(Storage.remove("/.crosspoint/pokemon-extras-b.bin"));
  CHECK(copyPokemonSave(&NOW, VERSION));
  CHECK(filesIn(NOW_FOLDER) == SAVE_FILES.size() - 2);

  // No game at all: nothing to copy, and old copies stay.
  for (const std::string& name : SAVE_FILES) Storage.remove(("/.crosspoint/" + name).c_str());
  const SaveCopyTime later{2026, 12, 24, 9, 5};
  CHECK(copyPokemonSave(&later, VERSION));
  CHECK(copyFolders() == std::set<std::string>{NOW_FOLDER});
  Storage.clear();
  CHECK(copyPokemonSave(&NOW, VERSION));
}

// After a failure the card holds the same as before: no half copy, and no old
// copy deleted to make room for one that never came.
template <typename Fail>
void checkFailureIsReported(Fail&& fail) {
  setUpCard();
  for (int day = 1; day <= 5; ++day) {
    const SaveCopyTime earlier{2026, 11, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&earlier, VERSION));
  }
  const auto before = Storage.files();
  fail();
  CHECK(!copyPokemonSave(&NOW, VERSION));
  CHECK(Storage.files() == before);
}

void failuresAreReported() {
  // The card fills up: at once, inside the first file, and on a later file.
  for (const size_t limit : {size_t{0}, size_t{100}, size_t{3000}}) {
    checkFailureIsReported([limit] { Storage.setWriteLimit(limit); });
  }
  checkFailureIsReported([] { Storage.setFailWritableOpen(true); });
  checkFailureIsReported([] { Storage.setFailSync(true); });
  checkFailureIsReported([] { Storage.setFailRead(true); });
  checkFailureIsReported([] { Storage.setFailRename(true); });
  checkFailureIsReported([] { Storage.setFailMakeDirectory(true); });
  checkFailureIsReported([] { Storage.setFailDirectoryListing("/.crosspoint"); });
  checkFailureIsReported([] { Storage.setFailDirectoryListing("/.crosspoint-backups"); });
  // The name of one game file cannot be read: the copy would miss that file.
  checkFailureIsReported([] { Storage.setUnreadableName("/.crosspoint/pokemon-moves-a.bin"); });
  // Written without an error, but wrong on the card.
  checkFailureIsReported(
      [] { Storage.setCorruptNextWrite("/.crosspoint-backups/unfinished/pokemon-moves-b.bin", 700); });
}

void theNewestFiveAreKept() {
  setUpCard();
  // Not copies made here: never counted and never deleted.
  put(ROOT + "my own copy/pokemon-a.bin", {9});
  put(ROOT + "20250101-0000-a file.txt", {9});
  put(ROOT + "2025-01-01-old/pokemon-a.bin", {9});
  const auto before = filesOutsideTheCopies();
  for (int day = 1; day <= 8; ++day) {
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
  }
  CHECK(copyFolders() ==
        (std::set<std::string>{"20261204-0800-2.1.0", "20261205-0800-2.1.0", "20261206-0800-2.1.0",
                               "20261207-0800-2.1.0", "20261208-0800-2.1.0", "2025-01-01-old", "my own copy"}));
  CHECK(Storage.exists((ROOT + "20250101-0000-a file.txt").c_str()));
  CHECK(filesOutsideTheCopies() == before);

  // Old copies that cannot be deleted do not make the new one a failure.
  Storage.setFailRemove(true);
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  CHECK(Storage.exists((ROOT + "20261223-0905-2.1.0").c_str()));
}

// A dated folder is always complete, also when deleting an old one stops partway.
void aHalfDeletedCopyLosesItsDate() {
  setUpCard();
  for (int day = 1; day <= 5; ++day) {
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
  }
  Storage.setRemoveDirLimit(4);
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  CHECK(copyFolders() == (std::set<std::string>{"20261202-0800-2.1.0", "20261203-0800-2.1.0", "20261204-0800-2.1.0",
                                                "20261205-0800-2.1.0", "20261223-0905-2.1.0", "unfinished"}));
  CHECK(filesIn("unfinished") == SAVE_FILES.size() - 4);
  for (const std::string& folder : copyFolders()) {
    if (folder != "unfinished") CHECK(filesIn(folder) == SAVE_FILES.size());
  }

  Storage.setRemoveDirLimit(SIZE_MAX);
  const SaveCopyTime later{2026, 12, 24, 8, 0};
  CHECK(copyPokemonSave(&later, "2.1.0"));
  CHECK(copyFolders() == (std::set<std::string>{"20261203-0800-2.1.0", "20261204-0800-2.1.0", "20261205-0800-2.1.0",
                                                "20261223-0905-2.1.0", "20261224-0800-2.1.0"}));

  // A folder of someone's own with an unreadable name is not a reason to fail.
  put(ROOT + "own/a.bin", {9});
  Storage.setUnreadableName((ROOT + "own").c_str());
  const SaveCopyTime last{2026, 12, 25, 8, 0};
  CHECK(copyPokemonSave(&last, "2.1.0"));
  CHECK(Storage.exists((ROOT + "own/a.bin").c_str()));
}

void onlyTheCopyFolderIsWritten() {
  setUpCard();
  for (int day = 1; day <= 7; ++day) {
    // Only the paths of the copies themselves: the set-up above wrote others.
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
    Storage.forgetWrittenPaths();
    CHECK(copyPokemonSave(&time, VERSION));
    CHECK(!Storage.writtenPaths().empty());
    for (const std::string& path : Storage.writtenPaths()) CHECK(path.rfind(ROOT, 0) == 0);
  }
}

void theNumberAlwaysGoesUp() {
  setUpCard();
  CHECK(copyPokemonSave(nullptr, VERSION));
  CHECK(copyPokemonSave(nullptr, VERSION));
  CHECK(copyFolders() == (std::set<std::string>{"00000000-0001-2.1.0-dev+extras", "00000000-0002-2.1.0-dev+extras"}));
  // The clock is set, used twice in one minute, turned back, then lost.
  const SaveCopyTime past{2025, 1, 1, 0, 0};
  CHECK(copyPokemonSave(&NOW, VERSION));
  CHECK(copyPokemonSave(&NOW, VERSION));
  CHECK(copyPokemonSave(&past, VERSION));
  CHECK(copyPokemonSave(nullptr, VERSION));
  CHECK(copyFolders() ==
        (std::set<std::string>{"00000000-0002-2.1.0-dev+extras", NOW_FOLDER, "20261223-0906-2.1.0-dev+extras",
                               "20261223-0907-2.1.0-dev+extras", "20261223-0908-2.1.0-dev+extras"}));
}

void aHalfCopyFromAPowerCutIsCleared() {
  setUpCard();
  put(ROOT + "unfinished/pokemon-old.bin", {9});
  CHECK(copyPokemonSave(&NOW, VERSION));
  CHECK(copyFolders() == std::set<std::string>{NOW_FOLDER});
  CHECK(filesIn(NOW_FOLDER) == SAVE_FILES.size());
}

void theVersionMakesASafeFolderName() {
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0-dev+me/../a:b*?."));
  CHECK(copyFolders() == std::set<std::string>{"20261223-0905-2.1.0-dev+me-..-a-b--"});
  setUpCard();
  CHECK(copyPokemonSave(&NOW, std::string(300, 'v').c_str()));
  CHECK(copyFolders() == std::set<std::string>{"20261223-0905-" + std::string(48, 'v')});
}

}  // namespace

int main() {
  everyFileIsCopiedAndIdentical();
  missingFilesAreFine();
  failuresAreReported();
  theNewestFiveAreKept();
  aHalfDeletedCopyLosesItsDate();
  onlyTheCopyFolderIsWritten();
  theNumberAlwaysGoesUp();
  aHalfCopyFromAPowerCutIsCleared();
  theVersionMakesASafeFolderName();
  if (failures == 0) std::puts("PokemonExtrasSaveCopyTest passed");
  return failures == 0 ? 0 : 1;
}
