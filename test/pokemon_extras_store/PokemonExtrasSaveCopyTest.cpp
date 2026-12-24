// The copy of the game made before a firmware update: complete and identical or
// reported, the newest five kept, and nothing outside its own folder written.
// Then putting one back: identical, the current game copied first, and a failed
// file reported.

#include <HalStorage.h>

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <map>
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
using pokemon::listPokemonSaveCopies;
using pokemon::restorePokemonSave;
using pokemon::SaveCopy;
using pokemon::SaveCopyTime;
using pokemon::SaveRestoreReport;
using pokemon::SaveRestoreResult;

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

const SaveCopyTime LATER{2026, 12, 24, 9, 5};
const std::string LATER_FOLDER = "20261224-0905-2.1.0-dev+extras";
const std::string LIVE = "/.crosspoint/";

// The game's own files, by name.
std::map<std::string, Bytes> liveGame() {
  std::map<std::string, Bytes> game;
  for (const std::string& name : SAVE_FILES) {
    const auto file = Storage.files().find(LIVE + name);
    if (file != Storage.files().end()) game[name] = file->second;
  }
  return game;
}

std::map<std::string, Bytes> gameIn(const std::string& folder) {
  std::map<std::string, Bytes> game;
  const std::string prefix = ROOT + folder + "/";
  for (const auto& file : Storage.files()) {
    if (file.first.rfind(prefix, 0) == 0) game[file.first.substr(prefix.size())] = file.second;
  }
  return game;
}

std::map<std::string, Bytes> otherFiles() {
  std::map<std::string, Bytes> files = filesOutsideTheCopies();
  for (const std::string& name : SAVE_FILES) files.erase(LIVE + name);
  return files;
}

// Every file of the game changes, in size too.
void playOn() {
  for (size_t index = 0; index < SAVE_FILES.size(); ++index) put(LIVE + SAVE_FILES[index], contentsFor(index + 101));
}

void aRestoredGameIsIdentical() {
  setUpCard();
  const auto old = liveGame();
  CHECK(copyPokemonSave(&NOW, VERSION));
  playOn();
  const auto current = liveGame();
  const auto others = otherFiles();
  CHECK(current != old);

  Storage.forgetWrittenPaths();
  const SaveRestoreReport report = restorePokemonSave(NOW_FOLDER, &LATER, VERSION);
  CHECK(report.result == SaveRestoreResult::Restored);
  CHECK(report.failedFile.empty());
  CHECK(report.gameBefore.folder == LATER_FOLDER);
  CHECK(liveGame() == old);
  CHECK(gameIn(LATER_FOLDER) == current);  // the current game was copied first
  CHECK(gameIn(NOW_FOLDER) == old);
  CHECK(otherFiles() == others);
  // Nothing but the game's own files and the copies was even opened for writing.
  for (const std::string& path : Storage.writtenPaths()) {
    const bool ownFile = path.rfind(LIVE, 0) == 0 &&
                         std::find(SAVE_FILES.begin(), SAVE_FILES.end(), path.substr(LIVE.size())) != SAVE_FILES.end();
    CHECK(ownFile || path.rfind(ROOT, 0) == 0);
  }

  // And back again, from the copy the restore made.
  const SaveCopyTime last{2026, 12, 25, 9, 5};
  CHECK(restorePokemonSave(LATER_FOLDER, &last, VERSION).result == SaveRestoreResult::Restored);
  CHECK(liveGame() == current);
}

void onlyGameFilesInTheCopyAreRestored() {
  setUpCard();
  const auto old = liveGame();
  CHECK(copyPokemonSave(&NOW, VERSION));
  put(ROOT + NOW_FOLDER + "/global_stats.bin", {9});
  put(ROOT + NOW_FOLDER + "/._pokemon-a.bin", {9});
  put(ROOT + NOW_FOLDER + "/pokemon-b.bin/pokemon-a.bin", {9});
  Storage.remove((ROOT + NOW_FOLDER + "/pokemon-b.bin").c_str());
  const auto others = otherFiles();
  CHECK(restorePokemonSave(NOW_FOLDER, &LATER, VERSION).result == SaveRestoreResult::Restored);
  CHECK(otherFiles() == others);
  auto expected = old;
  expected.erase("pokemon-b.bin");
  CHECK(liveGame() == expected);
}

// A file the copy does not have goes away: the game would take a newer one for
// the current save. It stays in the copy made first.
void aCopyWithoutTheExtrasFileRestores() {
  setUpCard();
  CHECK(Storage.remove("/.crosspoint/pokemon-extras-a.bin"));
  CHECK(Storage.remove("/.crosspoint/pokemon-extras-b.bin"));
  const auto old = liveGame();
  CHECK(copyPokemonSave(&NOW, VERSION));
  playOn();
  const auto current = liveGame();
  CHECK(restorePokemonSave(NOW_FOLDER, &LATER, VERSION).result == SaveRestoreResult::Restored);
  CHECK(liveGame() == old);
  CHECK(gameIn(LATER_FOLDER) == current);

  // The other way round: the card has no game, or not even the folder for it.
  for (const bool wholeFolder : {false, true}) {
    for (const std::string& name : SAVE_FILES) Storage.remove((LIVE + name).c_str());
    if (wholeFolder) Storage.removeDir("/.crosspoint");
    const auto copies = copyFolders();
    const SaveRestoreReport report = restorePokemonSave(NOW_FOLDER, &LATER, VERSION);
    CHECK(report.result == SaveRestoreResult::Restored);
    CHECK(report.gameBefore.folder.empty());
    CHECK(liveGame() == old);
    CHECK(copyFolders() == copies);
  }
}

// The file is named, and both copies are still there and right.
template <typename Fail>
void checkFailedFile(const std::string& name, Fail&& fail) {
  setUpCard();
  const auto old = liveGame();
  CHECK(copyPokemonSave(&NOW, VERSION));
  playOn();
  put(LIVE + "pokemon-new-a.bin", {7});  // not in the copy
  const auto current = gameIn(NOW_FOLDER).size() + 1;
  const auto playedOn = liveGame();
  const auto others = [] {
    auto files = otherFiles();
    files.erase(LIVE + "pokemon-new-a.bin");
    return files;
  };
  const auto before = others();
  fail();
  const SaveRestoreReport report = restorePokemonSave(NOW_FOLDER, &LATER, VERSION);
  CHECK(report.result == SaveRestoreResult::FileFailed);
  CHECK(report.failedFile == name);
  CHECK(report.gameBefore.folder == LATER_FOLDER);
  auto fresh = gameIn(LATER_FOLDER);
  CHECK(fresh.size() == current);
  CHECK(fresh.erase("pokemon-new-a.bin") == 1);
  CHECK(fresh == playedOn);
  CHECK(gameIn(NOW_FOLDER) == old);
  CHECK(others() == before);

  // Once the card works again, that copy brings the game back.
  Storage.clearWriteLimit();
  Storage.setFailRemove(false);
  const SaveCopyTime last{2026, 12, 25, 9, 5};
  CHECK(restorePokemonSave(LATER_FOLDER, &last, VERSION).result == SaveRestoreResult::Restored);
  CHECK(liveGame() == playedOn);
}

void aFailedFileIsReported() {
  // Wrong on the card, first file and a later one. Files go in name order here.
  checkFailedFile("pokemon-a.bin", [] { Storage.setCorruptNextWrite("/.crosspoint/pokemon-a.bin", 3); });
  checkFailedFile("pokemon-moves-b.bin", [] { Storage.setCorruptNextWrite("/.crosspoint/pokemon-moves-b.bin", 700); });
  // The card is full right after the current game was copied.
  checkFailedFile("pokemon-a.bin", [] {
    size_t bytes = LATER_FOLDER.size();  // the note of a restore under way
    for (const auto& file : Storage.files()) {
      if (file.first.rfind("/.crosspoint/pokemon-", 0) == 0 && file.first.ends_with(".bin"))
        bytes += file.second.size();
    }
    Storage.setWriteLimit(bytes);
  });
  // The file that is not in the copy cannot be taken away.
  checkFailedFile("pokemon-new-a.bin", [] { Storage.setFailRemove(true); });
}

// The game from before the first try stays, is the one named, and brings the game
// back, however often a restore fails.
void failedRestoresInARowKeepTheGameFromBefore() {
  const std::string note = ROOT + "restoring.txt";
  setUpCard();
  for (int day = 1; day <= 5; ++day) {
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
    playOn();
    put(LIVE + "pokemon-a.bin", {static_cast<uint8_t>(day)});
  }
  const auto good = liveGame();
  const std::string before = "20261223-0905-2.1.0";
  std::set<std::string> afterTwo;
  for (int attempt = 0; attempt < 8; ++attempt) {
    Storage.setCorruptNextWrite("/.crosspoint/pokemon-moves-b.bin", 700);
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(23 + attempt), 9, 5};
    const SaveRestoreReport report = restorePokemonSave("20261201-0800-2.1.0", &time, "2.1.0");
    CHECK(report.result == SaveRestoreResult::FileFailed);
    CHECK(report.gameBefore.folder == before);
    CHECK(report.gameBefore.dated && report.gameBefore.time.day == 23);
    CHECK(gameIn(before) == good);
    CHECK(Storage.exists(note.c_str()));
    // The mix is copied once, and then not again.
    if (attempt == 1) afterTwo = copyFolders();
    if (attempt > 1) CHECK(copyFolders() == afterTwo);
  }

  // Playing on and updating do not push it out either.
  for (int day = 1; day <= 7; ++day) {
    put(LIVE + "pokemon-a.bin", {static_cast<uint8_t>(day + 50)});
    const SaveCopyTime time{2027, 1, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
    CHECK(copyFolders().size() == 5);
    CHECK(gameIn(before) == good);
  }

  const SaveCopyTime last{2027, 1, 9, 9, 5};
  const SaveRestoreReport report = restorePokemonSave(before, &last, "2.1.0");
  CHECK(report.result == SaveRestoreResult::Restored);
  CHECK(liveGame() == good);
  CHECK(!Storage.exists(note.c_str()));

  // Then the next failure is about a new game again.
  playOn();
  Storage.setCorruptNextWrite("/.crosspoint/pokemon-a.bin", 0);
  const SaveCopyTime later{2027, 1, 10, 9, 5};
  CHECK(restorePokemonSave(before, &later, "2.1.0").gameBefore.folder == "20270110-0905-2.1.0");
}

// One failed restore, at the file `name`.
SaveRestoreReport failAt(const std::string& name, const std::string& folder, const int day) {
  Storage.setCorruptNextWrite((LIVE + name).c_str(), 0);
  const SaveCopyTime time{2027, 2, static_cast<uint8_t>(day), 9, 5};
  const SaveRestoreReport report = restorePokemonSave(folder, &time, "2.1.0");
  CHECK(report.result == SaveRestoreResult::FileFailed);
  CHECK(report.failedFile == name);
  return report;
}

std::string copyOfDay(const int day) {
  return std::string("202702") + (day < 10 ? "0" : "") + std::to_string(day) + "-0905-2.1.0";
}

std::vector<std::string> laterFolders(const SaveRestoreReport& report) {
  std::vector<std::string> folders;
  for (const SaveCopy& copy : report.gameLater) folders.push_back(copy.folder);
  return folders;
}

std::vector<std::string> days(std::initializer_list<int> numbers) {
  std::vector<std::string> folders;
  for (const int day : numbers) folders.push_back(copyOfDay(day));
  return folders;
}

// Enough updates to delete every copy that no note protects.
void updateOften() {
  for (int day = 1; day <= 7; ++day) {
    const SaveCopyTime time{2027, 3, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
  }
}

void noNotesAreLeft() {
  for (const char* note : {"restoring.txt", "restoring-later.txt", "restoring-later-2.txt", "restoring-later-8.txt",
                           "restoring-mix.txt"}) {
    CHECK(!Storage.exists((ROOT + note).c_str()));
  }
}

void playingOnAfterAFailureNamesBothCopies() {
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  playOn();
  const auto first = liveGame();
  CHECK(failAt("pokemon-b.bin", "20261223-0905-2.1.0", 1).gameLater.empty());

  put(LIVE + "pokemon-a.bin", {1, 2, 3});  // weeks of playing
  const auto latest = liveGame();
  SaveRestoreReport report = failAt("pokemon-b.bin", "20261223-0905-2.1.0", 2);
  CHECK(report.gameBefore.folder == copyOfDay(1));
  CHECK(laterFolders(report) == days({2}));
  // Failing again without playing names the same two.
  for (int day = 3; day <= 6; ++day) {
    report = failAt("pokemon-b.bin", "20261223-0905-2.1.0", day);
    CHECK(report.gameBefore.folder == copyOfDay(1));
    CHECK(laterFolders(report) == days({2}));
  }
  // Updates delete neither.
  for (int day = 1; day <= 7; ++day) {
    const SaveCopyTime time{2027, 3, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
  }
  CHECK(copyFolders().size() == 5);
  CHECK(gameIn(copyOfDay(1)) == first);
  CHECK(gameIn(copyOfDay(2)) == latest);
  const SaveCopyTime last{2027, 4, 1, 8, 0};
  CHECK(restorePokemonSave(copyOfDay(2), &last, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(liveGame() == latest);
  noNotesAreLeft();
}

// A power cut leaves no fingerprint: the first copy is still the one named first,
// and the copy of what is there now is noted next to the later one.
void aPowerCutKeepsTheNotedCopies() {
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  playOn();
  failAt("pokemon-b.bin", "20261223-0905-2.1.0", 1);
  put(LIVE + "pokemon-a.bin", {1, 2, 3});
  failAt("pokemon-b.bin", "20261223-0905-2.1.0", 2);
  Storage.remove((ROOT + "restoring-mix.txt").c_str());
  put(LIVE + "pokemon-hof-a.bin", {4});
  const SaveRestoreReport report = failAt("pokemon-b.bin", "20261223-0905-2.1.0", 3);
  CHECK(report.gameBefore.folder == copyOfDay(1));
  CHECK(laterFolders(report) == days({2, 3}));
}

// Opening the game after real play changes a file too. The copy with the play
// stays named and protected, whichever of the two changes came first.
void laterSmallChangesKeepTheRealPlay() {
  const std::string source = "20261223-0905-2.1.0";
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  playOn();
  failAt("pokemon-b.bin", source, 1);
  put(LIVE + "pokemon-hof-a.bin", {1});  // only opened
  failAt("pokemon-b.bin", source, 2);
  put(LIVE + "pokemon-a.bin", {1, 2, 3});  // weeks of playing
  const auto played = liveGame();
  CHECK(laterFolders(failAt("pokemon-b.bin", source, 3)) == days({2, 3}));
  put(LIVE + "pokemon-hof-a.bin", {2});
  const SaveRestoreReport report = failAt("pokemon-b.bin", source, 4);
  CHECK(report.gameBefore.folder == copyOfDay(1));
  CHECK(laterFolders(report) == days({2, 3, 4}));

  updateOften();
  CHECK(copyFolders().size() == 5);
  CHECK(gameIn(copyOfDay(3)) == played);

  Storage.setUnreadableFile((ROOT + "restoring-later-2.txt").c_str());
  const auto before = Storage.files();
  const SaveCopyTime last{2027, 4, 1, 8, 0};
  CHECK(restorePokemonSave(copyOfDay(3), &last, "2.1.0").result == SaveRestoreResult::CardUnreadable);
  CHECK(Storage.files() == before);
  Storage.setUnreadableFile("");
  CHECK(restorePokemonSave(copyOfDay(3), &last, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(liveGame() == played);
  noNotesAreLeft();
}

// Failed tries with changes until no note is free. A restore that would leave the
// current files without a protected copy then writes none of them. The noted
// copies all stay, and a copy before an update is still made and kept.
void manyFailedTriesKeepEveryNotedCopy() {
  const std::string source = "20261223-0905-2.1.0";
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  SaveRestoreReport report;
  for (int day = 1; day <= 9; ++day) {
    put(LIVE + "pokemon-a.bin", {static_cast<uint8_t>(day)});
    report = failAt("pokemon-b.bin", source, day);
    CHECK(report.gameBefore.folder == copyOfDay(1));
  }
  CHECK(laterFolders(report) == days({2, 3, 4, 5, 6, 7, 8, 9}));
  // The leftovers of the last try need no note.
  CHECK(laterFolders(failAt("pokemon-b.bin", source, 10)) == days({2, 3, 4, 5, 6, 7, 8, 9}));

  put(LIVE + "pokemon-a.bin", {11});  // played since
  const auto played = liveGame();
  const auto before = Storage.files();
  for (int day = 11; day <= 12; ++day) {
    const SaveCopyTime time{2027, 2, static_cast<uint8_t>(day), 9, 5};
    CHECK(restorePokemonSave(source, &time, "2.1.0").result == SaveRestoreResult::NoNoteLeft);
    CHECK(liveGame() == played);
  }
  // Only the new copy was added, and it may have taken an unnoted copy's place.
  for (const auto& file : before) {
    if (file.first.rfind(LIVE, 0) == 0 || file.first.rfind(ROOT + "restoring", 0) == 0) {
      CHECK(Storage.files().count(file.first) == 1 && Storage.files().at(file.first) == file.second);
    }
  }
  CHECK(gameIn(copyOfDay(11)) == played);

  updateOften();
  for (int day = 1; day <= 9; ++day) CHECK(copyFolders().count(copyOfDay(day)) == 1);
  CHECK(copyFolders().count("20270307-0800-2.1.0") == 1);
  CHECK(copyFolders().size() == 10);
  // The computer route takes the notes away, and the reader restores again.
  for (const auto& file : before) {
    if (file.first.rfind(ROOT + "restoring", 0) == 0) Storage.remove(file.first.c_str());
  }
  const SaveCopyTime last{2027, 4, 1, 8, 0};
  CHECK(restorePokemonSave(copyOfDay(9), &last, "2.1.0").result == SaveRestoreResult::Restored);
  noNotesAreLeft();
}

// The live folder has only side files: the main save was lost.
void aLostMainSaveCanBeRestored() {
  const auto loseMainSave = [] {
    setUpCard();
    for (int day = 1; day <= 5; ++day) {
      const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
      CHECK(copyPokemonSave(&time, "2.1.0"));
    }
    Storage.remove((LIVE + "pokemon-a.bin").c_str());
    Storage.remove((LIVE + "pokemon-b.bin").c_str());
  };
  setUpCard();
  const auto good = liveGame();
  loseMainSave();
  CHECK(restorePokemonSave("20261203-0800-2.1.0", &NOW, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(liveGame() == good);
  noNotesAreLeft();

  // A copy without a main save is never called the game from before, and retries
  // take at most two places: the side files, then the mix.
  loseMainSave();
  std::set<std::string> afterTwo;
  for (int day = 1; day <= 6; ++day) {
    const SaveRestoreReport report = failAt("pokemon-b.bin", "20261203-0800-2.1.0", day);
    CHECK(report.gameBefore.folder.empty() && report.gameLater.empty());
    if (day == 2) afterTwo = copyFolders();
    if (day > 2) CHECK(copyFolders() == afterTwo);
  }
  CHECK(gameIn("20261205-0800-2.1.0") == good);
  CHECK(restorePokemonSave("20261205-0800-2.1.0", &NOW, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(liveGame() == good);
}

// A card with a copy and no game, on which one restore has failed partway.
void failOnAnEmptyCard() {
  setUpCard();
  CHECK(copyPokemonSave(&NOW, "2.1.0"));
  for (const std::string& name : SAVE_FILES) Storage.remove((LIVE + name).c_str());
  const SaveRestoreReport report = failAt("pokemon-moves-b.bin", "20261223-0905-2.1.0", 1);
  CHECK(report.gameBefore.folder.empty() && report.gameLater.empty());
}

void leftoversOnAnEmptyCardAreNotAGame() {
  failOnAnEmptyCard();
  for (int day = 2; day <= 4; ++day) {
    const SaveRestoreReport report = failAt("pokemon-moves-b.bin", "20261223-0905-2.1.0", day);
    CHECK(report.gameBefore.folder.empty() && report.gameLater.empty());
  }
}

// Just opening the game can change a side file. The leftovers are then copied and
// protected, but never called the game from before.
void aSmallChangeOnAnEmptyCardMakesNoGameFromBefore() {
  failOnAnEmptyCard();
  put(LIVE + "pokemon-hof-a.bin", {4});
  const auto leftovers = liveGame();
  for (int day = 2; day <= 4; ++day) {
    const SaveRestoreReport report = failAt("pokemon-moves-b.bin", "20261223-0905-2.1.0", day);
    CHECK(report.gameBefore.folder.empty());
    CHECK(laterFolders(report) == days({2}));
  }
  updateOften();
  CHECK(gameIn(copyOfDay(2)) == leftovers);
  const SaveCopyTime last{2027, 4, 1, 8, 0};
  CHECK(restorePokemonSave(copyOfDay(2), &last, "2.1.0").result == SaveRestoreResult::Restored);
  noNotesAreLeft();
}

// A power cut leaves no fingerprint. What was played since is still protected.
void playingOnAfterAPowerCutIsProtected() {
  failOnAnEmptyCard();
  Storage.remove((ROOT + "restoring-mix.txt").c_str());
  playOn();
  const auto played = liveGame();
  const SaveRestoreReport report = failAt("pokemon-moves-b.bin", "20261223-0905-2.1.0", 2);
  CHECK(report.gameBefore.folder.empty());
  CHECK(laterFolders(report) == days({2}));
  updateOften();
  CHECK(gameIn(copyOfDay(2)) == played);
  const SaveCopyTime last{2027, 4, 1, 8, 0};
  CHECK(restorePokemonSave(copyOfDay(2), &last, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(liveGame() == played);
  noNotesAreLeft();
}

// What an unreadable note protects may be the oldest copy: nothing is deleted, and
// a restore stops before it writes.
void anUnreadableNoteStopsEverything() {
  const std::string source = "20261223-0905-2.1.0";
  const auto check = [&](auto&& fail) {
    setUpCard();
    CHECK(copyPokemonSave(&NOW, "2.1.0"));
    playOn();
    failAt("pokemon-b.bin", source, 1);
    put(LIVE + "pokemon-a.bin", {1, 2, 3});
    failAt("pokemon-b.bin", source, 2);
    put(LIVE + "pokemon-a.bin", {3, 2, 1});
    fail();
    const auto before = Storage.files();
    CHECK(restorePokemonSave(source, &LATER, "2.1.0").result == SaveRestoreResult::CardUnreadable);
    CHECK(Storage.files() == before);
    const auto folders = copyFolders();
    for (int day = 1; day <= 6; ++day) {
      const SaveCopyTime time{2027, 3, static_cast<uint8_t>(day), 8, 0};
      CHECK(copyPokemonSave(&time, "2.1.0"));
    }
    CHECK(copyFolders().size() == folders.size() + 6);
  };
  check([] { Storage.setUnreadableFile((ROOT + "restoring.txt").c_str()); });
  check([] { Storage.setUnreadableFile((ROOT + "restoring-later.txt").c_str()); });
  check([] { Storage.setUnreadableName((ROOT + "restoring.txt").c_str()); });
  check([] { Storage.setFailDirectoryListing((ROOT + copyOfDay(1)).c_str()); });
}

// A note that names no copy on the card is not believed.
void aNoteWithoutItsCopyIsIgnored() {
  for (const std::string& text :
       {std::string("20260101-0000-gone"), std::string("../.crosspoint"), std::string(), std::string(400, 'x')}) {
    setUpCard();
    CHECK(copyPokemonSave(&NOW, VERSION));
    playOn();
    put(ROOT + "restoring.txt", Bytes(text.begin(), text.end()));
    Storage.setCorruptNextWrite("/.crosspoint/pokemon-a.bin", 0);
    CHECK(restorePokemonSave(NOW_FOLDER, &LATER, VERSION).gameBefore.folder == LATER_FOLDER);
  }
}

void nothingChangesUnlessTheCurrentGameIsSaved() {
  const auto check = [](auto&& fail, const SaveRestoreResult expected) {
    setUpCard();
    CHECK(copyPokemonSave(&NOW, VERSION));
    playOn();
    fail();
    const auto before = Storage.files();
    CHECK(restorePokemonSave(NOW_FOLDER, &LATER, VERSION).result == expected);
    CHECK(Storage.files() == before);
  };
  using enum SaveRestoreResult;
  check([] { Storage.setWriteLimit(100); }, CurrentGameNotSaved);
  check([] { Storage.setFailRename(true); }, CurrentGameNotSaved);
  check([] { Storage.setFailDirectoryListing("/.crosspoint"); }, CurrentGameNotSaved);
  // A copy that is gone, unreadable, or would leave the game without a save.
  check([] { Storage.removeDir((ROOT + NOW_FOLDER).c_str()); }, CopyUnusable);
  check([] { Storage.setFailRead(true); }, CopyUnusable);
  check([] { Storage.setUnreadableFile((ROOT + NOW_FOLDER + "/pokemon-moves-b.bin").c_str()); }, CopyUnusable);
  check([] { Storage.setFailDirectoryListing((ROOT + NOW_FOLDER).c_str()); }, CopyUnusable);
  check([] { Storage.setUnreadableName((ROOT + NOW_FOLDER + "/pokemon-moves-a.bin").c_str()); }, CopyUnusable);
  check(
      [] {
        Storage.remove((ROOT + NOW_FOLDER + "/pokemon-a.bin").c_str());
        Storage.remove((ROOT + NOW_FOLDER + "/pokemon-b.bin").c_str());
      },
      CopyUnusable);
  for (const char* folder : {"", "unfinished", "my own copy", "../.crosspoint"}) {
    CHECK(restorePokemonSave(folder, &LATER, VERSION).result == CopyUnusable);
  }
}

void theRestoredCopyIsNeverDeleted() {
  setUpCard();
  const auto oldest = liveGame();
  for (int day = 1; day <= 5; ++day) {
    const SaveCopyTime time{2026, 12, static_cast<uint8_t>(day), 8, 0};
    CHECK(copyPokemonSave(&time, "2.1.0"));
    playOn();
  }
  put(LIVE + "pokemon-a.bin", {5});  // not the same as in the newest copy
  // The oldest of five: the next oldest goes instead, and five are left.
  CHECK(restorePokemonSave("20261201-0800-2.1.0", &NOW, "2.1.0").result == SaveRestoreResult::Restored);
  CHECK(copyFolders() == (std::set<std::string>{"20261201-0800-2.1.0", "20261203-0800-2.1.0", "20261204-0800-2.1.0",
                                                "20261205-0800-2.1.0", "20261223-0905-2.1.0"}));
  CHECK(liveGame() == oldest);
  CHECK(gameIn("20261201-0800-2.1.0") == oldest);
}

void theCopiesAreListedNewestFirst() {
  std::vector<SaveCopy> copies(1);
  Storage.clear();
  CHECK(listPokemonSaveCopies(copies) && copies.empty());

  setUpCard();
  put(ROOT + "my own copy/pokemon-a.bin", {9});
  put(ROOT + "unfinished/pokemon-a.bin", {9});
  put(ROOT + "20250101-0000-a file.txt", {9});
  put(ROOT + "20261223-0960-2.1.0/pokemon-a.bin", {9});  // counted up from 09:59
  CHECK(copyPokemonSave(&LATER, VERSION));
  put(ROOT + "00000000-0012-2.1.0.3/pokemon-a.bin", {9});
  CHECK(listPokemonSaveCopies(copies));
  CHECK(copies.size() == 3);
  if (copies.size() != 3) return;
  CHECK(copies[0].folder == LATER_FOLDER && copies[0].version == VERSION && copies[0].dated);
  CHECK(copies[0].time.year == 2026 && copies[0].time.month == 12 && copies[0].time.day == 24);
  CHECK(copies[0].time.hour == 9 && copies[0].time.minute == 5);
  CHECK(copies[1].dated && copies[1].time.hour == 10 && copies[1].time.minute == 0);
  CHECK(!copies[2].dated && copies[2].number == 12 && copies[2].version == "2.1.0.3");

  Storage.setFailDirectoryListing("/.crosspoint-backups");
  CHECK(!listPokemonSaveCopies(copies) && copies.empty());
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
  aRestoredGameIsIdentical();
  onlyGameFilesInTheCopyAreRestored();
  aCopyWithoutTheExtrasFileRestores();
  aFailedFileIsReported();
  failedRestoresInARowKeepTheGameFromBefore();
  aNoteWithoutItsCopyIsIgnored();
  playingOnAfterAFailureNamesBothCopies();
  aPowerCutKeepsTheNotedCopies();
  laterSmallChangesKeepTheRealPlay();
  manyFailedTriesKeepEveryNotedCopy();
  aLostMainSaveCanBeRestored();
  leftoversOnAnEmptyCardAreNotAGame();
  aSmallChangeOnAnEmptyCardMakesNoGameFromBefore();
  playingOnAfterAPowerCutIsProtected();
  anUnreadableNoteStopsEverything();
  nothingChangesUnlessTheCurrentGameIsSaved();
  theRestoredCopyIsNeverDeleted();
  theCopiesAreListedNewestFirst();
  if (failures == 0) std::puts("PokemonExtrasSaveCopyTest passed");
  return failures == 0 ? 0 : 1;
}
