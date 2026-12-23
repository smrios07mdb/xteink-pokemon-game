// Trainer Card awards (docs/extras/features/15-awards.md). The bag write, the
// save and the files are in the compat test (SAVE-SAFETY R10).

#include <array>
#include <cstdio>

#include "PokemonExtrasAwards.h"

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

constexpr uint16_t BADGES = 0x00FF;
constexpr uint16_t CHAMPION_BIT = 1U << 12U;

PokemonState caughtCount(const uint16_t count) {
  PokemonState state{};
  for (uint16_t species = 1; species <= count; ++species) markSpecies(state.caughtSpecies, species);
  return state;
}

struct Case {
  Award award;
  PokemonState below;
  PokemonState at;
  ExtrasState extrasBelow;
  ExtrasState extrasAt;
  uint32_t booksBelow;
  uint32_t booksAt;
};

Case save(const Award award, const PokemonState& below, const PokemonState& at) {
  return Case{award, below, at, {}, {}, 0, 0};
}

Case books(const Award award, const uint32_t below, const uint32_t at) {
  return Case{award, {}, {}, {}, {}, below, at};
}

std::array<Case, AWARD_COUNT> cases() {
  PokemonState minutes10{};
  PokemonState minutes50{};
  PokemonState minutes100{};
  minutes10.lifetimeMinutes = 10 * 60;
  minutes50.lifetimeMinutes = 50 * 60;
  minutes100.lifetimeMinutes = 100 * 60;
  auto minuteShort = [](PokemonState state) {
    --state.lifetimeMinutes;
    return state;
  };
  PokemonState sevenBadges{};
  PokemonState eightBadges{};
  sevenBadges.battleProgress = 0x007F;
  eightBadges.battleProgress = BADGES;
  PokemonState eliteFour{};
  PokemonState champion{};
  eliteFour.battleProgress = 0x0FFF;
  champion.battleProgress = static_cast<uint16_t>(0x0FFF | CHAMPION_BIT);
  Case rival = save(Award::RivalLast, champion, champion);
  rival.extrasBelow.rivalPointWon = RIVAL_POINT_COUNT - 1;
  rival.extrasAt.rivalPointWon = RIVAL_POINT_COUNT;
  return {
      save(Award::Pokedex50, caughtCount(49), caughtCount(50)),
      save(Award::Pokedex100, caughtCount(99), caughtCount(100)),
      save(Award::Pokedex151, caughtCount(150), caughtCount(151)),
      save(Award::Read10Hours, minuteShort(minutes10), minutes10),
      save(Award::Read50Hours, minuteShort(minutes50), minutes50),
      save(Award::Read100Hours, minuteShort(minutes100), minutes100),
      books(Award::Book1, 0, 1),
      books(Award::Books10, 9, 10),
      books(Award::Books25, 24, 25),
      save(Award::Badges8, sevenBadges, eightBadges),
      save(Award::Champion, eliteFour, champion),
      rival,
  };
}

void eachAwardJustBelowAndAtItsNumber() {
  for (const Case& entry : cases()) {
    const uint16_t bit = awardBit(entry.award);
    CHECK((earnedAwards(entry.extrasBelow, entry.below, entry.booksBelow) & bit) == 0);
    CHECK((earnedAwards(entry.extrasAt, entry.at, entry.booksAt) & bit) != 0);
    const AwardGoal below = awardGoal(entry.award, entry.extrasBelow, entry.below, entry.booksBelow);
    CHECK(below.have + 1 == below.need);
    const AwardGoal at = awardGoal(entry.award, entry.extrasAt, entry.at, entry.booksAt);
    CHECK(at.have == at.need);
  }
}

void theGamesOwnBookCountCountsWhenItIsHigher() {
  ExtrasState extrasState{};
  extrasState.ribbonCount = 10;
  CHECK(awardGoal(Award::Books10, extrasState, {}, 3).have == 10);
  CHECK(awardGoal(Award::Books10, extrasState, {}, 12).have == 12);
}

void eachItemIsGivenOnlyOnce() {
  for (const Case& entry : cases()) {
    ExtrasState extrasState = entry.extrasAt;
    CHECK(earnAwards(extrasState, entry.at, entry.booksAt));
    CHECK(validateExtrasState(extrasState));
    const AwardDelivery first = takeAwards(extrasState, entry.at);
    CHECK(validateExtrasState(extrasState));
    CHECK((first.listed & awardBit(entry.award)) != 0);
    CHECK(first.waiting == 0);
    // Every earned item arrives, one per earned item award.
    uint8_t expected = 0;
    for (uint8_t index = 0; index < AWARD_COUNT; ++index) {
      const auto award = static_cast<Award>(index);
      if ((extrasState.awardsEarned & awardBit(award)) != 0 && awardItem(award) != 0) ++expected;
    }
    CHECK(first.itemCount == expected);
    CHECK(!earnAwards(extrasState, entry.at, entry.booksAt));
    const AwardDelivery second = takeAwards(extrasState, entry.at);
    CHECK(second.listed == 0 && second.itemCount == 0 && second.waiting == 0);
    CHECK(awardWaiting(extrasState, entry.at) == AwardWait::None);
  }
}

void nineAwardsGiveAnItemAndThreeGiveOdds() {
  int items = 0;
  int odds = 0;
  for (uint8_t index = 0; index < AWARD_COUNT; ++index) {
    const auto award = static_cast<Award>(index);
    const uint8_t item = awardItem(award);
    if (item != 0) {
      CHECK(item >= 7 && item <= 83);  // a PokemonState::bagCounts slot
      CHECK(awardShinyDenominator(award) == 0);
      ++items;
    } else {
      CHECK(awardShinyDenominator(award) != 0);
      ++odds;
    }
  }
  CHECK(items == 9 && odds == 3);
}

void anAwardStaysEarnedWhenABookIsUnmarked() {
  ExtrasState extrasState{};
  CHECK(earnAwards(extrasState, {}, 1));
  CHECK((earnedAwards(extrasState, {}, 0) & awardBit(Award::Book1)) != 0);
  CHECK(!earnAwards(extrasState, {}, 0));
  CHECK(extrasState.awardsEarned == awardBit(Award::Book1));
}

void milestonesAlreadyPassedComeInOneDelivery() {
  PokemonState old = caughtCount(151);
  old.lifetimeMinutes = 200 * 60;
  old.battleProgress = 0x1FFF;
  ExtrasState extrasState{};
  extrasState.rivalPointWon = RIVAL_POINT_COUNT;
  CHECK(awardWaiting(extrasState, old) == AwardWait::Ready);
  CHECK(earnAwards(extrasState, old, 30));
  const AwardDelivery delivery = takeAwards(extrasState, old);
  CHECK(delivery.listed == AWARD_MASK && delivery.itemCount == 9 && delivery.waiting == 0);
  CHECK(awardTally(extrasState.awardsGiven) == AWARD_COUNT);
}

void aFullBagMakesTheItemWait() {
  PokemonState main{};
  main.lifetimeMinutes = 10 * 60;
  const uint8_t item = awardItem(Award::Read10Hours);
  uint8_t& count = main.bagCounts[item - EVOLUTION_ITEM_COUNT - 1U];
  count = 255;
  ExtrasState extrasState{};
  CHECK(earnAwards(extrasState, main, 0));
  // Not named yet: opening the game still has something to show.
  CHECK(awardWaiting(extrasState, main) == AwardWait::Ready);
  const AwardDelivery first = takeAwards(extrasState, main);
  // Told once, not given, so Home keeps the word.
  CHECK(first.listed == awardBit(Award::Read10Hours));
  CHECK(first.waiting == awardBit(Award::Read10Hours) && first.itemCount == 0);
  CHECK(validateExtrasState(extrasState));
  CHECK(awardWaiting(extrasState, main) == AwardWait::NeedsRoom);
  // Still full: no second message.
  const AwardDelivery still = takeAwards(extrasState, main);
  CHECK(still.listed == 0 && still.itemCount == 0 && still.waiting != 0);
  // Room again: given once, and named again.
  count = 254;
  CHECK(awardWaiting(extrasState, main) == AwardWait::Ready);
  const AwardDelivery later = takeAwards(extrasState, main);
  CHECK(later.listed == awardBit(Award::Read10Hours) && later.itemCount == 1 && later.itemIds[0] == item);
  CHECK(awardWaiting(extrasState, main) == AwardWait::None);
  CHECK(takeAwards(extrasState, main).itemCount == 0);
}

void twoAwardsOfOneItemShareTheLastSlot() {
  // Both Master Ball awards at once, room for one.
  PokemonState main{};
  main.lifetimeMinutes = 100 * 60;
  main.bagCounts[awardItem(Award::Read100Hours) - EVOLUTION_ITEM_COUNT - 1U] = 254;
  CHECK(awardItem(Award::Read100Hours) == awardItem(Award::Books25));
  ExtrasState extrasState{};
  CHECK(earnAwards(extrasState, main, 25));
  const AwardDelivery delivery = takeAwards(extrasState, main);
  CHECK(delivery.waiting == awardBit(Award::Books25));
  CHECK((extrasState.awardsGiven & awardBit(Award::Read100Hours)) != 0);
}

void shinyOddsFollowTheCaughtCount() {
  const ExtrasState on{};
  CHECK(wildShinyDenominator(on, caughtCount(0)) == 64);
  CHECK(wildShinyDenominator(on, caughtCount(49)) == 64);
  CHECK(wildShinyDenominator(on, caughtCount(50)) == 48);
  CHECK(wildShinyDenominator(on, caughtCount(99)) == 48);
  CHECK(wildShinyDenominator(on, caughtCount(100)) == 40);
  CHECK(wildShinyDenominator(on, caughtCount(150)) == 40);
  CHECK(wildShinyDenominator(on, caughtCount(151)) == 32);

  ExtrasState off{};
  setFeatureEnabled(off, Feature::Awards, false);
  CHECK(wildShinyDenominator(off, caughtCount(50)) == 64);
  CHECK(wildShinyDenominator(off, caughtCount(151)) == 64);
}

void awardsOffDoesNothing() {
  PokemonState old = caughtCount(151);
  old.lifetimeMinutes = 200 * 60;
  ExtrasState off{};
  setFeatureEnabled(off, Feature::Awards, false);
  const ExtrasState before = off;
  CHECK(!earnAwards(off, old, 30));
  CHECK(awardWaiting(off, old) == AwardWait::None);
  const AwardDelivery delivery = takeAwards(off, old);
  CHECK(delivery.listed == 0 && delivery.itemCount == 0);
  CHECK(off == before);
}

void theSwitchStartsOnAndAResetForgetsTheAwards() {
  ExtrasState state{};
  CHECK(isFeatureEnabled(state, Feature::Awards));
  state.awardsEarned = state.awardsTold = state.awardsGiven = awardBit(Award::Champion);
  setFeatureEnabled(state, Feature::Awards, false);
  resetExtrasProgress(state);
  CHECK(!isFeatureEnabled(state, Feature::Awards));
  CHECK(state.awardsEarned == 0 && state.awardsTold == 0 && state.awardsGiven == 0);
}

void impossibleMasksAreInvalid() {
  ExtrasState state{};
  state.awardsEarned = static_cast<uint16_t>(AWARD_MASK + 1U);
  CHECK(!validateExtrasState(state));
  state = {};
  state.awardsTold = 1;
  CHECK(!validateExtrasState(state));
  state = {};
  state.awardsEarned = state.awardsGiven = 1;
  CHECK(!validateExtrasState(state));
}

}  // namespace

int main() {
  eachAwardJustBelowAndAtItsNumber();
  theGamesOwnBookCountCountsWhenItIsHigher();
  eachItemIsGivenOnlyOnce();
  nineAwardsGiveAnItemAndThreeGiveOdds();
  anAwardStaysEarnedWhenABookIsUnmarked();
  milestonesAlreadyPassedComeInOneDelivery();
  aFullBagMakesTheItemWait();
  twoAwardsOfOneItemShareTheLastSlot();
  shinyOddsFollowTheCaughtCount();
  awardsOffDoesNothing();
  theSwitchStartsOnAndAResetForgetsTheAwards();
  impossibleMasksAreInvalid();
  if (failures != 0) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("PokemonExtrasAwardsTest passed\n");
  return 0;
}
