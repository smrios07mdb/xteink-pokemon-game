# Traders

Now and then a trader offers a swap: one Pokémon from your PC Box for another of the same level.

- **When:** a trader comes after about 5 hours of credited reading, counted from your last answer. There is
  one offer at a time and it waits until you answer. With nothing in the Box to ask for, they look
  again an hour later.
- **Asks for:** any Pokémon in the PC Box, each equally likely. Never one in the party or Day Care, a
  shiny, the starter, a legendary or Mew, or one with an evolution or a new move waiting.
- **Gives:** a Pokémon of the same level, evolution stage and rarity (the wild encounter's four tiers).
  A species you have not caught comes first. Exeggcute and Raticate have no equal, so theirs is one
  tier away. Never a legendary or Mew, never a shiny.
- **Trade evolutions:** while the Box holds a Kadabra, Machoke, Graveler or Haunter, one offer in three
  asks for it and gives Alakazam, Machamp, Golem or Gengar. The other two ask for something else. If
  the Box holds nothing else, the offer is for the trade evolution.
- **Screen:** Pokémon menu > **Trade offer**. It shows You give and You get, with a picture, name and
  level each. Trade asks "Give away <name> for good?" and starts on No. No and Back change nothing.
  No thanks ends the offer.
- Home says Trade offer while one waits. Only Rival is less urgent.
- The Pokémon asked for is checked again just before the trade. If it was released, evolved, moved to
  the party or sent to Day Care, the offer is dropped.
- Switch: **Pokémon > Settings > Extras > Traders**, on by default. Off hides an open offer and keeps it.

The new Pokémon is like a fresh catch: no nickname, its own level-up moves, full health, new hidden
stats and no training. It stays in the PC Box. A trade does not count toward a catch quest.

## Save safety

This is the one extra that may replace a Pokémon (R3 and R7 in [SAVE-SAFETY.md](../SAVE-SAFETY.md)).

1. The trade is noted in the extras file (`tradePending`).
2. The main save is written once: a Replace under the same record id, plus the new species' Pokédex marks.
   There is never a remove and an add.
3. The old battle state, moves and hidden stats under that id are cleared, and new hidden stats rolled.
4. The offer is closed in the extras file.

A power cut leaves a note. The next time the save is opened, before anything else uses it, the species
under that id says which Pokémon is there. The new one: steps 3 and 4 are finished. The old one: the
note is cleared and the offer waits again. The two species always differ, so there is no third case.
The compat test cuts the power after every byte written, and again during the repair.

New state in the extras file, version 4: when the wait for the next trader started, the record and species
asked for, the species and gender offered, and the note. Older files load with no offer.

Code: `lib/Pokemon/PokemonExtrasTrade.*` (rules), `PokemonService::acceptExtrasTrade()` and
`settleExtrasPendingTrade()` (writes), `PokemonActivity::openTrade()` (screen).
