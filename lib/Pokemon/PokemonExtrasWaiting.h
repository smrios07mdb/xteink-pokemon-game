#pragma once

// Extras: what is waiting in the game, for the word next to the "!" on Home
// (the Pokemon band and the Cover Grid tile). Pure and storage-free like
// PokemonExtras.h. Nothing here is persisted, so it may be reordered freely.
//
// Adding a word:
//   1. Add it to Waiting at its rank: the first one is the most urgent.
//   2. Set its bit in waitingInSave(), waitingInExtras() or waitingForAwards(),
//      or, when it needs both files, where PokemonService fills
//      PokemonDashboardSnapshot (Trade, Rival).
//   3. Give it a label in waitingLabel() (PokemonHomeAccessory.cpp).
//
// The .cpp compiles to nothing unless CROSSINK_POKEMON_EXTRAS is defined
// (SAVE-SAFETY R11).

#include <cstdint>

#include "PokemonExtras.h"

namespace pokemon::extras {

// Most urgent first.
enum class Waiting : uint8_t {
  EggReady,
  QuestReward,
  Trainer,
  NewPokemon,
  Evolution,
  NewMove,
  Award,         // opening the game hands it over, so it goes above the ones that keep
  Trade,         // waits until answered, like the rival
  SafariTicket,  // keeps, so below everything that wants an answer
  Rival,         // he waits until beaten, so he must not hide the others
  AwardNoRoom,   // last: only using up an item clears it. Home's word is "Award"
  Count,         // also "nothing is waiting"
};

// One bit per Waiting.
using WaitingSet = uint16_t;
static_assert(static_cast<uint8_t>(Waiting::Count) <= 16);

constexpr WaitingSet waitingBit(const Waiting waiting) {
  return static_cast<WaitingSet>(1U << static_cast<uint8_t>(waiting));
}

// Anywhere in the pending queue, not only at its front.
WaitingSet waitingInSave(const PokemonState& state);
// A ready egg, an unclaimed quest reward and a Safari ticket, unless that feature is off.
WaitingSet waitingInExtras(const ExtrasState& state);
// Award while opening the game would hand something over, AwardNoRoom when
// every reward left is an item the bag cannot take, else empty.
WaitingSet waitingForAwards(const ExtrasState& state, const PokemonState& mainState);
// Waiting::Count when the set is empty.
Waiting mostUrgentWaiting(WaitingSet set);

}  // namespace pokemon::extras
