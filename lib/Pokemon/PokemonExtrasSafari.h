#pragma once

// Extras rules: Safari Zone (docs/extras/features/14-safari-zone.md). Pure,
// storage-free, host-testable. PokemonServiceExtras.cpp does the writes:
//   - tickets, the open visit and the counted books live in the extras file (R1);
//   - a catch is appended to the main save exactly like any catch (R3);
//   - the book's reading time is only read, by the caller, and passed in (R4).
//
// Random draws come from the caller's source, never from the extras stream, so
// the bosses, eggs and quests drawn from that stream stay the same.
//
// Links PokemonExtrasBoss (the finished-book rule), PokemonExtrasRules (the
// rare pool) and PokemonExtrasEggs (the append). Compiles to nothing without
// CROSSINK_POKEMON_EXTRAS (R11).

#include <cstdint>

#include "PokemonExtras.h"
#include "PokemonExtrasBoss.h"
#include "PokemonGame.h"
#include "PokemonTypes.h"

namespace pokemon::extras {

// ---------------------------------------------------------------------------
// Tickets
// ---------------------------------------------------------------------------
// 19% per book, and always the fourth after SAFARI_MAX_MISSES misses: one
// ticket per 2.997 books on average.
constexpr uint32_t SAFARI_TICKET_PERCENT = 19;

enum class SafariBookResult : uint8_t {
  Ignored = 0,         // switch off, hash 0 or no random source: nothing changed
  AlreadyCounted = 1,  // this book was counted before, here or by Book boss
  TooShort = 2,        // counted; not enough reading, so no chance and no miss
  NoTicket = 3,        // counted, one more miss
  Ticket = 4,          // counted, ticket +1
  TicketsFull = 5,     // counted; no chance at SAFARI_TICKET_CAP, the misses stay
};

// Call when a book goes from not-completed to completed, BEFORE Book boss's
// onBookFinished(): a book that one counted earlier had its chance. Uses its
// rule for enough reading (bookEarnsBoss()), whatever Book boss's switch says,
// and never touches its fields.
SafariBookResult onSafariBookFinished(ExtrasState& state, const BookFinish& book, const RandomSource& random);

// ---------------------------------------------------------------------------
// The visit
// ---------------------------------------------------------------------------
bool safariVisitOpen(const ExtrasState& state);
// The menu button: the switch is on, and a ticket or an open visit waits.
bool safariShown(const ExtrasState& state);

// Per mille, by mood (0 calmest .. SAFARI_MOOD_MAX angriest). Bait calms by one
// step, Rock angers by one; each new Pokemon starts in the middle.
uint16_t safariCatchPermille(uint16_t speciesId, uint8_t mood);
uint16_t safariFleePermille(uint8_t mood);

// Spends a ticket: SAFARI_BALLS balls and the first Pokemon, from the rare pool
// (never a legendary, never Mew) at `level`, clamped to 2..100. All or nothing;
// false with the switch off, no ticket, or a visit already open.
bool startSafariVisit(ExtrasState& state, const PokemonState& mainState, uint8_t level, const RandomSource& random);

enum class SafariAction : uint8_t { Ball, Bait, Rock };
enum class SafariOutcome : uint8_t {
  Stayed,  // still there (a Ball missed)
  Fled,    // gone; the next one is there unless the visit is over
  Caught,  // still in the state: see beginSafariCatch()
};
struct SafariTurn {
  SafariOutcome outcome = SafariOutcome::Stayed;
  bool visitOver = false;  // no ball or no Pokemon left; the visit is closed
};

// One turn. A Ball costs a ball. Whatever did not catch it may make it flee. A
// missed last ball ends the visit. False (state untouched) with the switch off,
// no open visit, a catch still pending, or no random source.
bool playSafariTurn(ExtrasState& state, SafariAction action, const PokemonState& mainState, uint8_t level,
                    const RandomSource& random, SafariTurn& turn);

// Leave: the visit and what is left of it are gone.
void endSafariVisit(ExtrasState& state);

// ---------------------------------------------------------------------------
// The catch, in three commits like an egg hatch (PokemonExtrasEggs.h):
//   1. beginSafariCatch(extras, nextRecordId()); commit extras.
//   2. buildSafariRecord(...); commit the MAIN save.
//   3. finishSafariCatch(extras); commit extras.
// resolvePendingSafari() settles a crash in between: the record is there, so
// the visit moves on; it is not, so the ball comes back and the Pokemon stays.
// Never two records from one Pokemon.
// ---------------------------------------------------------------------------
bool beginSafariCatch(ExtrasState& state, uint32_t requestedRecordId);
bool buildSafariRecord(const ExtrasState& state, PokemonState& mainState, RecordMutation& mutation);
// Moves on to the next Pokemon. Returns true when the visit is over.
bool finishSafariCatch(ExtrasState& state, const PokemonState& mainState, uint8_t level, const RandomSource& random);
// `recordWithPendingId` as for resolvePendingHatch(). False: nothing was pending.
bool resolvePendingSafari(ExtrasState& state, const PokemonRecord* recordWithPendingId, const PokemonState& mainState,
                          uint8_t level, const RandomSource& random);

}  // namespace pokemon::extras
