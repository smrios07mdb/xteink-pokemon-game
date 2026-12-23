#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasTrade.h"

#include <algorithm>
#include <cstdlib>

#include "PokemonExtrasRules.h"

namespace pokemon::extras {
namespace {

constexpr int RAREST = 1;
constexpr int MOST_COMMON = 4;

bool isTradable(const SpeciesData& species) {
  return species.acquisition != Acquisition::Legendary && species.acquisition != Acquisition::Special;
}

bool hasPromptWaiting(const PokemonState& mainState, const uint32_t recordId) {
  return std::any_of(mainState.pendingEvents.begin(), mainState.pendingEvents.end(), [&](const PendingEvent& event) {
    return (event.kind == PendingEventKind::Evolution || event.kind == PendingEventKind::MoveLearn) &&
           event.recordId == recordId;
  });
}

void clearOffer(ExtrasState& state) {
  state.tradeAskedRecordId = 0;
  state.tradeAskedSpeciesId = 0;
  state.tradeOfferedSpeciesId = 0;
  state.tradeOfferedGender = 0;
  state.tradePending = 0;
}

}  // namespace

uint16_t tradeEvolutionOf(const uint16_t speciesId) {
  for (const EvolutionRule& rule : evolutionsFor(speciesId)) {
    if (rule.trigger == EvolutionTrigger::Item && rule.item == EvolutionItem::LinkCable) return rule.targetSpeciesId;
  }
  return 0;
}

uint8_t tradeRarity(const SpeciesData& species) {
  // The starters and Pikachu are rare in the wild whatever their capture rate.
  if (species.speciesId == 1 || species.speciesId == 4 || species.speciesId == 7 || species.speciesId == 25) return 1;
  if (species.captureRate >= 200) return 4;
  if (species.captureRate >= 120) return 3;
  if (species.captureRate >= 60) return 2;
  return 1;
}

uint16_t chooseTradeSpecies(ExtrasState& state, const PokemonState& mainState, const uint16_t askedSpecies) {
  const SpeciesData* asked = speciesData(askedSpecies);
  if (asked == nullptr) return 0;
  const int rarity = tradeRarity(*asked);
  for (int distance = 0; distance <= MOST_COMMON - RAREST; ++distance) {
    for (const bool caught : {false, true}) {
      uint16_t chosen = 0;
      uint32_t seen = 0;
      for (uint16_t id = 1; id <= KANTO_SPECIES_COUNT; ++id) {
        const SpeciesData& species = *speciesData(id);
        if (id == askedSpecies || !isTradable(species) || species.stage != asked->stage ||
            std::abs(tradeRarity(species) - rarity) != distance ||
            isSpeciesMarked(mainState.caughtSpecies, id) != caught) {
          continue;
        }
        if (randomBelow(state, ++seen) == 0) chosen = id;
      }
      if (chosen != 0) return chosen;
    }
  }
  return 0;
}

bool canAskFor(const ExtrasState& state, const PokemonState& mainState, const PokemonRecord& record) {
  const SpeciesData* species = speciesData(record.speciesId);
  return record.recordId != 0 && species != nullptr && isTradable(*species) && !isRecordShiny(record) &&
         record.origin != Origin::Starter && record.recordId != state.dayCareRecordId &&
         !isInParty(mainState, record.recordId) && !hasPromptWaiting(mainState, record.recordId);
}

bool isTradeOpen(const ExtrasState& state) {
  return isFeatureEnabled(state, Feature::Traders) && state.tradeAskedRecordId != 0 && state.tradePending == 0;
}

bool isTraderDue(ExtrasState& state, const PokemonState& mainState) {
  if (!isFeatureEnabled(state, Feature::Traders) || state.tradeAskedRecordId != 0) return false;
  if (state.tradeMinuteAnchor == 0 || state.tradeMinuteAnchor > mainState.lifetimeMinutes) {
    state.tradeMinuteAnchor = mainState.lifetimeMinutes;
    return false;
  }
  return mainState.lifetimeMinutes - state.tradeMinuteAnchor >= TRADE_INTERVAL_MINUTES;
}

void TradeSearch::consider(const PokemonRecord& record) {
  if (!canAskFor(state_, mainState_, record)) return;
  Pick& pick = tradeEvolutionOf(record.speciesId) != 0 ? evolves_ : other_;
  if (randomBelow(state_, ++pick.seen) != 0) return;
  pick.recordId = record.recordId;
  pick.speciesId = record.speciesId;
}

bool TradeSearch::finish() {
  if (evolves_.seen == 0 && other_.seen == 0) {
    state_.tradeMinuteAnchor = mainState_.lifetimeMinutes > TRADE_INTERVAL_MINUTES - TRADE_RETRY_MINUTES
                                   ? mainState_.lifetimeMinutes - (TRADE_INTERVAL_MINUTES - TRADE_RETRY_MINUTES)
                                   : 1;
    return false;
  }
  // With both kinds in the Box: one in three. With one kind, that one.
  const bool evolves =
      evolves_.seen != 0 && (other_.seen == 0 || randomBelow(state_, TRADE_EVOLUTION_CHANCE) == 0);
  const Pick& pick = evolves ? evolves_ : other_;
  const uint16_t offered =
      evolves ? tradeEvolutionOf(pick.speciesId) : chooseTradeSpecies(state_, mainState_, pick.speciesId);
  Gender gender = Gender::Unknown;
  if (offered == 0 || !chooseGenderForSpecies(offered, randomSource(state_), gender)) return false;
  state_.tradeAskedRecordId = pick.recordId;
  state_.tradeAskedSpeciesId = pick.speciesId;
  state_.tradeOfferedSpeciesId = offered;
  state_.tradeOfferedGender = static_cast<uint8_t>(gender);
  state_.tradePending = 0;
  return true;
}

bool readTradeOffer(const ExtrasState& state, const PokemonState& mainState, const PokemonRecord& asked,
                    TradeOffer& offer) {
  if (!isTradeOpen(state) || asked.recordId != state.tradeAskedRecordId ||
      asked.speciesId != state.tradeAskedSpeciesId || !canAskFor(state, mainState, asked)) {
    return false;
  }
  offer.asked = asked;
  offer.speciesId = state.tradeOfferedSpeciesId;
  offer.gender = static_cast<Gender>(state.tradeOfferedGender);
  offer.level = levelForXp(asked.totalXp);
  return true;
}

void closeTrade(ExtrasState& state, const PokemonState& mainState) {
  clearOffer(state);
  state.tradeMinuteAnchor = mainState.lifetimeMinutes;
}

bool buildTrade(const TradeOffer& offer, PokemonState& mainState, RecordMutation& mutation) {
  PokemonRecord received{};
  received.recordId = offer.asked.recordId;
  received.totalXp = xpRequired(offer.level);
  received.speciesId = offer.speciesId;
  received.caughtLevel = offer.level;
  received.gender = offer.gender;
  received.origin = Origin::Caught;  // no new Origin value in the main save (R2)
  PokemonState updated = mainState;
  if (!validateRecord(received) || !markSpecies(updated.seenSpecies, received.speciesId) ||
      !markSpecies(updated.caughtSpecies, received.speciesId) || !validateState(updated)) {
    return false;
  }
  mainState = updated;
  mutation = RecordMutation{received.recordId, received, RecordMutationKind::Replace};
  return true;
}

bool beginTrade(ExtrasState& state) {
  if (!isTradeOpen(state)) return false;
  state.tradePending = 1;
  return true;
}

bool isTradeWritten(const ExtrasState& state, const PokemonRecord* found) {
  // The two species always differ, so the record itself says which one is there.
  return state.tradePending != 0 && found != nullptr && found->recordId == state.tradeAskedRecordId &&
         found->speciesId == state.tradeOfferedSpeciesId;
}

void settleTrade(ExtrasState& state, const PokemonState& mainState, const bool written) {
  if (written) {
    closeTrade(state, mainState);
  } else {
    state.tradePending = 0;
  }
}

}  // namespace pokemon::extras

#endif
