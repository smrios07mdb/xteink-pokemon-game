// Extras: the reader drawer's Pokemon button (built with the extras flags on).
#include <gtest/gtest.h>

#include "EpubReaderMenuModel.h"

namespace {

int pokemonRows(const ReaderDrawerCatalog& catalog) {
  int found = 0;
  for (const auto& tab : catalog) {
    for (uint8_t row = 0; row < tab.count; ++row) {
      if (tab.items[row] == ReaderDrawerCatalogItem::Pokemon) ++found;
    }
  }
  return found;
}

const ReaderDrawerTabCatalog& openingTab(const ReaderDrawerCatalog& catalog, const bool hasTouch) {
  return catalog[static_cast<size_t>(initialReaderDrawerState(hasTouch).tab)];
}

TEST(PokemonDrawerButton, TouchDeviceHasItFirstOnTheOpeningTab) {
  ReaderDrawerAvailability available;
  available.openPokemon = true;
  const auto catalog = makeReaderDrawerCatalog(available);

  EXPECT_EQ(openingTab(catalog, true).items[0], ReaderDrawerCatalogItem::Pokemon);
  EXPECT_EQ(openingTab(catalog, true).items[1], ReaderDrawerCatalogItem::ReaderFont);
  EXPECT_EQ(pokemonRows(catalog), 1);
}

TEST(PokemonDrawerButton, ButtonDeviceHasItFirstOnTheOpeningTab) {
  ReaderDrawerAvailability available;
  available.buttonDevice = true;
  available.hasDictionary = true;  // Lookup would otherwise be the first row
  available.openPokemon = true;
  const auto catalog = makeReaderDrawerCatalog(available);

  EXPECT_EQ(openingTab(catalog, false).items[0], ReaderDrawerCatalogItem::Pokemon);
  EXPECT_EQ(openingTab(catalog, false).items[1], ReaderDrawerCatalogItem::Lookup);
  EXPECT_EQ(pokemonRows(catalog), 1);
}

TEST(PokemonDrawerButton, AbsentWithOpenFromBooksOff) {
  for (const bool buttonDevice : {false, true}) {
    ReaderDrawerAvailability available;
    available.buttonDevice = buttonDevice;
    EXPECT_EQ(pokemonRows(makeReaderDrawerCatalog(available)), 0);
  }
}

}  // namespace
