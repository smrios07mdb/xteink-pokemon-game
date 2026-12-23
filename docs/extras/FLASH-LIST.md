# Flash list

File: `extras-quick-1d4f4380.bin`, everything merged up to commit `1d4f4380`. On the Mac it is in
`~/.ao/data/artifacts/pokemon-14/`. Its SHA-256 is in [PROGRESS.md](PROGRESS.md).

## 1. Back up

1. On the reader, open **Settings > System > About**. Write down the Firmware and Build lines.
2. Show the card to the Mac: **File Transfer > USB Drive**, or use a card reader.
3. In the repo folder, run `scripts/extras/backup_sd_save.sh /Volumes/<SD> ~/x4pro-backups`.
4. Go on only if it prints `Backup OK` and no warning.

## 2. Flash

1. Copy `extras-quick-1d4f4380.bin` to the card's top folder. Keep the older `.bin` files there.
2. Eject the card on the Mac.
3. Open **Settings > System > SD Card Firmware Update** and pick `extras-quick-1d4f4380.bin`.
4. Check the name, confirm, and do not power off.
5. After the restart, About shows `2.1.0-dev+extras` and commit `1d4f43809`.

## 3. What to try

Switches are in **Pokémon > Settings > Extras**. All start on, except Party sleep screen.

- **Eggs:** read for a few hours; a found egg shows as an **Egg** line in the Pokémon menu.
- **Reading streaks:** the Trainer Card shows your streak and XP bonus.
- **Book boss:** mark a book finished after 60 minutes or more of reading; a strong Pokémon appears.
- **Kindle credit:** sync after reading on the Kindle; Pokémon reports the minutes. Check sync both ways.
- **Post-game:** after the Champion, **Gym Battle** has rematches and the Battle Tower.
- **Day Care:** in the PC Box, pick a Pokémon and **Send to Day Care**.
- **Daily quests:** open **Quests** in the Pokémon menu and claim a reward.
- **Party sleep screen:** switch it on, then put the reader to sleep.
- **Open from books:** tap **Pokémon** in an EPUB or XTC menu, then Back. Home shows what is waiting.
- **Rival:** from 1 gym badge, look for **Blue wants to battle!** in the Pokémon menu.
- **Traders:** after about 5 hours of reading, look for **Trade offer** in the Pokémon menu.
- **Safari Zone:** a finished book can give a ticket; use it from the Pokémon menu.
- **Awards:** tap **Awards** on the Trainer Card. Milestones you already passed pay out too.

## Going back to the earlier firmware

- Use **SD Card Firmware Update** again and pick the file you flashed before this one. Its name
  should carry the commit you wrote down.
- If it is not on the card, copy one from the Mac. The M4 extras build is
  `~/x4pro-backups/x4pro-20261116-155059/m4-extras-1203dca4.bin`. Upstream's is
  `~/x4pro-backups/x4pro-20261113-213217/xteink-pokemon-x4-pro-firmware-v2.1.0.bin`.
- The earlier extras build will not overwrite the newer extras file. It runs on default switches and
  saves no extras progress until you flash the new file again. Upstream firmware ignores that file.
- If the save looks wrong, turn the reader off, put the card in a card reader and run
  `scripts/extras/restore_sd_save.sh ~/x4pro-backups/<timestamp> /Volumes/<SD>`.
