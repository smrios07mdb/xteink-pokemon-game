# Flash list

GitHub builds the firmware after every merge into `extras`. No Mac build is needed.

## Get the file

Use only the build after the stack fix, or a newer GitHub build.

1. Sign in to GitHub and open the repo's
   [Extras checks runs on `extras`](https://github.com/smrios07mdb/xteink-pokemon-game/actions/workflows/extras-checks.yml?query=branch%3Aextras+event%3Apush).
2. Open the newest run with a green check. Its summary shows the size, bytes free and SHA-256.
3. Under **Artifacts**, download `extras-<commit>` and unzip it. GitHub keeps it for 90 days.
4. In Terminal, go to the unzipped folder and run `shasum -a 256 -c firmware-x4-pro.bin.sha256`.
   Go on only if it prints `firmware-x4-pro.bin: OK`.
5. Rename `firmware-x4-pro.bin` to `extras-<commit>.bin`, so the card shows which build it is.
   Keep a copy on the Mac: you need it to go back after the 90 days.

## 1. Back up

1. On the reader, open **Settings > System > About**. Write down the Firmware and Build lines.
2. Show the card to the Mac: **File Transfer > USB Drive**, or use a card reader.
3. In the repo folder, run `scripts/extras/backup_sd_save.sh /Volumes/<SD> ~/x4pro-backups`.
4. Go on only if it prints `Backup OK` and no warning.

## 2. Flash

1. Copy `extras-<commit>.bin` to the card's top folder. Keep the older `.bin` files there.
2. Eject the card on the Mac.
3. Open **Settings > System > SD Card Firmware Update** and pick `extras-<commit>.bin`.
4. Check the name, confirm, and do not power off. The reader first copies the game to
   `/.crosspoint-backups/` on the card. If it says it could not, choose **No** and look at the card first.
5. After the restart, About shows `2.1.0-dev+extras` and the same commit as the file name.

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

## 4. After a day of use

- Open `/.crosspoint/extras-health.txt` on the card. Each line has the lowest numbers of one restart.
- Write the lowest of each number in the "Extras stack room" row of [PROGRESS.md](PROGRESS.md).
  Then delete the file: it stops growing at 4 KB.

## Going back to the earlier firmware

- Skip the Dec 22 Mac build, `extras-quick-1d4f4380.bin`, and never flash it: it was made before the
  fixes for a larger extras file and for stack use.
- Use **SD Card Firmware Update** again. These are safe to go back to, in this order:
  1. The file you flashed just before this one, if it is a GitHub build made after both fixes. Its
     name should carry the commit you wrote down.
  2. The M4 extras build, `~/x4pro-backups/x4pro-20261116-155059/m4-extras-1203dca4.bin`.
  3. Upstream's v2.1.0 file,
     `~/x4pro-backups/x4pro-20261113-213217/xteink-pokemon-x4-pro-firmware-v2.1.0.bin`.
- If the file you pick is not on the card, copy it from the Mac.
- The earlier extras build will not overwrite the newer extras file. It runs on default switches and
  saves no extras progress until you flash the new file again. Upstream firmware ignores that file.
- If the save looks wrong, turn the reader off, put the card in a card reader and run
  `scripts/extras/restore_sd_save.sh ~/x4pro-backups/<timestamp> /Volumes/<SD>`.

## Going back to a copy of the game

Before each update the reader copies the game to `/.crosspoint-backups/<date>-<version>/` on the card. It
keeps the newest five. The version is the one that made the copy. Use one if the game looks wrong after an
update and the Mac backup is older. Reading stats are not in it and stay as they are.

1. Turn the reader off and put the card in a card reader. In Terminal, set the card's name:
   `SD=/Volumes/<SD>`
2. List the copies, newest last. The names start with a dot, so Finder hides the folder.
   `ls "$SD/.crosspoint-backups"`
3. Set the one you want: `COPY="$SD/.crosspoint-backups/<folder>"`. Check that `ls "$COPY"` lists
   `pokemon-a.bin` or `pokemon-b.bin`. Go on only if it does.
4. Back up the card as it is now. Go on only if this prints `Backup OK`:
   `scripts/extras/backup_sd_save.sh "$SD" ~/x4pro-backups`
5. Take the current game files off the card, then put the copy in place. Both steps are needed: the game
   uses the newest file it finds, so a file left behind could win over the copy.
   `rm "$SD"/.crosspoint/pokemon-*.bin`
   `cp "$COPY"/pokemon-*.bin "$SD/.crosspoint/"`
6. Eject the card, put it back and open Pokémon.

If the clock was not set, a folder starts with a number like `00000000-0001`. A higher number is always a
later copy. Ignore a folder called `unfinished`: it is a copy that a power cut stopped.
