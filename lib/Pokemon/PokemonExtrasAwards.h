#pragma once

// Extras: awards on the Trainer Card (docs/extras/features/15-awards.md).
// Pure, storage-free, host-testable.
//
// Every goal is read from what the save and the extras file already hold, plus
// the number of finished books the caller read from the reading stats (read
// only, SAVE-SAFETY R4). Only the three award masks are new state. Items go in
// the bag through grantQuestItem() (R3); shiny odds are derived, never stored.
//
// Compiles to nothing without CROSSINK_POKEMON_EXTRAS (R11).

#include <array>
#include <cstdint>

#include "PokemonExtras.h"
#include "PokemonTypes.h"

namespace pokemon::extras {

// Bit positions in the three masks, persisted: append only, never renumber.
enum class Award : uint8_t {
  Pokedex50 = 0,
  Pokedex100 = 1,
  Pokedex151 = 2,
  Read10Hours = 3,
  Read50Hours = 4,
  Read100Hours = 5,
  Book1 = 6,
  Books10 = 7,
  Books25 = 8,
  Badges8 = 9,
  Champion = 10,
  RivalLast = 11,
};
static_assert(static_cast<uint8_t>(Award::RivalLast) + 1U == AWARD_COUNT);

constexpr uint16_t awardBit(const Award award) { return static_cast<uint16_t>(1U << static_cast<uint8_t>(award)); }

// Wild and Safari shiny odds are 1 in this. Eggs and book bosses keep their own.
constexpr uint32_t BASE_SHINY_DENOMINATOR = 64;

struct AwardGoal {
  uint32_t have = 0;  // caught species, whole hours, books, badges or 0/1; not capped at `need`
  uint32_t need = 0;
};

// `booksRead` is the reading stats' count of finished books; the game's own
// count ("Books finished" on the Trainer Card) is used when that is higher.
AwardGoal awardGoal(Award award, const ExtrasState& state, const PokemonState& mainState, uint32_t booksRead);

// The bag item the award gives once, or 0 for the three shiny-odds awards.
uint8_t awardItem(Award award);
// The shiny odds the award gives (1 in N), or 0.
uint32_t awardShinyDenominator(Award award);

// 64, or 48 / 40 / 32 from 50 / 100 / 151 caught. 64 with Awards off.
uint32_t wildShinyDenominator(const ExtrasState& state, const PokemonState& mainState);

// Every award earned: those recorded, and those the goals meet right now. An
// award stays earned once recorded (a book can be marked unfinished again).
uint16_t earnedAwards(const ExtrasState& state, const PokemonState& mainState, uint32_t booksRead);
uint8_t awardTally(uint16_t mask);

// Records earnedAwards() in `state`. True when something was new. Does nothing
// with Awards off.
bool earnAwards(ExtrasState& state, const PokemonState& mainState, uint32_t booksRead);

// Whether an earned award's reward is still to be handed over, for Home's word.
enum class AwardWait : uint8_t {
  None,
  Ready,      // opening the game names or gives something
  NeedsRoom,  // only items the bag cannot take, already named in a message
};
// `booksRead` is not needed: book awards are recorded as books are finished.
AwardWait awardWaiting(const ExtrasState& state, const PokemonState& mainState);

// What takeAwards() hands over now.
struct AwardDelivery {
  uint16_t listed = 0;   // awards the message names: new ones, and waiting items now given
  uint16_t waiting = 0;  // of those earned, items the bag cannot take yet
  std::array<uint8_t, AWARD_COUNT> itemIds{};
  uint8_t itemCount = 0;
};

// Marks every recorded award as told, and as given when its reward can be
// handed over now. An item the bag cannot take stays for a later call. The
// caller saves EXTRAS first, then grants itemIds with grantQuestItem() and
// commits the main save: a crash in between loses an item, never gives it twice
// (R6). Call earnAwards() first. Empty with Awards off.
AwardDelivery takeAwards(ExtrasState& state, const PokemonState& mainState);

}  // namespace pokemon::extras
