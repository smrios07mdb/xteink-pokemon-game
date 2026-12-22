#pragma once

// Extras: traders who offer a swap for a Pokemon in the PC Box
// (docs/extras/features/13-traders.md). Pure, storage-free, host-testable.
//
// This is the one extra allowed to replace a Pokemon (SAVE-SAFETY R3 and R7):
// only the boxed one the player confirmed twice, in one main-save Replace
// write that keeps its record id.
//
// Compiles to nothing without CROSSINK_POKEMON_EXTRAS (R11).

#include <cstdint>

#include "PokemonExtras.h"
#include "PokemonGame.h"
#include "PokemonSpecies.h"

namespace pokemon::extras {

constexpr uint32_t TRADE_INTERVAL_MINUTES = 300;  // credited reading between an answer and the next trader
constexpr uint32_t TRADE_RETRY_MINUTES = 60;      // the Box held nothing to ask for: look again after this
constexpr uint32_t TRADE_EVOLUTION_CHANCE = 3;    // one offer in three, while the Box holds one

// What the Trade screen shows and what the player agrees to.
struct TradeOffer {
  PokemonRecord asked{};  // as it is in the PC Box now
  uint16_t speciesId = 0;
  Gender gender = Gender::Unknown;
  uint8_t level = 0;  // of both

  bool operator==(const TradeOffer&) const = default;
};

// The species a Kadabra, Machoke, Graveler or Haunter becomes when traded, or 0.
uint16_t tradeEvolutionOf(uint16_t speciesId);

// 1 (rarest) to 4, the tiers upstream weighs wild encounters by.
uint8_t tradeRarity(const SpeciesData& species);

// The species to give for `askedSpecies`: same evolution stage and rarity, or
// the nearest rarity that has one. Not caught yet first. Never the same
// species, a legendary or Mew. 0 only for an invalid species.
uint16_t chooseTradeSpecies(ExtrasState& state, const PokemonState& mainState, uint16_t askedSpecies);

// A boxed Pokemon a trader may ask for: not in the Party or Day Care, not
// shiny, not the starter, not a legendary, no prompt waiting for it.
bool canAskFor(const ExtrasState& state, const PokemonState& mainState, const PokemonRecord& record);

// An offer waits for an answer (Traders on, no trade half done).
bool isTradeOpen(const ExtrasState& state);

// True when a trader should look through the Box now. Starts the clock the
// first time (and again when the save's reading time went backwards).
bool isTraderDue(ExtrasState& state, const PokemonState& mainState);

// One pass over every record, in any order, keeping no list: each Pokemon
// that can be asked for is equally likely.
class TradeSearch {
 public:
  TradeSearch(ExtrasState& state, const PokemonState& mainState) : state_(state), mainState_(mainState) {}
  void consider(const PokemonRecord& record);
  // Opens the offer. With nothing to ask for: false, and the next look is
  // TRADE_RETRY_MINUTES away.
  bool finish();

 private:
  struct Pick {
    uint32_t seen = 0;
    uint32_t recordId = 0;
    uint16_t speciesId = 0;
  };
  ExtrasState& state_;
  const PokemonState& mainState_;
  Pick evolves_{};  // Kadabra, Machoke, Graveler, Haunter
  Pick other_{};
};

// Fills `offer` from the open offer and `asked`, the record it names. False
// when that Pokemon no longer fits: the caller then drops the offer.
bool readTradeOffer(const ExtrasState& state, const PokemonState& mainState, const PokemonRecord& asked,
                    TradeOffer& offer);

// Ends the offer (answered, dropped or done). The next trader is
// TRADE_INTERVAL_MINUTES of credited reading away.
void closeTrade(ExtrasState& state, const PokemonState& mainState);

// The new Pokemon under the asked one's record id, like a fresh catch at the
// same level, and its Pokedex marks. False leaves everything untouched.
bool buildTrade(const TradeOffer& offer, PokemonState& mainState, RecordMutation& mutation);

// Crash safety (R6): tradePending is saved in extras before the main save is
// written, and cleared after the old moves, battle state and hidden stats are.
bool beginTrade(ExtrasState& state);
// With `found`, the record now under the asked id (nullptr: gone), settles a
// pending trade. True when the main save holds the new Pokemon.
bool isTradeWritten(const ExtrasState& state, const PokemonRecord* found);
// Written: the offer ends. Not written: only the pending mark goes and the
// offer waits again.
void settleTrade(ExtrasState& state, const PokemonState& mainState, bool written);

}  // namespace pokemon::extras
