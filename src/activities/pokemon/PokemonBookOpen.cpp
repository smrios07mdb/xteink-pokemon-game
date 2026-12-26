#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonBookOpen.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>
#include <MemoryBudget.h>

#include "FeatureToggles.h"
#include "MappedInputManager.h"
#include "PokemonActivity.h"
#include "pokemon/PokemonExtrasStore.h"
#include "pokemon/PokemonService.h"

namespace pokemon {
namespace {

// What the game needs on top of the open book: the screen object itself, then
// room for save reads and art rows. Boards with PSRAM place the large blocks
// there, so only a small reserve has to be internal.
constexpr size_t GAME_WORKING_BYTES = 32U * 1024U;
constexpr size_t GAME_INTERNAL_RESERVE = 20U * 1024U;

// What the reader was drawing in. Not the saved reading orientation: the XTC
// reader never applies that, its pre-rendered pages stay as Home left them.
GfxRenderer::Orientation orientationBeforeGame = GfxRenderer::Orientation::Portrait;

bool memoryAllowsGame() {
  const MemoryBudget::PoolRequirement screen{sizeof(PokemonActivity) + GAME_WORKING_BYTES, sizeof(PokemonActivity), 0};
  const auto internal = byteHeapSnapshot(MemoryPool::Internal);
  if (internal.free < GAME_INTERNAL_RESERVE) return false;
  if (MemoryBudget::admits(byteHeapSnapshot(MemoryPool::Psram), screen)) return true;
  return MemoryBudget::admits(internal, {screen.bytes, screen.largest, GAME_INTERNAL_RESERVE});
}

}  // namespace

bool openFromBooksShown() {
  return features::pokemonGame() && devicePokemonExtrasStore().isFeatureEnabled(extras::Feature::OpenFromBooks);
}

std::unique_ptr<Activity> openGameOverBook(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  if (!memoryAllowsGame()) {
    // The book's font caches rebuild on the next page draw; try without them.
    if (auto* fontCache = renderer.getFontCacheManager()) fontCache->releaseSdFontCaches();
  }
  std::unique_ptr<PokemonActivity> game;
  if (memoryAllowsGame()) game = makeUniqueNoThrow<PokemonActivity>(renderer, mappedInput);
  if (!game) {
    LOG_ERR("POKEMON", "Not enough memory to open the game over a book (free=%u)", ESP.getFreeHeap());
    return nullptr;
  }
  devicePokemonService().flushOnExit(millis());
  orientationBeforeGame = renderer.getOrientation();
  mappedInput.setReaderMode(false);
  mappedInput.setReaderTouchscreenOverride(false);
  return game;
}

void returnToBookFromGame(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  mappedInput.setReaderMode(true);
  // The game is portrait only.
  renderer.setOrientation(orientationBeforeGame);
  if (features::pokemonGame()) devicePokemonService().beginReadingSession();
}

}  // namespace pokemon

#endif
