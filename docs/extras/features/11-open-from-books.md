# Open from books, and what is waiting on Home

## Open from books

- The EPUB and XTC reader menus show a **Pokémon** button on the view they open with: first row of
  the first tab on touch devices (of the More tab on button devices), first row of the XTC menu.
- Back from the game's main menu returns to the same page.
- Reading credit is saved before the game opens. Time in the game counts neither as reading time
  nor toward the game.
- Too little memory: the reader stays on the page and shows a message.
- Switch: **Pokémon > Settings > Extras > Open from books**, on by default. Off hides the button.
- Plain text books have no reader menu, so they have no button.

Code: `src/activities/pokemon/PokemonBookOpen.*` (the hand-off both readers use). The switch is
`Feature::OpenFromBooks`, a spare bit of the extras file, so the file version does not change.

## What is waiting

The Home band and the Cover Grid tile show one word with the "!", the most urgent first:
Egg ready, Quest reward, Trainer, New Pokémon, Evolution, New move, Award, Trade offer, Safari ticket,
Rival. An [award](15-awards.md) whose item is only waiting for room in the bag comes last, after Rival.
Items found have no word; they keep the plain "!".

To add a word, follow the three steps at the top of `lib/Pokemon/PokemonExtrasWaiting.h`.
