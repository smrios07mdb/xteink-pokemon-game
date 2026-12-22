#pragma once

#if defined(CROSSINK_ENABLE_POKEMON)

#include "GfxRenderer.h"
#include "components/themes/BaseTheme.h"
#include "pokemon/PokemonService.h"

namespace pokemon {

bool pokemonHomeAccessorySupported(uint8_t theme);
#if defined(CROSSINK_POKEMON_EXTRAS)
// The word for the most urgent thing waiting in the game, or nullptr.
const char* pokemonWaitingLabel(extras::WaitingSet waiting);
#endif
void drawPokemonHomeAccessory(const GfxRenderer& renderer, const PokemonDashboardSnapshot& snapshot, Rect bounds);

}  // namespace pokemon

#endif
