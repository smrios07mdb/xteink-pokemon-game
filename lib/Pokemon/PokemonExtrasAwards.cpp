#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasAwards.h"

#include <algorithm>
#include <bit>

#include "PokemonBattleTypes.h"

namespace pokemon::extras {
namespace {

struct AwardRule {
  uint32_t need;
  uint8_t itemId;
  uint32_t shinyDenominator;
};

constexpr uint8_t ITEM_ULTRA_BALL = 9;
constexpr uint8_t ITEM_MASTER_BALL = 10;
constexpr uint8_t ITEM_MAX_REVIVE = 16;
constexpr uint8_t ITEM_FULL_RESTORE = 17;
constexpr uint8_t ITEM_RARE_CANDY = 24;
constexpr uint8_t ITEM_MAX_ELIXIR = 28;

// In Award order.
constexpr std::array<AwardRule, AWARD_COUNT> RULES{{
    {50, 0, 48},
    {100, 0, 40},
    {KANTO_SPECIES_COUNT, 0, 32},
    {10, ITEM_ULTRA_BALL, 0},
    {50, ITEM_FULL_RESTORE, 0},
    {100, ITEM_MASTER_BALL, 0},
    {1, ITEM_RARE_CANDY, 0},
    {10, ITEM_MAX_ELIXIR, 0},
    {25, ITEM_MASTER_BALL, 0},
    {8, ITEM_MAX_REVIVE, 0},
    {1, ITEM_MASTER_BALL, 0},
    {1, ITEM_RARE_CANDY, 0},
}};

constexpr uint16_t GYM_BADGE_MASK = 0x00FFU;  // battleProgress bits 0-7: the 8 gyms

bool awardsOn(const ExtrasState& state) { return isFeatureEnabled(state, Feature::Awards); }

uint8_t bagCountOf(const PokemonState& mainState, const uint8_t itemId) {
  return mainState.bagCounts[itemId - EVOLUTION_ITEM_COUNT - 1U];
}

}  // namespace

AwardGoal awardGoal(const Award award, const ExtrasState& state, const PokemonState& mainState,
                    const uint32_t booksRead) {
  AwardGoal goal{};
  goal.need = RULES[static_cast<uint8_t>(award)].need;
  switch (award) {
    case Award::Pokedex50:
    case Award::Pokedex100:
    case Award::Pokedex151:
      goal.have = countMarkedSpecies(mainState.caughtSpecies);
      break;
    case Award::Read10Hours:
    case Award::Read50Hours:
    case Award::Read100Hours:
      goal.have = mainState.lifetimeMinutes / 60U;
      break;
    case Award::Book1:
    case Award::Books10:
    case Award::Books25:
      goal.have = std::max<uint32_t>(booksRead, state.ribbonCount);
      break;
    case Award::Badges8:
      goal.have = std::popcount(static_cast<uint16_t>(mainState.battleProgress & GYM_BADGE_MASK));
      break;
    case Award::Champion:
      goal.have = (mainState.battleProgress >> (CHAMPION_GYM_INDEX - 1U)) & 1U;
      break;
    case Award::RivalLast:
      goal.have = state.rivalPointWon >= RIVAL_POINT_COUNT ? 1 : 0;
      break;
  }
  return goal;
}

uint8_t awardItem(const Award award) { return RULES[static_cast<uint8_t>(award)].itemId; }

uint32_t awardShinyDenominator(const Award award) { return RULES[static_cast<uint8_t>(award)].shinyDenominator; }

uint32_t wildShinyDenominator(const ExtrasState& state, const PokemonState& mainState) {
  uint32_t denominator = BASE_SHINY_DENOMINATOR;
  if (!awardsOn(state)) return denominator;
  const uint32_t caught = countMarkedSpecies(mainState.caughtSpecies);
  for (const AwardRule& rule : RULES) {
    if (rule.shinyDenominator != 0 && caught >= rule.need) {
      denominator = std::min(denominator, rule.shinyDenominator);
    }
  }
  return denominator;
}

uint16_t earnedAwards(const ExtrasState& state, const PokemonState& mainState, const uint32_t booksRead) {
  uint16_t earned = state.awardsEarned;
  for (uint8_t index = 0; index < AWARD_COUNT; ++index) {
    const auto award = static_cast<Award>(index);
    const AwardGoal goal = awardGoal(award, state, mainState, booksRead);
    if (goal.have >= goal.need) earned = static_cast<uint16_t>(earned | awardBit(award));
  }
  return earned;
}

uint8_t awardTally(const uint16_t mask) { return static_cast<uint8_t>(std::popcount(mask)); }

bool earnAwards(ExtrasState& state, const PokemonState& mainState, const uint32_t booksRead) {
  if (!awardsOn(state)) return false;
  const uint16_t earned = earnedAwards(state, mainState, booksRead);
  if (earned == state.awardsEarned) return false;
  state.awardsEarned = earned;
  return true;
}

AwardWait awardWaiting(const ExtrasState& state, const PokemonState& mainState) {
  if (!awardsOn(state)) return AwardWait::None;
  const uint16_t earned = earnedAwards(state, mainState, 0);
  const auto pending = static_cast<uint16_t>(earned & ~state.awardsGiven);
  if (pending == 0) return AwardWait::None;
  if ((earned & ~state.awardsTold) != 0) return AwardWait::Ready;
  for (uint8_t index = 0; index < AWARD_COUNT; ++index) {
    if ((pending & awardBit(static_cast<Award>(index))) == 0) continue;
    const uint8_t itemId = RULES[index].itemId;
    if (itemId == 0 || bagCountOf(mainState, itemId) < UINT8_MAX) return AwardWait::Ready;
  }
  return AwardWait::NeedsRoom;
}

AwardDelivery takeAwards(ExtrasState& state, const PokemonState& mainState) {
  AwardDelivery delivery{};
  if (!awardsOn(state)) return delivery;
  uint16_t listed = static_cast<uint16_t>(state.awardsEarned & ~state.awardsTold);
  for (uint8_t index = 0; index < AWARD_COUNT; ++index) {
    const uint16_t bit = awardBit(static_cast<Award>(index));
    if ((state.awardsEarned & bit) == 0 || (state.awardsGiven & bit) != 0) continue;
    const uint8_t itemId = RULES[index].itemId;
    if (itemId != 0) {
      // Room for this one on top of the same item from earlier awards in this batch.
      const auto pending = std::count(delivery.itemIds.begin(), delivery.itemIds.begin() + delivery.itemCount, itemId);
      if (bagCountOf(mainState, itemId) + pending >= UINT8_MAX) {
        delivery.waiting = static_cast<uint16_t>(delivery.waiting | bit);
        continue;
      }
      delivery.itemIds[delivery.itemCount++] = itemId;
      listed = static_cast<uint16_t>(listed | bit);
    }
    state.awardsGiven = static_cast<uint16_t>(state.awardsGiven | bit);
  }
  state.awardsTold = state.awardsEarned;
  delivery.listed = listed;
  return delivery;
}

}  // namespace pokemon::extras

#endif
