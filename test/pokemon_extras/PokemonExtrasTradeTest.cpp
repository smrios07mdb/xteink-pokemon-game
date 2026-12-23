// Extras trader rules (docs/extras/features/13-traders.md). The writes, the
// power cuts and the untouched save are in the compat test (SAVE-SAFETY R10).

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "PokemonExtrasTrade.h"

namespace {

using namespace pokemon;
using namespace pokemon::extras;

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

constexpr uint16_t RATTATA = 19;
constexpr uint16_t SPEAROW = 21;

PokemonRecord boxed(const uint32_t recordId, const uint16_t speciesId, const uint8_t level = 12) {
  PokemonRecord record{};
  record.recordId = recordId;
  record.speciesId = speciesId;
  record.caughtLevel = 5;
  record.totalXp = xpRequired(level) + 1;
  ExtrasState random{};
  chooseGenderForSpecies(speciesId, randomSource(random), record.gender);
  record.origin = Origin::Caught;
  return record;
}

PokemonState saveAt(const uint32_t minutes) {
  PokemonState save{};
  save.partyRecordIds[0] = 1;
  save.lifetimeMinutes = minutes;
  markSpecies(save.seenSpecies, 25);
  markSpecies(save.caughtSpecies, 25);
  return save;
}

bool search(ExtrasState& state, const PokemonState& save, const std::vector<PokemonRecord>& box) {
  TradeSearch search(state, save);
  for (const PokemonRecord& record : box) search.consider(record);
  return search.finish();
}

void eachExcludedPokemonIsNeverAsked() {
  const PokemonRecord plain = boxed(7, RATTATA);
  CHECK(canAskFor(ExtrasState{}, saveAt(300), plain));

  const auto refused = [](const ExtrasState& state, const PokemonState& save, const PokemonRecord& record) {
    ExtrasState searched = state;
    return !canAskFor(state, save, record) && !search(searched, save, {record}) && !isTradeOpen(searched);
  };
  // Party.
  PokemonState save = saveAt(300);
  save.partyRecordIds[1] = 7;
  CHECK(refused(ExtrasState{}, save, plain));
  // Day Care.
  ExtrasState state{};
  state.dayCareRecordId = 7;
  CHECK(refused(state, saveAt(300), plain));
  // Shiny.
  PokemonRecord shiny = plain;
  shiny.flags = recordFlag(RecordFlag::Shiny);
  CHECK(refused(ExtrasState{}, saveAt(300), shiny));
  // The starter, evolved or not.
  for (const uint16_t species : {25, 26}) {
    PokemonRecord starter = boxed(1, species);
    starter.origin = Origin::Starter;
    PokemonState withoutIt = saveAt(300);
    withoutIt.partyRecordIds[0] = 2;
    CHECK(refused(ExtrasState{}, withoutIt, starter));
  }
  // The legendary birds, Mewtwo and Mew.
  for (const uint16_t species : {144, 145, 146, 150, 151}) CHECK(refused(ExtrasState{}, saveAt(300), boxed(7, species)));
  // A waiting evolution or move.
  for (const PendingEventKind kind : {PendingEventKind::Evolution, PendingEventKind::MoveLearn}) {
    PokemonState prompted = saveAt(300);
    prompted.pendingEvents[0].kind = PendingEventKind::Encounter;
    prompted.pendingEvents[1].kind = kind;
    prompted.pendingEvents[1].recordId = 7;
    CHECK(refused(ExtrasState{}, prompted, plain));
    CHECK(canAskFor(ExtrasState{}, prompted, boxed(8, RATTATA)));  // another one's prompt does not matter
  }
  // Among all of them, only the plain one is ever asked for.
  PokemonState mixed = saveAt(300);
  mixed.partyRecordIds[1] = 10;
  ExtrasState dayCare{};
  dayCare.dayCareRecordId = 11;
  PokemonRecord mixedShiny = shiny;
  mixedShiny.recordId = 12;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    ExtrasState searched = dayCare;
    searched.rngState = seed * 7919U;
    CHECK(search(searched, mixed, {plain, boxed(10, RATTATA), boxed(11, 64), mixedShiny, boxed(13, 150)}));
    CHECK(searched.tradeAskedRecordId == 7);
  }
}

void theFourTradeEvolutions() {
  const uint16_t pairs[][2] = {{64, 65}, {67, 68}, {75, 76}, {93, 94}};
  int evolving = 0;
  for (uint16_t id = 1; id <= KANTO_SPECIES_COUNT; ++id) evolving += tradeEvolutionOf(id) != 0 ? 1 : 0;
  CHECK(evolving == 4);
  for (const auto& pair : pairs) {
    CHECK(tradeEvolutionOf(pair[0]) == pair[1]);
    // Alone in the Box it is always the one, even with its evolution caught.
    ExtrasState state{};
    PokemonState save = saveAt(300);
    markSpecies(save.caughtSpecies, pair[1]);
    CHECK(search(state, save, {boxed(9, pair[0], 30)}));
    CHECK(state.tradeAskedRecordId == 9 && state.tradeOfferedSpeciesId == pair[1]);
    CHECK(validateExtrasState(state));

    // With others in the Box: one offer in three.
    int asked = 0;
    constexpr int TRIES = 6000;
    ExtrasState random{};
    seedRandom(random, 0x1234ABCDU);
    for (int i = 0; i < TRIES; ++i) {
      random.tradeAskedRecordId = 0;
      CHECK(search(random, save, {boxed(7, RATTATA), boxed(8, SPEAROW), boxed(9, pair[0], 30)}));
      if (random.tradeAskedRecordId != 9) continue;
      ++asked;
      CHECK(random.tradeOfferedSpeciesId == pair[1]);
    }
    CHECK(asked > TRIES * 30 / 100 && asked < TRIES * 37 / 100);
  }
}

void anEmptyBoxMakesNoOfferAndIsAskedAgainInAnHour() {
  ExtrasState state{};
  state.tradeMinuteAnchor = 1000;
  CHECK(isTraderDue(state, saveAt(1300)));
  CHECK(!search(state, saveAt(1300), {}));
  CHECK(!isTradeOpen(state) && validateExtrasState(state));
  CHECK(!isTraderDue(state, saveAt(1359)));
  CHECK(isTraderDue(state, saveAt(1360)));
  // Everything owned is in the Party: the same.
  CHECK(!search(state, saveAt(1360), {boxed(1, 25)}));
}

void oneOfferEveryFiveHours() {
  ExtrasState state{};
  CHECK(!isTraderDue(state, saveAt(5000)));  // the clock starts on the first credit
  CHECK(!isTraderDue(state, saveAt(5299)));
  CHECK(isTraderDue(state, saveAt(5300)));
  CHECK(search(state, saveAt(5300), {boxed(7, RATTATA)}));
  // Kept until answered, however long that takes.
  CHECK(isTradeOpen(state) && !isTraderDue(state, saveAt(9000)));
  closeTrade(state, saveAt(9000));
  CHECK(!isTradeOpen(state) && validateExtrasState(state));
  CHECK(!isTraderDue(state, saveAt(9299)));
  CHECK(isTraderDue(state, saveAt(9300)));
  // A save from an earlier day starts the clock again.
  CHECK(!isTraderDue(state, saveAt(100)));
  CHECK(!isTraderDue(state, saveAt(399)) && isTraderDue(state, saveAt(400)));
  // Off: no trader, and a waiting offer is hidden, not lost.
  CHECK(search(state, saveAt(400), {boxed(7, RATTATA)}));
  setFeatureEnabled(state, Feature::Traders, false);
  CHECK(!isTradeOpen(state) && !isTraderDue(state, saveAt(9000)) && !beginTrade(state));
  setFeatureEnabled(state, Feature::Traders, true);
  CHECK(isTradeOpen(state));
}

void everySpeciesGetsAFairOffer() {
  for (uint16_t id = 1; id <= KANTO_SPECIES_COUNT; ++id) {
    const SpeciesData& asked = *speciesData(id);
    if (asked.acquisition == Acquisition::Legendary || asked.acquisition == Acquisition::Special) continue;
    ExtrasState state{};
    seedRandom(state, id);
    for (int i = 0; i < 40; ++i) {
      const uint16_t offered = chooseTradeSpecies(state, saveAt(300), id);
      const SpeciesData* species = speciesData(offered);
      CHECK(species != nullptr && offered != id);
      if (species == nullptr) continue;
      CHECK(species->acquisition != Acquisition::Legendary && species->acquisition != Acquisition::Special);
      CHECK(species->stage == asked.stage);
      // Exeggcute and Raticate have no equal: one tier away.
      const int distance = std::abs(tradeRarity(*species) - tradeRarity(asked));
      CHECK(id == 102 || id == 20 ? distance == 1 : distance == 0);
    }
  }
}

void uncaughtSpeciesComeFirst() {
  // Every partner of Rattata caught but one.
  PokemonState save = saveAt(300);
  for (uint16_t id = 1; id <= KANTO_SPECIES_COUNT; ++id) {
    if (id != SPEAROW) markSpecies(save.caughtSpecies, id);
  }
  ExtrasState state{};
  for (int i = 0; i < 50; ++i) CHECK(chooseTradeSpecies(state, save, RATTATA) == SPEAROW);
  markSpecies(save.caughtSpecies, SPEAROW);
  CHECK(chooseTradeSpecies(state, save, RATTATA) != 0);  // a full Pokedex still trades
}

void theNewPokemonIsAFreshCatchAtTheSameLevel() {
  for (const uint8_t level : {5, 12, 100}) {
    PokemonState save = saveAt(300);
    PokemonRecord asked = boxed(7, RATTATA);
    asked.totalXp = xpRequired(level);
    setNickname(asked, "Ratty");
    ExtrasState state{};
    CHECK(search(state, save, {asked}));
    TradeOffer offer{};
    CHECK(readTradeOffer(state, save, asked, offer));
    CHECK(offer.level == level && offer.asked == asked);
    RecordMutation mutation{};
    CHECK(buildTrade(offer, save, mutation));
    CHECK(mutation.kind == RecordMutationKind::Replace && mutation.requestedRecordId == 7);
    const PokemonRecord& received = mutation.record;
    CHECK(received.recordId == 7 && received.speciesId == state.tradeOfferedSpeciesId);
    CHECK(levelForXp(received.totalXp) == level && received.caughtLevel == level);
    CHECK(received.nickname[0] == '\0' && received.flags == 0 && received.origin == Origin::Caught);
    CHECK(isSpeciesMarked(save.seenSpecies, received.speciesId));
    CHECK(isSpeciesMarked(save.caughtSpecies, received.speciesId));
    CHECK(validateRecord(received) && validateState(save));
  }
}

void anOfferWhosePokemonChangedNoLongerFits() {
  const PokemonState save = saveAt(300);
  const PokemonRecord asked = boxed(7, RATTATA);
  ExtrasState state{};
  CHECK(search(state, save, {asked}));
  TradeOffer offer{};
  CHECK(readTradeOffer(state, save, asked, offer));
  CHECK(!readTradeOffer(state, save, PokemonRecord{}, offer));       // released
  CHECK(!readTradeOffer(state, save, boxed(7, 20), offer));          // evolved
  PokemonState inParty = save;
  inParty.partyRecordIds[1] = 7;
  CHECK(!readTradeOffer(state, inParty, asked, offer));              // withdrawn
  ExtrasState inDayCare = state;
  inDayCare.dayCareRecordId = 7;
  CHECK(!readTradeOffer(inDayCare, save, asked, offer));             // sent to Day Care
}

void aPendingTradeIsFinishedOrCleared() {
  const PokemonState save = saveAt(777);
  const PokemonRecord asked = boxed(7, RATTATA);
  ExtrasState state{};
  CHECK(search(state, save, {asked}));
  CHECK(beginTrade(state) && !beginTrade(state) && !isTradeOpen(state));
  CHECK(validateExtrasState(state));

  // The main save still holds the old one: the offer waits again.
  CHECK(!isTradeWritten(state, &asked));
  CHECK(!isTradeWritten(state, nullptr));
  ExtrasState cleared = state;
  settleTrade(cleared, save, false);
  CHECK(isTradeOpen(cleared) && cleared.tradeAskedRecordId == 7);

  // It holds the new one: the offer is over.
  const PokemonRecord received = boxed(7, state.tradeOfferedSpeciesId);
  CHECK(isTradeWritten(state, &received));
  settleTrade(state, save, true);
  CHECK(state.tradeAskedRecordId == 0 && state.tradePending == 0 && state.tradeMinuteAnchor == 777);
  CHECK(validateExtrasState(state));
}

void badOffersAreInvalidStates() {
  ExtrasState good{};
  good.tradeAskedRecordId = 7;
  good.tradeAskedSpeciesId = RATTATA;
  good.tradeOfferedSpeciesId = SPEAROW;
  good.tradeOfferedGender = 1;
  CHECK(validateExtrasState(good));
  for (const uint16_t species : {0, int(RATTATA), 144, 145, 146, 150, 151, 152}) {
    ExtrasState bad = good;
    bad.tradeOfferedSpeciesId = species;
    CHECK(!validateExtrasState(bad));
  }
  ExtrasState bad = good;
  bad.tradePending = 2;
  CHECK(!validateExtrasState(bad));
  bad = good;
  bad.tradeAskedRecordId = 0;
  CHECK(!validateExtrasState(bad));
  resetExtrasProgress(good);
  CHECK(good.tradeAskedRecordId == 0 && validateExtrasState(good));
}

}  // namespace

int main() {
  eachExcludedPokemonIsNeverAsked();
  theFourTradeEvolutions();
  anEmptyBoxMakesNoOfferAndIsAskedAgainInAnHour();
  oneOfferEveryFiveHours();
  everySpeciesGetsAFairOffer();
  uncaughtSpeciesComeFirst();
  theNewPokemonIsAFreshCatchAtTheSameLevel();
  anOfferWhosePokemonChangedNoLongerFits();
  aPendingTradeIsFinishedOrCleared();
  badOffersAreInvalidStates();
  if (failures == 0) std::printf("PokemonExtrasTradeTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
