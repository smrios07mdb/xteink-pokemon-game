#if defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasWaiting.h"

#include "PokemonExtrasAwards.h"
#include "PokemonExtrasEggs.h"
#include "PokemonExtrasQuests.h"

namespace pokemon::extras {

WaitingSet waitingInSave(const PokemonState& state) {
  WaitingSet set = 0;
  const size_t count = pendingEventCount(state);
  for (size_t index = 0; index < count; ++index) {
    switch (state.pendingEvents[index].kind) {
      case PendingEventKind::Trainer:
        set |= waitingBit(Waiting::Trainer);
        break;
      case PendingEventKind::Encounter:
        set |= waitingBit(Waiting::NewPokemon);
        break;
      case PendingEventKind::Evolution:
        set |= waitingBit(Waiting::Evolution);
        break;
      case PendingEventKind::MoveLearn:
        set |= waitingBit(Waiting::NewMove);
        break;
      case PendingEventKind::None:
      case PendingEventKind::Item:
        break;
    }
  }
  return set;
}

WaitingSet waitingInExtras(const ExtrasState& state) {
  WaitingSet set = 0;
  if (isFeatureEnabled(state, Feature::Eggs) && isEggReadyToHatch(state)) set |= waitingBit(Waiting::EggReady);
  // questRewardsReadyMask() is already 0 with Daily quests off.
  if (questRewardsReadyMask(state) != 0) set |= waitingBit(Waiting::QuestReward);
  if (isFeatureEnabled(state, Feature::Safari) && state.safariTickets > 0) set |= waitingBit(Waiting::SafariTicket);
  return set;
}

WaitingSet waitingForAwards(const ExtrasState& state, const PokemonState& mainState) {
  switch (awardWaiting(state, mainState)) {
    case AwardWait::Ready:
      return waitingBit(Waiting::Award);
    case AwardWait::NeedsRoom:
      return waitingBit(Waiting::AwardNoRoom);
    case AwardWait::None:
      break;
  }
  return 0;
}

Waiting mostUrgentWaiting(const WaitingSet set) {
  for (uint8_t rank = 0; rank < static_cast<uint8_t>(Waiting::Count); ++rank) {
    if ((set & waitingBit(static_cast<Waiting>(rank))) != 0) return static_cast<Waiting>(rank);
  }
  return Waiting::Count;
}

}  // namespace pokemon::extras

#endif
