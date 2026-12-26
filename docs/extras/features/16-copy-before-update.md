# Copy before update

The reader saves a copy of the game on its own card just before it installs new firmware.

- **When**: after you confirm an update, from the card or over Wi-Fi, and before anything is installed.
- **What**: every `/.crosspoint/pokemon-*.bin` file. That is the main save, moves, battle, hidden stats,
  Hall of Fame and extras, both the A and B file of each. Reading stats and sync files are not copied.
- **Where**: `/.crosspoint-backups/<yyyymmdd-hhmm>-<version>/`. The version is the one running before
  the update.
- **How many**: normally the newest five. Older ones are deleted after a new copy is complete. Copies noted
  by a failed restore are kept as well (see the notes under "Restoring on the reader").
- **If it fails**: "Could not save a copy of your game. Update anyway?" No is the default. Back, or a tap
  outside the question, is also No.
- **No game on the card**: nothing is copied and the update goes on.
- Switch: **Pokémon > Settings > Extras > Copy before update**, on by default. It is switch 14 of 16, so
  the extras file stays version 6.

It is a small safety net on the same card. The full backup on the Mac ([FLASH-LIST](../FLASH-LIST.md),
section 1) also covers a lost or broken card, and the reading stats.

## The number in front

The firmware keeps no count of its starts, so there is no boot counter to use when the clock is not set.
The copy then takes the number of the newest copy plus one, starting at `00000000-0001`. The same happens
when the clock is not past the newest copy: two copies in one minute, or a clock turned back. So a higher
number is always a later copy, and "the newest five" is right with or without a clock.

## Save safety

- The game's files are opened read-only.
- Each file is written, closed, then read back and compared with its source.
- A copy is made in `/.crosspoint-backups/unfinished` and gets its dated name only when every file is
  right. An old copy is moved back to `unfinished` before it is deleted. A dated folder is therefore always
  complete. After a power cut the next copy clears `unfinished`.
- Only folders with a number in front, inside `/.crosspoint-backups/`, are ever deleted. A folder you put
  there yourself under another name stays.
- If a copy fails, no old copy is deleted.

## Restoring on the reader

**Settings > System > Restore game copy** lists the copies, newest first, with the date and the firmware
version. One made without a clock shows its number instead of a date.

1. Picking one asks: "Replace your game with this copy? Your current game is saved first." No is the default.
2. The current game is copied as above, also when the switch is off. Normally the newest five are kept, plus
   any a failed restore noted (below), and the copy being restored is never the one deleted. If this fails,
   nothing else happens.
3. Each `pokemon-*.bin` file of the copy is written over the game's own, read back and compared.
4. The game's `pokemon-*.bin` files that are not in the copy are removed. The game loads the newer of each A
   and B file, so one left behind could win over the copy. They are in the copy made in step 2.
5. The reader restarts, because the running game still holds the old save in memory.

If a file fails, the screen names it, says which copy is the game from before, and asks to restore that one.
When there was no game before, it names the later copies only as the files from before a failed try.
Every way out of that screen restarts.

The game's files are then a mix of old and restored ones. Small notes in `/.crosspoint-backups/` keep
track of that until a restore succeeds:

- `restoring.txt`: the copy of the game from before the first try, or `none` when there was no game. It is
  written before the first file, so a power cut halfway leaves it too.
- `restoring-mix.txt`: a fingerprint of the files as the failed try left them.
- `restoring-later.txt`, then `restoring-later-2.txt` to `-8`: if the files changed since then, the copy of
  what they were at the next try. After a power cut there is no fingerprint, so that copy is noted too.
  Playing changes the files, but so can just opening Pokémon, so no note replaces another and the screen
  names them all. With all eight in use, a restore that would need a ninth stops before it writes any of the
  game's files, and the screen says to restore on a computer. Files still as the last failed try left them
  need no note, so that restore goes on.

The copies in the notes are never deleted, also not by a copy before an update, so the card can hold more
than five. If a note cannot be read, no copy is deleted and a restore stops before it writes anything. With
`none`, no later copy is ever called the game from before: it may hold only what a failed try left.

Restoring again without playing in between makes no new copy when the newest one already has the same files, so
the mix takes one of the five places, however often it fails.

Every file of the copy is read once first. A copy that cannot be read to its end, or has no main save, is
refused before anything is written. Reading stats and
sync files are never opened.

It can also be done on the Mac: [FLASH-LIST](../FLASH-LIST.md), "Going back to a copy of the game".
