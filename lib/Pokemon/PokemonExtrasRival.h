#pragma once

// Extras: the rival who returns as badges are earned
// (docs/extras/features/12-rival.md). Pure, storage-free, host-testable.
//
// The rival is the Champion: same name, same picture, same roster, met earlier
// at the stage each Pokemon has reached by then. battleProgress is read, never
// written, and nothing is queued in the main save (SAVE-SAFETY R2, R3).
//
// Compiles to nothing without CROSSINK_POKEMON_EXTRAS (R11).

#include <cstdint>

#include "PokemonExtras.h"
#include "PokemonExtrasPostGame.h"

namespace pokemon::extras {

// Points are numbered 1..RIVAL_POINT_COUNT (PokemonExtras.h): 1, 3, 5 and 8
// badges, then after the Champion. 0 means "none".

// Who the rival is, in one place: the Champion's name.
const char* rivalName();

// The highest point the save has reached, whatever was fought.
uint8_t rivalPointReached(const PokemonState& mainState);

// The point the rival waits at, or 0: the highest one reached, unless it (or a
// later one) is already won. Points passed on the way are skipped, so an older
// save never meets a row of old battles. 0 with the Rival switch off.
uint8_t rivalPointWaiting(const ExtrasState& state, const PokemonState& mainState);

// partyTopLevel plus the point's offset, kept within 1..100.
uint8_t rivalLevel(uint8_t point, uint8_t partyTopLevel);

// How well the trainer AI plays (BattleCombatant::aiSkill, 1-3).
uint8_t rivalAiSkill(uint8_t point);

// point + 1 Pokemon, all at rivalLevel(): the Champion's own roster in order,
// then the starter line that counters `starterSpeciesId` (0 = unknown: the
// roster's own last slot), each at the stage the level allows, with level-up
// moves. False for an invalid point or party level 0.
bool buildRivalTeam(uint8_t point, uint8_t partyTopLevel, uint16_t starterSpeciesId, RematchTeam& team);

// Marks `point` won. False (state untouched) unless the rival waits there, so
// a point pays out once. Save extras BEFORE paying the reward: a crash in
// between loses it, never doubles it (R6).
bool recordRivalWin(ExtrasState& state, const PokemonState& mainState, uint8_t point);

}  // namespace pokemon::extras
