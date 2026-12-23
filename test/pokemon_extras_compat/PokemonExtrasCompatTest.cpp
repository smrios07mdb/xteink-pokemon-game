// docs/extras/SAVE-SAFETY.md R10: the main save stays upstream-readable.
//
// Starts from a v11 save, runs every extras operation that exists so far
// through the host-test service and the extras store, then decodes the main
// save with the upstream codec (PokemonStoreCodec, PokemonTypes - unchanged
// in this fork, R1) and asserts that the version is still 11, the state is
// still 437 bytes, and validateState()/validateRecord() pass for every record.
//
// The fixture save is built here through the unmodified PokemonStore. To run
// the same checks on a real save (the PLAN M1 exit gate), point
// CROSSINK_EXTRAS_COMPAT_SAVE_DIR at a COPY of a `.crosspoint` folder: the
// test reads that folder's pokemon-*.bin files into the in-memory storage stub
// and never writes to disk. CROSSINK_EXTRAS_COMPAT_CHECK_ONLY=1 only decodes
// the folder's main save (no operations), for checking a save after a
// simulator session.
//
// Extend this test with every extras operation each milestone adds.

#include <HalStorage.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "PokemonExtras.h"
#include "PokemonExtrasAwards.h"
#include "PokemonExtrasBoss.h"
#include "PokemonExtrasEggs.h"
#include "PokemonExtrasKindle.h"
#include "PokemonExtrasPostGame.h"
#include "PokemonExtrasQuests.h"
#include "PokemonExtrasRules.h"
#include "PokemonExtrasSafari.h"
#include "PokemonExtrasTrade.h"
#include "PokemonStoreCodec.h"
#include "pokemon/PokemonBattleStore.h"
#include "pokemon/PokemonExtrasHooks.h"
#include "pokemon/PokemonExtrasStore.h"
#include "pokemon/PokemonHallOfFameStore.h"
#include "pokemon/PokemonIvEvStore.h"
#include "pokemon/PokemonMovesetStore.h"
#include "pokemon/PokemonService.h"
#include "pokemon/PokemonStore.h"

namespace {

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

constexpr const char* MAIN_SAVE_PATHS[] = {"/.crosspoint/pokemon-a.bin", "/.crosspoint/pokemon-b.bin"};
// Every upstream Pokemon side file (SAVE-SAFETY "What must stay untouched").
constexpr const char* UPSTREAM_SAVE_FILES[] = {
    "pokemon-a.bin",        "pokemon-b.bin",        "pokemon-moves-a.bin", "pokemon-moves-b.bin",
    "pokemon-battle-a.bin", "pokemon-battle-b.bin", "pokemon-ivev-a.bin",  "pokemon-ivev-b.bin",
    "pokemon-hof-a.bin",    "pokemon-hof-b.bin",
};
constexpr const char* EXTRAS_PATHS[] = {"/.crosspoint/pokemon-extras-a.bin", "/.crosspoint/pokemon-extras-b.bin"};

uint32_t zeroRandom(void*, uint32_t) { return 0; }
uint32_t fixedEntropy() { return 0x2468ACE1U; }

std::string devicePath(const char* name) { return std::string("/.crosspoint/") + name; }

std::vector<uint8_t> readStub(const std::string& path) {
  FsFile file = Storage.open(path.c_str(), O_RDONLY);
  if (!file) return {};
  std::vector<uint8_t> bytes(static_cast<size_t>(file.fileSize64()));
  if (!bytes.empty()) file.read(bytes.data(), bytes.size());
  file.close();
  return bytes;
}

void writeStub(const std::string& path, const std::vector<uint8_t>& bytes) {
  FsFile file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
  if (!bytes.empty()) file.write(bytes.data(), bytes.size());
  file.close();
}

std::map<std::string, std::vector<uint8_t>> snapshotUpstreamFiles() {
  std::map<std::string, std::vector<uint8_t>> files;
  for (const char* name : UPSTREAM_SAVE_FILES) {
    const std::string path = devicePath(name);
    if (Storage.exists(path.c_str())) files[path] = readStub(path);
  }
  return files;
}

uint32_t read32(const uint8_t* bytes) {
  return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8U) |
         (static_cast<uint32_t>(bytes[2]) << 16U) | (static_cast<uint32_t>(bytes[3]) << 24U);
}

// Decodes one main-save slot with the upstream codec only (no PokemonStore).
// Returns false if the slot is absent.
bool checkMainSaveSlot(const char* path) {
  if (!Storage.exists(path)) return false;
  const std::vector<uint8_t> file = readStub(path);
  CHECK(file.size() >= pokemon::POKEMON_SNAPSHOT_HEADER_BYTES + pokemon::POKEMON_SNAPSHOT_CRC_BYTES);
  if (file.size() < pokemon::POKEMON_SNAPSHOT_HEADER_BYTES + pokemon::POKEMON_SNAPSHOT_CRC_BYTES) return true;

  pokemon::HeaderBytes headerBytes{};
  std::copy_n(file.begin(), headerBytes.size(), headerBytes.begin());
  pokemon::SnapshotHeader header{};
  CHECK(pokemon::decodeSnapshotHeader(headerBytes, header) == pokemon::HeaderDecodeResult::Ready);
  CHECK(header.version == 11);
  CHECK(pokemon::POKEMON_SNAPSHOT_VERSION == 11);
  CHECK(pokemon::snapshotStateBytes(header.version) == 437);
  CHECK(pokemon::POKEMON_STATE_BYTES == 437);
  CHECK(file.size() == pokemon::snapshotFileBytes(header));
  if (header.version != 11 || file.size() != pokemon::snapshotFileBytes(header)) return true;

  size_t offset = pokemon::POKEMON_SNAPSHOT_HEADER_BYTES;
  pokemon::PokemonState state{};
  CHECK(pokemon::decodeState(file.data() + offset, 437, header.version, state));
  CHECK(pokemon::validateState(state));
  CHECK(state.sequence == header.sequence);
  offset += 437;
  for (uint32_t index = 0; index < header.recordCount; ++index) {
    pokemon::RecordBytes recordBytes{};
    std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(offset), recordBytes.size(), recordBytes.begin());
    pokemon::PokemonRecord record{};
    CHECK(pokemon::decodeRecord(recordBytes, record));
    CHECK(pokemon::validateRecord(record));
    offset += pokemon::POKEMON_RECORD_BYTES;
  }
  const uint32_t crc = pokemon::finishSnapshotCrc32(
      pokemon::updateSnapshotCrc32(pokemon::POKEMON_SNAPSHOT_CRC32_INITIAL, file.data(), offset));
  CHECK(read32(file.data() + offset) == crc);
  return true;
}

void checkMainSave() {
  int slots = 0;
  for (const char* path : MAIN_SAVE_PATHS) slots += checkMainSaveSlot(path) ? 1 : 0;
  CHECK(slots > 0);
}

// The v11 fixture: a starter plus two catches, written by the unmodified store.
void buildFixtureSave() {
  pokemon::PokemonStore store;
  CHECK(store.begin() == pokemon::StoreBeginResult::Empty);
  pokemon::PokemonState state{};
  const auto append = [&](const uint32_t recordId, const uint16_t speciesId, const pokemon::Origin origin) {
    pokemon::PokemonRecord record{};
    record.recordId = recordId;
    record.totalXp = pokemon::xpRequired(5);
    record.speciesId = speciesId;
    record.caughtLevel = 5;
    record.gender = pokemon::Gender::Female;
    record.origin = origin;
    CHECK(pokemon::markSpecies(state.seenSpecies, speciesId));
    CHECK(pokemon::markSpecies(state.caughtSpecies, speciesId));
    state.partyRecordIds[recordId - 1] = recordId;
    CHECK(store.commit(state, pokemon::RecordMutation{recordId, record, pokemon::RecordMutationKind::Append}));
  };
  append(1, 25, pokemon::Origin::Starter);
  append(2, 16, pokemon::Origin::Caught);
  append(3, 19, pokemon::Origin::Caught);
}

bool loadSaveDirectory(const char* directory) {
  bool foundMain = false;
  for (const char* name : UPSTREAM_SAVE_FILES) {
    std::ifstream input(std::string(directory) + "/" + name, std::ios::binary);
    if (!input) continue;
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    writeStub(devicePath(name), bytes);
    foundMain = foundMain || std::string(name).rfind("pokemon-a", 0) == 0 || std::string(name).rfind("pokemon-b", 0) == 0;
  }
  return foundMain;
}

// What the streak rules see in place of the firmware's reading statistics.
pokemon::extras::StreakInput testStreak{};
pokemon::extras::StreakInput testStreakSource() { return testStreak; }

size_t countEncounters(const pokemon::PokemonState& state) {
  size_t count = 0;
  for (const pokemon::PendingEvent& event : state.pendingEvents) {
    count += event.kind == pokemon::PendingEventKind::Encounter ? 1 : 0;
  }
  return count;
}

// M2 (docs/extras/M2-HOOKS.md): the streak bonus, the streak milestone
// encounter and Day Care XP, all through PokemonService::creditMinutes(), plus
// the Day Care slot being cleared on withdraw and release. `fixture` is false
// for a real save, where the party, the queue and the levels are whatever the
// player has: the checks then adapt, and nothing is released.
void runM2Operations(const bool fixture) {
  using pokemon::ServiceStatus;
  using pokemon::extras::DayCareSendResult;
  using pokemon::extras::Feature;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();  // the M1 block wrote the files through its own store object
  CHECK(extrasStore.setFeatureEnabled(Feature::Streaks, true));
  CHECK(extrasStore.setFeatureEnabled(Feature::DayCare, true));
  pokemon::setExtrasStreakInputSource(testStreakSource);

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const uint32_t leaderId = snapshot.party[0].recordId;
  const auto recordOf = [&](const uint32_t recordId) {
    pokemon::PokemonRecord record{};
    CHECK(service.readRecord(recordId, record) == ServiceStatus::Ok);
    return record;
  };
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };

  // --- Streak bonus: a 6-day streak is +30%, so 10 minutes grant 10 + 3 XP.
  {
    testStreak = {true, 6, 20000};
    const uint32_t xpBefore = recordOf(leaderId).totalXp;
    CHECK(service.creditMinutes(10, 40));
    if (xpBefore + 13U <= pokemon::MAXIMUM_TOTAL_XP) CHECK(recordOf(leaderId).totalXp == xpBefore + 13U);
    std::printf("  streak bonus: 10 minutes at a 6-day streak gave the lead %lu XP\n",
                static_cast<unsigned long>(recordOf(leaderId).totalXp - xpBefore));
    CHECK(extrasStore.state().streakXpRemainderPermille == 0);
    // 1 minute at +30% is 0.3 XP: nothing granted yet, the fraction is kept.
    const uint32_t xpMid = recordOf(leaderId).totalXp;
    CHECK(service.creditMinutes(1, 40));
    if (xpMid + 1U <= pokemon::MAXIMUM_TOTAL_XP) CHECK(recordOf(leaderId).totalXp == xpMid + 1U);
    CHECK(extrasStore.state().streakXpRemainderPermille == 300);
    checkMainSave();
  }

  // --- No clock: no bonus, and the remainder is left alone.
  {
    testStreak = {};
    const uint32_t xpBefore = recordOf(leaderId).totalXp;
    CHECK(service.creditMinutes(1, 40));
    if (xpBefore + 1U <= pokemon::MAXIMUM_TOTAL_XP) CHECK(recordOf(leaderId).totalXp == xpBefore + 1U);
    CHECK(extrasStore.state().streakXpRemainderPermille == 300);
    CHECK(extrasStore.state().lastRewardedStreakMilestone == 0);
  }

  // --- Milestone: day 7 queues one ordinary wild Encounter, once.
  {
    testStreak = {true, 7, 20001};
    const pokemon::PokemonState before = stateNow();
    const bool room = pokemon::extras::hasEncounterRoom(before);
    CHECK(service.creditMinutes(1, 40));
    const pokemon::PokemonState after = stateNow();
    std::printf("  streak milestone: room in the queue %s, encounters queued %lu -> %lu, rewarded milestone %u\n",
                room ? "yes" : "no", static_cast<unsigned long>(countEncounters(before)),
                static_cast<unsigned long>(countEncounters(after)),
                static_cast<unsigned>(extrasStore.state().lastRewardedStreakMilestone));
    if (room) {
      CHECK(extrasStore.state().lastRewardedStreakMilestone == 7);
      CHECK(countEncounters(after) >= countEncounters(before) + 1);
      if (fixture) CHECK(pokemon::pendingEventCount(after) == pokemon::pendingEventCount(before) + 1);
    } else {
      CHECK(extrasStore.state().lastRewardedStreakMilestone == 0);  // retried at the next checkpoint
    }
    checkMainSave();
    // The same streak day again: no second encounter.
    const size_t pendingMid = pokemon::pendingEventCount(after);
    CHECK(service.creditMinutes(1, 40));
    if (room) {
      CHECK(pokemon::extras::dueStreakMilestone(extrasStore.state(), testStreak) == 0);
      if (fixture) CHECK(pokemon::pendingEventCount(stateNow()) == pendingMid);
    }
    checkMainSave();
  }
  testStreak = {};  // the Day Care checks below count XP without a bonus

  // --- Day Care. Needs a boxed Pokemon: the last party member is deposited,
  // or the first boxed one is used when the party has a single member.
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  uint32_t boxedId = 0;
  bool deposited = false;
  if (snapshot.partyCount > 1) {
    const uint32_t candidate = snapshot.party[snapshot.partyCount - 1U].recordId;
    if (service.depositPokemon(candidate) == ServiceStatus::Ok) {
      boxedId = candidate;
      deposited = true;
    }
  }
  if (boxedId == 0) {
    std::array<pokemon::PokemonRecord, 1> page{};
    size_t count = 0;
    if (service.readPcPage(pokemon::PcOrder::CatchDate, 0, page, count) == ServiceStatus::Ok && count > 0) {
      boxedId = page[0].recordId;
    }
  }
  if (boxedId == 0) {
    std::printf("PokemonExtrasCompatTest: no boxed Pokemon available, Day Care checks skipped\n");
  } else {
    DayCareSendResult result = DayCareSendResult::InvalidRecord;
    CHECK(service.sendToDayCare(leaderId, result) == ServiceStatus::Ok);
    CHECK(result == DayCareSendResult::InParty);
    CHECK(extrasStore.state().dayCareRecordId == 0);
    CHECK(service.sendToDayCare(boxedId, result) == ServiceStatus::Ok);
    CHECK(result == DayCareSendResult::Sent);
    CHECK(extrasStore.state().dayCareRecordId == boxedId);
    pokemon::PokemonRecord resident{};
    CHECK(service.readDayCareRecord(resident));
    CHECK(resident.recordId == boxedId);

    // 11 minutes: 5 XP for the Day Care Pokemon (never past the lead's level)
    // and the odd minute kept.
    const uint32_t residentXp = resident.totalXp;
    CHECK(service.creditMinutes(11, 40));
    const uint32_t cap = pokemon::extras::dayCareXpCap(pokemon::levelForXp(recordOf(leaderId).totalXp));
    const uint32_t expected = residentXp >= cap ? 0U : std::min<uint32_t>(5U, cap - residentXp);
    CHECK(recordOf(boxedId).totalXp == residentXp + expected);
    std::printf("  Day Care: 11 minutes gave record %lu %lu XP (cap %lu, had %lu)\n",
                static_cast<unsigned long>(boxedId), static_cast<unsigned long>(recordOf(boxedId).totalXp - residentXp),
                static_cast<unsigned long>(cap), static_cast<unsigned long>(residentXp));
    CHECK(recordOf(boxedId).totalXp <= std::max(cap, residentXp));
    CHECK(extrasStore.state().dayCareMinuteRemainder == 1);
    checkMainSave();

    // Feature off: the Pokemon stays, and earns nothing.
    CHECK(extrasStore.setFeatureEnabled(Feature::DayCare, false));
    const uint32_t pausedXp = recordOf(boxedId).totalXp;
    CHECK(service.creditMinutes(4, 40));
    CHECK(recordOf(boxedId).totalXp == pausedXp);
    CHECK(extrasStore.state().dayCareRecordId == boxedId);
    CHECK(extrasStore.setFeatureEnabled(Feature::DayCare, true));

    // Back to the Party (or taken back): the slot is cleared.
    if (deposited) {
      CHECK(service.withdrawPokemon(boxedId) == ServiceStatus::Ok);
    } else {
      CHECK(service.takeFromDayCare() == ServiceStatus::Ok);
    }
    CHECK(extrasStore.state().dayCareRecordId == 0);
    CHECK(extrasStore.state().dayCareMinuteRemainder == 0);
    CHECK(service.takeFromDayCare() == ServiceStatus::NotApplicable);
    checkMainSave();

    if (fixture && deposited) {
      // Released while in Day Care: cleared too.
      CHECK(service.depositPokemon(boxedId) == ServiceStatus::Ok);
      CHECK(service.sendToDayCare(boxedId, result) == ServiceStatus::Ok);
      CHECK(result == DayCareSendResult::Sent);
      CHECK(service.releasePokemon(boxedId) == ServiceStatus::Ok);
      CHECK(extrasStore.state().dayCareRecordId == 0);
      // A slot left holding a record that no longer exists is cleared
      // silently by the next reading credit.
      pokemon::extras::ExtrasState stale = extrasStore.state();
      stale.dayCareRecordId = boxedId;
      CHECK(extrasStore.commit(stale));
      CHECK(service.creditMinutes(2, 40));
      CHECK(extrasStore.state().dayCareRecordId == 0);
      checkMainSave();
    }
  }

  pokemon::setExtrasStreakInputSource(nullptr);
  // What was saved reads back the same from disk.
  pokemon::PokemonExtrasStore reader(fixedEntropy);
  CHECK(reader.state() == extrasStore.state());
}

// What the daily quests see in place of the firmware's clock.
pokemon::extras::QuestClock testClock{};
pokemon::extras::QuestClock testClockSource() { return testClock; }

std::vector<uint8_t> extrasFileBytes() {
  std::vector<uint8_t> bytes;
  for (const char* path : EXTRAS_PATHS) {
    const std::vector<uint8_t> file = readStub(path);
    bytes.insert(bytes.end(), file.begin(), file.end());
    bytes.push_back(0xFF);  // separator: a file that moved between slots differs
  }
  return bytes;
}

// The first day whose set the service can finish without a trainer, a catch
// or an egg: one reading quest, a wild win and a level-up.
uint32_t questDayWithoutCatches() {
  using pokemon::extras::QuestKind;
  for (uint32_t day = 20000; day < 60000; ++day) {
    const auto set = pokemon::extras::chooseQuestSet(pokemon::extras::questSeedForDay(day), false);
    bool ok = true;
    for (const QuestKind kind : set) {
      ok = ok && (pokemon::extras::isReadingQuest(kind) || kind == QuestKind::WinWild || kind == QuestKind::LevelUp);
    }
    if (ok) return day;
  }
  return 0;
}

uint32_t bagTotal(const pokemon::PokemonState& state) {
  uint32_t total = 0;
  for (const uint8_t count : state.bagCounts) total += count;
  return total;
}

// M3 (docs/extras/M3-HOOKS.md section 8): find an egg, count it down, hatch
// it through the service, a crash between the hatch's commits 1-2 and 2-3
// (one record per egg either way), a finished quest set and its rewards, a
// rotation that grants a ready reward, and every toggle off writing nothing.
void runM3Operations(const bool fixture) {
  using pokemon::ServiceStatus;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }
  CHECK(extrasStore.setFeatureEnabled(Feature::Eggs, true));
  pokemon::setExtrasQuestClockSource(testClockSource);
  testClock = {};

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };
  const auto countSpecies = [&](const uint16_t speciesId) {
    // Every record of a species, Party and PC Box.
    size_t count = 0;
    std::array<pokemon::PokemonRecord, 16> page{};
    for (size_t offset = 0;; offset += page.size()) {
      size_t got = 0;
      if (service.readPcPage(pokemon::PcOrder::CatchDate, offset, page, got) != ServiceStatus::Ok) break;
      for (size_t index = 0; index < got; ++index) count += page[index].speciesId == speciesId ? 1 : 0;
      if (got < page.size()) break;
    }
    const pokemon::PokemonState state = stateNow();
    for (const uint32_t recordId : state.partyRecordIds) {
      pokemon::PokemonRecord record{};
      if (recordId != 0 && service.readRecord(recordId, record) == ServiceStatus::Ok && record.speciesId == speciesId) {
        ++count;
      }
    }
    return count;
  };

  // --- Egg find: one roll per hour of reading, at most 4 hours to a find.
  const size_t recordsBefore = store.recordCount();
  for (int hour = 0; hour < 4 && !extras::hasEgg(extrasStore.state()); ++hour) CHECK(service.creditMinutes(60, 40));
  CHECK(extras::hasEgg(extrasStore.state()));
  CHECK(store.recordCount() == recordsBefore);  // a find touches extras only
  const uint16_t eggSpecies = extrasStore.state().eggSpeciesId;
  CHECK(extras::isEggPoolSpecies(eggSpecies));
  CHECK(extrasStore.state().eggPagesRemaining == extras::eggTotalPages(eggSpecies));
  std::printf("  egg: found species %u, %u pages\n", static_cast<unsigned>(eggSpecies),
              static_cast<unsigned>(extrasStore.state().eggPagesRemaining));
  checkMainSave();

  // --- Pages: RAM only until the next credit, then counted.
  CHECK(service.beginReadingSession());
  const std::vector<uint8_t> extrasBeforePages = extrasFileBytes();
  for (int page = 0; page < 50; ++page) service.countExtrasEggPage();
  CHECK(extrasFileBytes() == extrasBeforePages);  // no SD write per page
  const uint16_t pagesBefore = extrasStore.state().eggPagesRemaining;
  CHECK(service.creditMinutes(1, 40));
  CHECK(extrasStore.state().eggPagesRemaining == pagesBefore - 50);
  const uint16_t left = extrasStore.state().eggPagesRemaining;
  for (uint16_t page = 0; page < left + 5U; ++page) service.countExtrasEggPage();
  CHECK(service.creditMinutes(1, 40));
  CHECK(extras::isEggReadyToHatch(extrasStore.state()));
  service.flushOnExit(0);

  // --- Crash between commit 1 (intent) and 2 (main save): the next extras use
  // drops the intent and the egg hatches once.
  const auto speciesBefore = countSpecies(eggSpecies);
  {
    extras::ExtrasState intent = extrasStore.state();
    CHECK(extras::beginHatch(intent, store.nextRecordId()));
    CHECK(extrasStore.commit(intent));
  }
  extrasStore.load();  // reboot
  uint32_t hatchedId = 0;
  uint16_t hatchedSpecies = 0;
  const ServiceStatus hatch = service.hatchReadyEgg(hatchedId, hatchedSpecies);
  if (!fixture && hatch == ServiceStatus::BoxFull) {
    std::printf("  hatch: Party and PC Box full, the egg waits (as designed)\n");
    CHECK(extras::isEggReadyToHatch(extrasStore.state()));
  } else {
    CHECK(hatch == ServiceStatus::Ok);
    CHECK(hatchedSpecies == eggSpecies && hatchedId != 0);
    CHECK(countSpecies(eggSpecies) == speciesBefore + 1);
    CHECK(!extras::hasEgg(extrasStore.state()) && extrasStore.state().pendingHatchRecordId == 0);
    pokemon::PokemonRecord hatched{};
    CHECK(service.readRecord(hatchedId, hatched) == ServiceStatus::Ok);
    CHECK(hatched.origin == pokemon::Origin::Caught);
    CHECK(pokemon::levelForXp(hatched.totalXp) == extras::EGG_HATCH_LEVEL);
    CHECK(pokemon::isSpeciesMarked(stateNow().caughtSpecies, eggSpecies));
    const pokemon::IvEvEntry ivEv = service.peekIvEv(hatchedId);
    CHECK(ivEv.recordId == hatchedId);
    for (const uint8_t iv : ivEv.iv) CHECK(iv >= extras::EGG_IV_FLOOR && iv <= extras::EGG_IV_MAX);
    std::printf("  hatch: record %lu, species %u, after a crash between commits 1 and 2\n",
                static_cast<unsigned long>(hatchedId), static_cast<unsigned>(hatchedSpecies));
    checkMainSave();

    // --- Crash between commit 2 (main save) and 3 (egg cleared): the next
    // extras use finds the record and clears the egg; no second record.
    extras::ExtrasState egg = extrasStore.state();
    egg.eggSpeciesId = eggSpecies;
    egg.eggPagesRemaining = 0;
    egg.eggFlags = 0;
    CHECK(extrasStore.commit(egg));
    const auto speciesMid = countSpecies(eggSpecies);
    const uint32_t newId = store.nextRecordId();
    CHECK(extras::beginHatch(egg, newId));
    CHECK(extrasStore.commit(egg));
    pokemon::PokemonState state = stateNow();
    pokemon::RecordMutation mutation{};
    CHECK(extras::buildHatchedRecord(egg, state, newId, pokemon::Gender::Female, "", mutation));
    CHECK(store.commit(state, mutation));
    extrasStore.load();  // reboot
    CHECK(service.hatchReadyEgg(hatchedId, hatchedSpecies) == ServiceStatus::NotApplicable);
    CHECK(!extras::hasEgg(extrasStore.state()) && extrasStore.state().pendingHatchRecordId == 0);
    CHECK(countSpecies(eggSpecies) == speciesMid + 1);
    std::printf("  hatch: a crash between commits 2 and 3 left one record (%lu)\n", static_cast<unsigned long>(newId));
    checkMainSave();
  }

  // --- Daily quests: a set the service can finish, finished and claimed.
  const uint32_t day = questDayWithoutCatches();
  CHECK(day != 0);
  CHECK(extrasStore.setFeatureEnabled(Feature::DailyQuests, true));
  testClock = {true, day};
  CHECK(service.refreshDailyQuests() == ServiceStatus::Ok);
  CHECK(extrasStore.state().questDayAnchor == day);
  uint16_t readTarget = 0;
  for (uint8_t slot = 0; slot < extras::DAILY_QUEST_SLOTS; ++slot) {
    const extras::QuestKind kind = extras::questKindAt(extrasStore.state(), slot);
    if (extras::isReadingQuest(kind)) readTarget = extras::questTarget(kind);
  }
  CHECK(readTarget > 0);
  CHECK(service.creditMinutes(readTarget, 40));
  service.noteWildBattleWon();
  // A battle-style level-up for a Party member below 100.
  pokemon::PokemonState state = stateNow();
  for (const uint32_t recordId : state.partyRecordIds) {
    pokemon::PokemonRecord record{};
    if (recordId == 0 || service.readRecord(recordId, record) != ServiceStatus::Ok) continue;
    const uint8_t level = pokemon::levelForXp(record.totalXp);
    if (level >= 100) continue;
    CHECK(service.awardFixedXp(recordId, pokemon::xpRequired(level + 1U) - record.totalXp) == ServiceStatus::Ok);
    break;
  }
  CHECK(extras::questRewardsReadyMask(extrasStore.state()) == (extras::QUEST_SLOT_MASK | extras::QUEST_BONUS_BIT));
  const uint32_t bagBefore = bagTotal(stateNow());
  extras::QuestRewards granted{};
  CHECK(service.claimQuestRewards(granted) == ServiceStatus::Ok);
  CHECK(granted.count == 4);
  CHECK(granted.itemIds[3] == extras::QUEST_BONUS_ITEM);
  if (fixture) CHECK(bagTotal(stateNow()) == bagBefore + 4U);
  std::printf("  quests: day %lu finished, claimed %u items (bag %lu -> %lu)\n", static_cast<unsigned long>(day),
              static_cast<unsigned>(granted.count), static_cast<unsigned long>(bagBefore),
              static_cast<unsigned long>(bagTotal(stateNow())));
  CHECK(extras::questRewardsReadyMask(extrasStore.state()) == 0);
  CHECK(service.claimQuestRewards(granted) == ServiceStatus::NotApplicable);  // never twice
  checkMainSave();

  // --- Rotation: tomorrow's set; a ready reward of today's set is granted.
  testClock = {true, day + 1};
  CHECK(service.refreshDailyQuests() == ServiceStatus::Ok);
  CHECK(extrasStore.state().questDayAnchor == day + 1);
  // A reward taken in extras whose bag write never happened (a crash between
  // the two commits) is lost, never given twice.
  {
    extras::ExtrasState taken = extrasStore.state();
    taken.questDoneMask = 0x01;
    CHECK(extrasStore.commit(taken));
    const uint32_t bagMid = bagTotal(stateNow());
    extras::ExtrasState afterTake = extrasStore.state();
    CHECK(extras::takeQuestRewards(afterTake).count == 1);
    CHECK(extrasStore.commit(afterTake));
    extrasStore.load();  // reboot before the bag write
    CHECK(service.claimQuestRewards(granted) == ServiceStatus::NotApplicable);
    CHECK(bagTotal(stateNow()) == bagMid);
  }
  checkMainSave();

  // --- Every toggle off: reading, page turns and battle events write no extras.
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }
  const std::vector<uint8_t> extrasOff = extrasFileBytes();
  CHECK(service.beginReadingSession());
  for (int page = 0; page < 20; ++page) service.countExtrasEggPage();
  CHECK(service.creditMinutes(61, 40));
  service.noteWildBattleWon();
  CHECK(service.refreshDailyQuests() == ServiceStatus::NotApplicable);
  CHECK(service.hatchReadyEgg(hatchedId, hatchedSpecies) == ServiceStatus::NotApplicable);
  service.flushOnExit(0);
  CHECK(extrasFileBytes() == extrasOff);
  checkMainSave();

  pokemon::setExtrasQuestClockSource(nullptr);
  pokemon::PokemonExtrasStore reader(fixedEntropy);
  CHECK(reader.state() == extrasStore.state());
}

// M4 (docs/extras/M4-HOOKS.md section 5): the book boss and Kindle credit
// through the service, the way the reader hooks call it. Reading stats are not
// part of the host service (the hooks only read them, R4); the simulator gate
// covers those files.
void runM4Operations(const bool fixture) {
  using pokemon::ServiceStatus;
  using pokemon::extras::BookFinishResult;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const uint32_t leaderId = snapshot.party[0].recordId;
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };
  const auto leaderXp = [&] {
    pokemon::PokemonRecord record{};
    CHECK(service.readRecord(leaderId, record) == ServiceStatus::Ok);
    return record.totalXp;
  };
  // The queue is the player's on a real save: the test empties or fills it in
  // the in-memory copy only.
  const auto clearQueue = [&] {
    pokemon::PokemonState state = stateNow();
    while (pokemon::discardFrontPendingEvent(state)) {
    }
    CHECK(store.commit(state));
  };
  const auto fillQueue = [&] {
    pokemon::PokemonState state = stateNow();
    while (extras::hasEncounterRoom(state)) {
      pokemon::PendingEvent event{};
      event.kind = pokemon::PendingEventKind::Encounter;
      event.speciesId = 16;
      event.level = 5;
      event.gender = pokemon::Gender::Male;
      if (!pokemon::enqueuePendingEvent(state, event)) break;
    }
    CHECK(store.commit(state));
  };
  constexpr size_t masterBallSlot = extras::BOSS_ITEM_MASTER_BALL - pokemon::EVOLUTION_ITEM_COUNT - 1U;
  constexpr uint32_t BOOK_A = 0xB00C000AU;
  constexpr uint32_t BOOK_B = 0xB00C000BU;
  constexpr uint32_t BOOK_C = 0xB00C000CU;
  constexpr uint32_t BOOK_SHORT = 0xB00C0005U;
  constexpr uint32_t HOUR = 60U * 60U;

  // --- Toggles off: neither feature reads or writes anything.
  {
    const auto filesBefore = snapshotUpstreamFiles();
    const std::vector<uint8_t> extrasBefore = extrasFileBytes();
    extras::KindleSync sync{};
    sync.documentHash = BOOK_A;
    sync.localPermille = 100;
    sync.remotePermille = 900;
    sync.bookPages = 1000;
    CHECK(service.creditRemoteReading(sync) == 0);
    CHECK(service.onExtrasBookFinished({BOOK_A, 10 * HOUR}) == BookFinishResult::Ignored);
    CHECK(!service.deliverHeldExtrasBoss());
    CHECK(service.takeExtrasKindleNotice() == 0);
    CHECK(!service.takeExtrasBossNotice());
    CHECK(snapshotUpstreamFiles() == filesBefore);
    CHECK(extrasFileBytes() == extrasBefore);
    // Reading with a book open and every toggle off writes no extras either.
    service.setExtrasOpenBook(BOOK_A, 700);
    CHECK(service.creditMinutes(1, 40));
    CHECK(extrasFileBytes() == extrasBefore);
    CHECK(extras::kindleHighWaterPermille(extrasStore.state(), BOOK_A) == 0);
    service.setExtrasOpenBook(0, 0);
  }

  // --- Book boss on: a finished book with an hour of reading.
  CHECK(extrasStore.setFeatureEnabled(Feature::BookBoss, true));
  clearQueue();
  {
    const pokemon::PokemonState before = stateNow();
    const uint8_t ballsBefore = before.bagCounts[masterBallSlot];
    CHECK(service.onExtrasBookFinished({BOOK_A, HOUR}) == BookFinishResult::BossHeld);
    CHECK(service.takeExtrasBossNotice());
    CHECK(!service.takeExtrasBossNotice());  // once
    const pokemon::PokemonState after = stateNow();
    CHECK(countEncounters(after) == countEncounters(before) + 1);
    CHECK(pokemon::pendingEventCount(after) == pokemon::pendingEventCount(before) + 1);
    const pokemon::PendingEvent& boss = after.pendingEvents[pokemon::pendingEventCount(after) - 1];
    CHECK(boss.kind == pokemon::PendingEventKind::Encounter);
    CHECK(boss.speciesId != 151 && boss.speciesId != 0);
    if (ballsBefore < 255) CHECK(after.bagCounts[masterBallSlot] == ballsBefore + 1);
    CHECK(!extras::hasHeldBoss(extrasStore.state()));
    CHECK(extras::booksFinishedRibbons(extrasStore.state()) == 1);
    std::printf("  boss: species %u at level %u, Master Balls %u -> %u, ribbons 1\n",
                static_cast<unsigned>(boss.speciesId), static_cast<unsigned>(boss.level),
                static_cast<unsigned>(ballsBefore), static_cast<unsigned>(after.bagCounts[masterBallSlot]));
    checkMainSave();
    // The same book again (un-marked and marked again): nothing.
    const auto filesMid = snapshotUpstreamFiles();
    const std::vector<uint8_t> extrasMid = extrasFileBytes();
    CHECK(service.onExtrasBookFinished({BOOK_A, HOUR}) == BookFinishResult::AlreadyCounted);
    CHECK(snapshotUpstreamFiles() == filesMid);
    CHECK(extrasFileBytes() == extrasMid);
    // Under an hour, Kindle credit off: ribbon only.
    CHECK(service.onExtrasBookFinished({BOOK_SHORT, HOUR - 1}) == BookFinishResult::RibbonOnly);
    CHECK(snapshotUpstreamFiles() == filesMid);
    CHECK(extras::booksFinishedRibbons(extrasStore.state()) == 2);
  }

  // --- A full queue: the boss is held, then delivered once an event is cleared.
  {
    fillQueue();
    const pokemon::PokemonState full = stateNow();
    CHECK(service.onExtrasBookFinished({BOOK_B, 2 * HOUR}) == BookFinishResult::BossHeld);
    CHECK(extras::hasHeldBoss(extrasStore.state()));
    CHECK(pokemon::pendingEventCount(stateNow()) == pokemon::pendingEventCount(full));
    // A second qualifying book while one is held: counted, no second boss.
    CHECK(service.onExtrasBookFinished({BOOK_C, 2 * HOUR}) == BookFinishResult::BossAlreadyWaiting);
    CHECK(!service.deliverHeldExtrasBoss());  // still no room
    pokemon::PokemonState cleared = stateNow();
    CHECK(pokemon::discardFrontPendingEvent(cleared));
    CHECK(store.commit(cleared));
    const size_t encountersBefore = countEncounters(cleared);
    // The next credit checkpoint delivers it.
    CHECK(service.creditMinutes(1, 40));
    CHECK(!extras::hasHeldBoss(extrasStore.state()));
    CHECK(countEncounters(stateNow()) >= encountersBefore + 1);
    CHECK(extras::booksFinishedRibbons(extrasStore.state()) == 4);
    std::printf("  boss: held with a full queue, delivered at the next checkpoint\n");
    checkMainSave();
  }

  // --- A crash between the extras save (boss taken) and the main commit: no
  // boss, and no second boss later.
  {
    clearQueue();
    extras::ExtrasState held = extrasStore.state();
    CHECK(extras::holdBoss(held, 149));
    CHECK(extrasStore.commit(held));
    extras::ExtrasState taken = extrasStore.state();
    CHECK(extras::takeHeldBoss(taken) == 149);
    CHECK(extrasStore.commit(taken));  // step 1 done, then the power goes
    extrasStore.load();                // reboot
    const auto dragonites = [&] {
      size_t count = 0;
      const pokemon::PokemonState state = stateNow();
      for (size_t index = 0; index < pokemon::pendingEventCount(state); ++index) {
        count += state.pendingEvents[index].speciesId == 149 ? 1 : 0;
      }
      return count;
    };
    const size_t before = dragonites();
    CHECK(!service.deliverHeldExtrasBoss());
    CHECK(service.creditMinutes(1, 40));
    CHECK(dragonites() == before);
    std::printf("  boss: a crash between taking it and the main commit lost it, no second boss\n");
    CHECK(!extras::hasHeldBoss(extrasStore.state()));
    checkMainSave();
  }

  // --- Kindle credit on.
  CHECK(extrasStore.setFeatureEnabled(Feature::KindleCredit, true));
  CHECK(extrasStore.setFeatureEnabled(Feature::BookBoss, false));
  clearQueue();
  extras::KindleSync sync{};
  sync.documentHash = BOOK_A;
  sync.bookPages = 1000;
  sync.pace.bookSecondsPerPage = 60;  // a minute a page
  {
    // 42 pages at a minute a page.
    sync.localPermille = 100;
    sync.remotePermille = 142;
    const uint32_t lifetimeBefore = stateNow().lifetimeMinutes;
    CHECK(service.creditRemoteReading(sync) == 42);
    CHECK(stateNow().lifetimeMinutes == lifetimeBefore + 42U);
    CHECK(extras::kindleHighWaterPermille(extrasStore.state(), BOOK_A) == 142);
    // The same sync again: nothing, nothing written.
    const auto filesMid = snapshotUpstreamFiles();
    const std::vector<uint8_t> extrasMid = extrasFileBytes();
    CHECK(service.creditRemoteReading(sync) == 0);
    CHECK(snapshotUpstreamFiles() == filesMid);
    CHECK(extrasFileBytes() == extrasMid);
    std::printf("  kindle: a 42-minute sync credited 42 minutes; the same sync again, nothing\n");
    checkMainSave();
  }
  {
    // The mis-sync guard: 858 pages, 600 minutes in 10 chunks, the rest dropped.
    sync.localPermille = 142;
    sync.remotePermille = 1000;
    const uint32_t lifetimeBefore = stateNow().lifetimeMinutes;
    const uint32_t xpBefore = leaderXp();
    const uint16_t credited = service.creditRemoteReading(sync);
    CHECK(credited == extras::KINDLE_GUARD_MINUTES);
    const uint32_t lifetimeGained = stateNow().lifetimeMinutes - lifetimeBefore;
    CHECK(lifetimeGained <= extras::KINDLE_GUARD_MINUTES);
    CHECK(lifetimeGained % extras::KINDLE_CHUNK_MINUTES == 0);  // whole chunks, then XP only if the queue filled
    CHECK(extras::kindleHighWaterPermille(extrasStore.state(), BOOK_A) == 1000);
    std::printf("  kindle: guarded sync, %u minutes credited (%lu through the reading path), lead +%lu XP\n",
                static_cast<unsigned>(credited), static_cast<unsigned long>(lifetimeGained),
                static_cast<unsigned long>(leaderXp() - xpBefore));
    checkMainSave();
  }
  {
    // A full queue: XP only for the lead.
    fillQueue();
    sync.documentHash = BOOK_B;
    sync.localPermille = 0;
    sync.remotePermille = 20;
    const pokemon::PokemonState before = stateNow();
    const uint32_t xpBefore = leaderXp();
    CHECK(service.creditRemoteReading(sync) == 20);
    const pokemon::PokemonState after = stateNow();
    CHECK(after.lifetimeMinutes == before.lifetimeMinutes);
    CHECK(pokemon::pendingEventCount(after) == pokemon::pendingEventCount(before));
    if (pokemon::levelForXp(xpBefore) < 100) CHECK(leaderXp() > xpBefore);
    checkMainSave();
    clearQueue();
  }
  {
    // Local reading keeps the mark current: only pages past it are credited.
    service.setExtrasOpenBook(BOOK_C, 500);
    CHECK(service.creditMinutes(1, 50));
    CHECK(extras::kindleHighWaterPermille(extrasStore.state(), BOOK_C) == 500);
    service.setExtrasOpenBook(0, 0);
    sync.documentHash = BOOK_C;
    sync.localPermille = 0;
    sync.remotePermille = 520;
    CHECK(service.creditRemoteReading(sync) == 20);
    // A jump back and forward again earns nothing.
    sync.localPermille = 520;
    sync.remotePermille = 300;
    CHECK(service.creditRemoteReading(sync) == 0);
    sync.localPermille = 300;
    sync.remotePermille = 520;
    CHECK(service.creditRemoteReading(sync) == 0);
  }
  {
    const uint16_t notice = service.takeExtrasKindleNotice();
    CHECK(notice == 42 + extras::KINDLE_GUARD_MINUTES + 20 + 20);
    CHECK(service.takeExtrasKindleNotice() == 0);
    std::printf("  kindle: notice \"%u minutes credited\", shown once\n", static_cast<unsigned>(notice));
  }
  checkMainSave();
  (void)fixture;
}

// M5 (docs/extras/M5-HOOKS.md): Battle Passes, rematches, Battle Tower.
// battleProgress, badges and the Hall of Fame are never written.
void runM5Operations(const bool fixture) {
  using pokemon::ServiceStatus;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };
  const auto hallOfFameFiles = [] {
    std::map<std::string, std::vector<uint8_t>> files;
    for (const char* name : {"pokemon-hof-a.bin", "pokemon-hof-b.bin"}) files[name] = readStub(devicePath(name));
    return files;
  };

  // --- Toggle off: nothing, even with the Champion beaten.
  const uint16_t progressBefore = stateNow().battleProgress;
  {
    const std::vector<uint8_t> extrasBefore = extrasFileBytes();
    CHECK(service.beginExtrasRematch(1) == ServiceStatus::NotApplicable);
    CHECK(service.beginExtrasTowerRun() == ServiceStatus::NotApplicable);
    (void)service.creditMinutes(5, 40);
    CHECK(extrasFileBytes() == extrasBefore);
  }

  // --- On, Champion not beaten (Sergio's save today): hidden, no extras write.
  CHECK(extrasStore.setFeatureEnabled(Feature::PostGame, true));
  if (!extras::postGameUnlocked(stateNow())) {
    const std::vector<uint8_t> extrasBefore = extrasFileBytes();
    (void)service.creditMinutes(5, 40);
    (void)service.creditMinutes(60, 40);
    CHECK(extrasFileBytes() == extrasBefore);
    CHECK(extrasStore.state().battlePasses == 0 && extrasStore.state().passMinuteAnchor == 0);
    CHECK(service.beginExtrasRematch(1) == ServiceStatus::NotApplicable);
    CHECK(service.beginExtrasTowerRun() == ServiceStatus::NotApplicable);
    std::printf("  post-game: locked (Champion not beaten), nothing written\n");
  }

  // --- Champion beaten, in this in-memory copy only.
  {
    pokemon::PokemonState state = stateNow();
    state.battleProgress = pokemon::POKEMON_GYM_PROGRESS_MASK;
    CHECK(store.commit(state));
  }
  const uint16_t unlocked = stateNow().battleProgress;
  const auto hofBefore = hallOfFameFiles();

  // Passes: the first credit only anchors; 60 more minutes earn one.
  (void)service.creditMinutes(5, 40);
  CHECK(extrasStore.state().passMinuteAnchor == stateNow().lifetimeMinutes);
  CHECK(extrasStore.state().battlePasses == 0);
  for (int i = 0; i < 12; ++i) (void)service.creditMinutes(5, 40);
  CHECK(extrasStore.state().battlePasses == 1);
  CHECK(stateNow().battleProgress == unlocked);

  // Rematch: one pass, the gym is not marked again, no Hall of Fame write.
  CHECK(service.beginExtrasRematch(3) == ServiceStatus::Ok);
  CHECK(extrasStore.state().battlePasses == 0);
  service.noteExtrasRematchWin(3);
  CHECK(extras::rematchWinsFor(extrasStore.state(), 3) == 1);
  CHECK(service.beginExtrasRematch(3) == ServiceStatus::NotApplicable);  // no pass left
  CHECK(stateNow().battleProgress == unlocked);
  CHECK(hallOfFameFiles() == hofBefore);
  checkMainSave();

  // Battle Tower: one pass; the 5th win leaves exactly one item.
  {
    extras::ExtrasState withPass = extrasStore.state();
    withPass.battlePasses = 1;
    CHECK(extrasStore.commit(withPass));
  }
  CHECK(service.beginExtrasTowerRun() == ServiceStatus::Ok);
  CHECK(extrasStore.state().battlePasses == 0 && extras::towerRunActive(extrasStore.state()));
  CHECK(service.beginExtrasTowerRun() == ServiceStatus::NotApplicable);  // one run at a time
  uint32_t bagBefore = bagTotal(stateNow());
  for (uint16_t expected = 1; expected <= 5; ++expected) {
    extras::TowerWin win{};
    uint8_t reward = 0;
    CHECK(service.noteExtrasTowerWin(win, reward) == ServiceStatus::Ok);
    CHECK(win.wins == expected);
    CHECK(win.rewardDue == (expected == 5));
    const uint32_t bagNow = bagTotal(stateNow());
    if (expected < 5) {
      CHECK(reward == 0 && bagNow == bagBefore);
    } else {
      CHECK(reward != 0 && bagNow == bagBefore + 1);
    }
    bagBefore = bagNow;
  }
  // A party member that has fought is back at full HP after a win.
  for (int slot = 0; slot < snapshot.partyCount; ++slot) {
    const pokemon::BattleRecordEntry* entry = battleStore.findEntry(snapshot.party[slot].recordId);
    if (entry != nullptr) CHECK(entry->status == pokemon::Ailment::None);
  }
  uint16_t wins = 0;
  CHECK(service.endExtrasTowerRun(wins) == ServiceStatus::Ok);
  CHECK(wins == 5 && extras::towerBestStreak(extrasStore.state()) == 5);
  CHECK(!extras::towerRunActive(extrasStore.state()));
  CHECK(service.endExtrasTowerRun(wins) == ServiceStatus::NotApplicable);
  CHECK(stateNow().battleProgress == unlocked);
  CHECK(hallOfFameFiles() == hofBefore);
  std::printf("  post-game: pass after 60 min, rematch, tower 5 wins -> 1 item, battleProgress 0x%04x -> 0x%04x\n",
              static_cast<unsigned>(progressBefore), static_cast<unsigned>(stateNow().battleProgress));
  checkMainSave();
  (void)fixture;
}

// Rival (docs/extras/features/12-rival.md): a win pays XP and one item, once
// per point. Badges, the Hall of Fame and the event queue are never written.
void runRivalOperations() {
  using pokemon::ServiceStatus;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const uint32_t fighter = snapshot.party[0].recordId;
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };
  const auto xpNow = [&] {
    pokemon::PokemonRecord record{};
    CHECK(service.readRecord(fighter, record) == ServiceStatus::Ok);
    return record.totalXp;
  };
  const auto homeSaysRival = [&] {
    pokemon::PokemonDashboardSnapshot home{};
    CHECK(service.loadDashboardSnapshot(home) == ServiceStatus::Ok);
    return (home.waiting & extras::waitingBit(extras::Waiting::Rival)) != 0;
  };
  const auto hallOfFameFiles = [] {
    std::map<std::string, std::vector<uint8_t>> files;
    for (const char* name : {"pokemon-hof-a.bin", "pokemon-hof-b.bin"}) files[name] = readStub(devicePath(name));
    return files;
  };
  // In this in-memory copy only. An empty queue, so a level-up is the only
  // thing that could add to it; XP is kept at 0 where the queue is compared.
  const auto setProgress = [&](const uint16_t battleProgress) {
    pokemon::PokemonState state = stateNow();
    state.battleProgress = battleProgress;
    CHECK(store.commit(state));
  };

  // Switch off: no word, no battle to win, nothing written.
  setProgress(0x001F);  // 5 badges
  {
    const std::vector<uint8_t> extrasBefore = extrasFileBytes();
    const auto mainBefore = snapshotUpstreamFiles();
    uint8_t reward = 0;
    CHECK(service.extrasRivalPoint(stateNow()) == 0 && !homeSaysRival());
    CHECK(service.noteExtrasRivalWin(3, fighter, 50, 30, reward) == ServiceStatus::NotApplicable);
    CHECK(extrasFileBytes() == extrasBefore);
    CHECK(snapshotUpstreamFiles() == mainBefore);
  }
  CHECK(extrasStore.setFeatureEnabled(Feature::Rival, true));

  // Every point in turn. One item and the XP, once; the rest stays as it is.
  const uint16_t progressAt[] = {0x0001, 0x0007, 0x001F, 0x00FF, pokemon::POKEMON_GYM_PROGRESS_MASK};
  for (uint8_t point = 1; point <= extras::RIVAL_POINT_COUNT; ++point) {
    setProgress(progressAt[point - 1]);
    CHECK(service.extrasRivalPoint(stateNow()) == point && homeSaysRival());
    const pokemon::PokemonState before = stateNow();
    const auto hofBefore = hallOfFameFiles();
    const uint32_t xpBefore = xpNow();
    const uint32_t bagBefore = bagTotal(before);
    // Point 1 pays XP; the others 0, so no level-up prompt can join the queue.
    const uint32_t xp = point == 1 ? 1 : 0;
    uint8_t reward = 0;
    CHECK(service.noteExtrasRivalWin(point, fighter, xp, 30, reward) == ServiceStatus::Ok);
    const pokemon::PokemonState after = stateNow();
    CHECK(reward != 0 && bagTotal(after) == bagBefore + 1);
    CHECK(xpNow() == std::min(xpBefore + xp, pokemon::MAXIMUM_TOTAL_XP));
    CHECK(after.battleProgress == progressAt[point - 1]);
    CHECK(hallOfFameFiles() == hofBefore);
    if (xp == 0) CHECK(after.pendingEvents == before.pendingEvents);
    CHECK(service.extrasRivalPoint(after) == 0 && !homeSaysRival());

    // A second win at the same point pays nothing and writes nothing.
    const auto mainPaid = snapshotUpstreamFiles();
    CHECK(service.noteExtrasRivalWin(point, fighter, 50, 30, reward) == ServiceStatus::NotApplicable);
    CHECK(reward == 0 && snapshotUpstreamFiles() == mainPaid);
    checkMainSave();
  }

  // The points won survive a reload of the extras file.
  extrasStore.load();
  CHECK(extrasStore.state().rivalPointWon == extras::RIVAL_POINT_COUNT);
  std::printf("  rival: 5 points won, 1 item each, badges and Hall of Fame unchanged\n");
}

// Traders (docs/extras/features/13-traders.md): the one extra that replaces a
// Pokemon. Same record id, nothing else in the save touched, and a power cut
// at any byte leaves exactly one of the two Pokemon, never the new one with
// the old one's moves, battle state or hidden stats.
struct TradeGame {
  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonMovesetStore movesetStore;  // the service has its own; this one checks the file
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service{store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom}};
};

std::map<std::string, std::vector<uint8_t>> snapshotAllFiles() {
  auto files = snapshotUpstreamFiles();
  for (const char* path : EXTRAS_PATHS) {
    if (Storage.exists(path)) files[path] = readStub(path);
  }
  return files;
}

void restoreAllFiles(const std::map<std::string, std::vector<uint8_t>>& files) {
  Storage.clear();
  for (const auto& [path, bytes] : files) writeStub(path, bytes);
  pokemon::devicePokemonExtrasStore().load();
}

void runTradeOperations() {
  using pokemon::ServiceStatus;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }

  // A boxed Kadabra with a taught move, a PP Up, lost HP and training.
  constexpr uint16_t KADABRA = 64;
  constexpr uint16_t ALAKAZAM = 65;
  uint32_t askedId = 0;
  pokemon::BattleRecordEntry oldBattle{};
  pokemon::IvEvEntry oldIvEv{};
  pokemon::PokemonRecord oldRecord{};
  uint32_t recordCount = 0;
  {
    TradeGame game;
    pokemon::PokemonSnapshot snapshot{};
    CHECK(game.service.loadSnapshot(snapshot) == ServiceStatus::Ok);
    askedId = game.store.nextRecordId();
    oldRecord.recordId = askedId;
    oldRecord.speciesId = KADABRA;
    oldRecord.caughtLevel = 20;
    oldRecord.totalXp = pokemon::xpRequired(20) + 3;
    oldRecord.gender = pokemon::Gender::Male;
    oldRecord.origin = pokemon::Origin::Caught;
    CHECK(pokemon::setNickname(oldRecord, "Spoony"));
    pokemon::PokemonState state = snapshot.state;
    CHECK(pokemon::markSpecies(state.seenSpecies, KADABRA) && pokemon::markSpecies(state.caughtSpecies, KADABRA));
    CHECK(game.store.commit(state, {askedId, oldRecord, pokemon::RecordMutationKind::Append}));
    recordCount = game.store.recordCount();

    oldIvEv.recordId = askedId;
    oldIvEv.iv.fill(9);
    oldIvEv.ev.fill(77);
    CHECK(game.ivEvStore.upsertEntry(oldIvEv));
    CHECK(game.battleStore.reset());  // room for one entry on a real save whose slots are full
    oldBattle.recordId = askedId;
    oldBattle.currentHp = 3;
    oldBattle.moves = {99, 0, 0, 0};
    oldBattle.pp = {1, 0, 0, 0};
    oldBattle.ppUp = {2, 0, 0, 0};
    CHECK(game.battleStore.upsertEntry(oldBattle));
    CHECK(game.movesetStore.upsertEntry({askedId, oldBattle.moves, oldBattle.ppUp}));
  }
  const auto before = snapshotUpstreamFiles();

  // Switch off: no offer however long the reading, nothing written.
  {
    TradeGame game;
    CHECK(game.store.begin() == pokemon::StoreBeginResult::Ready);
    const std::vector<uint8_t> extrasBefore = extrasFileBytes();
    for (int hour = 0; hour < 6; ++hour) CHECK(game.service.creditMinutes(60, 40));
    extras::TradeOffer offer{};
    CHECK(game.service.loadExtrasTrade(offer) == ServiceStatus::NotApplicable);
    CHECK(extrasFileBytes() == extrasBefore);
  }

  // On: an offer after 5 credited hours, and Home says so.
  CHECK(extrasStore.setFeatureEnabled(Feature::Traders, true));
  const auto homeSaysTrade = [](TradeGame& game) {
    pokemon::PokemonDashboardSnapshot home{};
    CHECK(game.service.loadDashboardSnapshot(home) == ServiceStatus::Ok);
    return (home.waiting & extras::waitingBit(extras::Waiting::Trade)) != 0;
  };
  {
    TradeGame game;
    CHECK(game.store.begin() == pokemon::StoreBeginResult::Ready);
    for (int hour = 0; hour < 5; ++hour) CHECK(game.service.creditMinutes(60, 40));
    CHECK(!extras::isTradeOpen(extrasStore.state()) && !homeSaysTrade(game));  // the first credit only starts the clock
    CHECK(game.service.creditMinutes(60, 40));
    CHECK(extras::isTradeOpen(extrasStore.state()) && homeSaysTrade(game));
    CHECK(game.service.declineExtrasTrade() == ServiceStatus::Ok);
    CHECK(!extras::isTradeOpen(extrasStore.state()) && !homeSaysTrade(game));
    checkMainSave();
  }
  restoreAllFiles([&] {
    auto files = snapshotAllFiles();
    for (const auto& [path, bytes] : before) files[path] = bytes;
    return files;
  }());

  // The offer the rest of the checks use.
  extras::ExtrasState withOffer = extrasStore.state();
  withOffer.tradeAskedRecordId = askedId;
  withOffer.tradeAskedSpeciesId = KADABRA;
  withOffer.tradeOfferedSpeciesId = ALAKAZAM;
  withOffer.tradeOfferedGender = static_cast<uint8_t>(pokemon::Gender::Female);
  CHECK(extrasStore.commit(withOffer));
  const auto offered = snapshotAllFiles();

  // Looking at it, "No" and "Back" write nothing at all; "No thanks" ends the
  // offer in extras and leaves the save as it was.
  extras::TradeOffer shown{};
  {
    TradeGame game;
    CHECK(homeSaysTrade(game));
    CHECK(game.service.loadExtrasTrade(shown) == ServiceStatus::Ok);
    CHECK(shown.asked == oldRecord && shown.speciesId == ALAKAZAM && shown.level == 20);
    CHECK(snapshotAllFiles() == offered);
    CHECK(game.service.declineExtrasTrade() == ServiceStatus::Ok);
    CHECK(snapshotUpstreamFiles() == before);
    CHECK(game.service.acceptExtrasTrade(shown) == ServiceStatus::NotApplicable);  // answered already
    CHECK(snapshotUpstreamFiles() == before);
  }

  // The card cannot be read for a moment: an error, not "the trader left", and
  // the offer still waits. Without an offer the card is not read at all.
  {
    restoreAllFiles(offered);
    TradeGame game;
    CHECK(homeSaysTrade(game));
    extras::TradeOffer offer{};
    Storage.setFailRead(true);
    CHECK(game.service.loadExtrasTrade(offer) == ServiceStatus::StorageError);
    Storage.setFailRead(false);
    CHECK(game.service.loadExtrasTrade(offer) == ServiceStatus::Ok);
    CHECK(game.service.declineExtrasTrade() == ServiceStatus::Ok);
    Storage.setFailRead(true);
    CHECK(game.service.loadExtrasTrade(offer) == ServiceStatus::NotApplicable);
    Storage.setFailRead(false);
  }

  // The Pokemon changed after the offer was shown: no trade, the offer goes.
  {
    restoreAllFiles(offered);
    TradeGame game;
    CHECK(game.service.renamePokemon(askedId, "Other") == ServiceStatus::Ok);
    CHECK(game.service.acceptExtrasTrade(shown) == ServiceStatus::NotApplicable);
    pokemon::PokemonRecord record{};
    CHECK(game.service.readRecord(askedId, record) == ServiceStatus::Ok && record.speciesId == KADABRA);
    extras::DayCareSendResult sent{};
    CHECK(extrasStore.setFeatureEnabled(Feature::DayCare, true));
    CHECK(game.service.sendToDayCare(askedId, sent) == ServiceStatus::Ok);
    CHECK(sent == extras::DayCareSendResult::Sent && !homeSaysTrade(game));
    CHECK(game.service.loadExtrasTrade(shown) == ServiceStatus::NotApplicable);
    CHECK(extrasStore.state().tradeAskedRecordId == 0);
    CHECK(game.service.releasePokemon(askedId) == ServiceStatus::Ok);
  }

  // What must hold whenever the game is opened again. True: the trade is done.
  const auto checkAfterReopening = [&](const char* when, const size_t cut) {
    const int failuresBefore = failures;
    TradeGame game;
    pokemon::PokemonSnapshot snapshot{};
    CHECK(game.service.loadSnapshot(snapshot) == ServiceStatus::Ok);
    CHECK(extrasStore.state().tradePending == 0);
    CHECK(game.store.recordCount() == recordCount);
    pokemon::PokemonRecord record{};
    CHECK(game.service.readRecord(askedId, record) == ServiceStatus::Ok);
    const pokemon::BattleRecordEntry* battle = game.battleStore.findEntry(askedId);
    const pokemon::MovesetEntry* moves = game.movesetStore.findEntry(askedId);
    const pokemon::IvEvEntry* ivEv = game.ivEvStore.findEntry(askedId);
    const bool traded = record.speciesId == ALAKAZAM;
    if (traded) {
      CHECK(pokemon::levelForXp(record.totalXp) == 20 && record.gender == pokemon::Gender::Female);
      CHECK(record.nickname[0] == '\0');
      CHECK(battle == nullptr && moves == nullptr);
      CHECK(ivEv != nullptr && ivEv->iv != oldIvEv.iv && ivEv->ev == decltype(ivEv->ev){});
      const pokemon::BattleRecordEntry fresh = game.service.peekBattleMoves(record);
      CHECK(fresh.moves != oldBattle.moves && fresh.ppUp == decltype(fresh.ppUp){});
      CHECK(extrasStore.state().tradeAskedRecordId == 0);
    } else {
      CHECK(record == oldRecord);
      CHECK(battle != nullptr && *battle == oldBattle);
      CHECK(moves != nullptr && moves->moves == oldBattle.moves && moves->ppUp == oldBattle.ppUp);
      CHECK(ivEv != nullptr && *ivEv == oldIvEv);
      CHECK(extras::isTradeOpen(extrasStore.state()));  // the offer still waits
    }
    if (failures != failuresBefore) std::fprintf(stderr, "  (%s, cut after %lu bytes)\n", when, (unsigned long)cut);
    return traded;
  };

  // The trade itself, uninterrupted.
  {
    restoreAllFiles(offered);
    TradeGame game;
    pokemon::PokemonSnapshot snapshotBefore{};
    CHECK(game.service.loadSnapshot(snapshotBefore) == ServiceStatus::Ok);
    CHECK(game.service.loadExtrasTrade(shown) == ServiceStatus::Ok);
    CHECK(game.service.acceptExtrasTrade(shown) == ServiceStatus::Ok);
    pokemon::PokemonSnapshot snapshotAfter{};
    CHECK(game.service.loadSnapshot(snapshotAfter) == ServiceStatus::Ok);
    // One main-save write; only the Pokedex marks differ in the state.
    CHECK(snapshotAfter.state.sequence == snapshotBefore.state.sequence + 1);
    pokemon::PokemonState expected = snapshotBefore.state;
    expected.sequence = snapshotAfter.state.sequence;
    CHECK(pokemon::markSpecies(expected.seenSpecies, ALAKAZAM) && pokemon::markSpecies(expected.caughtSpecies, ALAKAZAM));
    CHECK(snapshotAfter.state == expected);
    CHECK(snapshotAfter.party == snapshotBefore.party);
    checkMainSave();
    extrasStore.load();
    CHECK(checkAfterReopening("no cut", 0));
  }

  // The same with the power cut after every single byte, then again while the
  // next opening finishes it.
  size_t cuts = 0;
  size_t keptOld = 0;
  bool finished = false;
  for (size_t cut = 0; !finished; ++cut, ++cuts) {
    restoreAllFiles(offered);
    ServiceStatus status{};
    {
      TradeGame game;
      CHECK(game.service.loadExtrasTrade(shown) == ServiceStatus::Ok);
      Storage.setWriteLimit(cut);
      status = game.service.acceptExtrasTrade(shown);
      finished = Storage.writableBytes(1) == 1;  // the card took everything: this was the last cut
    }
    const auto cutFiles = snapshotAllFiles();
    if (cut % 97 == 0) {
      for (size_t secondCut = 0; secondCut < 4000; secondCut += 211) {
        restoreAllFiles(cutFiles);
        {
          Storage.setWriteLimit(secondCut);
          TradeGame game;
          pokemon::PokemonSnapshot snapshot{};
          CHECK(game.service.loadSnapshot(snapshot) == ServiceStatus::Ok);
        }
        Storage.clearWriteLimit();
        extrasStore.load();
        (void)checkAfterReopening("second cut", cut);
      }
    }
    restoreAllFiles(cutFiles);
    const bool traded = checkAfterReopening("first cut", cut);
    CHECK((status == ServiceStatus::Ok) == traded);  // the screen told the truth
    if (!traded) ++keptOld;
    if (failures > 20) return;
  }
  CHECK(keptOld > 0 && keptOld < cuts);
  std::printf("  traders: %lu power cuts, %lu kept the old Pokemon, %lu have the new one, none mixed\n",
              static_cast<unsigned long>(cuts), static_cast<unsigned long>(keptOld),
              static_cast<unsigned long>(cuts - keptOld));
  checkMainSave();
}

uint32_t safariRoll = 0;  // 0 hits every chance, 999 none
uint32_t safariRandom(void*, const uint32_t upperExclusive) {
  return safariRoll < upperExclusive ? safariRoll : upperExclusive - 1U;
}

// Safari Zone (docs/extras/features/14-safari-zone.md): tickets with Book boss
// off, a visit across a restart, a catch that is an ordinary catch, a crash on
// either side of it, the last ball, and a full Box that spends nothing.
void runSafariOperations() {
  using pokemon::ServiceStatus;
  using pokemon::extras::BookFinishResult;
  using pokemon::extras::Feature;
  using pokemon::extras::SafariAction;
  using pokemon::extras::SafariOutcome;
  namespace extras = pokemon::extras;
  constexpr uint32_t HOUR = 60U * 60U;

  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, safariRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0 ||
      pokemon::catchBlockedByFullBox(snapshot.partyCount, snapshot.ownedCount)) {
    return;
  }
  const auto now = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current;
  };
  const auto homeSaysTicket = [&] {
    pokemon::PokemonDashboardSnapshot home{};
    CHECK(service.loadDashboardSnapshot(home) == ServiceStatus::Ok);
    return (home.waiting & extras::waitingBit(extras::Waiting::SafariTicket)) != 0;
  };
  extras::SafariTurn turn{};
  uint32_t recordId = 0;

  // Tickets, with Book boss off. The main save is not written.
  const auto mainBefore = snapshotUpstreamFiles();
  safariRoll = 0;
  CHECK(service.onExtrasBookFinished({0x5AFA0001U, HOUR}) == BookFinishResult::Ignored);
  CHECK(extrasStore.state().safariTickets == 0 && !homeSaysTicket());  // switched off
  CHECK(extrasStore.setFeatureEnabled(Feature::Safari, true));
  CHECK(!service.extrasSafariShown() && service.beginExtrasSafari() == ServiceStatus::NotApplicable);
  const uint16_t ribbons = extrasStore.state().ribbonCount;
  CHECK(service.onExtrasBookFinished({0x5AFA0001U, HOUR}) == BookFinishResult::Ignored);
  CHECK(extrasStore.state().safariTickets == 1 && homeSaysTicket() && service.extrasSafariShown());
  CHECK(extrasStore.state().ribbonCount == ribbons && !extras::hasHeldBoss(extrasStore.state()));
  const std::vector<uint8_t> once = extrasFileBytes();
  CHECK(service.onExtrasBookFinished({0x5AFA0001U, HOUR}) == BookFinishResult::Ignored);
  CHECK(extrasFileBytes() == once);  // the same book again: nothing, not even a write
  service.onExtrasBookFinished({0x5AFA0002U, HOUR - 1});
  CHECK(extrasStore.state().safariTickets == 1);  // under an hour
  service.onExtrasBookFinished({0x5AFA0003U, HOUR});
  service.onExtrasBookFinished({0x5AFA0004U, HOUR});
  CHECK(extrasStore.state().safariTickets == 3);
  CHECK(snapshotUpstreamFiles() == mainBefore);

  // A visit, left open across a restart.
  CHECK(service.beginExtrasSafari() == ServiceStatus::Ok);
  CHECK(extrasStore.state().safariTickets == 2 && extrasStore.state().safariBalls == 15);
  safariRoll = 999;
  CHECK(service.playExtrasSafari(SafariAction::Ball, turn, recordId) == ServiceStatus::Ok);
  CHECK(service.playExtrasSafari(SafariAction::Bait, turn, recordId) == ServiceStatus::Ok);
  CHECK(turn.outcome == SafariOutcome::Stayed && recordId == 0);
  const extras::ExtrasState midVisit = extrasStore.state();
  CHECK(midVisit.safariBalls == 14 && midVisit.safariMood == extras::SAFARI_MOOD_START - 1);
  extrasStore.load();  // the restart
  CHECK(extrasStore.state() == midVisit && service.extrasSafariShown());
  CHECK(snapshotUpstreamFiles() == mainBefore);

  // The catch: one ordinary record, in the Party or the Box.
  safariRoll = 0;
  const pokemon::PokemonSnapshot before = now();
  CHECK(service.playExtrasSafari(SafariAction::Ball, turn, recordId) == ServiceStatus::Ok);
  CHECK(turn.outcome == SafariOutcome::Caught && !turn.visitOver && recordId != 0);
  const pokemon::PokemonSnapshot after = now();
  CHECK(after.ownedCount == before.ownedCount + 1);
  CHECK(after.partyCount == std::min<int>(before.partyCount + 1, pokemon::PARTY_SIZE));
  pokemon::PokemonRecord caught{};
  CHECK(service.readRecord(recordId, caught) == ServiceStatus::Ok && pokemon::validateRecord(caught));
  CHECK(caught.speciesId == midVisit.safariSpeciesId && caught.caughtLevel == midVisit.safariLevel);
  CHECK(caught.origin == pokemon::Origin::Caught);
  CHECK(pokemon::isSpeciesMarked(after.state.caughtSpecies, caught.speciesId));
  CHECK(after.state.pendingEvents == before.state.pendingEvents && after.state.bagCounts == before.state.bagCounts);
  CHECK(extrasStore.state().safariNumber == 2 && extrasStore.state().safariBalls == 13);
  checkMainSave();

  // Cut off after the main save: the visit moves on and there is no second one.
  extras::ExtrasState cut = midVisit;
  CHECK(extras::beginSafariCatch(cut, recordId));
  CHECK(extrasStore.commit(cut));
  extrasStore.load();
  service.settleExtrasSafariCatch();
  CHECK(extrasStore.state().safariNumber == 2 && extrasStore.state().safariPendingRecordId == 0);
  CHECK(now().ownedCount == after.ownedCount);
  // Cut off before it: the ball is back and the Pokemon is still there.
  cut = midVisit;
  CHECK(extras::beginSafariCatch(cut, store.nextRecordId()));
  CHECK(extrasStore.commit(cut));
  extrasStore.load();
  service.settleExtrasSafariCatch();
  CHECK(extrasStore.state().safariNumber == 1 && extrasStore.state().safariBalls == midVisit.safariBalls + 1);
  CHECK(now().ownedCount == after.ownedCount);

  // The last ball misses: the visit is over, the other tickets stay.
  cut = midVisit;
  cut.safariBalls = 1;
  CHECK(extrasStore.commit(cut));
  safariRoll = 999;
  CHECK(service.playExtrasSafari(SafariAction::Ball, turn, recordId) == ServiceStatus::Ok);
  CHECK(turn.visitOver && !extras::safariVisitOpen(extrasStore.state()));
  CHECK(service.playExtrasSafari(SafariAction::Ball, turn, recordId) == ServiceStatus::NotApplicable);
  CHECK(extrasStore.state().safariTickets == 2);

  // A catch with the power cut after every single byte: always the Pokemon and
  // the next one, or neither and the ball back. Never both, never one lost.
  {
    const auto finalFiles = snapshotAllFiles();
    CHECK(extrasStore.commit(midVisit));
    const auto visitFiles = snapshotAllFiles();
    const uint32_t ownedBefore = now().ownedCount;
    safariRoll = 0;
    size_t cuts = 0;
    size_t caughtCount = 0;
    bool finished = false;
    for (size_t cut = 0; !finished && failures == 0; ++cut, ++cuts) {
      restoreAllFiles(visitFiles);
      extrasStore.load();
      ServiceStatus status{};
      {
        pokemon::PokemonStore cutStore;
        pokemon::PokemonBattleStore cutBattle;
        pokemon::PokemonIvEvStore cutIvEv;
        pokemon::PokemonHallOfFameStore cutHall;
        pokemon::PokemonService cutService(cutStore, cutBattle, cutIvEv, cutHall, {nullptr, safariRandom});
        CHECK(cutService.loadSnapshot(snapshot) == ServiceStatus::Ok);
        Storage.setWriteLimit(cut);
        status = cutService.playExtrasSafari(SafariAction::Ball, turn, recordId);
        finished = Storage.writableBytes(1) == 1;
      }
      Storage.clearWriteLimit();
      extrasStore.load();
      pokemon::PokemonStore openStore;
      pokemon::PokemonBattleStore openBattle;
      pokemon::PokemonIvEvStore openIvEv;
      pokemon::PokemonHallOfFameStore openHall;
      pokemon::PokemonService openService(openStore, openBattle, openIvEv, openHall, {nullptr, safariRandom});
      CHECK(openService.loadSnapshot(snapshot) == ServiceStatus::Ok);
      openService.settleExtrasSafariCatch();
      const extras::ExtrasState& settled = extrasStore.state();
      const bool joined = snapshot.ownedCount == ownedBefore + 1;
      CHECK(joined || snapshot.ownedCount == ownedBefore);
      CHECK(settled.safariPendingRecordId == 0);
      CHECK(settled.safariNumber == (joined ? 2 : 1));
      CHECK(settled.safariBalls == midVisit.safariBalls - (joined ? 1 : 0));
      if (status == ServiceStatus::Ok) CHECK(joined);
      if (joined) ++caughtCount;
      if (failures != 0) std::fprintf(stderr, "  (cut after %lu bytes)\n", static_cast<unsigned long>(cut));
    }
    CHECK(caughtCount > 0 && caughtCount < cuts);
    checkMainSave();
    std::printf("  safari: %lu power cuts, %lu with the catch, %lu without, none doubled or lost\n",
                static_cast<unsigned long>(cuts), static_cast<unsigned long>(caughtCount),
                static_cast<unsigned long>(cuts - caughtCount));
    restoreAllFiles(finalFiles);
    extrasStore.load();
    CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  }

  // Party and Box full, in a copy put back afterwards: no ticket, no ball.
  const auto saved = snapshotUpstreamFiles();
  {
    CHECK(service.beginExtrasSafari() == ServiceStatus::Ok);
    pokemon::PokemonState state = now().state;
    while (!pokemon::catchBlockedByFullBox(
        static_cast<size_t>(std::count_if(state.partyRecordIds.begin(), state.partyRecordIds.end(),
                                          [](const uint32_t id) { return id != 0; })),
        store.recordCount())) {
      pokemon::RecordMutation mutation{};
      pokemon::PokemonRecord filler = caught;
      filler.recordId = store.nextRecordId();
      if (!extras::appendAsCatch(state, filler, mutation) || !store.commit(state, mutation)) {
        CHECK(false);
        break;
      }
    }
    const auto mainFull = snapshotUpstreamFiles();
    std::vector<uint8_t> extrasFull = extrasFileBytes();
    safariRoll = 0;
    CHECK(service.playExtrasSafari(SafariAction::Ball, turn, recordId) == ServiceStatus::BoxFull);
    CHECK(recordId == 0 && extrasFileBytes() == extrasFull);  // the ball is still there
    CHECK(service.leaveExtrasSafari() == ServiceStatus::Ok);
    CHECK(extrasStore.state().safariTickets == 1);
    extrasFull = extrasFileBytes();
    CHECK(service.beginExtrasSafari() == ServiceStatus::BoxFull);
    CHECK(extrasFileBytes() == extrasFull);  // and so is the ticket
    CHECK(snapshotUpstreamFiles() == mainFull);
    checkMainSave();
  }
  for (const auto& [path, bytes] : saved) writeStub(path, bytes);
  checkMainSave();
  std::printf("  safari: caught species %u at level %u, restart, crashes, last ball and full Box all kept the save\n",
              static_cast<unsigned>(caught.speciesId), static_cast<unsigned>(caught.caughtLevel));
}

// Every upperExclusive asked for, so a test can see which shiny odds were used.
std::set<uint32_t> awardDraws;
uint32_t awardRandom(void*, const uint32_t upperExclusive) {
  awardDraws.insert(upperExclusive);
  return 0;
}
uint32_t booksRead = 0;
uint32_t testBooksRead() { return booksRead; }

// Awards (docs/extras/features/15-awards.md): all 12 earned through the service,
// each item once, a full bag waiting, and the odds creditMinutes() rolls.
void runAwardOperations() {
  using pokemon::ServiceStatus;
  using pokemon::extras::Feature;
  namespace extras = pokemon::extras;

  const auto saved = snapshotUpstreamFiles();
  pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
  extrasStore.load();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    CHECK(extrasStore.setFeatureEnabled(static_cast<Feature>(index), false));
  }
  CHECK(extrasStore.resetProgress());
  pokemon::setExtrasBooksReadSource(testBooksRead);

  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, awardRandom});
  pokemon::PokemonSnapshot snapshot{};
  CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
  if (snapshot.partyCount == 0) return;
  const auto stateNow = [&] {
    pokemon::PokemonSnapshot current{};
    CHECK(service.loadSnapshot(current) == ServiceStatus::Ok);
    return current.state;
  };
  const auto homeSaysAward = [&](const extras::Waiting rank = extras::Waiting::Award) {
    pokemon::PokemonDashboardSnapshot home{};
    CHECK(service.loadDashboardSnapshot(home) == ServiceStatus::Ok);
    return (home.waiting & extras::waitingBit(rank)) != 0;
  };
  const auto bagCount = [](const pokemon::PokemonState& state, const uint8_t itemId) {
    return state.bagCounts[itemId - pokemon::EVOLUTION_ITEM_COUNT - 1U];
  };

  // Every milestone already passed, in the save and the extras file.
  {
    pokemon::PokemonState state = stateNow();
    for (uint16_t species = 1; species <= pokemon::KANTO_SPECIES_COUNT; ++species) {
      CHECK(pokemon::markSpecies(state.seenSpecies, species));
      CHECK(pokemon::markSpecies(state.caughtSpecies, species));
    }
    state.lifetimeMinutes = 100U * 60U;
    state.battleProgress = pokemon::POKEMON_GYM_PROGRESS_MASK;
    while (pokemon::discardFrontPendingEvent(state)) {
    }
    state.bagCounts.fill(3);
    CHECK(store.commit(state));
    extras::ExtrasState progress = extrasStore.state();
    progress.rivalPointWon = extras::RIVAL_POINT_COUNT;
    CHECK(extrasStore.commit(progress));
  }
  booksRead = 25;
  const pokemon::PokemonState before = stateNow();

  // --- Awards off: nothing is shown, recorded, given or written.
  extras::AwardDelivery delivery{};
  const std::vector<uint8_t> extrasOff = extrasFileBytes();
  const auto mainOff = snapshotUpstreamFiles();
  CHECK(!homeSaysAward());
  CHECK(!service.takeExtrasAwards(delivery));
  service.noteExtrasBookAwards();
  CHECK(extrasFileBytes() == extrasOff && snapshotUpstreamFiles() == mainOff);
  awardDraws.clear();
  CHECK(service.creditMinutes(61, 40));
  CHECK(awardDraws.count(64) == 1 && awardDraws.count(32) == 0);

  // --- Awards on: Home says so before the game is opened, then one delivery.
  CHECK(extrasStore.setFeatureEnabled(Feature::Awards, true));
  CHECK(homeSaysAward());
  const pokemon::PokemonState passed = stateNow();
  CHECK(service.takeExtrasAwards(delivery));
  CHECK(delivery.listed == extras::AWARD_MASK && delivery.itemCount == 9 && delivery.waiting == 0);
  pokemon::PokemonState after = stateNow();
  for (uint8_t item = 7; item <= 83; ++item) {
    const auto given = std::count(delivery.itemIds.begin(), delivery.itemIds.begin() + delivery.itemCount, item);
    CHECK(bagCount(after, item) == bagCount(passed, item) + given);
  }
  CHECK(after.receivedItems == passed.receivedItems);  // the awards message names them
  CHECK(after.battleProgress == before.battleProgress && after.partyRecordIds == before.partyRecordIds);
  CHECK(!homeSaysAward());
  checkMainSave();

  // Only once, also after a restart.
  extrasStore.load();
  const auto mainOnce = snapshotUpstreamFiles();
  CHECK(!service.takeExtrasAwards(delivery));
  service.noteExtrasBookAwards();
  CHECK(snapshotUpstreamFiles() == mainOnce);

  // The wild encounter roll uses the odds of a full Pokedex.
  awardDraws.clear();
  CHECK(service.creditMinutes(61, 40));
  CHECK(awardDraws.count(32) == 1 && awardDraws.count(64) == 0);

  // --- A full bag: the item waits, Home says so, and it arrives when there is room.
  {
    extras::ExtrasState progress = extrasStore.state();
    progress.awardsEarned = progress.awardsTold = progress.awardsGiven = 0;
    CHECK(extrasStore.commit(progress));
    pokemon::PokemonState state = stateNow();
    const uint8_t candy = extras::awardItem(extras::Award::Book1);
    state.bagCounts[candy - pokemon::EVOLUTION_ITEM_COUNT - 1U] = 255;
    CHECK(store.commit(state));
    CHECK(service.takeExtrasAwards(delivery));
    const uint16_t candyAwards = extras::awardBit(extras::Award::Book1) | extras::awardBit(extras::Award::RivalLast);
    CHECK(delivery.waiting == candyAwards && delivery.itemCount == 7);
    // Only bag room is missing now, so the word drops to the lowest rank.
    CHECK(homeSaysAward(extras::Waiting::AwardNoRoom) && !homeSaysAward());
    CHECK(!service.takeExtrasAwards(delivery));
    state = stateNow();
    state.bagCounts[candy - pokemon::EVOLUTION_ITEM_COUNT - 1U] = 0;
    CHECK(store.commit(state));
    CHECK(service.takeExtrasAwards(delivery));
    CHECK(delivery.listed == candyAwards && delivery.itemCount == 2);
    CHECK(bagCount(stateNow(), candy) == 2);
    CHECK(!homeSaysAward() && !homeSaysAward(extras::Waiting::AwardNoRoom));
    checkMainSave();
  }

  pokemon::setExtrasBooksReadSource(nullptr);
  for (const auto& [path, bytes] : saved) writeStub(path, bytes);
  checkMainSave();
  std::printf("  awards: all 12 earned, 9 items given once, full bag waited, save still v11 / 437 bytes\n");
}

// Every switch this build has is off; the unused ones stay set.
constexpr uint16_t ALL_FEATURES_OFF = static_cast<uint16_t>(0xFFFFU << pokemon::extras::FEATURE_COUNT);

// Every extras operation there is so far, with the main save checked after each group.
void runExtrasOperations(const bool fixture) {
  checkMainSave();
  const auto before = snapshotUpstreamFiles();

  {
    pokemon::PokemonExtrasStore extrasStore(fixedEntropy);
    // Load (defaults on a missing file), every toggle off, then on/off again.
    CHECK(extrasStore.state().featureMask == pokemon::extras::DEFAULT_FEATURE_MASK);
    for (uint8_t index = 0; index < pokemon::extras::FEATURE_COUNT; ++index) {
      const auto feature = static_cast<pokemon::extras::Feature>(index);
      CHECK(extrasStore.setFeatureEnabled(feature, true));
      CHECK(extrasStore.setFeatureEnabled(feature, false));
    }
    CHECK(extrasStore.state().featureMask == ALL_FEATURES_OFF);
    // Progress, RNG draws, and a progress reset.
    pokemon::extras::ExtrasState progress = extrasStore.state();
    (void)pokemon::extras::randomBelow(progress, 100);
    progress.ribbonCount = 3;
    progress.eggSpeciesId = 1;
    progress.eggPagesRemaining = 100;
    CHECK(extrasStore.commit(progress));
    CHECK(extrasStore.resetProgress());
    CHECK(extrasStore.state().featureMask == ALL_FEATURES_OFF);
  }
  CHECK(Storage.exists(EXTRAS_PATHS[0]));
  CHECK(snapshotUpstreamFiles() == before);  // extras ops wrote nothing else
  checkMainSave();

  // A reading session with every toggle off goes through the main save as upstream.
  {
    pokemon::PokemonStore store;
    pokemon::PokemonBattleStore battleStore;
    pokemon::PokemonIvEvStore ivEvStore;
    pokemon::PokemonHallOfFameStore hallOfFameStore;
    pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
    (void)service.creditMinutes(10, 40);
  }
  checkMainSave();

  runM2Operations(fixture);
  runM3Operations(fixture);
  runM4Operations(fixture);
  runM5Operations(fixture);
  runRivalOperations();
  runTradeOperations();
  runSafariOperations();
  runAwardOperations();

  // Deleting the extras files changes nothing else.
  const auto withExtras = snapshotUpstreamFiles();
  for (const char* path : EXTRAS_PATHS) {
    if (Storage.exists(path)) CHECK(Storage.remove(path));
  }
  CHECK(snapshotUpstreamFiles() == withExtras);
  checkMainSave();
  pokemon::devicePokemonExtrasStore().load();  // the files it had loaded are gone

  // Game reset: main save first, then the extras store (R6). The fresh main
  // save is still upstream's v11, and extras progress is cleared.
  {
    pokemon::PokemonExtrasStore& extrasStore = pokemon::devicePokemonExtrasStore();
    CHECK(extrasStore.setFeatureEnabled(pokemon::extras::Feature::Eggs, false));
    pokemon::extras::ExtrasState progress = extrasStore.state();
    progress.ribbonCount = 4;
    CHECK(extrasStore.commit(progress));

    pokemon::PokemonStore store;
    pokemon::PokemonBattleStore battleStore;
    pokemon::PokemonIvEvStore ivEvStore;
    pokemon::PokemonHallOfFameStore hallOfFameStore;
    CHECK(store.begin() == pokemon::StoreBeginResult::Ready);  // the Pokemon screen has it open
    pokemon::PokemonService service(store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom});
    CHECK(service.reset() == pokemon::ServiceStatus::Ok);
    CHECK(extrasStore.state().ribbonCount == 0);
    CHECK(!extrasStore.isFeatureEnabled(pokemon::extras::Feature::Eggs));  // toggles survive a reset

    pokemon::PokemonExtrasStore reader(fixedEntropy);
    CHECK(reader.state().ribbonCount == 0);
  }
  // A reset leaves either no main save or an empty v11 one; either way any
  // slot present must still decode with the upstream codec.
  for (const char* path : MAIN_SAVE_PATHS) (void)checkMainSaveSlot(path);
}

}  // namespace

int main() {
  Storage.clear();
  const char* saveDirectory = std::getenv("CROSSINK_EXTRAS_COMPAT_SAVE_DIR");
  const char* checkOnly = std::getenv("CROSSINK_EXTRAS_COMPAT_CHECK_ONLY");
  const bool fixture = saveDirectory == nullptr || *saveDirectory == '\0';
  if (!fixture) {
    CHECK(loadSaveDirectory(saveDirectory));
    std::printf("PokemonExtrasCompatTest: using the save in %s\n", saveDirectory);
  } else {
    buildFixtureSave();
  }
  if (checkOnly != nullptr && std::string(checkOnly) == "1") {
    checkMainSave();
  } else {
    runExtrasOperations(fixture);
  }
  if (failures == 0) std::printf("PokemonExtrasCompatTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
