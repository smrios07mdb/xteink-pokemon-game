#pragma once

// Extras: the Pokemon button in the EPUB and XTC reader menus. The game screen
// is pushed over the reader, so Back from the game's main menu returns to the
// same page. Plain text books have no reader menu.

#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include <memory>

class Activity;
class GfxRenderer;
class MappedInputManager;

namespace pokemon {

// The game is switched on and Settings > Extras > Open from books is too.
bool openFromBooksShown();

// The game screen to start over a reader. Saves the reading credit first, so
// the game shows it and time spent in the game adds none. nullptr when memory
// is too low: then nothing has changed and the reader says so.
std::unique_ptr<Activity> openGameOverBook(GfxRenderer& renderer, MappedInputManager& mappedInput);

// Call from the result handler of that screen: restores the reader's input
// mode and orientation and starts crediting again from the next page turn.
void returnToBookFromGame(GfxRenderer& renderer, MappedInputManager& mappedInput);

}  // namespace pokemon

#endif
