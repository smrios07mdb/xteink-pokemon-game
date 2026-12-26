# Safari Zone

Finishing a book sometimes gives a Safari ticket: a visit with rare Pokémon and no battling.

## Tickets

- A book gives its chance once, when it is marked finished with at least 60 minutes read, or by the
  Kindle rule of the [book boss](03-book-boss.md).
- The chance is 19%, and the fourth book after three misses always gives one. That is one ticket in
  three books on average, and never more than four books apart.
- Tickets wait until used, up to 9. A book finished with 9 waiting has no chance, and is not a miss.
- A book finished sooner than 60 minutes is counted without a chance, as for the boss.
- A book the book boss counted before this feature existed had its turn. Marking it again gives nothing.
- It works with Book boss off, and no boss changes: the Safari Zone keeps its own list of books and
  does not draw from the random numbers the bosses use.

Home says Safari ticket while one waits, just above Rival, the least urgent one.

## A visit

The Pokémon menu shows **Safari Zone** while a ticket or an open visit waits. One ticket gives 15 balls
and up to 6 Pokémon, one at a time, at the level of the first Pokémon in the party.

They come from the same rare pool as the streak encounter: species that are hard to catch, plus the
starters. Never a legendary, never Mew. A species not caught yet is three times as likely.

| Button | What it does |
|--------|--------------|
| Ball | Uses a ball. It may catch the Pokémon |
| Bait | Calmer: less likely to flee, harder to catch |
| Rock | Angrier: more likely to flee, easier to catch |
| Leave | Ends the visit, after a Yes/No question |

Whatever did not catch it may make it flee. Each new Pokémon starts at step 0.

| Step | -2 (bait) | -1 | 0 | +1 | +2 (rock) |
|------|-----------|----|---|----|-----------|
| Catch, for most of them | 5% | 9% | 15% | 30% | 45% |
| Flee, each turn | 3% | 8% | 20% | 35% | 55% |

Throwing only balls catches about two per visit.

- The visit ends when the balls or the Pokémon run out, or on Leave. Back only goes to the menu: the
  visit stays open, also through sleep and a restart.
- A catch joins the party or the Box like any catch, asks for a nickname and counts for the daily quests.
  There was no battle, so it gives no experience and does not count as a battle won.
- With the party and the Box full, no ticket and no ball is used, and the usual full Box message shows.
- Switch: **Pokémon > Settings > Extras > Safari Zone**, on by default. Off hides the button and the
  word, and books give no chance. Tickets and an open visit are kept.

## Save safety

- Everything new is in the extras file, version 5 (1,533 bytes): the counted books, the misses, the
  tickets and the open visit. Older files load with none of it.
- A finished book is one write of the extras file, for the boss and the ticket together.
- A catch is saved in three steps, like an egg: the intent in the extras file, the Pokémon in the main
  save, then the next Pokémon in the extras file. A cut before the main save gives the ball back. A cut
  after it moves on. There are never two from one catch.
- If the extras file comes from a newer build it cannot be written, so the Safari Zone stays hidden.

Code: `lib/Pokemon/PokemonExtrasSafari.*` (rules), `PokemonService::playExtrasSafari()` (saves),
`PokemonActivity::playSafari()` (the screen).
