#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasRival.h"

#include <algorithm>
#include <array>
#include <bit>
#include <span>

#include "PokemonBattle.h"
#include "PokemonSpecies.h"

namespace pokemon::extras {
namespace {

struct RivalPoint {
  uint8_t badges;       // needed to reach it
  bool afterChampion;   // also needs the Champion beaten
  int8_t levelOffset;   // from the party's highest level
  uint8_t aiSkill;
};

constexpr std::array<RivalPoint, RIVAL_POINT_COUNT> POINTS{{
    {1, false, -2, 1},
    {3, false, -1, 1},
    {5, false, -1, 2},
    {8, false, 0, 2},
    {8, true, 2, 3},
}};

constexpr uint16_t BADGE_MASK = 0x00FFU;  // battleProgress bits 0-7: the 8 gyms
constexpr uint8_t STONE_OR_TRADE_LEVEL = 30;  // as in PokemonTrainers.cpp

static_assert(RIVAL_POINT_COUNT + 1U == MAX_GYM_TEAM_SIZE, "the last point uses the whole Champion roster");

bool validPoint(const uint8_t point) { return point >= 1 && point <= RIVAL_POINT_COUNT; }

// `speciesId`, stepped back to the stage a Pokemon of `level` can have.
uint16_t stageAtLevel(uint16_t speciesId, const uint8_t level) {
  for (uint16_t candidate = 1; candidate <= KANTO_SPECIES_COUNT; ++candidate) {
    for (const EvolutionRule& rule : evolutionsFor(candidate)) {
      if (rule.targetSpeciesId != speciesId) continue;
      const uint8_t needed = rule.trigger == EvolutionTrigger::Level ? rule.minimumLevel : STONE_OR_TRADE_LEVEL;
      return level >= needed ? speciesId : stageAtLevel(candidate, level);
    }
  }
  return speciesId;
}

}  // namespace

const char* rivalName() { return gymData(CHAMPION_GYM_INDEX)->leaderName; }

uint8_t rivalPointReached(const PokemonState& mainState) {
  const int badges = std::popcount(static_cast<uint16_t>(mainState.battleProgress & BADGE_MASK));
  const bool champion = postGameUnlocked(mainState);
  for (uint8_t point = RIVAL_POINT_COUNT; point > 0; --point) {
    const RivalPoint& rule = POINTS[point - 1U];
    if (badges >= rule.badges && (champion || !rule.afterChampion)) return point;
  }
  return 0;
}

uint8_t rivalPointWaiting(const ExtrasState& state, const PokemonState& mainState) {
  if (!isFeatureEnabled(state, Feature::Rival)) return 0;
  const uint8_t reached = rivalPointReached(mainState);
  return reached > state.rivalPointWon ? reached : 0;
}

uint8_t rivalLevel(const uint8_t point, const uint8_t partyTopLevel) {
  if (!validPoint(point)) return 0;
  return static_cast<uint8_t>(std::clamp(partyTopLevel + POINTS[point - 1U].levelOffset, 1, 100));
}

uint8_t rivalAiSkill(const uint8_t point) { return validPoint(point) ? POINTS[point - 1U].aiSkill : 1; }

bool buildRivalTeam(const uint8_t point, const uint8_t partyTopLevel, const uint16_t starterSpeciesId,
                    RematchTeam& team) {
  team = RematchTeam{};
  if (!validPoint(point) || partyTopLevel == 0) return false;
  const std::span<const GymTeamMember> roster = gymTeamFor(CHAMPION_GYM_INDEX);
  const size_t size = point + 1U;
  if (roster.size() < size) return false;
  const uint16_t starterLine =
      starterSpeciesId != 0 ? championFinalSlotFor(starterSpeciesId).speciesId : roster.back().speciesId;
  const uint8_t level = rivalLevel(point, partyTopLevel);
  for (size_t index = 0; index < size; ++index) {
    const uint16_t line = index + 1U == size ? starterLine : roster[index].speciesId;
    GymTeamMember& member = team.members[index];
    member.speciesId = stageAtLevel(line, level);
    member.level = level;
    std::array<uint8_t, BATTLE_MOVE_SLOTS> pp{};
    defaultMovesetForLevel(member.speciesId, level, member.moves, pp);
  }
  team.count = size;
  return true;
}

bool recordRivalWin(ExtrasState& state, const PokemonState& mainState, const uint8_t point) {
  if (point == 0 || rivalPointWaiting(state, mainState) != point) return false;
  state.rivalPointWon = point;
  return true;
}

}  // namespace pokemon::extras

#endif
