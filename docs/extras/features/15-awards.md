# Awards

Twelve milestones earn awards on the Trainer Card. Three raise the shiny odds, nine give one bag item.

## The awards

| Award | Reward |
|-------|--------|
| 50 Pokémon caught | Shiny odds 1 in 48 |
| 100 Pokémon caught | Shiny odds 1 in 40 |
| 151 Pokémon caught | Shiny odds 1 in 32 |
| 10 hours read | Ultra Ball |
| 50 hours read | Full Restore |
| 100 hours read | Master Ball |
| 1 book finished | Rare Candy |
| 10 books finished | Max Elixir |
| 25 books finished | Master Ball |
| 8 gym badges | Max Revive |
| Champion | Master Ball |
| Rival's last battle | Rare Candy |

- Hours are the reading time credited to the game, as on the Trainer Card.
- Books finished is the reader's own count of finished books, so books from before this feature count.
  The game's "Books finished" count is used when it is higher. The reading stats are only read.
- An award stays earned if a book is later marked unfinished.
- The rival's last battle is the one after the Champion ([rival](12-rival.md)).

## Shiny odds

Wild and Safari Pokémon are shiny 1 time in 64, or 48, 40 and 32 from 50, 100 and 151 caught. That covers
reading encounters, the streak encounter and the [Safari Zone](14-safari-zone.md). Eggs and book bosses
keep their own odds.

## Where it shows

- **Trainer Card**: "Awards: 4 of 12" with a mark for each. Tapping it opens the Awards screen. The
  Champion tile still opens the Hall of Fame. On a device without touch, Select opens the Hall of Fame
  once there is one, and the Awards screen before that.
- **Awards screen**: each award, its progress and its reward, over two pages.
- **Rewards** are handed over when the Pokémon screen opens, or the Awards screen. One message lists
  them all, so milestones passed before this feature arrive together. The items are not listed again on
  "Items received".
- **Full bag**: an item whose count is at 255 waits. It is given, with a new message, the next time there
  is room.
- **Home** says Award while a reward waits, just below New move. Once a message has named an item the bag
  cannot take, the word drops to the bottom of the list, so it hides no trade, ticket or rival.
- Switch: **Pokémon > Settings > Extras > Awards**, on by default. Off gives the normal 1 in 64, hides the
  line and the word, and records and gives nothing. Awards already received are kept.

A game reset clears the awards. Books already finished count again in the new game.

## Save safety

- The extras file is version 6 (1,539 bytes) and adds three 12-bit lists: awards earned, named in a
  message, and handed over. Older files load with none of them.
- Items go into the bag through the existing bag grant. No award changes a Pokémon or a badge.
- The extras file is written before the bag. A cut between the two loses that item, never gives it twice.
- If the bag write fails, the extras file is put back and the reward is tried again later.
- If the extras file comes from a newer build it cannot be written, so no reward is given and Home says
  nothing. The line and the screen show what the save has reached.

Code: `lib/Pokemon/PokemonExtrasAwards.*` (rules), `PokemonService::takeExtrasAwards()` (saves),
`PokemonActivity::showAwards()` (the screens).
