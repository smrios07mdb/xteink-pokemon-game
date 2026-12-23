#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasSafari.h"

#include <algorithm>
#include <array>

#include "PokemonExtrasEggs.h"
#include "PokemonExtrasRules.h"
#include "PokemonSpecies.h"

namespace pokemon::extras {
namespace {

constexpr uint32_t SHINY_DENOMINATOR = 64;       // as every other wild Pokemon
constexpr uint8_t EVERY_STAGE_PROGRESS = 100;    // no book gate on evolved Pokemon
// By mood, calmest first.
constexpr std::array<uint16_t, SAFARI_MOOD_MAX + 1U> CATCH_PERCENT{35, 60, 100, 200, 300};
constexpr std::array<uint16_t, SAFARI_MOOD_MAX + 1U> FLEE_PERMILLE{30, 80, 200, 350, 550};

bool rollPermille(const RandomSource& random, const uint16_t permille) {
  return random.below(random.context, PERMILLE) < permille;
}

void countSafariBook(ExtrasState& state, const uint32_t bookHash) {
  auto& hashes = state.safariBookHashes;
  if (state.safariBookCount == hashes.size()) {  // full: the oldest goes
    std::move(hashes.begin() + 1, hashes.end(), hashes.begin());
    --state.safariBookCount;
  }
  hashes[state.safariBookCount++] = bookHash;
}

// Puts Pokemon number `number` of the visit in front of the player.
bool drawSafariPokemon(ExtrasState& state, const uint8_t number, const PokemonState& mainState, const uint8_t level,
                       const RandomSource& random) {
  uint16_t speciesId = 0;
  Gender gender = Gender::Unknown;
  if (!chooseRareSpecies(mainState, EVERY_STAGE_PROGRESS, random, speciesId) ||
      !chooseGenderForSpecies(speciesId, random, gender)) {
    return false;
  }
  state.safariNumber = number;
  state.safariSpeciesId = speciesId;
  state.safariLevel = std::clamp<uint8_t>(level, 2, 100);
  state.safariGender = static_cast<uint8_t>(gender);
  state.safariShiny = random.below(random.context, SHINY_DENOMINATOR) == 0 ? 1 : 0;
  state.safariMood = SAFARI_MOOD_START;
  state.safariPendingRecordId = 0;
  return true;
}

// The Pokemon in front is gone. Returns true when the visit is over.
bool nextSafariPokemon(ExtrasState& state, const PokemonState& mainState, const uint8_t level,
                       const RandomSource& random) {
  if (state.safariBalls > 0 && state.safariNumber < SAFARI_POKEMON && random.below != nullptr &&
      drawSafariPokemon(state, static_cast<uint8_t>(state.safariNumber + 1U), mainState, level, random)) {
    return false;
  }
  endSafariVisit(state);
  return true;
}

}  // namespace

// --- Tickets ---------------------------------------------------------------

SafariBookResult onSafariBookFinished(ExtrasState& state, const BookFinish& book, const RandomSource& random) {
  if (book.bookHash == 0 || random.below == nullptr || !isFeatureEnabled(state, Feature::Safari)) {
    return SafariBookResult::Ignored;
  }
  const auto countedEnd = state.safariBookHashes.begin() + state.safariBookCount;
  if (isBookCounted(state, book.bookHash) ||
      std::find(state.safariBookHashes.begin(), countedEnd, book.bookHash) != countedEnd) {
    return SafariBookResult::AlreadyCounted;
  }
  countSafariBook(state, book.bookHash);
  if (!bookEarnsBoss(state, book)) return SafariBookResult::TooShort;
  if (state.safariTickets >= SAFARI_TICKET_CAP) return SafariBookResult::TicketsFull;
  if (state.safariMisses < SAFARI_MAX_MISSES && random.below(random.context, 100) >= SAFARI_TICKET_PERCENT) {
    ++state.safariMisses;
    return SafariBookResult::NoTicket;
  }
  state.safariMisses = 0;
  ++state.safariTickets;
  return SafariBookResult::Ticket;
}

// --- The visit -------------------------------------------------------------

bool safariVisitOpen(const ExtrasState& state) { return state.safariNumber != 0; }

bool safariShown(const ExtrasState& state) {
  return isFeatureEnabled(state, Feature::Safari) && (state.safariTickets > 0 || safariVisitOpen(state));
}

uint16_t safariCatchPermille(const uint16_t speciesId, const uint8_t mood) {
  const SpeciesData* species = speciesData(speciesId);
  if (species == nullptr || mood > SAFARI_MOOD_MAX) return 0;
  // 15% for the common rare rate of 45, before any bait or rock.
  // The cap keeps Pikachu, rare as a starter but easy to catch, in line.
  const uint32_t base = 60U + 2U * std::min<uint32_t>(species->captureRate, 60U);
  return static_cast<uint16_t>(std::min<uint32_t>(PERMILLE, base * CATCH_PERCENT[mood] / 100U));
}

uint16_t safariFleePermille(const uint8_t mood) { return mood > SAFARI_MOOD_MAX ? PERMILLE : FLEE_PERMILLE[mood]; }

bool startSafariVisit(ExtrasState& state, const PokemonState& mainState, const uint8_t level,
                      const RandomSource& random) {
  if (!isFeatureEnabled(state, Feature::Safari) || state.safariTickets == 0 || safariVisitOpen(state) ||
      random.below == nullptr || !drawSafariPokemon(state, 1, mainState, level, random)) {
    return false;
  }
  --state.safariTickets;
  state.safariBalls = SAFARI_BALLS;
  return true;
}

bool playSafariTurn(ExtrasState& state, const SafariAction action, const PokemonState& mainState, const uint8_t level,
                    const RandomSource& random, SafariTurn& turn) {
  if (!isFeatureEnabled(state, Feature::Safari) || !safariVisitOpen(state) || state.safariPendingRecordId != 0 ||
      random.below == nullptr) {
    return false;
  }
  turn = {};
  if (action == SafariAction::Ball) {
    --state.safariBalls;  // an open visit always has one
    if (rollPermille(random, safariCatchPermille(state.safariSpeciesId, state.safariMood))) {
      turn.outcome = SafariOutcome::Caught;
      return true;
    }
  } else if (action == SafariAction::Bait) {
    if (state.safariMood > 0) --state.safariMood;
  } else if (state.safariMood < SAFARI_MOOD_MAX) {
    ++state.safariMood;
  }
  if (rollPermille(random, safariFleePermille(state.safariMood))) {
    turn.outcome = SafariOutcome::Fled;
    turn.visitOver = nextSafariPokemon(state, mainState, level, random);
  } else if (state.safariBalls == 0) {
    endSafariVisit(state);
    turn.visitOver = true;
  }
  return true;
}

void endSafariVisit(ExtrasState& state) {
  state.safariBalls = 0;
  state.safariNumber = 0;
  state.safariSpeciesId = 0;
  state.safariLevel = 0;
  state.safariGender = 0;
  state.safariShiny = 0;
  state.safariMood = 0;
  state.safariPendingRecordId = 0;
}

// --- The catch -------------------------------------------------------------

bool beginSafariCatch(ExtrasState& state, const uint32_t requestedRecordId) {
  if (requestedRecordId == 0 || !safariVisitOpen(state) || state.safariPendingRecordId != 0) return false;
  state.safariPendingRecordId = requestedRecordId;
  return true;
}

bool buildSafariRecord(const ExtrasState& state, PokemonState& mainState, RecordMutation& mutation) {
  if (!safariVisitOpen(state) || state.safariPendingRecordId == 0) return false;
  PokemonRecord caught{};
  caught.recordId = state.safariPendingRecordId;
  caught.totalXp = xpRequired(state.safariLevel);
  caught.speciesId = state.safariSpeciesId;
  caught.caughtLevel = state.safariLevel;
  caught.gender = static_cast<Gender>(state.safariGender);
  caught.origin = Origin::Caught;
  if (state.safariShiny != 0) caught.flags |= recordFlag(RecordFlag::Shiny);
  return setNickname(caught, "") && appendAsCatch(mainState, caught, mutation);
}

bool finishSafariCatch(ExtrasState& state, const PokemonState& mainState, const uint8_t level,
                       const RandomSource& random) {
  return nextSafariPokemon(state, mainState, level, random);
}

bool resolvePendingSafari(ExtrasState& state, const PokemonRecord* recordWithPendingId, const PokemonState& mainState,
                          const uint8_t level, const RandomSource& random) {
  if (state.safariPendingRecordId == 0) return false;
  if (recordWithPendingId != nullptr && recordWithPendingId->recordId == state.safariPendingRecordId &&
      recordWithPendingId->speciesId == state.safariSpeciesId &&
      recordWithPendingId->caughtLevel == state.safariLevel) {
    finishSafariCatch(state, mainState, level, random);
  } else {
    state.safariPendingRecordId = 0;
    ++state.safariBalls;  // the one beginSafariCatch()'s throw spent
  }
  return true;
}

}  // namespace pokemon::extras

#endif
