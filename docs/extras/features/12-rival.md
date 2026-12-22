# Rival

A rival battles you at set points, with a team that grows alongside yours. He is the Champion, met
early: his name and picture come from the Champion's own entry, so there is no second copy to keep.

| Point | When | Team | Level, from your strongest party member |
|-------|------|------|------------------------------------------|
| 1 | 1 badge | 2 | 2 below |
| 2 | 3 badges | 3 | 1 below |
| 3 | 5 badges | 4 | 1 below |
| 4 | 8 badges | 5 | equal |
| 5 | after the Champion | 6 | 2 above |

- Levels stay within 1 to 100. The whole team has the same level.
- The last Pokémon is from the starter line the Champion's last one uses against you. The others are
  the Champion's, in his order. Each is at the stage its level allows (level 30 for a stage reached by
  stone or trade), with its level-up moves.
- He waits at the highest point reached. An unfinished earlier point is dropped, so a save already
  past some points never gets a row of old battles.
- While he waits, the Pokémon menu has a last button, "Blue wants to battle!", and Home says Rival.
  Rival is the least urgent word on Home, because he can wait a long time.
- A loss, or leaving the battle, costs nothing more than a lost gym battle: he keeps waiting.
- A win pays once per point: experience as for a gym's team of that level, to the Pokémon that
  finished the battle, and one item as a road trainer leaves. Experience comes only with the win, so
  losing on purpose earns none.
- Switch: **Pokémon > Settings > Extras > Rival**, on by default. Off hides the button and the word.

## Save safety

- The only new state is `rivalPointWon` (0 to 5), added to the extras file in version 3. Older files
  load with 0.
- Badges are read, never written. No Hall of Fame entry, and nothing in the main save's event list.
- The win is saved in the extras file first, then experience and the item. A crash in between loses
  the reward and never pays it twice.
- If the extras file comes from a newer build it cannot be written, so he stays away.

Code: `lib/Pokemon/PokemonExtrasRival.*` (rules), `PokemonService::noteExtrasRivalWin()` (rewards),
`PokemonActivity::startRivalBattle()` (the battle, on the same path as the Battle Tower).
