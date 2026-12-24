#pragma once

// The v11 fixture save: a starter plus two catches, written by the unmodified
// PokemonStore into the in-memory storage stub. Shared by PokemonExtrasCompatTest
// and test/extras_screens/ExtrasScreenSave.cpp.

#include <cstdint>

#include "PokemonStoreCodec.h"
#include "pokemon/PokemonStore.h"

inline bool buildPokemonFixtureSave() {
  pokemon::PokemonStore store;
  if (store.begin() != pokemon::StoreBeginResult::Empty) return false;
  pokemon::PokemonState state{};
  const auto append = [&](const uint32_t recordId, const uint16_t speciesId, const pokemon::Origin origin) {
    pokemon::PokemonRecord record{};
    record.recordId = recordId;
    record.totalXp = pokemon::xpRequired(5);
    record.speciesId = speciesId;
    record.caughtLevel = 5;
    record.gender = pokemon::Gender::Female;
    record.origin = origin;
    state.partyRecordIds[recordId - 1] = recordId;
    return pokemon::markSpecies(state.seenSpecies, speciesId) && pokemon::markSpecies(state.caughtSpecies, speciesId) &&
           store.commit(state, pokemon::RecordMutation{recordId, record, pokemon::RecordMutationKind::Append});
  };
  return append(1, 25, pokemon::Origin::Starter) && append(2, 16, pokemon::Origin::Caught) &&
         append(3, 19, pokemon::Origin::Caught);
}
