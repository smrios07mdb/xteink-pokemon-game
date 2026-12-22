// Extras rival rules (docs/extras/features/12-rival.md). The reward, the Home
// word and the untouched badges are in the compat test (SAVE-SAFETY R10).

#include <array>
#include <cstdio>
#include <cstring>

#include "PokemonExtrasRival.h"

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

constexpr uint16_t BEFORE_CHAMPION = 0x0FFFU;  // 8 badges and the Elite Four

PokemonState withProgress(const uint16_t battleProgress) {
  PokemonState state{};
  state.battleProgress = battleProgress;
  return state;
}

PokemonState withBadges(const int badges) { return withProgress(static_cast<uint16_t>((1U << badges) - 1U)); }

void heIsTheChampion() {
  CHECK(std::strcmp(rivalName(), "Blue") == 0);
  CHECK(rivalName() == gymData(CHAMPION_GYM_INDEX)->leaderName);
}

void allFivePointsInOrder() {
  const uint8_t byBadges[] = {0, 1, 1, 2, 2, 3, 3, 3, 4};
  for (int badges = 0; badges <= 8; ++badges) CHECK(rivalPointReached(withBadges(badges)) == byBadges[badges]);
  CHECK(rivalPointReached(withProgress(BEFORE_CHAMPION)) == 4);
  CHECK(rivalPointReached(withProgress(POKEMON_GYM_PROGRESS_MASK)) == 5);

  // A new game meets him at every point, once each.
  ExtrasState state{};
  int battles = 0;
  for (int step = 0; step <= 9; ++step) {
    const PokemonState save = step <= 8 ? withBadges(step) : withProgress(POKEMON_GYM_PROGRESS_MASK);
    const uint8_t point = rivalPointWaiting(state, save);
    if (point == 0) continue;
    ++battles;
    CHECK(point == battles);
    CHECK(recordRivalWin(state, save, point));
    CHECK(!recordRivalWin(state, save, point));  // one reward per point
    CHECK(rivalPointWaiting(state, save) == 0);
    CHECK(validateExtrasState(state));
  }
  CHECK(battles == 5);
}

void aSavePastFiveBadgesStartsAtTheHighestPoint() {
  ExtrasState state{};
  CHECK(rivalPointWaiting(state, withBadges(6)) == 3);
  CHECK(!recordRivalWin(state, withBadges(6), 1));  // the older points are gone
  CHECK(!recordRivalWin(state, withBadges(6), 2));
  CHECK(!recordRivalWin(state, withBadges(6), 4));  // and the next is not reached
  CHECK(state == ExtrasState{});
  CHECK(recordRivalWin(state, withBadges(6), 3));
  CHECK(rivalPointWaiting(state, withBadges(7)) == 0);
  CHECK(rivalPointWaiting(state, withBadges(8)) == 4);

  // The same with the Champion already beaten: only the last battle.
  ExtrasState late{};
  CHECK(rivalPointWaiting(late, withProgress(POKEMON_GYM_PROGRESS_MASK)) == 5);
  CHECK(recordRivalWin(late, withProgress(POKEMON_GYM_PROGRESS_MASK), 5));
  CHECK(rivalPointWaiting(late, withProgress(POKEMON_GYM_PROGRESS_MASK)) == 0);
}

void theSwitchHidesHim() {
  ExtrasState state{};
  setFeatureEnabled(state, Feature::Rival, false);
  CHECK(rivalPointWaiting(state, withBadges(5)) == 0);
  CHECK(!recordRivalWin(state, withBadges(5), 3));
  setFeatureEnabled(state, Feature::Rival, true);
  CHECK(rivalPointWaiting(state, withBadges(5)) == 3);
}

void aGameResetStartsHimAgain() {
  ExtrasState state{};
  state.rivalPointWon = RIVAL_POINT_COUNT;
  CHECK(validateExtrasState(state));
  resetExtrasProgress(state);
  CHECK(state.rivalPointWon == 0);
  state.rivalPointWon = RIVAL_POINT_COUNT + 1;
  CHECK(!validateExtrasState(state));
}

void levelsFollowTheStrongest() {
  const int offsets[] = {-2, -1, -1, 0, 2};
  for (uint8_t point = 1; point <= RIVAL_POINT_COUNT; ++point) {
    CHECK(rivalLevel(point, 40) == 40 + offsets[point - 1]);
    for (int top = 1; top <= 100; ++top) {
      const uint8_t level = rivalLevel(point, static_cast<uint8_t>(top));
      CHECK(level >= 1 && level <= 100);
    }
  }
  CHECK(rivalLevel(1, 1) == 1);
  CHECK(rivalLevel(5, 99) == 100 && rivalLevel(5, 100) == 100);
  CHECK(rivalLevel(0, 40) == 0 && rivalLevel(6, 40) == 0);
}

void teamsGrowFromTwoToSix() {
  for (uint8_t point = 1; point <= RIVAL_POINT_COUNT; ++point) {
    for (int top = 1; top <= 100; ++top) {
      RematchTeam team{};
      CHECK(buildRivalTeam(point, static_cast<uint8_t>(top), 1, team));
      CHECK(team.count == point + 1U);
      for (size_t i = 0; i < team.count; ++i) {
        CHECK(team.members[i].level == rivalLevel(point, static_cast<uint8_t>(top)));
        CHECK(team.members[i].speciesId >= 1 && team.members[i].speciesId <= KANTO_SPECIES_COUNT);
        CHECK(team.members[i].moves[0] != 0);  // never sent out without a move
      }
    }
  }
  RematchTeam team{};
  CHECK(!buildRivalTeam(0, 40, 1, team));
  CHECK(!buildRivalTeam(6, 40, 1, team));
  CHECK(!buildRivalTeam(1, 0, 1, team));

  // The last battle at a high level is the Champion's own six.
  CHECK(buildRivalTeam(5, 60, 1, team));
  const auto roster = gymTeamFor(CHAMPION_GYM_INDEX);
  for (size_t i = 0; i + 1 < roster.size(); ++i) CHECK(team.members[i].speciesId == roster[i].speciesId);
}

uint16_t starterSent(const uint16_t playerStarter, const uint8_t point, const uint8_t top) {
  RematchTeam team{};
  CHECK(buildRivalTeam(point, top, playerStarter, team));
  return team.members[team.count - 1].speciesId;
}

void hisStarterIsTheChampionsAtTheRightStage() {
  // Bulbasaur -> Charmander line, Charmander -> Squirtle, Squirtle -> Bulbasaur.
  // Party level 17 gives his level 15 at the first point.
  CHECK(starterSent(1, 1, 17) == 4 && starterSent(1, 1, 18) == 5);
  CHECK(starterSent(4, 1, 17) == 7 && starterSent(4, 1, 18) == 8);
  CHECK(starterSent(7, 1, 17) == 1 && starterSent(7, 1, 18) == 2);
  CHECK(starterSent(1, 4, 35) == 5 && starterSent(1, 4, 36) == 6);
  CHECK(starterSent(4, 4, 35) == 8 && starterSent(4, 4, 36) == 9);
  CHECK(starterSent(7, 4, 31) == 2 && starterSent(7, 4, 32) == 3);
  // At full growth it is the Champion's own last Pokemon, Pikachu included;
  // an unknown starter gets the roster's.
  for (const uint16_t starter : {1, 4, 7, 25}) {
    CHECK(starterSent(starter, 5, 60) == championFinalSlotFor(starter).speciesId);
  }
  CHECK(starterSent(0, 5, 60) == gymTeamFor(CHAMPION_GYM_INDEX).back().speciesId);
}

void theOthersAreAtTheRightStageToo() {
  RematchTeam team{};
  CHECK(buildRivalTeam(5, 10, 1, team));  // his level 12
  const uint16_t young[] = {16, 63, 111, 102, 129, 4};
  for (size_t i = 0; i < 6; ++i) CHECK(team.members[i].speciesId == young[i]);
  CHECK(buildRivalTeam(5, 28, 1, team));  // his level 30: stone and trade stages from here
  const uint16_t grown[] = {17, 65, 111, 103, 130, 5};
  for (size_t i = 0; i < 6; ++i) CHECK(team.members[i].speciesId == grown[i]);
}

}  // namespace

int main() {
  heIsTheChampion();
  allFivePointsInOrder();
  aSavePastFiveBadgesStartsAtTheHighestPoint();
  theSwitchHidesHim();
  aGameResetStartsHimAgain();
  levelsFollowTheStrongest();
  teamsGrowFromTwoToSix();
  hisStarterIsTheChampionsAtTheRightStage();
  theOthersAreAtTheRightStageToo();
  if (failures == 0) std::printf("PokemonExtrasRivalTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
