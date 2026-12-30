# mstream-mp3-player

An experimental portable MP3/FLAC/Opus player on the **M5Stack Core2** that will
keep a copy of part of your [mStream](https://mstream.io) library and sync it
over WiFi. Listening is Bluetooth-first (A2DP headphones), with the built-in
speaker as a fallback.

> **Status:** proof of concept. Plays MP3, FLAC and Opus from the SD card (or the
> Core2's internal flash) to Bluetooth headphones or the speaker. The UI is a
> tab bar (Now Playing, Library, Queue, Dance, Output), all five built:
> Now Playing with the album cover, the Library (artists, albums with
> covers, folders, the A-Z jump grid, and this player's playlists, which
> take tracks from any list, Now Playing or the Queue, and are edited,
> renamed and deleted on the player, with Undo), the Queue
> (editing, Undo, saving it as a playlist), Output
> (Bluetooth pairing, per-output volume, a 5-band equalizer for the
> headphones, settings, About), and Auto DJ, which
> keeps the queue going from the card's AutoDJ index (from 0.11.0); library
> sync comes next. The UI's language can be set to the mobile app's ten
> (Output > Language): the nine besides English are machine translations,
> from the mStream apps' words, not yet reviewed by native speakers. The library is indexed from the card (and cached there), and the
> play queue survives a restart. Measurements: [docs/POC-RESULTS.md](docs/POC-RESULTS.md).
> Design: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Hardware

M5Stack Core2 (tested on v1.3): original ESP32 (dual core, 240 MHz), 16 MB
flash, 8 MB PSRAM (4 MB usable), AXP192 power chip, 320×240 touch LCD with
three touch buttons, 1 W mono speaker, microSD. There is no headphone jack:
use Bluetooth headphones, the speaker, or (later) M5Stack's RCA/3.5 mm module.
The firmware is for the Core2 only: flashed onto another M5Stack board it
says "This firmware is for the M5Stack Core2" and which board it found, and
stops there (on battery it powers off after a minute).

### The microSD card

- Format it **FAT32**, with an **MBR** partition table ("Master Boot
  Record"). Cards of 32 GB and less usually come that way. Cards of 64 GB
  and up come **exFAT**, and a card a Mac erased whole gets a **GPT**
  ("GUID Partition Map", Disk Utility's default scheme): the player
  doesn't mount those and says what it found ("This card is exFAT", "This
  card is NTFS", "This card uses GPT", or "Can't read this card" for one
  it doesn't recognise, such as a blank card).
- Formatting erases the card: copy anything on it off first, and check
  the disk you pick is the card (by its size) before you erase.
- Or let the player format it (since 0.14.0): a card it can't use offers
  **Format...** beside Try again. It asks twice, restarts and formats the
  card FAT32 on an MBR, with an empty `/music` (seconds on a small card, a
  few minutes on a big one: a bar on the start-up screen). Everything on
  the card goes, even what the player can't read; a card it can't read at
  all is first sent to a computer's disk check.
- Put the music under **`/music`**, e.g. `/music/Artist/Album/01 - Title.mp3`.
  An album's cover is the `cover.jpg` (or `folder.jpg`) next to its tracks.
- The player reads the files' tags (ID3, FLAC and Opus comments) in the
  background after it starts: on a card filled by hand, the first start
  lists the tracks by their folders and file names at once, then reads
  every file's tags (a few minutes for 20,000 files, while it plays, on
  battery too), and the Library shows the tags' names once it's done
  ("Reading tags 1,234 / 19,410", then "Library updated"). Files copied
  later are found at the next start and read the same way; a card filled
  by the transfer software comes with its tags read already
  ([docs/METADATA.md](docs/METADATA.md)). The artists and the albums are
  still the two folders (an album shows its tags' name, year and artist);
  where a file has no tags, or until they are read, the number and the
  title come from the file name. These names all work:
  - `01 - Title`, `01. Title`, `01 Title`, `01_Title`, `(01) Title`: track 1.
  - `1-01 Title`, `2-03 - Title`, `2.03 Title`, `203 Title`: disc 2, track
    3, so an album plays disc after disc. Only in a folder where every file
    that starts with a number is written that way: `1-800 Hotline` isn't
    read as a disc and a track (it reads as track 1, "800 Hotline", as
    before), and `1999 - Title` keeps its year. Discs in subfolders (`CD1`,
    `CD2`) play in order too.
  - `Artist - 03 - Title`, `Artist - Album - 03 Title`, `CD2 - 03 - Title`,
    `Artist - Album (Disc 2) - 03 Title`: track 3 (on disc 2), when the
    files in the folder name the same album and are numbered like a track
    list. Two albums or works numbered from 01 in one folder play in their
    file names' order. `Artist - 1-800 Lanterns` keeps its title.
  - `03 - Artist - Title`: the title shows without the artist when it is the
    folder's artist (in any case, with or without "The" or accents);
    a compilation's `03 - Other Artist - Title` shows as it is.
  - Artists and albums sort without a leading "The" ("The Lantern Choir"
    under L, shown whole), or El, La, Las, Le, Les, Los, as mStream sorts
    them. The Folders list shows the card as it is.
  - Two discs in one folder whose numbers both start at 01, with nothing
    else to tell them apart, play by number, the discs mixed: put each disc
    in its own subfolder, or name them `1-01`, `2-01`.

Making a FAT32 (MBR) card. One of 32 GB or less that isn't GPT: the
computer's own Format, FAT32 (File Explorer's on Windows). Over 32 GB, or
a GPT card:

- **Windows 11, updated since May 2026** (KB5089549 or later): in a
  Terminal run as administrator, `format X: /FS:FAT32 /Q /V:MUSIC`, where
  `X:` is the card's drive letter. The command line now makes FAT32 up to
  2 TB; File Explorer's Format still offers it only up to 32 GB.
- **Windows 10, or when `format` answers "The volume is too big for
  FAT32"** (a PC without the change yet): Ridgecrop's free **FAT32
  Format** (`guiformat.exe`; or `winget install -e --id Ridgecrop.guiformat`):
  pick the card's drive letter, Start.
- **A GPT card on Windows:** neither of those changes the partition table,
  so a GPT card stays GPT. Make it MBR first, in that administrator
  Terminal: `diskpart`, then `list disk` (find the card by its size),
  `select disk N`, `clean` (it erases whichever disk is selected: check N
  twice), `convert mbr`, `create partition primary`, `assign`, `exit`.
  Cancel Windows' offer to format it, then format it as above.
- **macOS:** Disk Utility, **View > Show All Devices**, select the card
  itself (the device, not the volume under it), **Erase**: Format **MS-DOS
  (FAT)**, Scheme **Master Boot Record** (the default, GUID Partition Map,
  makes a GPT card). Or in Terminal: `diskutil list` to find the card's
  `/dev/diskN`, then `sudo diskutil eraseDisk FAT32 MUSIC MBRFormat /dev/diskN`.
- **Linux:** `lsblk` to find the card (`/dev/sdX`, or `/dev/mmcblk0` in a
  built-in reader: its partition is then `/dev/mmcblk0p1`), unmount it
  (e.g. `sudo umount /dev/sdX1`: a desktop mounts a card as it goes in),
  then `sudo parted /dev/sdX --script mklabel msdos mkpart primary fat32 4MiB 100%`
  and `sudo mkfs.fat -F 32 -s 64 -n MUSIC /dev/sdX1` (mkfs.fat is in
  dosfstools).
- Not the SD Association's **SD Card Formatter** for cards over 32 GB: it
  makes them exFAT (for 32 GB and less it's fine).

## Quick start (Windows)

1. **PlatformIO Core 6.2.0 or newer:** `pip install -U platformio`.
2. **Build and flash from PowerShell** (not Git Bash: the ESP-IDF tools that
   pioarduino uses refuse to run under MSYS). The first build downloads the
   pioarduino platform and toolchain (about 1 GB) and takes a while.

   ```powershell
   Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
   pio run -e core2 -t upload
   ```

   Each build ends with a `flash_guard: ok` line (see
   [Installing and updating](#installing-and-updating)). `core2` runs the
   flash in QIO; if the Core2 keeps restarting after the upload, flash the
   DIO build instead: `pio run -e core2-dio -t upload`. A Core2 flashed
   before the current layout (a 4 MB `factory` app, settings at 0x9000)
   needs [moving to it](docs/ARCHITECTURE.md#moving-an-existing-unit-to-the-new-layout)
   once, or it loses its settings.

3. **Test audio.** Make known-pitch test files, plus optional excerpts of your
   own tracks, then write them to the Core2's flash filesystem (3.8 MB; a
   real library goes on the SD card):

   ```powershell
   python -m venv .venv-tools
   .venv-tools\Scripts\pip install imageio-ffmpeg
   .venv-tools\Scripts\python tools\make_test_audio.py --mp3 song.mp3 --flac song.flac
   pio run -e core2 -t uploadfs
   ```

4. **Headphones.** Pair them on the device: put them in pairing mode, open
   **Output > Pair new headphones**, and tap them in the list (each audio
   device nearby with its kind and signal). The Core2 connects, moves the
   music to them and remembers them: after a drop or a restart it pages
   them (3 tries, then now and then, resting after 15 min), and they can
   also reconnect by themselves whenever they wake up. When you ask for
   them (Connect, a B hold, a play) it tries 8 times, about a minute:
   headphones that are connected to a phone hardly listen for anyone
   else, so disconnect them there first if you can. Until some are
   paired the Bluetooth card says "No headphones paired", and a B hold or a
   play on Bluetooth only points there.

   **It never pairs by itself.** With no headphones paired the Core2 doesn't
   scan at all (at the boot, on Connect, a B hold or a play): it stays
   quiet, connectable only, and never picks a device for you, by name or by
   signal strength. (An early build took the strongest audio device when
   no name was set, and once paired a TV in the next room.) Remembered
   headphones are only ever paged, never scanned for.

   For development, a build can scan by name while none are remembered:
   set the name in a gitignored `local.ini`

   ```ini
   [local]
   build_flags = -DBT_SINK_NAME=\"My Headphones\"
   ```

   and put the headphones in pairing mode near the Core2 (the console's
   `c<name>` changes the name in such a build, saved on the device).
   Release builds have no name.

5. **Host unit tests** for the portable core (needs a host C++ compiler, e.g.
   MinGW-w64): `pio test -e native`.

## Installing and updating

A release installs from the browser with the web installer, or from the
files on its GitHub Release page with esptool
([Releases and the install page](#releases-and-the-install-page)). Either
way the image is the merged one below.

**If your Core2 keeps restarting after installing, flash the
`-dio-full.bin` instead (same firmware, slower flash mode):**
`esptool --chip esp32 -b 921600 write-flash 0x0 mstream-player-core2-<v>-dio-full.bin`,
from the same release page, without erasing (the settings stay). From
0.6.0 the firmware runs the flash in **QIO** at 80 MHz, 4 data lines
instead of 2: list scrolling with an MP3 playing is ~65 % faster and MP3
decoding ~9 % cheaper ([docs/ENERGY.md](docs/ENERGY.md) section 5, "Audit
2: measured"). M5Stack ships the Core2 in DIO at 40 MHz and only one
Core2 (v1.3) has been tried in QIO, so every release also carries the
same firmware in DIO, built from `[env:core2-dio]`. A Core2 that can't
take QIO still takes a USB flash: the download mode is in the chip's ROM.

A build makes two ways to install:

- `pio run -e core2 -t upload` writes the pieces: the bootloader, the
  partition table, otadata and the app (QIO; `-e core2-dio` for DIO).
- `.pio/build/core2/firmware.factory.bin` is the same in one file, written
  at **0x0** (what a web installer, M5Burner or
  `esptool write-flash 0x0 firmware.factory.bin` do). It ends far below the
  settings (NVS at 0xC10000), so an update this way **keeps** them: the
  settings, the touch calibration, the paired headphones and the resume
  point. Leave "erase" unticked for updates. Tick it (`esptool erase-flash`
  first) only for the first install over other firmware (M5Stack's demo,
  UIFlow), whose leftovers would sit where the settings and the filesystem
  go.

`pio run -e core2 -t uploadfs` writes `data/` to the 3.8 MB LittleFS
partition (test audio; the player uses it when no SD card is in). It is
separate from the app: an update keeps it, and uploadfs replaces all of it.

The layout ([partitions.csv](partitions.csv),
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md#flash-layout)) is two 6 MB app
slots for later WiFi updates from mStream, then NVS, then LittleFS. It can
never change after release, and `tools/flash_guard.py` fails the build if
the app outgrows its slot (a warning at 80 %), the merged image is missing
or would reach NVS, or the table isn't the one the firmware expects. On
the device, the boot log's `[flash]` line and the console's `L` show the
layout as flashed.

## Versions and releases

Versions are git tags, SemVer with a `v`: `vMAJOR.MINOR.PATCH`. The first
release is **v0.5.0**. Up to v0.15.0 the releases were called betas; since
v0.16.0 a release is named by its version alone, and only a tag with a
hyphen (`v0.16.1-rc.1`) is a pre-release. `tools/version.py` names every
build from git (`git describe`) and prints a `version:` line:

| The build | Reads |
|---|---|
| From the tag | `v0.5.0` |
| 3 commits past it, with uncommitted changes | `v0.5.0-3-gabc1234-dirty` |
| No `v*` tag reachable (before the first release, or a clone without its tags: `git fetch --tags`) | `v0.17.0-dev+abc1234` (`-dirty` too) |

The `0.17.0` in the last one is `NEXT_RELEASE`, at the top of
`tools/version.py`: the one place the next version is written. The date a
build shows is its commit's, not the day it was built.

The version shows in **About** (the Version row: the version, under the
commit's date and `ELF` with the first 8 hex digits of the firmware's ELF
SHA-256), under the mStream logo on the boot screen, in the first serial line
(`mstream-mp3-player v0.5.0 (commit abc1234, 2026-10-01), ELF 1a2b3c4d`), and
in the console's `L`, which shows the image's app description, the version
a later WiFi update will compare. With a crash report, the ELF digits say
which `firmware.elf` decodes its backtrace.

A build with `RELEASE=1` in the environment (CI sets it for a tag) fails
unless HEAD is exactly a SemVer `v*` tag, the tree is clean (untracked
files too: they would be built but aren't in the tag), `BT_SINK_NAME` is
empty, and no `local*.ini` sets build flags. So a release's binary is
exactly the tagged source, the one its licence offer points to. With
`RELEASE_TAG` set too (CI sets it to the tag that started the run), that tag
must be HEAD and is the version, even when the commit has another tag that
`git describe` would pick (an annotated `v0.5.0-rc.1` wins over a
lightweight `v0.5.0`). Releases are built by CI only
([below](#releases-and-the-install-page)); to try a release build locally,
from a clean checkout of a tag (PowerShell):

```powershell
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
$env:RELEASE = "1"; $env:RELEASE_TAG = "v0.5.0"; pio run -e core2 -e core2-dio
```

## Releases and the install page

**The web installer is off for now:** installing is planned in
mstream-terminal. The workflow builds and packages the install page
(`dist/site/`) but deploys it to GitHub Pages only when the repository
variable `WEB_INSTALLER` is `true`; until then the release notes point to
esptool.

[`.github/workflows/firmware.yml`](.github/workflows/firmware.yml) runs on
every push, pull request and `v*` tag: `pio test -e native`, then
`pio run -e core2 -e core2-dio` (the QIO firmware and its DIO fallback;
their `flash_guard` and `version` checks fail a bad image), then
[`tools/package_release.py`](tools/package_release.py), which packages the
builds (checking they are the same source, each in its flash mode). The packaged files are kept as the run's artifact
(`mstream-player-core2-<version>`, for 90 days), so any commit's firmware
can be downloaded from its run. A `v*` tag also:

1. builds with `RELEASE=1`;
2. makes a **GitHub Release** with the files below and the notes from
   [`.github/release-notes.md`](.github/release-notes.md), the version
   filled in (hardware, install and update commands, the SD card, drivers,
   known limits, and "Source for this binary: …/tree/<tag>"), titled
   "mStream Player <tag>". A tag with a hyphen (`v0.5.0-rc.1`) is marked
   pre-release, and its title and notes say so. Only the highest
   `vX.Y.Z` tag is marked **Latest**, so a fix tagged on an older line
   doesn't take it. Re-running the workflow finishes a release an
   interrupted run left as a draft (its files replaced, its notes kept,
   then published); a published release is left as it is;
3. puts the **web installer** on GitHub Pages,
   <https://irosthebeggar.github.io/mstream-mp3-player/>: ESP Web Tools'
   install button ([`site/index.html`](site/index.html)), `manifest.json`
   and the firmware (the QIO image), all on the same origin (release files
   have no CORS headers, so the browser can't fetch them from GitHub). Only for the
   newest full release, the highest `vX.Y.Z` tag: not for a pre-release,
   and not for an older tag (pushed together with a newer one, a fix on an
   old line, a re-run, or Run workflow on it), so the installer never goes
   back to older firmware. Pages holds that one version; older ones are on
   the Releases page.

| Release file | What it is |
|---|---|
| `mstream-player-core2-<v>-full.bin` | `firmware.factory.bin`: everything, written at 0x0 (install, or update without erasing) |
| `…-dio-full.bin` | the same from `[env:core2-dio]`: the same firmware with the flash in DIO, for a Core2 that keeps restarting with the one above |
| `…-app.bin` | `firmware.bin`, at 0x10000 |
| `…-parts.zip` | bootloader 0x1000, partitions 0x8000, boot_app0 0xe000, app 0x10000, and `flash_args.txt` (`esptool --chip esp32 write-flash @flash_args.txt`) |
| `…-elf.zip` | `firmware.elf` and `firmware.map`, to decode a crash's backtrace (match the ELF digits in About) |
| `…-dio-elf.zip` | the same for `…-dio-full.bin` (its own ELF) |
| `…-licenses.zip`, `LICENSE`, `THIRD-PARTY-NOTICES.md` | The licences (`LICENSES/` is in the zip) |
| `…-source.tar.gz` | The source the binary was built from: this repository's files, the git-pinned `lib_deps` checkouts (ESP8266Audio, ESP32-A2DP) and the parts of the Arduino core the build compiled, so the GPL and LGPL source stays available beside the binary even if an upstream download goes away |
| `SHA256SUMS` | `sha256sum -c SHA256SUMS` |

The filesystem image (`littlefs.bin`, `data/music`) is never packaged.

**Cutting a release:**

1. On `main`, on the commit to release: CI is green, and `NEXT_RELEASE` in
   `tools/version.py` is the version (a release build warns when it
   isn't).
2. Tag and push the tag:

   ```
   git tag -a v0.16.0 -m "mStream Player v0.16.0"
   git push origin v0.16.0
   ```

3. Watch the run (Actions > firmware). When it's green, check the release
   page and the installer, and install it once with the installer.
4. Set `NEXT_RELEASE` to the next planned version, so a clone without tags
   doesn't read as the one just released.

**Once, in the repository's settings on GitHub:**

- **Pages > Build and deployment > Source: GitHub Actions.** (Pages needs
  the repository to be public on a free plan.)
- **Environments > github-pages > Deployment branches and tags:** add a
  tag rule `v*`. Pages creates that environment allowing only the default
  branch, and the deploy runs from the tag; without the rule it is refused.
- **Actions > General > Workflow permissions** can stay at the read-only
  default: the workflow asks for what each job needs (`contents: write`
  for the release, `pages: write` and `id-token: write` for the deploy).
  If the organisation caps them lower, the release and deploy jobs fail.

**Locally:** after `pio run -e core2 -e core2-dio`,
`python tools/package_release.py` writes the same files to `dist/` (`dist/release/`, `dist/site/`,
`dist/release-notes.md`). `--release --tag v0.5.0` packages only a release
build: one made with `RELEASE=1` that passed its checks (a plain build of
the tag, with a `local.ini` say, is refused), from a checkout still clean
and at that commit. To try the page, serve `dist/site` over
`http://localhost` (Web Serial needs HTTPS or localhost).

## Using it

Switched on, the Core2 shows the mStream logo and the player's version
for about 3 s, or until the library is ready: about 20 s the first time a
new card of 20,000 tracks is read. Once the library is ready, the touch
rescue's line (**Touch calibration**, below) shows at the bottom, for at
least 1.5 s, and only then does a finger held on the screen count. Then
the tabs. A new Core2 first asks for its language (the ten, each in its
own name: tap one), then shows the touch check and the tips in it. What the boot screen used to list (the board and its chips,
memory, the battery, the library) is in **Output > About > Device info**.

The three touch buttons under the screen do the same on every screen (but
the middle one's click on Now Playing, below):
**volume down** 5 % (hold: again every 0.2 s while held),
**play/pause** (hold: switch between speaker and Bluetooth; switching to the
speaker pauses first, so a slow press meant as a pause never moves the music
out loud: play/pause starts it again), **volume up** (hold: again every
0.2 s). Now Playing labels the two volume buttons at its bottom edge, a −
and a + right above them with the level between (a tap or a hold on the −
or the + itself counts as its button), and skips tracks with its
own previous and next buttons (as do the headphones' keys). On Now Playing
the middle button's click does nothing: play and pause there with the
page's own button, right above it between the − and the +. Its hold still
switches the output. A hold
acts at half a second. The vibration motor confirms: one tick for a click
(or a tap on the screen that did something), a double tick the moment a hold
is recognised (a button's, or a long press on a list row that has one, on a
long A-Z list's up or down arrow or on delete in Search;
console `ah0` turns that off). A slow press on anything else on the screen
still counts as a tap. Volume is per output: the speaker and
Bluetooth keep their own. A volume step, or a hold on play/pause, shows the
volume (or where the output went) over the tab bar for a moment; on Now
Playing the level under the + and − shows it instead.

**The power button** on the side: a short press turns the screen off at
once, and the music plays on; another short press lights it again. (By
itself the screen goes off after the time in **Screen off after**, on the
Output tab, dimming for its last 10 s (from 7 s with 15 s); a touch on
the dim screen brightens it.) The press doesn't turn it off while
something keeps it lit, such as the start-up screen, the touch
calibration, a pairing or a play waiting for the headphones. Held for
about 4 s, the button turns the Core2 off.

While the screen is off, a touch on it or on the three buttons does what
**Touch when off** on the Output tab says:

- **Nothing** (the default): nothing at all, so a pocket or a bag can't
  light the screen or press anything: the power button turns it on.
- **Wake**: the touch turns the screen on and does nothing else; the next
  one acts.
- **Track**: the touch shows what is playing for 10 s, on a screen with
  nothing to tap: the cover, the title, the artist and the album, the
  time, and the output, volume and battery at the top. Another touch shows
  it 10 s more; the power button opens the whole screen with its
  controls.

Whichever you pick, the touch that finds the screen dim or dark presses
nothing, and something that needs you (the headphones lost, a track that
failed, USB plugged in or out) still turns the screen on by itself. After
the screen comes on from dark (by the power button or a touch),
play/pause won't start the music on the speaker until you have touched
the screen itself ("Tap the screen first, then B plays"), so a pocket
can't start it out loud; pausing, the volume and the headphones aren't
affected. To pause without looking once the screen has gone dark, press
the power button, then play/pause (with Wake: a touch, then play/pause).
While it is still bright, play/pause pauses at once (on a dim screen the
first press only brightens it): the power button would turn it off, and
the press after it would then do nothing. None of this pauses while Now
Playing is the screen, where the middle button's click is off: there it
takes the play button on the screen, or the headphones' own key.

**Gapless playback**: when a track ends by itself the next one starts on
the very next sample, with no gap and no fade, so albums whose tracks run
into each other (live albums, mixes, classical movements) play as one
piece. MP3s are trimmed by their LAME tag (the encoder's silence at both
ends); an MP3 without one keeps that silence (about 50 ms). A change to
what comes next in the last second and a half is taken into account; the
sleep timer's End of track still pauses exactly at the end. Details:
[docs/GAPLESS.md](docs/GAPLESS.md).

**The screen** has a tab bar at the top, on every page: **Now Playing** (its
icon's bars move while playing, with a progress line under them),
**Library**, **Queue** (a badge with the number of tracks up next), **Dance**,
and **Output**, which also shows the volume and the battery, and whose icon
is cyan with the headphones connected, amber while connecting, red when they
dropped out. Tap a tab to go there: each tab keeps its place (the Library
where you left it, the lists where they were scrolled). Tap the tab you are
on to go back to its start, "‹" in a page's header to go back one step.
Lists scroll with a finger and fling (a touch stops a moving list without
tapping a row). A long A-Z list (over 30) has three buttons on the right
(hidden while the list moves): an up arrow and a down arrow, which turn
the list a page (hold one to keep turning), and between them **A - Z**,
which opens a grid of the letters; a letter with many entries opens a
second grid of its two-letter starts ("Ka", "Ke", "Ki"...). What the
pages do:

- **Now Playing**: the album's cover, the title, the artist and the album.
  Tap any of them for **Add to playlist…** (the playing track, to a
  playlist: **Add to playlist** opens over Now Playing, as from the
  Library's **+ Playlist…**, below), **Go to artist**, **Go to album**
  and **Go to folder**, which open the Library there, scrolled to the
  playing track.
  The progress line: tap it, or drag along it and lift, to move in the
  track (never into its last 6 s; slide off it, or back onto where it
  plays, to leave it; paused, it stays paused, and play, or the next boot,
  starts there). When the transfer software wrote the track's waveform to
  the card, the line is that waveform, what has played in colour; a track or
  a card without one has a plain line, in the same place, that works the
  same. It writes waveforms only for a player that says it reads them: from
  0.12.0 the player says so on the card (`/.player/device.txt`), so after the
  update, start the player once with the card in before the next transfer.
  Then **DJ**, which turns Auto DJ (below) on or off and is lit while it
  is on, prev / play-pause / next,
  and "..." for **Shuffle** (on, off), **Repeat** (off, all, one), the
  **Sleep timer** and **Auto DJ** (below): a tap on Shuffle or Repeat
  changes it there and then, the menu staying open; a tap on Auto DJ opens
  its page (its switch and settings). A small shuffle and
  repeat sign under the "..." shows which is on (the loop with a "1"
  beside it is Repeat One). Along the bottom edge, a − and a + over the A
  and C buttons, which change the volume (touching the − or the + does the
  same), and the level between them.
- **Library**: the pill at the top shows the list you are on and how many
  rows it has: **Artists**, **Albums** (with their covers), **Playlists**
  (this player's, below) or **Folders** (the card's folders; only audio
  files are listed, the others counted: "14 audio files, 1 other"). Tap it
  for the view tiles (**Artists**, **Albums**, **Playlists**, **Folders**
  and **Stats**, below) and tap one to switch: each
  list keeps its place, the one you are on again goes to its top, and after
  a restart the Library opens on the one you last picked. An artist opens its
  albums and "All tracks"; an album or a folder its tracks. An album of
  more than one disc (tags, or `1-01`, `2-01` names) has a "Disc 1", "Disc
  2" row before each disc's first track. With the tags read
  (docs/METADATA.md), the lists show their names: an album's tag name, year
  and artist, an artist's albums newest first, a guest artist under its
  track. While the player checks the card or reads tags, a line at the
  bottom of the Library says so ("Checking the card…", "Reading tags 1,234
  / 19,410", "Updating library…"). Play / Play
  next / + Queue sit at the top of each (at the Folders' top: "Play all N"
  and + Queue), and under a track once you tap it (Play on a track plays its
  album or folder from there); a long press on any row offers the same
  without opening it (on a track the card's AutoDJ index knows, with
  **Auto DJ from here** first: below), its last row split in two,
  **+ Queue** on the left and **+ Playlist…** on the right (below). What plays is tinted in every
  list. Every change to the queue shows a message at the top with **Undo** (and **View** after an
  add: the Queue at the added tracks). Two levels down, "‹ Library" in the
  header goes straight back to the lists (not on the search's keys or
  results: below). On a card with mood scores from
  mStream, the Albums list starts with a **Filters** row: a tap opens one
  screen of moods (Happy, Neutral or Sad; Relaxed, Neutral or Aggressive;
  Instrumental or Vocals; Acoustic, Party, Danceable; how strict), each tap
  applied at once with the count of albums that fit, and the list then
  shows only the albums where most of the analysed tracks fit. The row says
  what is set and how many remain, its cross clears it, and a dot after
  "Albums" in the pill says a filter is on once the row is scrolled away. A restart
  forgets it ([docs/MOOD-FILTERS.md](docs/MOOD-FILTERS.md)). With the
  play log on, the **Stats** tile opens the listening stats (it is faint,
  and does nothing, while they can't be shown: the play log off, the
  library updating): **Last 7 days** (the week's time and plays, seven bars
  and the big day), **Most played** (a tray picks 7 days, 30 days or All
  time), **New finds**, **Old favourites**, **Not played yet** (albums,
  A-Z) and **Recently played**. Their tracks play as an album's do (Play,
  Play next, + Queue). Rows that need a month of plays, or the board's
  clock, say so and open nothing. The stats are counted from the play log
  on the card ([docs/LISTENING-STATS.md](docs/LISTENING-STATS.md)).
  **Playlists** lists the playlists made on this player, A-Z under "On
  this player" and its count, below **New playlist**: tap it to name one
  on the search's letter grid (a capital first, 24 characters at most;
  with nothing typed, **Save** gives the name shown dim, "Playlist 4",
  the next number no playlist has; a name another playlist has says
  "Name in use" and keeps what you typed; ‹ or a tab cancels), and the
  new playlist's page opens, empty. **+ Playlist…**, the right half of a
  long press's last row in every list (an artist, an album, a folder, a
  track, a search result, a playlist's tracks, a playlist in the list,
  the stats' shelves), opens **Add to playlist**, on whichever tab you
  are: ✕ at the left, what you held beside the title, or under it when
  it doesn't fit there ("Discovery, 14 tracks" beside; a track's
  "Lanterns Over the Water, 1 track" under), then **New
  playlist** (name it as above: **Save** makes it with those tracks,
  its message with **View** and **Undo**, which deletes it again while
  it is as made; ‹ goes back) and this player's playlists: those
  holding tracks by their last add (or the Save that made them with
  tracks), the latest first, then the empty ones A-Z (an edit or a
  rename, below, keeps the place of one holding tracks; a Remove of all
  its tracks makes it an empty one). Tap one and the tracks go at its
  end: "Added 12 tracks to" over its name, with **View** (opens it) and
  **Undo** (takes the add back, for 4 s); tracks already in it are left
  out ("Added 6 of 12 to"; all of them: "Already in: Kitchen", nothing
  added), and a playlist holds 5,000 at most ("Playlist full: 5000
  tracks at most"; of something bigger, a folder of the whole card, the
  first 5,000 go in: "Added 5000 of 19443 to"). Now Playing's
  **Add to playlist…** (above) and the Queue's **Save as a playlist…**
  (below) open the same page. ✕, a tab, or anything that leaves it
  closes it, nothing added; it never stays behind on a tab. A
  playlist's page shows its name, "24 tracks · 92 min", **Edit** at the
  right, and its tracks in order, with **Play**, **Shuffle** and
  **+ Queue** at the top and each
  track's bar and long press as in every list (Play on a track plays the
  playlist from there); a long press on a playlist in the list offers
  Play, Play next and + Queue | + Playlist… without opening it (its
  right half adds the playlist's tracks to another). **Edit** (on every
  playlist once its page has read it, an empty one too; not while the
  library updates) opens edit mode: ✕, the name and "Tap tracks to pick
  them" (then "3 selected"), **All** (or **None**; on an empty one, ✕
  and the name alone); a box on each row, which a tap ticks (a long press too: no sheet), the same rows on
  screen, without Play, Shuffle and + Queue; and a bar at the bottom:
  **Remove 3** (red; outlined while nothing is ticked), **▲** and **▼**
  (the ticked tracks one place up or down, the ticks with them; faint
  when nothing can move that way) and **…**, a sheet of **Rename…** and
  **Delete playlist…** (red). Each edit is written to the card at its
  tap (near 5,000 tracks about a second a tap, ESTIMATED). Remove says
  "Removed 3 tracks" with **Undo** (they go back where they were) and
  stays in edit mode, nothing ticked; a move says nothing, and takes the
  last change's Undo away. **Rename…** opens the name pad with the name
  in it: **Save** says "Renamed to" over the new name, with **Undo** (the
  old name back); the name unchanged, it just closes; another playlist's
  name says "Name in use" and keeps the pad. **Delete playlist…** asks
  first ("Delete Road trip?", "Its 24 tracks stay on the card; only the
  list goes."), and **Delete** goes back to the Playlists view,
  "Deleted" over the name, with **Undo** (the playlist back, its tracks
  and its place). ✕ ends edit mode, and so does leaving the page (a tab),
  the library updating, a new language or another screen; the screen
  going dark, a sheet or a message over it keep it. The playlists' Undo
  is the last change's, whichever playlist it changed (an add, a new
  playlist from **Add to playlist**, a rename, a Remove, a delete), and
  outlives its message: the console's `Yu` takes it back until the next
  change or a restart (a Remove's only until the library updates). A
  track the library doesn't list stays in the file, moving with the track
  after it (and where it was when that one is removed). Playlists are files on
  the card, one each in `/.player/playlists/`, at most 200, each of up to
  5,000 tracks (the queue's most); a track the library doesn't list is
  left off the page and kept in the file. They are this player's data,
  not a cache: deleting `/.player` on a computer deletes them
  ([docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), "Playlists").
  The magnifier at the left of the pill (or the last key of the
  **A - Z** button's grid) opens **Search**. The letters find the
  artists, albums and songs by the starts of their words ("lan cho" finds
  The Lantern Choir; accents don't matter), and a key that would find
  nothing is faint (on Smart, left out), so a search never comes up
  empty. The pill at the top right says how many were found: tap it for
  the list (artists, then albums, then songs, the part found in colour;
  its "‹" goes back to the keys). Hold delete to clear the search.
  **Output > Search keys** picks the keys:
  - **Letters** (the default): a grid of A-Z, a space and delete.
  - **Phone**: a phone's keypad, 2 ABC to 9 WXYZ; tap each letter's key
    once (G L A is 4 5 2), and the field shows the letters the best match
    spells. The best match is above the keys; **Clear** empties the field.
  - **Smart**: only the keys that still find something (the letters, then
    the space and delete once something is typed), as large as their
    number allows; the rows they leave show the first results.
  - **QWERTY**: touch a key, slide to the one you want (it shows large
    above your finger), lift to type it. The best match is on the line
    above the keys. With no touch calibration saved (the touch check's
    "Touch is accurate" saves none), the keys on the right may read as
    the one beside them: calibrate in **Output > Touch calibration** and
    tap **Save**, even where it says there's no need.

  A result above the keys (on QWERTY, the line) opens its artist or
  album; a song opens the list with its Play, Play next and + Queue
  showing. A long press there does the same: unlike the list's rows,
  these offer nothing without opening.
- **Queue**: the queue, opened on the playing track, with what's left in
  the header ("4 of 16 · 12 up next · 49 min": lengths are learned as
  tracks play, "49+ min" until they all are). Tap a track for Play now /
  Play next / Remove. After Play next or + Queue in the Library, the next
  visit shows the added tracks, highlighted. **Edit** (or a long press on
  a track) selects: tap tracks, or All; then Remove, Play next, or
  **More…**: **Save as a playlist…** (the ticked tracks in queue order, or
  with none ticked the whole queue: **Add to playlist** opens, as from
  the Library's + Playlist… above, "3 of 16 selected" or "Queue, 16
  tracks" beside its title, and selection mode ends; **New playlist**
  makes one of them, a playlist takes them at its end), "Clear up next"
  (keeps the playing song) or "Clear queue" (stops the music, and asks
  first). Every change can be undone from the message at the top (a
  playlist made or added to is not a change to the queue: its message's
  Undo is the playlist's, which takes the add back or deletes the new
  playlist). A track that
  couldn't be played is skipped with a note, and keeps a small "!", and
  a track Auto DJ added a small DJ mark. Tap the "Queue" title to go to
  the playing track, the top, the end, in turn.
  Empty, it offers Open Library and Shuffle all (or Auto DJ: below).
- **Dance**: the dancer (below).
- **Output**: a card for the Bluetooth headphones (connected, with the
  codec and delay; connecting, "try 2 of 8", with Cancel; failed, with Try
  again; Disconnect; Forget, which takes a second tap within 3 s, or,
  while connected, is in the "..." sheet and asks first) and one for the
  speaker; each shows its own volume (tap it for a slider). Tap a card to
  make it the output: the music stays where it is until the headphones
  are connected ("Now playing on ..." says when), and it pauses whenever
  it leaves them. Forgotten headphones stay forgotten (not even looked
  for by name) until you pair some again. With none paired the card reads
  "No headphones paired": tap it, or its button, for the Pair screen.
  **Pair new headphones** lists the audio devices in pairing mode nearby
  (with their signal); tap one to pair it, in place of the ones paired
  before (they stay if the new pairing fails). Its search runs for 2
  minutes and the screen stays lit meanwhile (no dim and no timeout, so a
  tap always acts; the power button still turns it off, which stops the
  search), then the normal screen timeout again; **Search again**
  starts another. Each search is in the serial log: every audio device
  it found, and at its end how many devices it saw. Then the line-out
  module's place (not fitted yet), **Equalizer** (five bands for the
  Bluetooth headphones: a preset, Off, Bass boost, Treble boost, Vocal,
  Loudness, Less bass, or Custom, your own curve with each band's - and +,
  from -12 to +12 dB; a boost lowers the rest instead of clipping, which
  the Level row shows, so turn the volume up a little; a change is heard
  at once without a click, and remembered; the speaker plays without it:
  [docs/EQ.md](docs/EQ.md)), **Haptics**
  on/off, **Screen off after**, **Brightness**, **Touch when off**
  (Nothing, Wake or Track: above), **Turn off when idle**, **CPU speed** (240 MHz, the default,
  is the smooth one; 160 MHz saves a little battery, but lists scroll at
  about half speed while music plays; it takes a restart, asked first: the
  music pauses, and after it waits at the same second until you play) and
  **Bluetooth power** (Low, Normal,
  High), **Touch calibration** ("Not calibrated", or "Calibrated on this
  Core2": below), **Language** (English, Deutsch, Español, Français,
  Italiano, 日本語, Polski, Português, Русский or 中文, each in its own
  name; a tap changes every text at once and is remembered (the
  Library's search's own words and the Search keys setting's are English
  for now: [docs/I18N.md](docs/I18N.md#still-to-do-in-phase-3)); the
  nine other than English are machine translations, as a toast says when
  one is picked), **Search keys** (Letters, Phone, Smart or QWERTY: the
  Library's search above; a tap takes the next, and a search left open
  closes), **Library** (how many tracks, where their names come
  from, and **Rescan** to read the tags again, asked first), and **About**
  (battery, storage, library, headphones, CPU speed and Bluetooth power,
  memory, **Device info**, version, the licence and where the source is,
  and the tips again). **Device info** is the device's own facts, for a
  bug report or out of curiosity: the board, the power chip and the IMU,
  the chip and its revision, the CPU's clock, flash, PSRAM and its free
  part, the last reset's cause, the battery (level, voltage, charging),
  the library's storage, its tracks and where their names come from
  ("99% tagged"), internal RAM free (now, the lowest since boot, the
  largest block), the uptime, and the firmware's version and build
  (commit, date, ELF hash);
  the rows that change are redrawn every 3 s while it's open. The boot
  log's `[diag]` lines are the same texts.

The first time, two tips show what the three red buttons do and that
tapping the tab you're on goes back to its start (console `uic` shows them
again). With no microSD card (and no music on the flash), the pages say so
and offer **Try again** (with a card in, the player restarts to use it);
a card that is in but doesn't mount is named as what it is ("This card is
exFAT", "This card is NTFS", "This card uses GPT", "Can't read this card"),
with what to do ([The microSD card](#the-microsd-card)) and **Format...**
(the player formats it, after asking twice); a card without
music offers the same, which looks through `/music` again.
If the headphones drop out while playing, the music pauses (it never
carries on out loud) and a message follows their reconnecting, with **Use
speaker** or **OK** to keep waiting.
The headphones' own buttons work too (play, pause, next, previous, volume),
but never start music that wasn't playing: their play resumes paused
playback (not from stopped), and their next/previous while paused or stopped
only select the track: the Core2's play starts it, or the headphones' play
when paused. Their previous past a track's first 3 s goes back to its start,
as the Core2's does.
Headphones with AVRCP absolute volume (most current ones) take over the
Bluetooth volume when they connect: the Core2 and the headphones show the same
value, and changing it on either side changes both. (Headphones whose remote
control only comes up after playback started take over mid-song: the music
goes silent for about a second, then fades back in over ~2 s, so the
change of their level is never heard as a jump.)

The music is the `.mp3`, `.flac` and `.opus` files under `/music`
(`/music/Artist/Album/NN - Title.mp3`). Any sample rate from 8 to 48 kHz
plays, on the headphones and on the speaker alike (48 kHz files too, over
Bluetooth): the Core2 converts everything that isn't 44.1 kHz to 44.1 kHz
as it decodes ([docs/RESAMPLER.md](docs/RESAMPLER.md)). 88.2 and 96 kHz
files are skipped for now ("96 kHz isn't supported"): they are turned on
once measured on the device, and will then need the 240 MHz CPU speed
(Output > CPU speed). Anything else (176.4/192 kHz, odd rates) is skipped
with a note that names the rate. The index of the files is kept in
`/.player` on the card and loaded as it is at boot; a few seconds after,
the player checks the card in the background, and what was added, changed
or removed on a computer shows once it has (new files with their file
names, then their tags once read; built again once after an update that
changes what the index records).
An album's cover is the `cover.jpg` in its folder (else `folder.jpg`,
`front.jpg`, or the largest `.jpg` there), or, on a card the transfer
software filled, the thumbnail it made (a cover you add to the album's
folder still wins). It is made into thumbnails the first time it shows,
which are kept in `/.player/thumbs` (delete that folder to have them made
again, after replacing a cover under the same name). A progressive JPEG
can't be decoded on the Core2: its album shows a note instead.

**Opus**: `.opus` files (Ogg Opus, [RFC 7845](https://www.rfc-editor.org/rfc/rfc7845):
what mStream's `/transcode` makes and what yt-dlp downloads) play like any
other track, in the Library with an OPUS badge, in the queue, over
Bluetooth and on the speaker: mono or stereo, every bitrate, 10-120 ms
frames, decoded with the libopus that ESP8266Audio bundles behind the
player's own Ogg reader ([docs/OPUS.md](docs/OPUS.md)). Opus is always
48 kHz, so a track costs what a 48 kHz MP3 does (about 37 % of a core at
240 MHz for mStream's 128k, decoding and conversion together, with the
converter's filter tables in a PSRAM block pinned beside the decoder's
state so that 7.6 KB of internal RAM stay free; the console's `Ot0` puts
them back in internal RAM for about 3 points less); it plays at the
160 MHz CPU speed too (Output > CPU speed), at about 60 % of a core,
where list scrolling is slower, as with a 48 kHz MP3. Tracks are sample
exact from the file alone (the pre-skip and the end trim), so a gapless
album transcoded by mStream joins without a gap, and an Opus track joins
an MP3 or FLAC the way a 48 kHz track does. Its tags (OpusTags) are read
as the other formats' are; the cover is the folder's `cover.jpg`.
Not played, each skipped with a note on Now Playing ("Skipped <title>:
...") and the full reason in the serial log: surround files (more than two
channels: "surround Opus isn't supported"; the log adds the channel
count), files with frames under 10 ms ("Opus with 2.5 ms frames isn't
supported": too slow to decode here; encoders write 20 ms unless told
otherwise), and the other Ogg codecs (an `.ogg` or `.oga` isn't indexed; a
Vorbis stream renamed `.opus` says "Ogg Vorbis isn't supported"). A
chained file plays its first stream. Seeks (the seek bar, the console's
`qs`) and the resume point after a restart land on the exact sample, as
on a FLAC: the player finds the page by the file's own sample counts and
decodes a short run-in before the spot (200 ms for a seek, 600 ms for a
resume point; [docs/OPUS.md](docs/OPUS.md) section 9). What it learns
about a file at its open (its headers and its exact length) is kept in
`/.player/opus.idx`, so a seek, a track played before and the resume
point after a restart open with one read (section 10).

Opus decoding uses libopus under the IETF royalty-free patent grants
(Xiph.Org [#1524](https://datatracker.ietf.org/ipr/1524/), Microsoft
[#1914](https://datatracker.ietf.org/ipr/1914/), Broadcom
[#1526](https://datatracker.ietf.org/ipr/1526/)). Separately, members of
the Vectis Opus patent pool (Dolby, Fraunhofer, NTT) assert patents against
makers of hardware that decodes Opus. If you sell devices with this
firmware installed, that may concern you.

The first time, the queue is the whole library (artist, album, track order;
on a card of more than 5,000 tracks, its first 5,000).
The built-in test tones and click tracks (60 s at 90-174 BPM, for the beat
tracker) stay out of it; the console's `qb` queues them. The queue and its position are saved on the card:
after a restart it's where it was, stopped. A pause, or a seek while
paused, also saves the second it is at: after the boot that follows (the
CPU speed's restart, the idle power-off, the power key while paused) Now
Playing shows that second and play picks up there; next or another track
start from the top, and
previous goes to the top of that track without starting it. (A power cut
while playing starts the track from its beginning:
nothing is written while it plays.) The Library and Queue tabs edit
it, and so do the console's `q` commands (play an album, play it next, add
it, remove, clear, undo).
**The queue holds up to 5,000 tracks.** Play all, an artist's or a big
folder's Play, and Shuffle all on more than that take 5,000 of them: the
first 5,000 in order, or with shuffle on a random 5,000 (each Shuffle all
another), and the message says so. Play next and + Queue on a full queue
make room by pushing out tracks that already played (those before the
track that plays that were played, oldest first; never one skipped over,
left before a track you started from, or sorted in front by turning
shuffle off; the message says how many, and its Undo puts them back
where they were); they add as many as fit and say how many, and are
refused ("No played track can make way: the queue holds 5,000 tracks")
while no played track is before the one that plays (right after a Play
all, or once those have all gone). After a restart every track before
the one that plays counts as played. With Repeat All on, what is pushed
out no longer comes round again. Undo works whatever the size. A
longer queue saved by an older firmware comes back as its 5,000 around
the track it was on.
**Shuffle and repeat** are kept across a restart too. Shuffle on shuffles
what's up next (the track that plays plays on, and the Queue tab shows the
order that plays); off puts the queue's own order back. While it's on, an
album's or an artist's Play starts on a random track; Play next and +
Queue never shuffle what you add. **Shuffle all** (an empty queue's
button) turns shuffle on; its Undo puts the queue and shuffle back as
they were. **Repeat is off by default: the queue stops at
its end** (before 0.7.0 it always started again from the top). All starts
it again from the top, with no gap; One plays the track again at its end,
and next and previous still move. The sleep timer's End of track, End of
album and End of queue pause at the end of a track on Repeat One (it's the
last one that would play); while shuffled, End of album means the album
of the track that plays next in the shuffled order. Going back to a
firmware from before 0.7.0 while shuffled loses the queue once (it can't
read the shuffled file).

**Auto DJ** (from 0.11.0; [docs/AUTODJ.md](docs/AUTODJ.md)) keeps the music
going: when the last track in the queue starts, it adds one more that
sounds like what has been playing, so the music goes on without a gap. It
never starts music by itself, and never changes the output or the volume.

- **Switch it on** with Now Playing's **DJ**, or on its page. Now
  Playing's "..." menu shows its state on its Auto DJ row (On, Off,
  Waiting while Repeat One is on or the sleep timer is set to End of
  queue, Paused after three of its tracks in a row failed to play), and a
  tap there opens the page. It stays on after a restart, and waits there
  for Play. Switched on with nothing queued, it follows the next track you
  play.
- **Its page** (Now Playing's "..." menu > Auto DJ; until 0.16.0 it was
  Output > Auto DJ): the switch; **Anchor**, Follow the vibe (each pick
  close to the last few tracks that played; the default) or Stay on seed
  (every pick close to the first track, the seed); **Match strictness**,
  from "55% or closer" (the default, the most variety) to "75% or closer",
  a tap for the next step; **BPM continuity** (prefer tracks within 8 BPM,
  or at half or double the tempo) and **Harmonic mixing** (prefer keys that
  mix well), both off by default; and a status line: how many of the
  library's tracks have neighbours, or why Auto DJ has no index or waits.
- **What steers it:** every track that plays, yours as well as its own,
  except one you skip in its first 30 s. Each Play (a new queue) starts it
  afresh from the track it plays. Where it can, it avoids the last 50
  tracks and the last 3 artists.
- **An empty queue** offers **Auto DJ** in place of Shuffle all (on Now
  Playing and in the Queue, on a card with an AutoDJ index): a tap plays a
  random track that has neighbours and switches Auto DJ on. **Auto DJ from
  here**, the first row of a long press on a track in the Library, plays
  that track as a new queue with Auto DJ on. Both messages have Undo,
  which also switches Auto DJ off again if that tap had switched it on.
- **The DJ mark:** in the Queue, the tracks Auto DJ added have a small DJ
  mark on the right (its last 64; not kept across a restart). Its
  additions don't flash the Queue tab's badge.
- **The end of the queue:** if the queue had already stopped at its end
  (Auto DJ switched on after it, or the sleep timer's End of queue stopped
  it there), Auto DJ gets the next track ready, paused at 0:00, and says
  "the next track is ready, press play": nothing plays until you do (the
  headphones' play button doesn't start it). Repeat All doesn't come round
  to the first track while Auto DJ adds; Repeat One holds it.
- **What a card needs: an AutoDJ index** (`/.mstream/autodj-<gen>.bin`),
  which the transfer software writes from mStream's audio analysis
  ([docs/AUTODJ-INDEX.md](docs/AUTODJ-INDEX.md)). It writes one only for a
  player that says it reads it: from 0.11.0 the player says so on the card
  (`/.player/device.txt`), so after the update, start the player once with
  the card in before the next transfer. Without an index (a card filled by
  hand), Auto DJ adds random tracks from the library and says so once,
  and its settings are dimmed. With one, tracks it doesn't cover (files
  you copied yourself, tracks mStream hasn't analysed) play as usual, but
  Auto DJ doesn't pick them and they don't steer it.

**Touch calibration.** Core2 touch panels differ: one measured reads
touches on the right half of the screen too far right (about 20 px at x
190, 35-45 px from x 240, and it stops at 319), the same with any finger;
another may read true. Out of the box nothing is corrected. Every button
in the calibration is a full-width bar, which works however far off the
taps land sideways, and the red **A** dot under the screen is the way out
of every step ("A: Cancel" over it says what it does there; tapping that
label on the screen does the same).

- **The touch check.** The first start with nothing calibrated shows three
  dots, one at a time, before the tips: tap the centre of each. Each tap
  leaves a mark where the Core2 read it. If they land off ("Taps land
  about 40 px to the right of your finger. Calibrate now?"), **Calibrate**
  goes on to the crosses and **Not now** leaves it (it's in Output > Touch
  calibration any time); else "Touch is accurate", and a tap goes on. Once
  skipped or answered, it doesn't come back; left alone, it closes after a
  minute and asks again at the next start.
- **Output > Touch calibration** opens a sheet: **Calibrate** (9 crosses,
  about 20 s), **Test taps** (tap anywhere and see where each tap lands),
  and, once calibrated, **Remove calibration** (asked first; taps are then
  read as the panel reports them).
- **Calibrate**: tap the centre of each cross with the finger you usually
  use (a buzz: missed, tap again; a tick and a green flash: taken). Then
  it compares: "Now: up to 42 px off, average 21" against "Calibrated: up
  to 12 px off, average 6", with **Save**, **Try again** and **Discard**.
  The calibrated figures are honest: each tap is measured with a
  calibration made from the other taps, so finger wobble can't flatter
  it (on a panel that is off, a tap it reads at its very edge, where every
  finger further out reads the same, is measured with the calibration
  itself). Save comes first only when the calibration is clearly better
  (3 px or more on average); when the touch is already accurate (or the
  new calibration is no better) it says there's no need to save, and
  Discard comes first. After Save, the Test taps page: tap anywhere, and
  the ring should land under your finger (a grey dot: where it would land
  without the calibration); A undoes the Save there.
- **The rescue.** If the taps are too far off to reach the Output tab,
  switch the Core2 off and on, and once the start-up screen's bottom line
  says "Touch trouble? Hold a finger on the screen." (under the logo, when
  the library is ready), hold a finger anywhere on the screen for 2 s: the
  calibration opens. Put the finger on after the screen lights, not while
  switching on.

On the console: `a` + Enter opens the crosses (`a5` for 5), `ac` the check
page, `ab` the first-start touch check (`ab0` has it ask again at the next
start), `ad` removes the calibration.

**Dancing crab** (proof of concept, [docs/MASCOT-POC.md](docs/MASCOT-POC.md)):
on the Dance tab (or send `d`), a pixel-art crab
dances to what's playing: it lands, squashes and snaps a claw on every beat.
The Core2 finds the beat itself (tempo and phase from the audio, no metadata
needed), over Bluetooth and on the speaker, and the crab idles (breathing,
blinking, glancing around, in dimmed colours) when there's no beat to follow.
A tap on the crab, or `m`, swaps it for the first proof of concept, a stick
figure, and back.

**USB visualizer** (a demo, [docs/USB-VISUALIZER.md](docs/USB-VISUALIZER.md)):
a computer playing music can make the crab dance to it over the USB cable.
The Core2 pauses its own player, shows the Dance tab and keeps it lit; a
touch beside the crab or any button hands it back. The mStream terminal
player will send the beats later; for now `tools/usb_viz.py` (Python 3 and
pyserial; close `pio monitor` first, it needs the port) does:

```
python tools/usb_viz.py --port COM3 --click 120              # a click track's beats, silent
python tools/usb_viz.py --port COM3 --file song.flac --play   # plays it here too (WAV; MP3/FLAC need ffmpeg)
python tools/usb_viz.py --selftest                            # no Core2 needed
```

It plays nothing on the computer unless `--play` is given, and nothing
plays on the Core2.

**The board's status over USB** ([docs/HOST-STATUS.md](docs/HOST-STATUS.md)):
the mStream terminal player's MP3 Player tab asks the running firmware,
without resetting it, for its version, its card (its size and free
space), its library's tracks, the battery, what plays and the paired
headphones (`@status`); counts the card's free space once when asked
(`@count`, never while music plays, and FatFs keeps the count after it);
and can light the screen with "This one" and the port's name for 5 s,
with a buzz (`@identify COM5`), to tell two boards apart. Since 0.9.0;
older firmware answers `@err 7 status`. Since 0.14.0 it also reads and
sets the board's clock (`@time`: the Core2's RTC, which dates the plays
the player will log; `@status` says `clock=ok` or `unset`), and can put
the question that formats the card on the board's screen (`@format`: only
the listener's two answers there, a tap and a 2 s hold, format it).

![The crab over two beats, phase 0/8 to 7/8 of each](docs/img/crab-phases.png)

The serial console (115200 baud) is there for scripted testing:

| Key | Action | Key + Enter | Action |
|---|---|---|---|
| `n` / `p` | next / previous (past 3 s: the track's start) | `i<n>` | play queue entry n (0-based) |
| space | play / pause | `b<n>` | benchmark decoding track n (and, at another rate than 44.1 kHz, decode + convert); `b</path>` a file by its path, one the library doesn't list (an `.opus` under `/bench/opus/`, say; [docs/OPUS.md](docs/OPUS.md)) |
| `o` | switch output | `c<name>` | the name a build with `BT_SINK_NAME` scans for while none are remembered (saved) |
| `+` / `-` | volume | `h<n>` | Bluetooth headroom -n dB, 0-12 (default 2, not saved) |
| `s` / `l` | stats / list the queue | `t<bpm>` | tempo prior for the dance (`t` clears) |
| `f` | forget the paired headphones and restart | `y<ms>` | dance latency offset (not saved) |
| `z` | silent test mode: speaker at volume 0, Bluetooth doesn't take over (until restart) | `k<n>` | freeze the dance pose, 0-15 (`k` unfreezes) |
| `d` / `v` | the Dance tab (again: back) / per-beat log | `ui` (`ui0`-`ui4`, `uib`) | the UI's navigation state: each tab's stack, scroll positions, frames, bus holds, the loop's stack; `ui<n>` taps tab n, `uib` goes back; a scripted finger for tests: `uit<x>,<y>` tap, `uih<x>,<y>` long press, `uis<x0>,<y0>,<x1>,<y1>,<ms>` swipe (a fling when fast), `uid...` drag (one that goes nowhere is a hold of that length), `uip<x>,<ms>` a press on the button strip (y >= 240 is the strip in all of them); `uiv` how a moving list's frames go (the panel's scan as timed, the list's reserved memory; `uiv0` / `uiv1` take them off the scan and back, to compare by eye; `uiv!` times the panel again), `uif<ms>` the frame clock's period; `uiB` times the list shown (a row, the band, a move), `uiBv` checks the sprites' fast text against M5GFX's pixel for pixel, `uiBf0` / `uiBf1` turns that text off and on; `uil<n>` the Library shows a made-up library of n tracks (look only, to see the lists at scale), `uil0` the card's again; `uiS` the listening stats' pages as the UI reads them (the state and its counting days, the held condition, the phase, the snapshot served, then the page shown: whether the Stats tile opens the hub, the hub's rows, a shelf's window, tray and rows, Last 7 days' look), a dark screen left dark; `uiSh`, `uiSw`, `uiS<shelf>[w]` open the hub, Last 7 days or a shelf over the hub, as their rows' taps do (shelf 0 Most played at window w: 0 the last 7 days, 1 the last 30, 2 All time, else the snapshot's; 1 New finds, 2 Old favourites, 3 Not played yet, 4 Recently played; with no clock `uiSw` shows Week shut on "Needs dates", which no tap reaches): they wake the screen and print the push's ms, and are refused while the hub can't be reached (the stats off, the library updating, `uil<n>`'s library); `uiSx1`-`uiSx9` a made-up stats view, to see the pages in each state (1 a full card, 2 nothing played, 3 no clock, 4 day 5 of counting, 5 folding, 6 no card, 7 waiting, 8 no room, 9 unread; RAM only, nothing ranked or read from the card): the pages ask nothing, and Play, the queue's adds, Auto DJ, Shuffle all and Try again are refused with a toast (the tray still works); `uiSx0` the card's own again, a bare `uiSx` the list; 1-9 are refused under `uil<n>`, and 1, 3 and 4 (their snapshot borrows the Dance tab's block) while the Dance tab is up ([docs/LISTENING-STATS.md](docs/LISTENING-STATS.md) 9.3); `uiQ` the Library's search (its state: the query, what it found, the keys live, the last work's time, its memory, the search keys and, on the phone's keys, what the query spells; no wake), `uiQk<keys>` its keys pressed as taps press them (a-z, `_` the space, `<` delete; on the phone's keys a letter presses its key, and 2-9 too; each key's work done at once and logged), `uiQr` its results, `uiQ-` the query cleared, `uiQb<query>` the time each prefix's last key takes (5 runs each; no prefix begun once it has held the loop 2 s, counted from the command, the prefix under way and the old query typed back on top; on the phone's keys a letter is its key's digit); each of `uiQk`, `uiQr`, `uiQ-` and `uiQb` first gives back a boost a moving list kept, so its work runs below the decoder; `uiQm<n>` the search keys (Output > Search keys, saved: 0 Letters, 1 Phone, 2 Smart, 3 QWERTY; an open search closes), `uiQm` says which; `uiY` this player's playlists as the UI holds them (the store, the list held, the tracks stashed, the playlist held, the name pad (a rename's too), the playlist picker (its tab, its item and its counts), edit mode (its playlist, how many ticked), whose Undo the toast offers (none, the queue's or a playlist change's), the store's last change, the page shown; nothing read from the card, no wake), `uiYv` the Playlists view (as its tile picks it: saved), `uiY<8 hex>` a playlist's page over the Playlists root (as the toast's View opens it), `uiYn` the name pad for a new playlist, `uiYq` the playlist picker for the whole queue (as More… > Save as a playlist… with none ticked), `uiYt` the playing track to a playlist (as Now Playing's Add to playlist…), `uiYp` the picker's item and its rows in its order (0 its New playlist row), `uiYp<8 hex>` that playlist picked (as its row's tap: the add, its toast), `uiYpn` its New playlist row (the name pad over it), `uiYx` its ✕, `uiYu` the toast's Undo when it is a playlist change's (as its tap), `uiYk<keys>` the name pad's keys as taps press them (a-z, `_` the space, `<` delete, `!` delete's hold: the field emptied), `uiYs` its Save (a new playlist's, or a rename's), `uiYc` its ‹; on a playlist's page, its edit mode as taps work it: `uiYe` the Edit pill (or edit mode's ✕), `uiYe<a>[-<b>]` rows a to b ticked or unticked (1-based, as numbered), `uiYea` All / None, `uiYer` Remove, `uiYeu` / `uiYed` ▲ / ▼, `uiYem` the More sheet, `uiYemr` its Rename… (the name pad: `uiYk`, `uiYs`, `uiYc`), `uiYemd` its Delete playlist… (the dialog), `uiYemd1` / `uiYemd0` the dialog's Delete / Cancel (a sheet, dialog or pad up over the page closed first, but for the dialog's buttons; `uiY` and 8 hex digits that begin with an `e` is still `uiY<8 hex>`, a page; `uiYe?` the forms); `uiM` the Albums list's mood filter ([docs/MOOD-FILTERS.md](docs/MOOD-FILTERS.md) 9.3: what is set, the albums it holds, the last pass's time, the editor), `uiMa<hex>` set it (bare hex, as `gm<hex>`: `uiMa127`; each pass logs its us), `uiMa0` clear it, `uiMe` open the editor (over Auto DJ's page, Auto DJ's, as its Smart filters row's tap; its taps then the scripted finger's; while the library updates both say so and do nothing); `uiJ` Auto DJ's page over Now Playing, as the "..." menu's Auto DJ row opens it; `uic` the coach cards, `uiL` the languages (`uiL<tag>` uses one, `uiL-` forgets it and the tips, `uiP` the first start's picker), `uiT` decode the covers again (timings), `uiV` the volume HUD, `uiF<c/s/p/r/l/n/f/t/g/u/w>` show a faked Bluetooth (connecting, searching, pairing, resting, lost), no-card, exFAT-card, NTFS-card, GPT-card, can't-read-the-card or waiting-for-the-headphones state for screenshots, `uiF0` the real one; `uk1` the scripted finger on a skewed panel (the measured one's x), `uk2` the same with up to 4 px of jitter, `uk0` off: the touch check and the calibration run end to end without a hand |
| `m` | next dancer: crab (default) / stick figure | | |
| `x` / `X` | screenshot of the dancer / whole screen (base64 RGB565) | `q...` | the queue: `q` status, `qa` play everything, `qb` the built-in tracks, `ql` list albums, `qp<n>` / `qn<n>` / `q+<n>` album n: play / play next / add, `qr<n>` remove entry n, `qc` clear up next, `qx` clear, `qu` undo, `qs<sec>` start the current entry that far in, as a resume point would (`qs0` none), `qS` shuffle on/off (`qS0` / `qS1`), `qR` repeat off / all / one in turn (`qR0`-`qR2`) |
| `L` | the partition table as flashed, the running app slot and the next, NVS use (the boot log has a `[flash]` line too) | `P...` | power measurement ([ARCHITECTURE.md](docs/ARCHITECTURE.md#power-measurement)): `P` a line (5 s of the power chip's readings: USB in, battery, the state), `Pl` one every 5 s, `Pw` to `/.player/power.csv`, `Pm<name>` a marker, `Pq1` the coulomb counter; A/B knobs (`P?`): backlight, screen off (and Touch when off, a finger's landing on it), CPU clock, Bluetooth TX power, 5 V boost, LED, IMU, speaker amp, loop delay, the dance tracker, the background reconnect; `Pz` plays an hour of silence |
| | | `R...` | the rate converter ([docs/RESAMPLER.md](docs/RESAMPLER.md)): `R` the current track's conversion (the exact ratio, source frames taken, ring frames made, clamped samples); `Rt` lists its test tracks (a 1 kHz tone and silence at other rates), `Rt<n>` or `Rt<tone:...@rate>` plays one on its own (the player is stopped first, keeping your place in the track: nothing follows it; only silence on Bluetooth, a tone only in silent mode `z`); `Rf</music/...>` plays a file on its own (silent mode only; `Rf48000</music/...>` converts it as if it were 48 kHz, a load test), `Rx` stops what `Rt` or `Rf` started; `Rb` its bench (the MAC16 kernel's self-test and route check, then 10 s of audio per rate with each kernel: cycles and share of a core at the clock running; 88.2/96 kHz too, though they don't play yet) |
| | | `G...` | gapless playback ([docs/GAPLESS.md](docs/GAPLESS.md)): `G` its status (what the player says comes next, the join waiting to be heard, joins, cuts and failed opens since boot, the decoding track's LAME trim); `G0` / `G1` off / on (off: tracks end as before 0.6.0, for an A/B; RAM only); `Gt0` / `Gt1` trimming by the LAME tag off / on from the next track; `Gx<n>` the ring's cut against a reader on the other core (a stress test: stops the player, keeping your place) |
| | | `O...` | Opus knobs for the device checks ([docs/OPUS.md](docs/OPUS.md); a file the library doesn't list plays by its path, `Rf</bench/opus/x.opus>` in silent mode, or benches by it, `b</bench/opus/x.opus>`): `O` status, `Ol` / `Oi` / `Oh` the decoder's state in the pinned PSRAM block / internal RAM / the PSRAM above 0x3FA00000 from the next open (an A/B of where it decodes fastest), `Ot1` / `Ot0` the rate converter's 7.6 KB table copy in a PSRAM block pinned next to it (the default: 7.6 KB of internal RAM stay free, for about 3 points of a core) / in internal RAM, from the next converted track |
| | | `B...` | Bluetooth tests that leave your pairing alone: `B` status; `Bs` auto-pair by signal for the next scan (a device at -55 dBm or closer, whatever its name; RAM only, off at boot, logged; it starts that scan, with none remembered: `Bn` first), `Bs0` off; `Bf` the next boot as a fresh unit (a flag that boot clears: as if nothing were remembered and there were no `BT_SINK_NAME`, the stored address and the bond not read or touched; restarts now); `Bn` the same for this session (RAM only; not while linked or pairing), `Bn0` back |
| | | `D...` | Auto DJ ([docs/AUTODJ.md](docs/AUTODJ.md)): `D` its status (the settings, the index or why there is none, the join, the session, the counters, the memory, the last pick's reads and time); `D0` / `D1` off / on; `Dm0` / `Dm1` Anchor: Follow the vibe / Stay on seed; `Df55`-`Df75` Match strictness, by 5; `Dt0` / `Dt1` BPM continuity off / on, `Dk0` / `Dk1` Harmonic mixing off / on (each saved, as the UI's); `Dq<hex>` the mood filter, its q as `gm<hex>` takes it, every pick then inside it (saved; [docs/MOOD-FILTERS.md](docs/MOOD-FILTERS.md) 6), `Dq0` none, a value that isn't a filter (`Dq800`) refused; `Ds<hex>` the next session's seed (1-8 hex digits, for a reproducible run), `Dr` a new session now; `Dp` a pick appended now, whatever the trigger says (cued at a finished queue), with its decision; `Dn<k>` k dry-run picks (1-2,000) on a copy of the session, the live one untouched, `Db<n>` n slot reads of random rows (1-5,000), a bench, both one a loop pass, `Dx` stops either with its summary so far; `Dj` the join again (only while Auto DJ is on), `Dc` the index file closed and opened again (a new session; after a read of the card's root that failed, the root read again, the session kept unless it names otherwise than an earlier read did); `Dh` / `Dh<id>` Auto DJ from here on the current track or on library track id, `De` the empty states' Auto DJ button (both play, as `qp` does); `D?` the list. None touches the output or the volume |
| | | `H...` | the listening stats ([docs/LISTENING-STATS.md](docs/LISTENING-STATS.md) 9.3; counted into `/.player/stats.bin` and shown in the Library (the Stats tile's hub, the shelves, Last 7 days); RAM holds only the plays since the last save, and every save merges them into the card's file): `H` the state (on, off, folding the boot's scan, its save tried again with its overflow held, behind its log, and why; how `stats.bin` was read; HEAD's totals by source; counting since and the counting days; RAM: the glue's object (internal RAM), the records (of 40; their save due from 24), MARK's rows and room (a card past 8 rows: MARK's block in PSRAM), the boot's overflow chunks (now and at the peak) and the scan's ranges' block; the last save; then, at the next pass the play log's write gate lets through and not behind the library update's fence, as `Hd` and `Ht`, `stats.bin`'s header and each section's rows on the card now); `Hd` the last 7 UTC days (plays, skips, time listened, by source: `stats.bin`'s DAYS and HOUR merged with the records; needs the board's clock; read at the next pass the write gate lets through); `Hm` MARK's rows beside the root's ACKS and the highest seq the boot's scan met for each player and epoch, with HEAD's twice and gap; `Ht<16 hex>` a track's row by its path hash (the base and `stats.bin`'s rows since it, read on the card at the next pass the write gate lets through, and the records); `Hs` save now (never a compaction), at the next pass the write gate lets through once the plays waiting for their slots are written (so it holds them): refused during the boot's scan or while its save is tried again, behind the library update's fence, with the stats off or the card away, after a log file not read whole (or the card gone away during the boot's scan), once the card's `stats.bin` isn't the one this session read or wrote, and when the session is behind its log (the records full after a save that didn't land, the boot's overflow not saved, a held `stats.tmp` lost, a section of `stats.bin` damaged). The lists (S2: nothing is held between asks, one ask at a time, its PSRAM given back at its end; each waits for the boot's scan, a library update and Auto DJ's join to be done, then runs at the next pass the write gate lets through, the card worker reading the card): `Hr` rank now (the card worker's time, the rows read, the lists' sizes); `Hl<shelf>[window]` a list with its track ids and titles: shelf 0 Most played (window 0 the last 7 days, 1 the last 30, 2 All time, the default), 1 New finds, 2 Old favourites, 3 Not played yet (the albums with no track played), 4 Recently played; `Hw` rank and walk the library now (passes, ms, the played hashes matched to a track and not, the albums played, the lists' ids); `Hp` the playing track's row as `Ht` gives it, read on the card worker (a binary search of the base). The stats pages' asks (9.7: the pages make them, these are their console twins; one ask at a time with the lists'): each waits as the lists' do, then for the card worker's walk or compaction, the tag scan while it holds its memory (its work memory or its View, a Rescan's too: a fresh card's or a Rescan's whole rest holds them (minutes); not while the battery floor pauses the scan (below 10% off USB, until USB or above 15%): a floor met mid-rest keeps that memory with no step to give it back, so a visit goes ahead and its take still checks there's room for a decoder; a scan the floor held before its first step, or one a library update's fence emptied, holds nothing; memory no step will give back, a chunk the card refused after a failed compaction, doesn't hold them; the wait stops a take only, and a scan that starts during a visit's hold carves beside it), and the rank's own waits (a lit list moving, input in the last 0.5 s, the ring low, an underrun, a long decode pass, a track change, a seek, Bluetooth; no memory taken while one holds, each wait and the pages' phase said), and runs at the next pass the write gate lets through: `Hv` a visit's ask as a stats page makes it (Full when Not played yet may open, else Lists; Full refused, Lists): its snapshot lent first (the Dance tab's 4,096 B tracker block, kept from the boot and idle off that tab, so nothing is carved: 3,860 B of it on a card of 1,706 albums; its address and PSRAM's free beside it; refused while the Dance tab is up, and past 18,432 albums: No room), then the grade's block taken, ranked on the card worker and walked on the loop; its lines give the grade and the block, the hold (the screen lit or dark at the take, the rank and the walk), the rank's priority, the queued, rank and walk ms with the passes and the longest, the loop's pieces in µs, then the snapshot as a page reads it (each list's rows and total, the 7 days, DAYS' span, Not played yet's count), released after it (a console ask holds nothing) unless one was held before (a page's or `Hu`'s: rewritten and kept); `Hv1` the same with Lists forced; `Hn` Not played yet's lean ask (the u40 played set; without the folders' states if refused): its count written into a held snapshot that has landed, else counted from its walk (it needs no snapshot, so it runs with the Dance tab up too; `Hv`, `Hv1` and `Hu` are refused then); `Hn1` without the folders' states, forced; `Hu` a held visit (`Hv`'s ask, its snapshot kept as a page keeps it: released when the Dance tab comes up, not asked again then, and at the library update's fence, then asked again after the Live and Auto DJ's rejoin); `Hu0` releases `Hu`'s snapshot (a page's is kept); `Hk` the held snapshot as a page reads it (its header, each list's rows, with titles once it has landed over this library, and Not played yet's first 20 albums), printed over later passes as the serial port's buffer has room, and cut short (it says so) when that snapshot is released or written over after its header; with no clock `Hk` and `Hl4` mark this session's rows; `Hc0`, `Hc1` the lit cap off, on for this session (RAM; on: the stats pages' asks and `Hv`, `Hn`, `Hu` rank at priority 1 and walk at the dark's pace, lit or not, and a visit's block is given back once its holds reach 3 s in all: Capped), `Hc` which (its default `kLitCap`, on). Under a made-up view (`uiSx1`-`uiSx9`, the `ui` row): its snapshot (views 1, 3 and 4) says so in `Hk` ("MADE UP"), in `Hv`'s and `Hu`'s lines, its release's and `Hu0`'s (which keeps it); `Hv` and `Hu` rewrite it whole at their write, a real snapshot the pages read once the view ends (still the view's if the ask ends first), and `Hn` writes nothing into it (its count from the walk); a view put on the stats pages (at once, or at their next rise) ends a console visit or lean ask under way (`Hv`, `Hn`, `Hu`), its result dropped (S2's `Hr`, `Hl`, `Hw` and `Hp` go on) |
| | | `Q...` | the equalizer ([docs/EQ.md](docs/EQ.md)): `Q` its status (the preset, the curve that plays, the precut, whether it filters, the samples held at full scale, your own curve); `Qoff`, `Qbass`, `Qtreble`, `Qvocal`, `Qloudness`, `Qlessbass`, `Qcustom` a preset; `Q6,3,0,0,0` (or `Q-2 0 3 3 0`) your own curve in dB from 60 Hz up (-12 to +12); `Qb` the filters' bench (steady, ramping and flat, in cycles a frame and share of a core at the clock running); `Q?` the list. A change is the Output page's: applied at once, saved |
| | | `Y...` | this player's playlists ([docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), "Playlists"; `/.player/playlists/<8 hex>.txt`): `Y` the list read now from the card (each playlist's id, name, tracks, seconds, untimed tracks and seq; the playlist picker's order, its first 10; how many files, listed, not a playlist's, unread, past the cap of 200, the tmps a cut write left and the twins a cut rename or a purge left, which a disk check frees; the deleted playlists' files, `<8 hex>.del`, it purged: every one but the one the last change's Undo keeps, up to 4 a listing), behind the library update's fence too, then what the player holds (the list, a playlist, the picker's item: its tracks, its whole count, its line; the last remove's Undo rows) and the last change (an add, a new playlist, a rename, a remove or a delete: `Yu` undoes it) or "no change to undo"; `Y<8 hex>` one file: its header (a line past 257 B read as the list and a page read it: its first 257 B, the name cut), its first 10 lines, whole or not, its size; `Yn<name>` a new playlist of the whole queue's tracks (refused while a playlist picker is open: it holds the one stash), `Ye<name>` a new empty one (both refused behind the fence; each prints its `[playlist] made ...` line); `Ya<8 hex>` the whole queue (its first 5,000) added to that playlist as a pick adds it (the tracks already in it left out, the 5,000 cap, its `[playlist] added to ...` or `not added to ...` line; refused as `Yn` is, and with the queue empty; exactly 8 hex digits after the `a`: `Y` and 8 hex digits that begin with an `a` is still a file's dump), its Undo kept; `Yx<8 hex> <rows>` those rows removed (1-based, as its page numbers them: `3`, `3-7`, `1,4,9`), `Ym<8 hex> <rows> u|d` those rows moved one place up or down, `Yr<8 hex> <name>` renamed (another playlist's name refused, as the pad's), `Yd<8 hex>` deleted (put aside as `<8 hex>.del`, `Yu` puts it back; exactly 8 hex digits after the `d`: `Y` and 8 hex digits that begin with a `d` is still a file's dump), each written as the page's edits are (refused behind the fence; a playlist no page holds read for the call), with its `[playlist] removed ...`, `moved ...`, `renamed ...` or `deleted ...` line, then a page of that playlist on screen reads it again (edit mode's ticks kept only while the same rows stand in the same order); `Yu` the last change's Undo, any kind, as the toast's (its `[playlist] undone: ...` line; refused behind the fence, with the card held or with no memory, its record kept for a later `Yu`; "changed since" once the file is not as the change left it or the card was mounted again since, but for a delete, whose rename back is safe; a remove's record goes at the library update's fence; a delete's is kept when the card failed its rename back, and `Yu` tries again); `Yg` the library update's memory check's give-back of the playlists' blocks, as when the new track table is short (a plain `gb` never reaches it), then the UI's part of that pass; `Y?` the forms. `Y`, `Y<8 hex>`, `Yn`, `Ye`, `Yx`, `Ym`, `Yr` and `Yd` are refused while the card is held (another card in the slot, the guard's restart), `Ya` and `Yu` too, each in its own line; `Yg` and `Y?` run |
| | | `a...` | touch and haptics: `a` touch calibration (9 crosses; `a5`-`a9` for fewer), `ac` test taps, `ab` the first-start touch check (`ab0`: ask it again at the next start), `as` status, `ad` remove the calibration (no correction), `ah0` / `ah1` haptics off / on, `ar0` / `ar1` the ticks of the scroll lab's A-Z rail (`w`) off / on, `aq` close (saved on the device) |
| | | `@...` | not a command: a computer's line (the USB visualizer, [docs/USB-VISUALIZER.md](docs/USB-VISUALIZER.md); the board's status for the terminal player's MP3 Player tab, `@status`, `@count`, `@identify <port>`, `@time [<unix-ms>]` and `@format`, [docs/HOST-STATUS.md](docs/HOST-STATUS.md)). Every byte from the `@` to the end of the line is the line's, never a key; an `@` abandons a half-typed command (logged), except inside an `R` argument that has text (`Rttone:1000@48000`). Typed by hand such a line gets an `@err` reply and does nothing else (but `@status` answers, `@count` counts, `@identify COM5` shows the banner, `@time` says the board's time or sets it and `@format` puts up the format's question, as a computer's would). `tools/usb_viz.py` sends the visualizer's (`--dry-run` prints them instead). If the Core2 starts reading in the middle of one (it booted while the computer sent, or input was lost), the rest of that line is dropped, not run as keys (`[console] dropped ...`); a command sent with its Enter in that moment goes too: send it again |

The UI spike's tools ([docs/UI-SPIKE.md](docs/UI-SPIKE.md)) measure the
browsing UI's risks before its screens are built. Each is a letter, an
optional argument and Enter:

| Command | Tool |
|---|---|
| `u` (`u0`-`u3`, `us`, `uh<ms>`, `ut<ms>`) | input lab: button and glass-touch logging, tab target practice, button practice, haptic ticks, percentile summary |
| `w` (`w0`-`w3`, `wv` `wf` `wh` `wc` `wd` `wk` `wg` `wm` `wp` `ws`) | scroll lab: a flick-scrolled library list, interactive or a 60 s stress while audio plays (hardware scroll and 30 fps by default) |
| `g` (`g0`, `g<n>`) | library index: report (and where its names came from: tags or paths; its mood words' bytes, the tracks built with one), `g0` walk the card and update the library (the queue follows by path; on a card the walk and the update run in the background), or a synthetic library of n tracks for the labs (the player keeps the real one) |
| `gs` (`gs0`), `gt</music/...>`, `gr` (`gr!`, `gw`, `gb`, `gb!`, `gv`) | the tags ([docs/METADATA.md](docs/METADATA.md) 3.3.6): `gs` the scan's status (the card worker: what it waited for, each job's steps, its stack; the device's records in `/.player/tags.bin` by status, its journals, the transfer's root and tags file, an unfinished transfer; the sector cache), the two tags files checked a piece a loop pass (the player stays live; their lines follow, about 32 s later with the screen lit and 60 s dark on a 19,412-track card, 52-75 s while tracks play; after a compaction under way, which `gs` waits for and says so), `gs0` starts its waits, steps, stack and RAM figures again; `gt` one file: its tags read now, its records in both files (the transfer's with its mood tail as the bytes stand, valid or not, and what a reader takes), which one a build takes, and the names and the mood word the library has for it; `gr` Rescan tags (`gr!` the transfer's files too, a diagnostic), `gw` walk the card now, `gb` build the library now (`gb!` defer it to the next boot, as a short memory would), `gv` check the transfer's files' fingerprints; `g?` lists them |
| `gc` (`gc0`, `gc1`, `gc2`), `gl` (`glw`) | the card ([docs/METADATA.md](docs/METADATA.md) 6.3.1): `gc` the PSRAM sector cache's counts (hits, misses, the card's reads and their time), `gc0` off and `gc1` on (until restart, for A/B measurements), `gc2` on with every hit checked against the card (each prints the counts so far, then starts them again); `gl` the card's bench (its time per sector, the opens of a file under `/music`'s 1st, 353rd and 703rd entries with and without the cache), `glw` also the walks of `/music` (minutes on a big card; stop the music first) |
| `gw?` (`gw=<99 digits>`, `gw#<480 hex>`, `gw-`) | the waveform index ([docs/WAVEFORM-INDEX.md](docs/WAVEFORM-INDEX.md)): `gw?` its state: the file, the track wanted, the record, the reads (hits, misses, damaged, the probes a read, the job's time); `gw=` a test shape with no card, a digit 0-9 for each of Now Playing's 99 columns, on whatever plays until `gw-`; `gw#` the same from 240 bars in hex, through the reduction. `gw` alone is the walk, above |
| `gm` (`gm<hex>`) | the mood words, a track's from the transfer's mood scores ([docs/MOOD-FILTERS.md](docs/MOOD-FILTERS.md) 5.4, 9.3): `gm` how many of the library's tracks have one, and the block's bytes (or "no mood data"); `gm<hex>` the tracks and the albums the filter `<hex>` lets through (bare hex, 1-4 digits: `gm127` Sad, Relaxed, Vocals, Danceable at Standard), each pass's time in us and the first 8 of each, to set beside `tools/synthtransfer.py --check --mood-filter`; a value that isn't a filter (`gm800`) is refused, and while the library updates it says so and counts nothing |
| `gx` (`gx<n>`), `gxs` (`gxs<n>`) | the card's write bench ([docs/SWAP-MODE.md](docs/SWAP-MODE.md) section 7): `gx` writes a file of 8 MB (`gx<n>`: n MB, 1-64) in `/.player` once per setting (4 to 64 KB pieces, `f_expand`, syncs, ACMD23, raw CMD25s) and prints each run's MB/s, its pieces' p50/p99/max and the driver's split of the time, some runs read back and checked; `gxs` the clock soak, 64 MB (`gxs<n>`: 1-256) written raw and read back at the mount's 20 MHz, then at 26.67 MHz; `gxc` the data blocks' CRC16s timed (the stock one, the ROM's, which is the driver's, and two bytes a step from tables in RAM and in flash), `gxc0` the driver on the stock one until a restart and `gxc1` back on the ROM's (the A/B). Music paused; the loop waits throughout; the file is deleted after each run |
| `e` (`e1`-`e5`) | font probe: list rows in FreeSans (folded) and the UI's VLW font, timed (efont only in a build with `-DUI_SPIKE_EFONT=1`) |
| `j` (`j<n>`, `jw<n>`, `ja`) | thumbnail probe: cover.jpg to 40x40 / 80x80, decoder RAM, PSRAM and .565 caches |

## Layout

```
platformio.ini        Build envs: core2 (QIO) | core2-dio (the DIO fallback) | native
                      (+ core2-psramfix, an A/B); local*.ini holds per-developer overrides
partitions.csv        Two 6 MB OTA app slots, NVS above anything a single-file
                      install writes, 3.8 MB LittleFS (test audio), coredump;
                      never changes after release (docs/ARCHITECTURE.md#flash-layout)
lib/core/             Portable logic, framework-agnostic (also compiled for native)
  PlaybackController  Transport over the queue; repeat Off / All / One;
                      skips tracks that fail
  QueueModel          The play queue: track ids in PSRAM (at most 5,000),
                      current position, stable keys, one level of undo,
                      shuffle (each entry's rank in the queue's own order)
  Shuffle             The shuffle's Fisher-Yates loop and the random pick
                      of 5,000 past the queue's cap (QueueModel's)
  QueueText           The queue saved as paths (survives a library rebuild;
                      version 2: a shuffled queue, with its ranks)
  TrackCatalog        Track ids to paths and names: the index's tracks and
                      the built-in ones
  QueueSaver          When the queue, its position and the resume point
                      (the second a paused track picks up at, and its
                      anchor) are saved: the file never while a list moves
                      or a finger is on the glass
  TrackProgress, TrackSeek
                      A track's length (headers, read rate, a truncated
                      file's share); starting part of the way in: an MP3's
                      start plan (CBR arithmetic, LAME's TOC inverted, a
                      chain of frames; a preroll before the landing frame),
                      an anchor's check, a FLAC's STREAMINFO (docs/SEEK.md)
  SeekIndex           The run index: every 4th MP3 frame decoded, for a
                      pause's resume anchor and exact seeks back into a run
  ResumeAnchor        The bytes that start a track on the sample it paused at
  OggPage, OggOpus    An Ogg Opus file as a track (docs/OPUS.md): the pages
                      and their CRC, the headers, the packets split into
                      frames, the trims that make it sample-exact, a
                      chained file's first link and its length, the gap
                      after a damaged page, the plan for a start part of
                      the way in (a bisection by granule, a preroll) and
                      its resume anchor
  FrameCursor         Which frame the sample a decoder offers comes from
  ByteStream          Byte sinks and sources for what is saved and loaded
  HeadsetKeys         What the headphones' transport keys do (never start music)
  PcmRing             PCM ring between the decode task and the active output
  RateConverter, ResamplerTables
                      Any supported rate to 44.1 kHz: Q15 polyphase and
                      halfband FIRs, exact counts (docs/RESAMPLER.md)
  RingFeed            The decode side of the ring: the converter, the stage,
                      the ring-full rule (RingOutput wraps it)
  TableCopy           The converter's tables copied out of flash while a
                      track at another rate plays (into a PSRAM block pinned
                      beside the decoder's state; internal RAM with the
                      console's Ot0; freed at a 44.1 kHz one)
  DecoderArena        One block for libmad's state, lent to one MP3 decoder
                      at a time (pinned in the PSRAM's fast lower 2 MB)
  DecoderParts        One decoder's state and who frees each part: given
                      back once, when the decoder stops
  TransportSync       Generation-tagged decode progress (no stale "track ended")
  ToneGen, ClickGen   Built-in test tones; click tracks with a known beat
  ToneTrack           What a built-in track's path asks for ("tone:1000@48000")
  AudioTap, TapReader What an output played, placed in its track; audible-time clock
  BeatTracker         Tempo, phase and confidence from the audio (onsets, ACF, PLL)
  DancePose           The stick figure's joints as functions of the beat phase
  CrabPose, CrabArt   The crab's layer frames and offsets per beat phase; its
                      pixel art (generated from tools/art/crab.json)
  DanceSkin           Which dancer is on screen (crab, stick)
  DanceRate           The Dance tab's frame rate: 10 fps idle, 24-30 dancing
  LibraryIndex        The library in a few PSRAM blocks: string arena, records,
                      sorted views, A-Z buckets, folder tree; saved and loaded
                      as one file (LibrarySynth: made-up libraries of any size)
  TextFold            UTF-8 to ASCII for the GFX fonts; the library's sort order
                      (and its sort names: "The Lantern Choir" under L)
  TrackName           A track's disc, number and title from its file name,
                      read with the other names in its folder
  JumpIndex           The A-Z jump grid: each letter's first row, and a big
                      letter's two-letter starts
  LibrarySearch       The Library's search: what a query finds (the starts of
                      its words, folded as the sort folds), the keys left
                      live, the results' order; one PSRAM block, its work
                      a slice at a time
  SearchLayout        The search's keys and their hits (the letter grid,
                      the phone's keys, the smart keys, QWERTY's slide and
                      bubble), its header, and the Library root's header
                      that leads there
  SearchBoards        The search keys' boards (Output > Search keys): their
                      numbers, words and names
  ViewTiles           The Library's view tiles (the root header's view
                      pill opens them): their places, which view a tile
                      is, the hits on the calibrated and the uncorrected
                      panel
  PlaylistText, PlaylistFiles, PlaylistName
                      This player's playlists (/.player/playlists/<8
                      hex>.txt): a file's text (its header line, a path a
                      line; a page's read never past its header's count,
                      each line's place kept for an edit; a whole file's
                      check; a row's "24 tracks · 92 min"), the folder
                      (its listing A-Z and in the playlist picker's
                      order, a cut write's tmp settled, its twins
                      counted, the deleted playlists' <id>.del files
                      purged, the view tile's count, a new playlist
                      written aside and renamed, its random id; an add,
                      deduped by path and rewritten through its tmp, and
                      its Undo; a delete, the file put aside as <id>.del,
                      and its Undo), names (the name pad's typing, "in
                      use", the default name's number, the field's tail)
  PlaylistEdit, PlaylistRewrite, PlaylistUndo, PlaylistIo
                      A playlist page's edits: edit mode's rules (which
                      moves change something, the order a move or a
                      Remove gives, the ticks following their rows), the
                      rewrite (the file's own bytes copied by offset into
                      its tmp, the lines the library doesn't list kept;
                      a Remove's Undo), the one Undo record (an add, a
                      new playlist, a rename, a Remove, a delete) and the
                      write parts they share with PlaylistFiles
                      (PlaylistIo.h)
  TextLines           Lines through the caller's buffers: queue.txt's and
                      a playlist's (the bytes used up: an add's copy,
                      each line's place for an edit)
  ThumbCache, ThumbScaler, JpegInfo
                      Album covers as thumbnails: the PSRAM LRU and what's
                      asked (only what a list at rest still shows), the
                      card's .565 files; the box-filter scaler;
                      a JPEG's size and whether it is progressive
  TouchCalibration    The touch correction: a monotonic piecewise-linear table
                      per axis, its fit to taps, and its bytes for NVS
  TouchCheck          The first-start touch check's verdict and when it
                      shows; the calibration's crosses, misses and result
  TouchRecognizer, StripButtons, ButtonGesture, ButtonPolicy, InputEvent
                      The glass's tap/hold/drag/fling events; the touch
                      buttons (only a touch that went down on one, and
                      stays), their click/hold/repeat, and what they do
  TitleLayout         Now Playing's title in its strip: two big lines, else
                      up to three Bold ones (too long for two, or with a
                      glyph from the glyph store: CJK, or a symbol like ☆)
  SeekBar             Now Playing's seek bar: x to whole seconds and back,
                      the ends and the reach, one touch's tap or scrub, the
                      stay detent and sliding off (docs/SEEK-BAR.md)
  WaveShape, WaveBar, WaveState
                      A track's waveform on it: a slot's bars brought down
                      to the 99 columns, the rows and inks they are drawn
                      in and which pass draws what, what is wanted of the
                      card and what came back (docs/WAVEFORM-INDEX.md 11)
  PowerWindow         The power chip's (AXP192) ADC registers decoded, and
                      their mean/min/max over a window (console P)
  OutputModel         The Output tab's Bluetooth card (its state for every
                      link state, a connection that failed), what the
                      listener asked for (BtSession), Forget's second
                      tap, the pairing scan's list
  PairFinds           The Pair screen's search in the serial log: each audio
                      device once per search, the rest counted, the summary
                      at its end; the ring from the Bluetooth task
  UiText              The UI's fixed texts next to their room (the host
                      tests measure them with the firmware's fonts)
  BootLayout, LogoArt, RleImage
                      The boot screen: where the logo, the version and the
                      rescue line go, and their colours; the mStream logo
                      as run-length coded parts and coverage (generated
                      from tools/art/mstream-logo.svg), read a row at a
                      time and blended into any background
  GlyphStore, CjkGlyphs16
                      The CJK and Hangul glyphs behind the DejaVu fonts: a
                      glyph store's reader (a code point's glyph, metrics
                      and 4-bit coverage, the Bold roles' synthetic bold)
                      and the built-in 16 px store (generated from Noto
                      Sans CJK; SIL OFL 1.1)
  DeviceInfo          Output > About > Device info's rows (and the boot
                      log's [diag] lines): each fact's label and text
  QueueView           The Queue's summary from learned track lengths, the
                      mark on what a Library add put in, the failed-track
                      ring
  TouchGesture, KineticScroll, ScrollGovernor
                      Tap/hold/drag/flick; inertial list scrolling (flings
                      capped at 2,000 px/s); how hard a list may use the SPI
                      bus, from the audio buffer's fill
  VScrollMap          The LCD's hardware vertical scroll: which lines to draw
  RowSlots            A list's six row sprites: which a row takes, which rows
                      keep theirs, which is rendered ahead of a move, and
                      which a list caught by a finger gets back
  ListFrames          What a list does with a loop pass (a frame, a band's
                      row, a page of the A-Z rail's arrows, nothing), when a
                      move's bus hold begins on the panel's scan, what the
                      time between two frames is for, and when the loop keeps
                      above the audio decoder from one hold to the next (a
                      list that moves by itself, a finger on its rows, a
                      track playing)
  ListTouch           What a finger does to a list: a press on what is under
                      it, a list caught while it moves, a drag, a tap and a
                      hold, the A-Z rail's buttons, the empty state's
  ListRail            The A-Z rail's three buttons (page up, the letters,
                      page down): where each is, what it does where the list
                      stands, where a page goes, a held arrow's pace
  ListBand, ListStage A list's band drawn in place a row a pass (a recount's
                      jump); what a recount of the rows still owes the
                      glass, and the order it is paid in
  RefillPacer         The decoder's gentle refill after a track start (on)
  BtControl           Bluetooth decisions: media stream (StreamControl), volume
                      (AbsVolumePolicy, GainRamp), reconnect (ReconnectPlanner)
  SinkSearch          When the Core2 may scan for headphones by itself (never
                      in a release build) and which find it may take (by the
                      build's name only; never by signal but for console Bs)
  CardFormat          What a card that didn't mount is (exFAT, NTFS, GPT),
                      from its first sectors
  CardMkfs            The card a player formats: its FAT32 layout (f_mkfs's
                      arithmetic), the MBR, the writer that holds the boot
                      sector to the last, the read-back, the request kept
                      across the restart
  HoldButton, FormatAsk
                      The format's second step, a 2 s hold (a press the loop
                      sees on the button all the while, by hand; its fill; a
                      lift, a slide or a stalled loop that empties it); the
                      question's clock (each step's minute, the second's
                      settle), its answers and a loop pass's order
  HostStatus, FreeCount
                      A computer's questions (docs/HOST-STATUS.md): the
                      @status line, the FSINFO rule, @identify's label; the
                      card's free clusters counted a piece of the FAT at a
                      time, exact with FatFs writing between the pieces
  WallClock, RtcSync  The board's clock: the RTC's boot reading (its
                      voltage-low flag, the range 2026-2099, whether this
                      player set the time it keeps), a computer's
                      @time, the UTC calendar both ways; the RTC's next
                      tick caught (the boot's ms), a @time's write on its
                      second and the phase it measures
  CardContract, CardContainer, CardTags, CardManifest, CardAutoDj, CardWaves
                      The card contract with the transfer software
                      (docs/METADATA.md part 2): its files' readers and
                      writers, CRC-32, the path hash, the fingerprint;
                      CardAutoDj the AutoDJ index (docs/AUTODJ-INDEX.md),
                      CardWaves the waveform index (docs/WAVEFORM-INDEX.md)
  AutoDjEngine, AutoDjTiers, AutoDjRng
                      Auto DJ's pick (docs/AUTODJ.md): a session's anchors,
                      seed and cooldowns, the gate over the AutoDJ index's
                      slots, the BPM and Camelot preferences, a PCG32
  AutoDjJoin          The AutoDJ index's rows to the library's track ids
                      and its filters, in slices
  AutoDjTrigger, AutoDjDriver, AutoDjCommand
                      When Auto DJ adds a track; its loop step (sessions,
                      steering, the picks, the DJ marks); the console's D
  AutoDjView          What the UI shows and says of Auto DJ
  AutoDjOpen          What a failed open of its index comes to: the card's
                      fault tried again
  PlayLog             The play log (/.player/plays.jnl, docs/METADATA.md
                      2.20): its slot, the device's files (the boot rules,
                      the rotation, the trim by the root's ACKS), a play
                      from its start to its end, the plays waiting (a slot
                      the card fails tried again, the same one; the orderly
                      end's flush), when the loop may write; the listening
                      stats' hooks (Folds)
  StatsFold, StatsFile, StatsGlue
                      The listening stats (/.player/stats.bin,
                      docs/LISTENING-STATS.md): the fold of the play log's
                      slots into the records in RAM (40, and the boot's
                      overflow); the card's files (the read and its
                      verdicts, the save that merges the records with
                      stats.bin as it streams, the base and its
                      compaction); the session's rules (the play log's
                      Folds, the saves and their refusals, the waits)
  StatsRank, StatsMap The listening stats' lists (docs/LISTENING-STATS.md
                      4.3, 6): the shelves ranked over the base, stats.bin
                      and the records (each its cap and 16), the played set;
                      the library walked for the album bits (Not played yet)
                      and the lists' track ids
  StatsVisit          The stats pages' snapshot (the lists, the 7 days, Not
                      played yet: one block of at most 4,096 B), the asks'
                      grades and their layouts, the pages' phase
  StatsView, StatsText
                      What the stats pages show and say
                      (docs/LISTENING-STATS.md 7): each page's look by
                      state and phase, the counting days a page holds, the
                      made-up views; every line's words and fit in the ten
                      languages
  IdView              A run of track ids read where they are (u16 or u32
                      at a stride): the queue's adds take one, so a stats
                      shelf acts on its snapshot's ids in place
  PathHashWalk        Every library track's path hash, a folder's path
                      hashed once: Auto DJ's join and the stats' map
  SheetLayout         Where a sheet sits (3 rows, or 4 from y 40)
  DialogLayout        Where a dialog and its buttons sit, and their hit areas
  DialogTouch         Which touch answers a dialog (a press, a tap, the hold
                      mode's hold button and its hint), and which control
                      that draws again alone, the Dialog's own
  OrderlyEnd          The last things before a restart or a power-off, in
                      their order: the settings queued, the play log, the end
  LibraryIndex, LibraryBuilder, LibraryBoot
                      The library index (library.idx v7), its build from
                      the tag records, the boot's decision
  MoodFilter          mStream's mood filter over the card's data
                      (docs/MOOD-FILTERS.md 4.1, 5.3, 5.4): a T record's
                      mood tail, a track's word in library.idx, a
                      filter's 11 bits, the song and album rules
  FilterGrid, FilteredAlbums
                      The mood filters' editor and the Albums list's
                      first row as numbers (docs/MOOD-FILTERS.md 7): the
                      cells, their font, widths and hits in every
                      language, a tap's new filter, the summary and the
                      count; the albums a filter lets through, in A-Z order
  CardWalk, TagStore, TagStoreWalk, TagScan, TagRules, CardRoot, CardJobs
                      The card's check, the device's tag records and their
                      journals, the tag reader, the transfer's root, the
                      card worker's jobs (a step at a time)
  ScanScheduler, SectorCache, CachedDrive, SdBusy
                      When the card worker works (it yields to the music
                      and the listener); the PSRAM sector cache under FatFs,
                      the diskio wrapper's rules (a refused write written
                      again, the card's identity: a card swapped while on
                      is write-protected), the SD driver's busy waits
  NvsLayout           The NVS schema number's boot step; the resume point's
                      versioned blob; the repeat mode's key; the play
                      log's ids
  hal/                IAudioBackend, IStorage
lib/SD/               The Arduino core's SD library (Apache-2.0), with
                      sd_diskio.cpp patched to wait out the card's busy
                      after a write (lib/SD/README.md); it replaces the
                      framework's in the build
src/                  Core2 firmware
  audio/              Core2AudioBackend (decode task), RingOutput, BtSink, SpeakerSink
  storage/            LocalStorage: SD card if present, else LittleFS; FileStream;
                      CardFat (FatFs itself: the walk's lister, the records'
                      files), SectorDisk (the sector cache under the card,
                      and its guard against a card swapped while on),
                      CardSpace (the card's free space: FatFs's count, and
                      @count's steps under FatFs's lock)
  ui/                 Ui (the one owner of the display: navigation, tab bar,
                      overlays, pages; its console commands in UiConsole),
                      TabBar, ListView (lists on the
                      hardware scroll), Overlays (toast, HUD, sheet, volume
                      sheet, jump grid, dialog, coach cards), FilterSheet
                      (the mood filters' editor), LibraryTiles (the
                      Library's view tiles), NamePad (the playlists' name
                      pad: a new playlist's, or a rename's; the Ui's side
                      of the playlists in UiPlaylists, the playlist
                      picker's in UiPlaylistPick: its way in, a pick, a
                      playlist change's Undo; a playlist page's edit mode
                      in UiPlaylistEdit, its life, the bar and an edit's
                      answer, and UiPlaylistEditMore, the More sheet's
                      answers, the delete and the console's uiYe, its
                      state in PlaylistEditor), EditBar (the Queue's
                      selection bar's Remove and a playlist's edit bar),
                      EmptyState,
                      the pages (NowPlaying; the Library tab's three:
                      LibraryPage, its own lists, the search's results and
                      the playlist picker (pushed on any tab),
                      and StatsPage, the listening stats' hub, shelves and
                      Last 7 days, both over LibraryTabPage, and
                      SearchPage, the search's keys: the letter grid, the
                      phone's, the smart keys or QWERTY; Queue, Dance;
                      the Output tab's six, an object each: OutputPage its
                      root, PairPage, AutoDjPage, LanguagePage, AboutPage
                      with DeviceInfoPage, over OutputTabPage and
                      OutputParts), Thumbs (album covers: the
                      card worker decodes them below the loop),
                      Fonts + VlwFonts (DejaVu, anti-aliased; CJK and
                      Hangul from the glyph store behind it), Icons +
                      IconData, Gfx (pushes through the scroll and the
                      bus lock; a picture that changes in place put whole,
                      on the panel's scan: PanelScan's Whole), Theme; Input
                      (the one input layer: corrected
                      touches and the buttons as events, haptic feedback,
                      settings in NVS); CalibrationScreen (touch calibration);
                      BootScreen (the mStream logo and the version);
                      DanceView;
                      ListScroller (hardware scroll); LcdLock (times how long
                      the LCD holds the SPI bus)
  app/                Library (the index at boot: load, build from the
                      tag records, or walk; the console's gm),
                      CardWorker + CardTasks (the card worker: covers, the
                      walk, the tag scan, the update step), TagConsole
                      (the other g commands), QueueStore
                      (the queue on the card, its position in NVS), Psram,
                      SerialConsole (the console's keys; main.cpp's commands
                      and benches in MainConsole, over MainParts), Diagnostics,
                      DanceMode, Screenshot, Haptics,
                      PowerProbe + PowerLab (power measurement and its knobs),
                      Version (the build's version and ELF hash; the image's
                      app description), BoardGuard (not a Core2: says so
                      and stops), BoardLcd (the LCD's setup, sent again
                      when a restart lost it), NvsSchema (the NVS layout's
                      number),
                      UsbViz (the USB visualizer), HostQuery (a computer's
                      @status, @count, @identify and @time:
                      docs/HOST-STATUS.md), BoardClock (the RTC at the
                      boot, its tick caught from the loop, and for a
                      @time; now() for the firmware),
                      AutoDj + AutoDjStore (Auto DJ on the device: the
                      card's AutoDJ index, its join, the loop step, the
                      console's D; its settings in NVS), Waves (the card's
                      waveform index: Now Playing's shapes, the console's gw?),
                      PlayHistory (the play log on the card: the player's
                      plays, a slot each, written on the loop; NVS's ids),
                      ListeningStats (the listening stats: stats.bin read
                      at the boot, the folds, the saves, the console's H),
                      StatsLists (the console's Hr, Hl, Hw, Hp, and the
                      stats pages' asks and their console twins Hv, Hn, Hu,
                      Hk, Hc: one ask at a time, its memory given back when
                      it ends; a visit's snapshot in the Dance tab's block,
                      lent while a page shows),
                      PlaylistStore (this player's playlists on the
                      card: the list, a playlist, the playlist picker's
                      item, each PSRAM and given back, and the last
                      remove's Undo rows, kept past its page until the
                      next change, its Undo, the fence or the memory
                      check; a Save and an add; a page's Remove and
                      moves, a rename, a
                      delete and the last change's Undo in
                      PlaylistStoreEdits; the console's Y)
  spike/              UI spike tools: input lab, scroll lab, font and thumbnail
                      probes (docs/UI-SPIKE.md)
  main.cpp            Wires it together; input events (the buttons' policy),
                      Bluetooth events, what the UI reads (UiHost), the
                      console's queue and touch commands
data/                 LittleFS image source (data/music is gitignored)
tools/                make_test_audio.py; version.py (build pre-script: the
                      version from git, the release checks); iram_diet.py,
                      cache_guard.py and flash_guard.py (build post-scripts:
                      IRAM and the MP3 synth loop pinned at the front of flash;
                      that loop's flash-cache sets, with test_cache_guard.py:
                      python -m unittest discover -s tools -p
                      "test_cache_guard.py"; the app's slot, the merged image,
                      NVS, the flash mode, the pieces' list);
                      package_release.py (the QIO and DIO builds' release
                      files, install page and release notes -> dist/);
                      crab_art.py + art/crab.json (the crab's art -> lib/core/CrabArt.*);
                      make_logo.py + art/mstream-logo.svg (the boot screen's
                      mStream logo -> lib/core/LogoArt.*);
                      vlw_font.py (the UI's DejaVu VLW fonts -> src/ui/VlwFonts.cpp,
                      --check; tests: python -m unittest discover -s tools
                      -p "test_vlw_font.py");
                      glyph_store.py (the CJK glyph store ->
                      lib/core/CjkGlyphs16.cpp, from a CJK font, --check,
                      --sizes; tests: python -m unittest discover -s tools
                      -p "test_glyph_store.py");
                      ui_icons.py (the UI's 1-bit icons -> src/ui/IconData.cpp);
                      gen_resampler_tables.py (the rate converter's filters ->
                      lib/core/ResamplerTables.cpp);
                      usb_viz.py + test_usb_viz.py (the USB visualizer's
                      reference sender, and its tests: python -m unittest
                      discover -s tools -p "test_usb_viz.py");
                      card_fixtures.py (the card contract's shared fixtures
                      -> test/fixtures/card, --check; docs/METADATA.md 2.17);
                      cardnames.py (the card paths from mStream's, 2.8.3's
                      reference namer; card_fixtures.py makes the vectors'
                      names group with it);
                      mpdj.py + test_mpdj.py (the AutoDJ index's reference
                      writer, reader and test vectors, docs/AUTODJ-INDEX.md;
                      tests: python -m unittest discover -s tools -p
                      "test_mpdj.py");
                      mpwf.py + test_mpwf.py (the waveform index's reference
                      writer, reader and test vectors, docs/WAVEFORM-INDEX.md;
                      tests: python -m unittest discover -s tools -p
                      "test_mpwf.py");
                      autodj_ref.py + test_autodj_ref.py (Auto DJ's pick
                      rule in plain Python, the engine's reference; it
                      writes test/fixtures/autodj, --check; tests: python
                      -m unittest discover -s tools -p "test_autodj_ref.py");
                      moodfilter.py + test_mood_vectors.py (the mood
                      filters' tail, word and rules in plain Python,
                      docs/MOOD-FILTERS.md 5.3, 5.4; the tests hold
                      test/fixtures/card/moods.json to mStream's own
                      predicate, run in SQLite: python -m unittest
                      discover -s tools -p "test_mood_vectors.py");
                      synthtransfer.py + test_synthtransfer.py (a test
                      card's /.mstream: a tags file with no records (with
                      --moods one a track, read from the card, with
                      made-up mood scores; --check --mood-filter Q counts
                      what filter Q lets through, as gm<hex>), an
                      AutoDJ index, synthetic or given, with --waves a
                      waveform index of made-up shapes, and the root
                      written last, so a synthcard.py tree or any FAT32
                      card gets an index the firmware accepts; --dry-run,
                      --check; it writes nothing outside /.mstream;
                      tests: python -m unittest discover -s tools -p
                      "test_synthtransfer.py")
                      beat_eval/ (the beat tracker's evaluation harness: the
                      firmware's tracker on a music corpus, scored against
                      reference beats; docs/BEAT-TRACKER-EVAL.md)
test/                 Host unit tests (Unity)
site/                 The web installer's page (filled in by package_release.py)
.github/              workflows/firmware.yml (CI, releases, the install page);
                      release-notes.md (the release notes' template)
docker/               mStream dev server
docs/                 ARCHITECTURE.md, POC-RESULTS.md, MASCOT-POC.md, UI-SPIKE.md,
                      RESAMPLER.md, BEAT-TRACKER-EVAL.md, HOST-STATUS.md,
                      METADATA.md (the card contract), AUTODJ-INDEX.md
                      (the AutoDJ index, MPDJ v2), AUTODJ.md (the
                      device's Auto DJ), WAVEFORM-INDEX.md (the waveform
                      index, MPWF v1), QUEUE-MODES.md (shuffle, repeat,
                      the queue's cap; Auto DJ with them), SWAP-MODE.md
                      (swap mode's research and the ESP-NOW link spike)
LICENSES/             The licence texts THIRD-PARTY-NOTICES.md refers to
THIRD-PARTY-NOTICES.md What else is in the firmware binary, and its licences
```

## License

Copyright (C) 2026 IrosTheBeggar.

This program is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Free
Software Foundation, either version 3 of the License, or (at your option)
any later version (GPL-3.0-or-later; the text is [LICENSE](LICENSE)). It is
distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.
Every source file says so in its first lines (`SPDX-License-Identifier`).

The firmware binary also contains other people's code, fonts and binary
libraries under their own licences, not all of them the GPL:
ESP8266Audio (GPL-3.0-or-later) with libmad (GPL-2.0-or-later), libFLAC
(BSD-3-Clause) and libopus (BSD-3-Clause, under the IETF patent grants:
see "Opus" above), ESP32-A2DP (Apache-2.0), M5Unified and M5GFX (MIT, with
LovyanGFX and fonts under BSD-style licences), the Arduino-ESP32 core
(LGPL-2.1-or-later and Apache-2.0), ESP-IDF with Espressif's binary
Bluetooth and radio libraries (Apache-2.0, with BSD- and MIT-licensed parts
such as TinyCrypt, TLSF and littlefs), newlib and the GCC runtime, and
the DejaVu fonts the UI is drawn in (Bitstream Vera and Arev licences).
Each is listed with its version, copyright and licence in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md); the licence texts are in
[LICENSES/](LICENSES). The Core2 shows the licence in Output > About and
prints it on the serial console at boot. Each release carries its source
as `…-source.tar.gz`, the GPL and LGPL libraries it was built with
included.

M5Stack is a trademark of M5Stack Technology Co., Ltd.; Bluetooth
is a registered trademark of Bluetooth SIG, Inc.; Beats and Powerbeats are
trademarks of Apple Inc. They are named only to say what this runs on and
what it was tested with. This project is not affiliated with, sponsored or
endorsed by any of them, and makes no Bluetooth qualification claim.
