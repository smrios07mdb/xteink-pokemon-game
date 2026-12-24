# Flash list

The reader updates itself over Wi-Fi. The SD card is the way back, or the way in when Wi-Fi does not work.

## Publish a build

1. Check that the newest [Extras checks run on `extras`](https://github.com/smrios07mdb/xteink-pokemon-game/actions/workflows/extras-checks.yml?query=branch%3Aextras+event%3Apush)
   is green.
2. Open [Publish extras build](https://github.com/smrios07mdb/xteink-pokemon-game/actions/workflows/publish-extras.yml),
   press **Run workflow**, keep the branch on `extras` and confirm.
3. When it is green, [Releases](https://github.com/smrios07mdb/xteink-pokemon-game/releases) shows `v2.1.0.<n>` as
   **Latest**, with the pull requests that are new in it. `<n>` goes up with every run. A failed run uses up a
   number, so gaps are normal.

If a run fails, nothing is published. Start a new run.

## 1. Back up

1. On the reader, open **Settings > System > About**. Write down the Firmware and Build lines.
2. Show the card to the Mac: **File Transfer > USB Drive**, or use a card reader.
3. In the repo folder, run `scripts/extras/backup_sd_save.sh /Volumes/<SD> ~/x4pro-backups`.
4. Go on only if it prints `Backup OK` and no warning.
5. Eject the card on the Mac.

## 2. Update over Wi-Fi

1. Open **Settings > System > Check for Updates**. The reader restarts and asks for a Wi-Fi network if it is
   not connected.
2. It shows **Checking for update...**, then **New update available!** with two lines:
   - **Current Version:** what About shows now, such as `2.1.0-dev+extras` or `2.1.0.1`.
   - **New Version:** the newest release, such as `v2.1.0.2`.
3. Tap **Update**. Do not power off. The reader first copies the game to `/.crosspoint-backups/` on the card.
   If it says it could not, choose **No** and look at the card first.
4. **Updating...** shows one bar for the download and the install. The reader checks the file against the
   release's SHA-256 before it touches the firmware.
5. After **Update complete** the reader restarts by itself in a few seconds.
6. Open **Settings > System > About**. **Firmware** shows the new version without the `v`, such as `2.1.0.2`.
   **Build / revision** shows the commit named in the run's summary.

If it shows something else:

| Screen | Meaning | What to do |
|---|---|---|
| **No update available** | The reader already has the newest release. | Compare About with Releases. |
| **Update failed** | No connection, no release yet, or the card could not be written. | Check Wi-Fi and Releases, then try again. The old firmware still runs. |
| **Update file did not match** | The download was damaged. Nothing was installed. | Try again. |
| **Firmware is for a different device** | The release holds the wrong file. Nothing was installed. | Do not use that release. |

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
- Write the lowest of each number in [progress/extras-stack-room.md](progress/extras-stack-room.md).
  Then delete the file: it stops growing at 4 KB.

## Going back to the earlier firmware

Wi-Fi only goes forward: it never offers an older version. Going back uses the SD card.

### Get the file

Skip the Dec 22 Mac build, `extras-quick-1d4f4380.bin`, and never flash it: it was made before the fixes for a
larger extras file and for stack use. These are safe to go back to, in this order:

1. The release before this one. In [Releases](https://github.com/smrios07mdb/xteink-pokemon-game/releases),
   open it and download `firmware-x4-pro.bin` and `SHA256SUMS.txt` to one folder. In Terminal, go to that folder
   and run `shasum -a 256 -c SHA256SUMS.txt`. Go on only if it prints `firmware-x4-pro.bin: OK`. Rename the file
   to `extras-<version>.bin`, so the card shows which one it is.
2. The `extras-<commit>.bin` you flashed before the first release, if it is a GitHub build made after both
   fixes. Its name should carry the commit you wrote down. If you do not have it, GitHub keeps each build
   for 90 days under **Artifacts** in its Extras checks run.
3. The M4 extras build, `~/x4pro-backups/x4pro-20261116-155059/m4-extras-1203dca4.bin`.
4. Upstream's v2.1.0 file,
   `~/x4pro-backups/x4pro-20261113-213217/xteink-pokemon-x4-pro-firmware-v2.1.0.bin`.

### Flash it from the card

1. Back up first, as in section 1.
2. Copy the file to the card's top folder. Keep the older `.bin` files there. Eject the card on the Mac.
3. Open **Settings > System > SD Card Firmware Update** and pick the file.
4. Check the name, confirm, and do not power off. The reader copies the game first here too, if the
   firmware it runs has that feature.
5. After the restart, check **Firmware** and **Build / revision** in About. A release shows its version. A build
   from the Extras checks run shows `2.1.0-dev+extras` and the commit in its file name.

Good to know:

- **Check for Updates** offers the newest release again after you go back. Tap **Cancel** until a fixed one is out.
- An earlier extras build will not overwrite a newer extras file. It runs on default switches and saves no
  extras progress until you install the newer firmware again. Upstream firmware ignores that file.
- If the save looks wrong, turn the reader off, put the card in a card reader and run
  `scripts/extras/restore_sd_save.sh ~/x4pro-backups/<timestamp> /Volumes/<SD>`.

## Going back to a copy of the game

Before each update the reader copies the game to `/.crosspoint-backups/<date>-<version>/` on the card. It
keeps the newest five. The version is the one that made the copy. Use one if the game looks wrong after an
update and the Mac backup is older. Reading stats are not in it and stay as they are.

On the reader: open **Settings > System > Restore game copy**, pick a copy by date and version, and tap **Yes**.
It saves the current game as a new copy first, then restarts. If that does not work, use the Mac:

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
   `rm -f "$SD"/.crosspoint-backups/restoring*.txt` (the notes of a failed restore on the reader)
6. Eject the card, put it back and open Pokémon.

If the clock was not set, a folder starts with a number like `00000000-0001`. A higher number is always a
later copy. Ignore a folder called `unfinished`: a power cut stopped it halfway.
