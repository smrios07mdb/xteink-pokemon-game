// Throwaway saves for the screen pictures (scripts/extras/screens.py). Not a
// test: the script compiles and runs it.
//
//   ExtrasScreenSave <scene> <out-dir> <unix-time>
//
// Starts from the compat test's fixture save, adds what `scene` needs, and
// writes the resulting pokemon-*.bin files to <out-dir>. Everything a picture
// shows comes from here and from <unix-time>, never from a real save.
//
//   fresh     the fixture as it is
//   egg       fresh plus an egg
//   sleep     egg with the Party sleep screen switched on
//   box       fresh plus two Pokemon in the PC Box, one of them in Day Care
//   waiting   box plus an egg, a finished quest, a trader, a Safari ticket and
//             the rival
//   safari    fresh plus an open Safari visit
//   champion  every gym beaten, Battle Passes and a tower run

#include <HalStorage.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "PokemonExtras.h"
#include "PokemonExtrasAwards.h"
#include "pokemon_extras_compat/PokemonExtrasFixtureSave.h"
#include "pokemon/PokemonExtrasStore.h"
#include "pokemon/PokemonIvEvStore.h"
#include "pokemon/PokemonStore.h"

namespace {

using pokemon::extras::ExtrasState;

constexpr const char* SAVE_FILES[] = {"pokemon-a.bin", "pokemon-b.bin", "pokemon-ivev-a.bin",
                                      "pokemon-ivev-b.bin", "pokemon-extras-a.bin", "pokemon-extras-b.bin"};
constexpr uint32_t DAY_CARE_RECORD = 4;
constexpr uint32_t TRADE_RECORD = 5;
constexpr uint32_t SEED = 0x2468ACE1U;
constexpr int64_t SECONDS_PER_DAY = 86400;
constexpr int64_t DAYS_1970_TO_2000 = 10957;  // readingStatsDayIndex() counts from 2000-01-01

uint32_t fixedEntropy() { return SEED; }

bool setLevel(pokemon::PokemonStore& store, const pokemon::PokemonState& state, const uint32_t recordId,
              const uint8_t level) {
  pokemon::PokemonRecord record{};
  if (!store.readRecord(recordId, record)) return false;
  const uint32_t base = pokemon::xpRequired(level);
  record.totalXp = level >= 100 ? base : base + (pokemon::xpRequired(static_cast<uint8_t>(level + 1)) - base) / 3;
  return store.commit(state, pokemon::RecordMutation{recordId, record, pokemon::RecordMutationKind::Replace});
}

bool addBoxed(pokemon::PokemonStore& store, pokemon::PokemonState& state, const uint32_t recordId,
              const uint16_t speciesId, const uint8_t level) {
  pokemon::PokemonRecord record{};
  record.recordId = recordId;
  record.totalXp = pokemon::xpRequired(level);
  record.speciesId = speciesId;
  record.caughtLevel = level;
  record.gender = pokemon::Gender::Male;
  record.origin = pokemon::Origin::Caught;
  return pokemon::markSpecies(state.seenSpecies, speciesId) && pokemon::markSpecies(state.caughtSpecies, speciesId) &&
         store.commit(state, pokemon::RecordMutation{recordId, record, pokemon::RecordMutationKind::Append});
}

// The hidden stats the game would otherwise roll the first time it needs them.
bool addHiddenStats(const uint32_t recordCount) {
  pokemon::PokemonIvEvStore ivEvStore;
  for (uint32_t recordId = 1; recordId <= recordCount; ++recordId) {
    pokemon::IvEvEntry entry{};
    entry.recordId = recordId;
    for (size_t stat = 0; stat < entry.iv.size(); ++stat) entry.iv[stat] = static_cast<uint8_t>(5U + recordId + stat);
    if (!ivEvStore.upsertEntry(entry)) return false;
  }
  return true;
}

void addEgg(ExtrasState& extras) {
  extras.eggSpeciesId = 133;
  extras.eggPagesRemaining = 180;
}

// One quest finished and unclaimed, one half done, one untouched.
void addQuests(ExtrasState& extras, const uint32_t today) {
  using pokemon::extras::QuestKind;
  extras.questDayAnchor = today;
  extras.questIds = {static_cast<uint8_t>(QuestKind::Read20), static_cast<uint8_t>(QuestKind::EggPages100),
                     static_cast<uint8_t>(QuestKind::WinWild)};
  extras.questProgress = {20, 45, 0};
  extras.questDoneMask = 0x01U;
}

bool buildScene(const std::string& scene, const uint32_t today) {
  if (!buildPokemonFixtureSave()) return false;
  pokemon::PokemonStore store;
  pokemon::PokemonState state{};
  if (store.begin() != pokemon::StoreBeginResult::Ready || !store.loadState(state)) return false;
  pokemon::PokemonExtrasStore extrasStore(fixedEntropy);
  const auto extras = std::make_unique<ExtrasState>(extrasStore.state());
  pokemon::extras::seedRandom(*extras, SEED);
  state.starterSpeciesId = 25;
  state.lifetimeMinutes = 754;

  if (scene == "egg" || scene == "sleep") {
    addEgg(*extras);
    pokemon::extras::setFeatureEnabled(*extras, pokemon::extras::Feature::PartySleepScreen, scene == "sleep");
  } else if (scene == "box" || scene == "waiting") {
    if (!setLevel(store, state, 1, 24) || !addBoxed(store, state, DAY_CARE_RECORD, 63, 14) ||
        !addBoxed(store, state, TRADE_RECORD, 93, 25)) {
      return false;
    }
    extras->dayCareRecordId = DAY_CARE_RECORD;
    if (scene == "waiting") {
      addEgg(*extras);
      addQuests(*extras, today);
      state.battleProgress = 0x0007U;  // three badges: the rival's second point
      extras->tradeMinuteAnchor = state.lifetimeMinutes;
      extras->tradeAskedRecordId = TRADE_RECORD;
      extras->tradeAskedSpeciesId = 93;
      extras->tradeOfferedSpeciesId = 64;
      extras->tradeOfferedGender = static_cast<uint8_t>(pokemon::Gender::Male);
      extras->safariTickets = 2;
    }
  } else if (scene == "safari") {
    extras->safariBalls = 9;
    extras->safariNumber = 3;
    extras->safariSpeciesId = 113;
    extras->safariLevel = 23;
    extras->safariGender = static_cast<uint8_t>(pokemon::Gender::Female);
    extras->safariMood = 1;
  } else if (scene == "champion") {
    for (uint32_t recordId = 1; recordId <= 3; ++recordId) {
      if (!setLevel(store, state, recordId, static_cast<uint8_t>(64 - recordId))) return false;
    }
    state.battleProgress = pokemon::POKEMON_GYM_PROGRESS_MASK;
    state.lifetimeMinutes = 6125;
    for (uint16_t species = 1; species <= 60; ++species) {
      if (!pokemon::markSpecies(state.seenSpecies, species) || !pokemon::markSpecies(state.caughtSpecies, species)) {
        return false;
      }
    }
    extras->rivalPointWon = pokemon::extras::RIVAL_POINT_COUNT;
    extras->ribbonCount = 12;
    extras->battlePasses = 2;
    extras->passMinuteAnchor = state.lifetimeMinutes;
    extras->towerBestStreak = 11;
    extras->towerRunSeed = SEED;
    extras->towerRunWins = 4;
  } else if (scene != "fresh") {
    std::fprintf(stderr, "unknown scene: %s\n", scene.c_str());
    return false;
  }

  // Awards already earned were handed over before, so no message opens the game.
  pokemon::extras::earnAwards(*extras, state, 0);
  extras->awardsTold = extras->awardsEarned;
  extras->awardsGiven = extras->awardsEarned;
  return store.commit(state) && addHiddenStats(store.recordCount()) && extrasStore.commit(*extras);
}

bool writeFiles(const std::string& directory) {
  for (const char* name : SAVE_FILES) {
    const std::string path = std::string("/.crosspoint/") + name;
    if (!Storage.exists(path.c_str())) continue;
    FsFile file = Storage.open(path.c_str(), O_RDONLY);
    std::vector<uint8_t> bytes(static_cast<size_t>(file.fileSize64()));
    if (!bytes.empty()) file.read(bytes.data(), bytes.size());
    file.close();
    std::ofstream output(directory + "/" + name, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!output) return false;
  }
  return true;
}

}  // namespace

int main(const int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: %s <scene> <out-dir> <unix-time>\n", argv[0]);
    return 2;
  }
  const auto today = static_cast<uint32_t>(std::atoll(argv[3]) / SECONDS_PER_DAY - DAYS_1970_TO_2000);
  Storage.clear();
  if (!buildScene(argv[1], today) || !writeFiles(argv[2])) {
    std::fprintf(stderr, "could not write the %s save\n", argv[1]);
    return 1;
  }
  return 0;
}
