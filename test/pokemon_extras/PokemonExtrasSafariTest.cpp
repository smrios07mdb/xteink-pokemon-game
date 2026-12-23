// Extras Safari Zone rules (docs/extras/features/14-safari-zone.md). The save,
// the full Box and the restart are in the compat test (SAVE-SAFETY R10).

#include <array>
#include <cstdio>
#include <vector>

#include "PokemonExtrasSafari.h"
#include "PokemonSpecies.h"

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

constexpr uint32_t HOUR = 60U * 60U;

// A fixed roll, clamped into each draw's range: 0 hits every chance, 999 none.
uint32_t fixedRoll(void* context, const uint32_t upperExclusive) {
  const uint32_t roll = *static_cast<uint32_t*>(context);
  return roll < upperExclusive ? roll : upperExclusive - 1U;
}
uint32_t alwaysRoll = 0;
uint32_t neverRoll = 999;
const RandomSource ALWAYS{&alwaysRoll, fixedRoll};
const RandomSource NEVER{&neverRoll, fixedRoll};

// The next draws in order, then "never".
struct Script {
  std::vector<uint32_t> rolls;
  size_t next = 0;
};
uint32_t scriptedRoll(void* context, const uint32_t upperExclusive) {
  auto& script = *static_cast<Script*>(context);
  const uint32_t roll = script.next < script.rolls.size() ? script.rolls[script.next++] : 999;
  return roll < upperExclusive ? roll : upperExclusive - 1U;
}

ExtrasState withTickets(const uint8_t tickets) {
  ExtrasState state{};
  state.safariTickets = tickets;
  return state;
}

ExtrasState visiting() {
  ExtrasState state = withTickets(1);
  CHECK(startSafariVisit(state, PokemonState{}, 25, ALWAYS));
  return state;
}

// --- Tickets ---------------------------------------------------------------

void tenThousandBooks() {
  for (const uint32_t seed : {1U, 20261222U, 0xCAFEF00DU}) {
    ExtrasState dice{};
    seedRandom(dice, seed);
    ExtrasState state{};
    int tickets = 0;
    int sinceLast = 0;
    int longest = 0;
    for (uint32_t book = 1; book <= 10000; ++book) {
      const SafariBookResult result = onSafariBookFinished(state, {book, HOUR}, randomSource(dice));
      ++sinceLast;
      if (result == SafariBookResult::Ticket) {
        ++tickets;
        if (sinceLast > longest) longest = sinceLast;
        sinceLast = 0;
        --state.safariTickets;  // used at once, so the cap never matters here
      } else {
        CHECK(result == SafariBookResult::NoTicket);
      }
    }
    CHECK(tickets >= 3000 && tickets <= 3700);
    CHECK(longest == 4 && sinceLast < 4);
    CHECK(validateExtrasState(state));
    std::printf("  seed %u: %d tickets in 10000 books, longest wait %d\n", static_cast<unsigned>(seed), tickets, longest);
  }
}

void theFourthBookAfterThreeMissesAlwaysGivesOne() {
  ExtrasState state{};
  for (uint32_t book = 1; book <= 3; ++book) {
    CHECK(onSafariBookFinished(state, {book, HOUR}, NEVER) == SafariBookResult::NoTicket);
  }
  CHECK(state.safariTickets == 0 && state.safariMisses == 3);
  CHECK(onSafariBookFinished(state, {4, HOUR}, NEVER) == SafariBookResult::Ticket);
  CHECK(state.safariTickets == 1 && state.safariMisses == 0);
}

void theSameBookCountsOnce() {
  ExtrasState state{};
  CHECK(onSafariBookFinished(state, {7, HOUR}, ALWAYS) == SafariBookResult::Ticket);
  const ExtrasState after = state;
  CHECK(onSafariBookFinished(state, {7, HOUR}, ALWAYS) == SafariBookResult::AlreadyCounted);
  CHECK(state == after);
  // Nor does a book Book boss counted before this switch existed.
  ExtrasState old{};
  CHECK(onBookFinished(old, PokemonState{}, {9, HOUR}) == BookFinishResult::BossHeld);
  CHECK(onSafariBookFinished(old, {9, HOUR}, ALWAYS) == SafariBookResult::AlreadyCounted);
}

void aShortBookHasNoChance() {
  ExtrasState state{};
  CHECK(onSafariBookFinished(state, {7, HOUR - 1}, ALWAYS) == SafariBookResult::TooShort);
  CHECK(state.safariTickets == 0 && state.safariMisses == 0);
  // As for a boss: counted, so reading on and marking it again does nothing.
  CHECK(onSafariBookFinished(state, {7, 2 * HOUR}, ALWAYS) == SafariBookResult::AlreadyCounted);
}

void theKindleRuleCounts() {
  ExtrasState state{};
  state.kindleMarkCount = 1;
  state.kindleMarks[0] = {7, BOSS_MIN_SYNCED_PERMILLE};
  ExtrasState switchedOff = state;
  setFeatureEnabled(switchedOff, Feature::KindleCredit, false);
  CHECK(onSafariBookFinished(state, {7, 0}, ALWAYS) == SafariBookResult::Ticket);
  CHECK(onSafariBookFinished(switchedOff, {7, 0}, ALWAYS) == SafariBookResult::TooShort);
}

void itWorksWithBookBossOffAndChangesNoBoss() {
  ExtrasState off{};
  setFeatureEnabled(off, Feature::BookBoss, false);
  CHECK(onSafariBookFinished(off, {7, HOUR}, ALWAYS) == SafariBookResult::Ticket);
  CHECK(off.rewardedBookCount == 0 && off.ribbonCount == 0 && off.heldBossSpeciesId == 0);
  // Book boss switched on later still counts that book, as it would have.
  setFeatureEnabled(off, Feature::BookBoss, true);
  CHECK(onBookFinished(off, PokemonState{}, {7, HOUR}) == BookFinishResult::BossHeld);

  // The same bosses, in the same order, with the Safari Zone on and off.
  ExtrasState with{};
  ExtrasState without{};
  setFeatureEnabled(without, Feature::Safari, false);
  seedRandom(with, 5);
  seedRandom(without, 5);
  for (uint32_t book = 1; book <= 300; ++book) {
    const BookFinish finish{book % 250 + 1, book % 5 == 0 ? 0 : HOUR};
    onSafariBookFinished(with, finish, ALWAYS);
    CHECK(onSafariBookFinished(without, finish, ALWAYS) == SafariBookResult::Ignored);
    CHECK(onBookFinished(with, PokemonState{}, finish) == onBookFinished(without, PokemonState{}, finish));
    CHECK(takeHeldBoss(with) == takeHeldBoss(without));
    CHECK(with.rngState == without.rngState && with.rewardedBookHashes == without.rewardedBookHashes &&
          with.ribbonCount == without.ribbonCount);
  }
  CHECK(without.safariBookCount == 0 && without.safariTickets == 0);
}

void ticketsWaitUpToNine() {
  ExtrasState state{};
  for (uint32_t book = 1; book <= 9; ++book) {
    CHECK(onSafariBookFinished(state, {book, HOUR}, ALWAYS) == SafariBookResult::Ticket);
  }
  state.safariMisses = 2;
  CHECK(onSafariBookFinished(state, {10, HOUR}, ALWAYS) == SafariBookResult::TicketsFull);
  CHECK(state.safariTickets == 9 && state.safariMisses == 2 && validateExtrasState(state));
}

void theBookListDropsTheOldest() {
  ExtrasState state{};
  for (uint32_t book = 1; book <= SAFARI_BOOK_CAPACITY + 1; ++book) onSafariBookFinished(state, {book, 0}, NEVER);
  CHECK(state.safariBookCount == SAFARI_BOOK_CAPACITY && state.safariBookHashes[0] == 2);
  CHECK(validateExtrasState(state));
}

// --- The visit -------------------------------------------------------------

void aTicketOpensAVisit() {
  ExtrasState none{};
  CHECK(!safariShown(none) && !startSafariVisit(none, PokemonState{}, 25, ALWAYS));
  ExtrasState state = withTickets(2);
  CHECK(safariShown(state));
  ExtrasState off = state;
  setFeatureEnabled(off, Feature::Safari, false);
  CHECK(!safariShown(off) && !startSafariVisit(off, PokemonState{}, 25, ALWAYS));

  CHECK(startSafariVisit(state, PokemonState{}, 25, ALWAYS));
  CHECK(state.safariTickets == 1 && state.safariBalls == 15 && state.safariNumber == 1 && state.safariLevel == 25);
  CHECK(state.safariMood == SAFARI_MOOD_START && validateExtrasState(state));
  CHECK(!startSafariVisit(state, PokemonState{}, 25, ALWAYS));  // one visit at a time
  CHECK(state.safariTickets == 1);
}

void onlyRareOnesNeverALegendary() {
  ExtrasState dice{};
  seedRandom(dice, 77);
  for (int visit = 0; visit < 3000; ++visit) {
    ExtrasState state = withTickets(1);
    CHECK(startSafariVisit(state, PokemonState{}, 100, randomSource(dice)));
    const SpeciesData* species = speciesData(state.safariSpeciesId);
    CHECK(species != nullptr && species->acquisition == Acquisition::Wild);
    CHECK(state.safariSpeciesId != 151 && validateExtrasState(state));
    const uint16_t chance = safariCatchPermille(state.safariSpeciesId, SAFARI_MOOD_START);
    CHECK(chance >= 60 && chance <= 200);
  }
}

void baitCalmsAndRockAngers() {
  const ExtrasState start = visiting();
  const uint16_t species = start.safariSpeciesId;
  for (uint8_t mood = 0; mood < SAFARI_MOOD_MAX; ++mood) {
    CHECK(safariCatchPermille(species, mood) < safariCatchPermille(species, mood + 1));
    CHECK(safariFleePermille(mood) < safariFleePermille(mood + 1));
  }
  SafariTurn turn{};
  ExtrasState bait = start;
  CHECK(playSafariTurn(bait, SafariAction::Bait, PokemonState{}, 25, NEVER, turn));
  CHECK(bait.safariMood == SAFARI_MOOD_START - 1 && bait.safariBalls == 15 && turn.outcome == SafariOutcome::Stayed);
  ExtrasState rock = start;
  CHECK(playSafariTurn(rock, SafariAction::Rock, PokemonState{}, 25, NEVER, turn));
  CHECK(rock.safariMood == SAFARI_MOOD_START + 1 && rock.safariBalls == 15);
  for (int i = 0; i < 5; ++i) {
    CHECK(playSafariTurn(bait, SafariAction::Bait, PokemonState{}, 25, NEVER, turn));
    CHECK(playSafariTurn(rock, SafariAction::Rock, PokemonState{}, 25, NEVER, turn));
  }
  CHECK(bait.safariMood == 0 && rock.safariMood == SAFARI_MOOD_MAX);
  CHECK(validateExtrasState(bait) && validateExtrasState(rock));

  // A roll between the two flee chances: the rock scares it off, the bait does not.
  uint32_t between = 200;
  const RandomSource roll{&between, fixedRoll};
  bait = start;
  rock = start;
  CHECK(playSafariTurn(bait, SafariAction::Bait, PokemonState{}, 25, roll, turn));
  CHECK(turn.outcome == SafariOutcome::Stayed);
  CHECK(playSafariTurn(rock, SafariAction::Rock, PokemonState{}, 25, roll, turn));
  CHECK(turn.outcome == SafariOutcome::Fled && !turn.visitOver);
  CHECK(rock.safariNumber == 2 && rock.safariMood == SAFARI_MOOD_START);
}

void theLastBallEndsTheVisit() {
  ExtrasState state = visiting();
  SafariTurn turn{};
  for (int ball = 1; ball <= 15; ++ball) {
    CHECK(playSafariTurn(state, SafariAction::Ball, PokemonState{}, 25, NEVER, turn));
    CHECK(turn.outcome == SafariOutcome::Stayed && turn.visitOver == (ball == 15));
    CHECK(validateExtrasState(state));
  }
  CHECK(!safariVisitOpen(state) && !safariShown(state));
  CHECK(!playSafariTurn(state, SafariAction::Ball, PokemonState{}, 25, NEVER, turn));

  // The last ball can still catch; the visit then ends with the catch.
  state = visiting();
  state.safariBalls = 1;
  CHECK(playSafariTurn(state, SafariAction::Ball, PokemonState{}, 25, ALWAYS, turn));
  CHECK(turn.outcome == SafariOutcome::Caught && !turn.visitOver && state.safariBalls == 0);
  CHECK(beginSafariCatch(state, 42) && validateExtrasState(state));
  CHECK(finishSafariCatch(state, PokemonState{}, 25, ALWAYS));
  CHECK(!safariVisitOpen(state) && validateExtrasState(state));
}

void sixPokemonAndItIsOver() {
  ExtrasState state = visiting();
  SafariTurn turn{};
  for (int number = 1; number <= 6; ++number) {
    CHECK(state.safariNumber == number);
    CHECK(playSafariTurn(state, SafariAction::Bait, PokemonState{}, 25, ALWAYS, turn));  // every one runs
    CHECK(turn.outcome == SafariOutcome::Fled && turn.visitOver == (number == 6));
  }
  CHECK(!safariVisitOpen(state) && validateExtrasState(state));

  state = visiting();
  endSafariVisit(state);  // Leave
  CHECK(!safariVisitOpen(state) && validateExtrasState(state));
}

void aCrashNeverGivesTwo() {
  ExtrasState state = visiting();
  Script script{{0}};  // the ball holds
  SafariTurn turn{};
  CHECK(playSafariTurn(state, SafariAction::Ball, PokemonState{}, 25, {&script, scriptedRoll}, turn));
  CHECK(turn.outcome == SafariOutcome::Caught && beginSafariCatch(state, 42));
  CHECK(!playSafariTurn(state, SafariAction::Ball, PokemonState{}, 25, ALWAYS, turn));  // settle first

  RecordMutation mutation{};
  PokemonState save{};
  save.partyRecordIds[0] = 1;
  save.caughtSpecies[0] = save.seenSpecies[0] = 1;
  CHECK(buildSafariRecord(state, save, mutation));
  CHECK(mutation.kind == RecordMutationKind::Append && mutation.record.recordId == 42);
  CHECK(mutation.record.origin == Origin::Caught && mutation.record.caughtLevel == 25);
  CHECK(save.partyRecordIds[1] == 42 && isSpeciesMarked(save.caughtSpecies, state.safariSpeciesId));

  // Cut off before the main save: the ball is back and it is still there.
  ExtrasState before = state;
  CHECK(resolvePendingSafari(before, nullptr, save, 25, ALWAYS));
  CHECK(before.safariNumber == 1 && before.safariBalls == 15 && validateExtrasState(before));
  // A different Pokemon under that id is not the catch either.
  PokemonRecord other = mutation.record;
  other.caughtLevel = 24;
  before = state;
  CHECK(resolvePendingSafari(before, &other, save, 25, ALWAYS) && before.safariNumber == 1);
  // Cut off after it: on to the next.
  CHECK(resolvePendingSafari(state, &mutation.record, save, 25, ALWAYS));
  CHECK(state.safariNumber == 2 && state.safariBalls == 14 && state.safariPendingRecordId == 0);
  CHECK(!resolvePendingSafari(state, nullptr, save, 25, ALWAYS));
}

void badStatesAreRefused() {
  const auto refused = [](void (*change)(ExtrasState&)) {
    ExtrasState state = visiting();
    CHECK(validateExtrasState(state));
    change(state);
    return !validateExtrasState(state);
  };
  CHECK(refused([](ExtrasState& s) { s.safariBalls = 16; }));
  CHECK(refused([](ExtrasState& s) { s.safariBalls = 0; }));
  CHECK(refused([](ExtrasState& s) { s.safariNumber = 7; }));
  CHECK(refused([](ExtrasState& s) { s.safariNumber = 0; }));
  CHECK(refused([](ExtrasState& s) { s.safariSpeciesId = 0; }));
  CHECK(refused([](ExtrasState& s) { s.safariSpeciesId = 144; }));
  CHECK(refused([](ExtrasState& s) { s.safariSpeciesId = 150; }));
  CHECK(refused([](ExtrasState& s) { s.safariSpeciesId = 151; }));
  CHECK(refused([](ExtrasState& s) { s.safariLevel = 101; }));
  CHECK(refused([](ExtrasState& s) { s.safariGender = 4; }));
  CHECK(refused([](ExtrasState& s) { s.safariMood = 5; }));
  CHECK(refused([](ExtrasState& s) { s.safariTickets = 10; }));
  CHECK(refused([](ExtrasState& s) { s.safariMisses = 4; }));
  CHECK(refused([](ExtrasState& s) { s.safariBookCount = 1; }));
  ExtrasState state = visiting();
  resetExtrasProgress(state);
  CHECK(!safariVisitOpen(state) && state.safariTickets == 0);
}

// For the log and the spec: what a visit gives when only Balls are thrown.
void whatAVisitGives() {
  ExtrasState dice{};
  seedRandom(dice, 99);
  int caught = 0;
  constexpr int visits = 5000;
  for (int visit = 0; visit < visits; ++visit) {
    ExtrasState state = withTickets(1);
    CHECK(startSafariVisit(state, PokemonState{}, 30, randomSource(dice)));
    while (safariVisitOpen(state)) {
      SafariTurn turn{};
      CHECK(playSafariTurn(state, SafariAction::Ball, PokemonState{}, 30, randomSource(dice), turn));
      if (turn.outcome != SafariOutcome::Caught) continue;
      ++caught;
      finishSafariCatch(state, PokemonState{}, 30, randomSource(dice));
    }
  }
  std::printf("  balls only: %.2f catches per visit\n", static_cast<double>(caught) / visits);
  CHECK(caught > visits && caught < 3 * visits);
}

// The shiny roll of a visit uses the awards' odds (15-awards.md).
void theAwardsRaiseASafariPokemonsOdds() {
  struct Draws {
    std::vector<uint32_t> asked;
    static uint32_t below(void* context, const uint32_t upperExclusive) {
      static_cast<Draws*>(context)->asked.push_back(upperExclusive);
      return upperExclusive - 1U;
    }
  };
  const auto asks = [](const uint16_t caught, const bool awardsOn, const uint32_t denominator) {
    PokemonState mainState{};
    for (uint16_t species = 1; species <= caught; ++species) markSpecies(mainState.caughtSpecies, species);
    ExtrasState state = withTickets(1);
    setFeatureEnabled(state, Feature::Awards, awardsOn);
    Draws draws;
    CHECK(startSafariVisit(state, mainState, 25, RandomSource{&draws, Draws::below}));
    return !draws.asked.empty() && draws.asked.back() == denominator;  // the shiny roll is the last
  };
  CHECK(asks(0, true, 64));
  CHECK(asks(50, true, 48));
  CHECK(asks(100, true, 40));
  CHECK(asks(151, true, 32));
  CHECK(asks(151, false, 64));
}

}  // namespace

int main() {
  theAwardsRaiseASafariPokemonsOdds();
  tenThousandBooks();
  theFourthBookAfterThreeMissesAlwaysGivesOne();
  theSameBookCountsOnce();
  aShortBookHasNoChance();
  theKindleRuleCounts();
  itWorksWithBookBossOffAndChangesNoBoss();
  ticketsWaitUpToNine();
  theBookListDropsTheOldest();
  aTicketOpensAVisit();
  onlyRareOnesNeverALegendary();
  baitCalmsAndRockAngers();
  theLastBallEndsTheVisit();
  sixPokemonAndItIsOver();
  aCrashNeverGivesTwo();
  badStatesAreRefused();
  whatAVisitGives();
  if (failures == 0) std::printf("PokemonExtrasSafariTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
