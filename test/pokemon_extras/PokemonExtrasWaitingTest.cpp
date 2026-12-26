#include <cstdio>

#include "PokemonExtrasAwards.h"
#include "PokemonExtrasQuests.h"
#include "PokemonExtrasWaiting.h"

namespace {

using namespace pokemon::extras;
using pokemon::PendingEventKind;
using pokemon::PokemonState;

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

ExtrasState eggReadyAndQuestDone() {
  ExtrasState state{};
  state.eggSpeciesId = 133;
  state.eggPagesRemaining = 0;
  state.questDayAnchor = 20406;
  state.questIds = {static_cast<uint8_t>(QuestKind::Read20), static_cast<uint8_t>(QuestKind::WinWild),
                    static_cast<uint8_t>(QuestKind::CatchAny)};
  state.questDoneMask = 0x01U;
  return state;
}

// The queue holds the kinds in the reverse of their urgency.
PokemonState everyPromptPending() {
  PokemonState state{};
  state.pendingEvents[0].kind = PendingEventKind::MoveLearn;
  state.pendingEvents[1].kind = PendingEventKind::Evolution;
  state.pendingEvents[2].kind = PendingEventKind::Encounter;
  state.pendingEvents[3].kind = PendingEventKind::Trainer;
  return state;
}

ExtrasState ticketWaiting() {
  ExtrasState state{};
  state.safariTickets = 1;
  return state;
}

void nothingWaiting() {
  CHECK(waitingInSave(PokemonState{}) == 0);
  CHECK(waitingInExtras(ExtrasState{}) == 0);
  CHECK(mostUrgentWaiting(0) == Waiting::Count);

  // An egg still counting pages, and quests not done, are not waiting.
  ExtrasState state = eggReadyAndQuestDone();
  state.eggPagesRemaining = 5;
  state.questDoneMask = 0;
  CHECK(waitingInExtras(state) == 0);

  // An item drop has no word; the "!" alone covers it.
  PokemonState items{};
  items.pendingEvents[0].kind = PendingEventKind::Item;
  CHECK(waitingInSave(items) == 0);
}

void wordsComeMostUrgentFirst() {
  WaitingSet set = static_cast<WaitingSet>(waitingInSave(everyPromptPending()) |
                                           waitingInExtras(eggReadyAndQuestDone()) | waitingBit(Waiting::Award) |
                                           waitingBit(Waiting::Trade) | waitingInExtras(ticketWaiting()) |
                                           waitingBit(Waiting::Rival) | waitingBit(Waiting::AwardNoRoom));
  const Waiting expected[] = {Waiting::EggReady,     Waiting::QuestReward, Waiting::Trainer,    Waiting::NewPokemon,
                              Waiting::Evolution,    Waiting::NewMove,     Waiting::Award,      Waiting::Trade,
                              Waiting::SafariTicket, Waiting::Rival,       Waiting::AwardNoRoom};
  static_assert(sizeof(expected) / sizeof(expected[0]) == static_cast<size_t>(Waiting::Count));
  // Each word shows only once everything above it is dealt with.
  for (const Waiting waiting : expected) {
    CHECK(mostUrgentWaiting(set) == waiting);
    set = static_cast<WaitingSet>(set & ~waitingBit(waiting));
  }
  CHECK(mostUrgentWaiting(set) == Waiting::Count);
}

// A full bag keeps a reward waiting for as long as the player keeps the items,
// so it must not hide the words that want an answer (or the ones that keep).
void aRewardWaitingForBagRoomHidesNothing() {
  PokemonState main{};
  main.lifetimeMinutes = 10 * 60;  // the 10-hour award: an Ultra Ball
  main.bagCounts[9 - pokemon::EVOLUTION_ITEM_COUNT - 1U] = 255;
  ExtrasState state{};
  // Not named in a message yet: opening the game has something to show.
  CHECK(waitingForAwards(state, main) == waitingBit(Waiting::Award));
  CHECK(earnAwards(state, main, 0));
  CHECK(takeAwards(state, main).waiting != 0);

  const WaitingSet award = waitingForAwards(state, main);
  CHECK(award == waitingBit(Waiting::AwardNoRoom));
  CHECK(mostUrgentWaiting(award) == Waiting::AwardNoRoom);
  CHECK(mostUrgentWaiting(award | waitingBit(Waiting::Trade)) == Waiting::Trade);
  CHECK(mostUrgentWaiting(award | waitingBit(Waiting::SafariTicket)) == Waiting::SafariTicket);
  CHECK(mostUrgentWaiting(award | waitingBit(Waiting::Rival)) == Waiting::Rival);

  // Room again: back above the trade, until the game is opened.
  main.bagCounts[9 - pokemon::EVOLUTION_ITEM_COUNT - 1U] = 254;
  CHECK(mostUrgentWaiting(waitingForAwards(state, main) | waitingBit(Waiting::Trade)) == Waiting::Award);
  CHECK(takeAwards(state, main).itemCount == 1);
  CHECK(waitingForAwards(state, main) == 0);
}

void switchedOffFeaturesSayNothing() {
  ExtrasState state = eggReadyAndQuestDone();
  setFeatureEnabled(state, Feature::Eggs, false);
  CHECK(waitingInExtras(state) == waitingBit(Waiting::QuestReward));
  setFeatureEnabled(state, Feature::DailyQuests, false);
  CHECK(waitingInExtras(state) == 0);

  ExtrasState ticket = ticketWaiting();
  CHECK(waitingInExtras(ticket) == waitingBit(Waiting::SafariTicket));
  setFeatureEnabled(ticket, Feature::Safari, false);
  CHECK(waitingInExtras(ticket) == 0);
}

}  // namespace

int main() {
  nothingWaiting();
  wordsComeMostUrgentFirst();
  aRewardWaitingForBagRoomHidesNothing();
  switchedOffFeaturesSayNothing();
  if (failures == 0) std::printf("PokemonExtrasWaitingTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
