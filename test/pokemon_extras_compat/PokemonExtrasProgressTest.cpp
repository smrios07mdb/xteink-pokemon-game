// Progress the extras could lose or give twice: a card that misreads for a
// moment, a save that worked but was reported as failed, the power going
// between two saves, and a clock that is lost and found again.
//
// Every check goes through the host-test PokemonService and the in-memory
// storage stub. restart() opens the files again, as the reader does after sleep.

#include <HalStorage.h>

#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "PokemonExtras.h"
#include "PokemonExtrasAwards.h"
#include "PokemonExtrasEggs.h"
#include "PokemonExtrasFixtureSave.h"
#include "PokemonExtrasPostGame.h"
#include "PokemonExtrasQuests.h"
#include "PokemonExtrasRules.h"
#include "pokemon/PokemonBattleStore.h"
#include "pokemon/PokemonExtrasHooks.h"
#include "pokemon/PokemonExtrasStore.h"
#include "pokemon/PokemonHallOfFameStore.h"
#include "pokemon/PokemonIvEvStore.h"
#include "pokemon/PokemonService.h"
#include "pokemon/PokemonStore.h"

namespace {

namespace extras = pokemon::extras;
using extras::ExtrasState;
using extras::Feature;
using pokemon::ServiceStatus;

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

constexpr const char* MAIN_A = "/.crosspoint/pokemon-a.bin";
constexpr const char* MAIN_B = "/.crosspoint/pokemon-b.bin";
constexpr const char* EXTRAS_A = "/.crosspoint/pokemon-extras-a.bin";
constexpr const char* EXTRAS_B = "/.crosspoint/pokemon-extras-b.bin";
constexpr uint32_t LEADER = 1;
constexpr uint16_t EGG_SPECIES = 133;
constexpr uint32_t TODAY = 9800;

uint32_t zeroRandom(void*, uint32_t) { return 0; }

extras::QuestClock testClock{};
extras::QuestClock testClockSource() { return testClock; }
extras::StreakInput testStreak{};
extras::StreakInput testStreakSource() { return testStreak; }

struct Game {
  pokemon::PokemonStore store;
  pokemon::PokemonBattleStore battleStore;
  pokemon::PokemonIvEvStore ivEvStore;
  pokemon::PokemonHallOfFameStore hallOfFameStore;
  pokemon::PokemonService service{store, battleStore, ivEvStore, hallOfFameStore, {nullptr, zeroRandom}};

  pokemon::PokemonState state() {
    pokemon::PokemonSnapshot snapshot{};
    CHECK(service.loadSnapshot(snapshot) == ServiceStatus::Ok);
    return snapshot.state;
  }
  uint32_t leaderXp() {
    pokemon::PokemonRecord record{};
    CHECK(service.readRecord(LEADER, record) == ServiceStatus::Ok);
    return record.totalXp;
  }
};

pokemon::PokemonExtrasStore& extrasStore() { return pokemon::devicePokemonExtrasStore(); }

// The reader starts again: only what is on the card is left.
std::unique_ptr<Game> restart() {
  extrasStore().load();
  auto game = std::make_unique<Game>();
  (void)game->state();  // opens the save
  return game;
}

// A fresh fixture save with only `features` on.
std::unique_ptr<Game> newGame(const std::vector<Feature>& features) {
  Storage.clear();
  testClock = {};
  testStreak = {};
  CHECK(buildPokemonFixtureSave());
  extrasStore().load();
  ExtrasState state = extrasStore().state();
  for (uint8_t index = 0; index < extras::FEATURE_COUNT; ++index) {
    extras::setFeatureEnabled(state, static_cast<Feature>(index), false);
  }
  for (const Feature feature : features) extras::setFeatureEnabled(state, feature, true);
  CHECK(extrasStore().commit(state));
  return restart();
}

template <typename Change>
void changeExtras(const Change change) {
  ExtrasState state = extrasStore().state();
  change(state);
  CHECK(extrasStore().commit(state));
}

uint32_t sequenceIn(const char* path, const size_t offset) {
  const auto found = Storage.files().find(path);
  if (found == Storage.files().end() || found->second.size() < offset + 4) return 0;
  const uint8_t* bytes = found->second.data() + offset;
  return bytes[0] | (bytes[1] << 8U) | (bytes[2] << 16U) | (static_cast<uint32_t>(bytes[3]) << 24U);
}

// The slot the next main save goes to: the one the store does not have open.
const char* nextMainSlot(Game& game) {
  const uint32_t active = game.state().sequence;
  return sequenceIn(MAIN_A, pokemon::POKEMON_SNAPSHOT_HEADER_BYTES + 108) == active ? MAIN_B : MAIN_A;
}

// The slot the next extras save goes to: the one a save of the same state now
// does not use.
const char* nextExtrasSlot() {
  Storage.forgetWrittenPaths();
  CHECK(extrasStore().commit(ExtrasState(extrasStore().state())));
  return Storage.writtenPaths().count(EXTRAS_A) != 0 ? EXTRAS_B : EXTRAS_A;
}

size_t countSpecies(Game& game, const uint16_t speciesId) {
  size_t count = 0;
  struct Context {
    uint16_t speciesId;
    size_t& count;
  } context{speciesId, count};
  CHECK(game.store.visitRecords(
      [](void* raw, const pokemon::PokemonRecord& record) {
        auto& wanted = *static_cast<Context*>(raw);
        if (record.speciesId == wanted.speciesId) ++wanted.count;
      },
      &context));
  return count;
}

uint32_t bagTotal(const pokemon::PokemonState& state) {
  uint32_t total = 0;
  for (const uint8_t count : state.bagCounts) total += count;
  return total;
}

size_t countEncounters(const pokemon::PokemonState& state) {
  size_t count = 0;
  for (const pokemon::PendingEvent& event : state.pendingEvents) {
    count += event.kind == pokemon::PendingEventKind::Encounter ? 1 : 0;
  }
  return count;
}

void readyEgg() {
  changeExtras([](ExtrasState& state) {
    state.eggSpeciesId = EGG_SPECIES;
    state.eggPagesRemaining = 0;
    state.eggFlags = 0;
  });
}

// All three of the day's quests done, nothing claimed.
void finishQuests(Game& game) {
  testClock = {true, TODAY};
  CHECK(game.service.refreshDailyQuests() == ServiceStatus::Ok);
  changeExtras([](ExtrasState& state) { state.questDoneMask = extras::QUEST_SLOT_MASK; });
}

// --- 1. The card cannot be read for a moment ---------------------------------

// However long the bad moment lasts, and wherever in a reading checkpoint it
// ends, the egg, the passes and the streak marks are still there afterwards.
void aBadMomentNeverWipesTheExtras() {
  for (size_t failedReads = 1; failedReads <= 40; ++failedReads) {
    auto game = newGame({Feature::Eggs, Feature::DailyQuests, Feature::Streaks, Feature::PostGame});
    testClock = {true, TODAY};
    testStreak = {true, 6, TODAY};
    changeExtras([](ExtrasState& state) {
      state.eggSpeciesId = EGG_SPECIES;
      state.eggPagesRemaining = 700;
      state.battlePasses = 2;
      state.towerBestStreak = 9;
      state.lastRewardedStreakMilestone = 14;
    });
    Storage.setFailNextOpens(EXTRAS_A, failedReads);
    extrasStore().load();
    CHECK(game->service.creditMinutes(5, 40));
    Storage.setFailNextOpens(EXTRAS_A, 0);
    game = restart();
    const ExtrasState& after = extrasStore().state();
    const bool kept = after.eggSpeciesId == EGG_SPECIES && after.eggPagesRemaining == 700 && after.battlePasses == 2 &&
                      after.towerBestStreak == 9 && after.lastRewardedStreakMilestone == 14;
    if (!kept) std::fprintf(stderr, "  extras wiped after %u failed reads\n", static_cast<unsigned>(failedReads));
    CHECK(kept);
  }
}

// --- 2. A save that worked but was reported as failed --------------------------

void anEggNeverHatchesTwice() {
  auto game = newGame({Feature::Eggs});
  readyEgg();
  Storage.setFailNextOpens(nextMainSlot(*game), 1);  // the check right after the save misreads
  uint32_t recordId = 0;
  uint16_t speciesId = 0;
  CHECK(game->service.hatchReadyEgg(recordId, speciesId) == ServiceStatus::Ok);
  CHECK(recordId != 0 && speciesId == EGG_SPECIES);
  game = restart();
  (void)game->service.hatchReadyEgg(recordId, speciesId);
  CHECK(countSpecies(*game, EGG_SPECIES) == 1);
  CHECK(!extras::hasEgg(extrasStore().state()));
}

// The save cannot be opened again either: the hatch is settled later, once.
void anEggHatchLeftUnsureIsSettledOnce() {
  auto game = newGame({Feature::Eggs});
  readyEgg();
  Storage.setFailNextOpens(nextMainSlot(*game), 3);
  uint32_t recordId = 0;
  uint16_t speciesId = 0;
  CHECK(game->service.hatchReadyEgg(recordId, speciesId) == ServiceStatus::StorageError);
  game = restart();
  (void)game->service.hatchReadyEgg(recordId, speciesId);
  CHECK(countSpecies(*game, EGG_SPECIES) == 1);
  CHECK(!extras::hasEgg(extrasStore().state()));
}

// A save that really failed keeps the egg.
void anEggWhoseSaveFailedStaysReady() {
  auto game = newGame({Feature::Eggs});
  readyEgg();
  Storage.setUnreadableFile(nextMainSlot(*game) == std::string(MAIN_A) ? MAIN_B : MAIN_A);  // the save it copies from
  uint32_t recordId = 0;
  uint16_t speciesId = 0;
  CHECK(game->service.hatchReadyEgg(recordId, speciesId) == ServiceStatus::StorageError);
  Storage.setUnreadableFile("");
  game = restart();
  CHECK(countSpecies(*game, EGG_SPECIES) == 0);
  CHECK(game->service.hatchReadyEgg(recordId, speciesId) == ServiceStatus::Ok);
  CHECK(countSpecies(*game, EGG_SPECIES) == 1);
}

void questRewardsAreNeverPaidTwice() {
  auto game = newGame({Feature::DailyQuests});
  finishQuests(*game);
  const uint32_t bagBefore = bagTotal(game->state());
  Storage.setFailNextOpens(nextMainSlot(*game), 1);
  extras::QuestRewards granted{};
  CHECK(game->service.claimQuestRewards(granted) == ServiceStatus::Ok);
  CHECK(granted.count == 4);
  game = restart();
  (void)game->service.claimQuestRewards(granted);
  CHECK(bagTotal(game->state()) == bagBefore + 4U);
}

void awardItemsAreNeverGivenTwice() {
  auto game = newGame({Feature::Awards});
  pokemon::PokemonState state = game->state();
  state.battleProgress = pokemon::POKEMON_GYM_PROGRESS_MASK;
  CHECK(game->store.commit(state));
  const uint32_t bagBefore = bagTotal(game->state());
  Storage.setFailNextOpens(nextMainSlot(*game), 1);
  extras::AwardDelivery delivery{};
  CHECK(game->service.takeExtrasAwards(delivery));
  const uint32_t given = delivery.itemCount;
  CHECK(given > 0);
  game = restart();
  (void)game->service.takeExtrasAwards(delivery);
  CHECK(bagTotal(game->state()) == bagBefore + given);
}

void aBookBossNeverComesTwice() {
  auto game = newGame({Feature::BookBoss});
  changeExtras([](ExtrasState& state) { CHECK(extras::holdBoss(state, 149)); });
  Storage.setFailNextOpens(nextMainSlot(*game), 1);
  CHECK(game->service.deliverHeldExtrasBoss());
  game = restart();
  (void)game->service.deliverHeldExtrasBoss();
  CHECK(countEncounters(game->state()) == 1);
}

// Reading saves several times (the minutes, the bonus XP, the milestone), so
// every read of either slot takes its turn at being the one that fails.
void aStreakMilestoneNeverComesTwice() {
  for (const char* path : {MAIN_A, MAIN_B}) {
    bool misread = true;
    for (size_t skipped = 0; misread; ++skipped) {
      auto game = newGame({Feature::Streaks});
      testStreak = {true, 7, TODAY};
      Storage.setFailNextOpens(path, 1, skipped);
      (void)game->service.creditMinutes(1, 40);
      misread = !Storage.failOpensPending();
      Storage.setFailNextOpens(path, 0);
      game = restart();
      (void)game->service.creditMinutes(1, 40);
      CHECK(countEncounters(game->state()) == 1);
    }
  }
}

// --- 3. Battle Tower -----------------------------------------------------------

void aTowerFightNeverPaysTwice() {
  auto game = newGame({Feature::PostGame});
  changeExtras([](ExtrasState& state) {
    state.towerRunSeed = 77;
    state.towerRunWins = 0;
  });
  const uint32_t xpBefore = game->leaderXp();
  extras::TowerWin win{};
  uint8_t reward = 0;
  Storage.setUnreadableFile(nextExtrasSlot());  // the win cannot be saved
  CHECK(game->service.noteExtrasTowerWin(LEADER, 40, win, reward) == ServiceStatus::StorageError);
  Storage.setUnreadableFile("");
  CHECK(extrasStore().state().towerRunWins == 0);  // the same trainer is still waiting
  CHECK(game->leaderXp() == xpBefore);
  CHECK(game->service.noteExtrasTowerWin(LEADER, 40, win, reward) == ServiceStatus::Ok);
  CHECK(win.wins == 1);
  CHECK(game->leaderXp() == xpBefore + 40U);
}

// --- 4. The clock is lost and found again ----------------------------------------

void theSameDaysQuestsArePaidOnce() {
  auto game = newGame({Feature::DailyQuests});
  finishQuests(*game);
  extras::QuestRewards granted{};
  CHECK(game->service.claimQuestRewards(granted) == ServiceStatus::Ok);
  testClock = {};  // the battery ran out: no clock until the next sync
  game = restart();
  CHECK(game->service.creditMinutes(5, 40));
  testClock = {true, TODAY};
  CHECK(game->service.refreshDailyQuests() == ServiceStatus::Ok);
  CHECK(extrasStore().state().questDayAnchor == TODAY);
  CHECK(extrasStore().state().questDoneMask == extras::QUEST_SLOT_MASK);
  CHECK(extrasStore().state().questRewardedMask == (extras::QUEST_SLOT_MASK | extras::QUEST_BONUS_BIT));
  // The next day still brings a new set.
  testClock = {true, TODAY + 1};
  CHECK(game->service.refreshDailyQuests() == ServiceStatus::Ok);
  CHECK(extrasStore().state().questDoneMask == 0 && extrasStore().state().questDayAnchor == TODAY + 1);
}

// --- 5. One misread right after the extras were saved ------------------------------

void aClaimedRewardIsNotLostToOneMisread() {
  auto game = newGame({Feature::DailyQuests});
  finishQuests(*game);
  const uint32_t bagBefore = bagTotal(game->state());
  Storage.setFailNextOpens(nextExtrasSlot(), 1);
  extras::QuestRewards granted{};
  (void)game->service.claimQuestRewards(granted);
  game = restart();
  (void)game->service.claimQuestRewards(granted);
  CHECK(bagTotal(game->state()) == bagBefore + 4U);
}

// --- 6. The save is left closed while reading --------------------------------

// The streak milestone save cannot be checked, and neither can the save be
// opened again. Once the card recovers, the same reading session goes on
// counting.
void readingGoesOnAfterAnUnsureMilestoneSave() {
  size_t unsure = 0;
  for (const char* path : {MAIN_A, MAIN_B}) {
    for (size_t skipped = 0; skipped < 30; ++skipped) {
      auto game = newGame({Feature::Streaks});
      testStreak = {true, 7, TODAY};
      const uint32_t minutesBefore = game->state().lifetimeMinutes;
      CHECK(game->service.beginReadingSession());
      Storage.setFailNextOpens(path, 3, skipped);  // the check, then both tries to open it again
      const bool credited = game->service.creditMinutes(1, 40);
      Storage.setFailNextOpens(path, 0);
      if (!credited || game->store.isReady()) continue;
      ++unsure;
      CHECK(game->service.creditMinutes(1, 40));  // before anything else opens the save
      CHECK(game->state().lifetimeMinutes == minutesBefore + 2U);
      CHECK(countEncounters(game->state()) <= 1);  // 0 when it was never written
    }
  }
  CHECK(unsure > 0);
}

}  // namespace

int main() {
  pokemon::setExtrasQuestClockSource(testClockSource);
  pokemon::setExtrasStreakInputSource(testStreakSource);
  const struct {
    const char* name;
    void (*run)();
  } tests[] = {
      {"aBadMomentNeverWipesTheExtras", aBadMomentNeverWipesTheExtras},
      {"anEggNeverHatchesTwice", anEggNeverHatchesTwice},
      {"anEggHatchLeftUnsureIsSettledOnce", anEggHatchLeftUnsureIsSettledOnce},
      {"anEggWhoseSaveFailedStaysReady", anEggWhoseSaveFailedStaysReady},
      {"questRewardsAreNeverPaidTwice", questRewardsAreNeverPaidTwice},
      {"awardItemsAreNeverGivenTwice", awardItemsAreNeverGivenTwice},
      {"aBookBossNeverComesTwice", aBookBossNeverComesTwice},
      {"aStreakMilestoneNeverComesTwice", aStreakMilestoneNeverComesTwice},
      {"aTowerFightNeverPaysTwice", aTowerFightNeverPaysTwice},
      {"theSameDaysQuestsArePaidOnce", theSameDaysQuestsArePaidOnce},
      {"aClaimedRewardIsNotLostToOneMisread", aClaimedRewardIsNotLostToOneMisread},
      {"readingGoesOnAfterAnUnsureMilestoneSave", readingGoesOnAfterAnUnsureMilestoneSave},
  };
  for (const auto& test : tests) {
    const int before = failures;
    test.run();
    std::printf("%s %s\n", failures == before ? "ok    " : "FAILED", test.name);
  }
  return failures == 0 ? 0 : 1;
}
