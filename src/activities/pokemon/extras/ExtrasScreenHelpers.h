#pragma once

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <GfxRenderer.h>
#include <PokemonTypes.h>

#include <cstdint>

// Helpers that live in PokemonActivity.cpp, which stays as upstream wrote it.
// The extras screens in this folder call them through these names. A screen that
// needs one more adds it here and beside the others in PokemonActivity.cpp.
namespace pokemon::extras::ui {

const char* speciesName(uint16_t id);
const char* trainerClassName(uint8_t classId);
const char* itemName(pokemon::EvolutionItem item);
void centered(const GfxRenderer& renderer, int font, int y, const char* text,
              EpdFontFamily::Style style = EpdFontFamily::REGULAR);

}  // namespace pokemon::extras::ui

#endif
