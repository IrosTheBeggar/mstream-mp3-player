{{STATUS_LINE}}
Bug reports are welcome in the [issues]({{REPO_URL}}/issues): please
include the Version row from **Output > About** (it reads {{VERSION}},
ELF {{ELF}} for this build; ELF {{DIO_ELF}} for the `-dio-full.bin`).

Source for this binary: {{SOURCE_URL}}, and with its libraries in
`{{SOURCE_TAR}}` below.

## What's new in 0.16.0

- **Search the Library.** The magnifier at the left of the Library's
  header (or the last key of the A - Z grid) opens **Search**: it finds
  the artists, albums and songs with words that start with the ones
  typed, accents aside, and a key that would find nothing is faint and
  does nothing, so a search never comes up empty. The pill at the top
  says how many it found; a tap on it lists them, artists first, then
  albums, then songs, the part found in colour (at most 500, then "N
  more: add a letter to narrow them"). An artist or an album opens; a
  song's Play plays its album from that song, and Play next and + Queue
  take the song. Hold delete to clear the field. There are no digit
  keys: a name's digits can't be typed.
- **Four keyboards for it,** picked in **Output > Search keys** (under
  Language): **Letters**, the default, a grid of A-Z, a space and
  delete; **Phone**, the keys 2 ABC to 9 WXYZ, each letter's key tapped
  once (G L A is 4 5 2), and **Clear**; **Smart**, only the keys that
  still find something, as large as their number allows, the first
  results in the room they leave; and **QWERTY**: touch a key, slide to
  the one you want (it shows large above your finger), lift to type it.
  On Phone, Smart and QWERTY the best matches show above the keys, and a
  tap opens one (a song: the list, with its Play, Play next and +
  Queue). On a Core2 with no touch calibration saved, QWERTY's keys on
  the right can read as the one beside them: calibrate in **Output >
  Touch calibration** and tap **Save**.
- **The buttons under the screen are the volume.** A click on A or C
  turns it down or up 5 % on every screen, and a hold steps again every
  0.2 s, as the holds did. They no longer skip tracks: Now Playing's
  previous and next do, as do the headphones' keys. Now Playing draws a
  minus and a plus right above A and C, the level between them (its
  value for 1.5 s after any change), and a tap on the minus or the plus
  counts as the button. There, B's click does nothing: play and pause
  with the page's own button, right above it (the power key then B, the
  way to pause without looking, works on every screen but Now Playing).
  B's hold still switches the output, and elsewhere B is as it was. The
  volume's button in Now Playing's row makes way for **DJ**, which turns
  Auto DJ on or off and is lit while it is on; the volume's slider is on
  the Output tab's cards. A press on the dark screen still only wakes
  it.
- **An equalizer for the headphones** (**Output > Equalizer**): five
  bands (60 Hz, 230 Hz, 910 Hz, 3.6 kHz and 14 kHz; -12 to +12 dB in
  1 dB steps), the presets Bass boost, Treble boost, Vocal, Loudness and
  Less bass, and Custom, your own curve; Off, the default, leaves the
  sound bit for bit as it was. A boost lowers everything else instead
  of clipping (the Level row says by how much: turn the volume up a
  little), a change is heard at once without a click (it ramps over
  about 93 ms), and the setting is kept. On a Core2 it took a median
  5.57 % of a core over 4 minutes streamed with a curve on. Bluetooth
  only: the speaker plays without it.
- **The A-Z rail is three buttons.** On a long A-Z list (over 30), the
  rail's column holds an up arrow, **A - Z** and a down arrow. An arrow
  turns the list a page (the four rows on the screen), 47 to 50 ms after
  the tap, about 100 ms (78 to 128) with an MP3 decoding; held, it turns
  one at the half second and then one every 0.3 s (8 pages in a 2.5 s
  hold), and at the list's end it is faint. **A - Z** opens the grid of
  letters as a tap on the rail did, and a drag that starts on the
  buttons scrolls the list. Sliding a finger down the rail, whose rows
  trailed the finger on a large library, is gone: the grid goes to the
  same places. A double tap on **A - Z** can't land on a letter of the
  grid it opens.
- **Lists keep up while music plays.** A list that moves now keeps
  ahead of the audio decoder from one frame to the next, and leaves it
  the time between them. With an MP3 decoding (in a silent test mode), a
  fling drew 65.2 frames a second instead of 55.5, a 100 px drag 49 to
  51 frames instead of 39 to 43, and a finger landing on a moving list
  turned it 9 ms sooner (in an earlier trial of the change). With
  nothing playing the lists are as they were. The speaker's own task now
  runs above the list, so the sound doesn't pay for it: with an MP3 on
  the speaker, 22.7 s of fast flings by hand left no buffer late (984 of
  them). A long run of fast flings can still bring the music's buffer
  low enough that the list gives way to it for a moment (two frames 90
  to 268 ms apart, in three bursts of four); the sound goes on.
- **A finger takes hold of a moving list.** It stops the list and drags
  it from its first 2 px, where the list stood still for 12 px and then
  jumped, and it is never a long press (a finger that rested half a
  second on a list it had stopped was one, and sliding then scrolled
  nothing). The row a turn brings back is ready for its first frame,
  and a cover that arrives is painted alone where it shows, not with its
  row drawn again.
- **Fewer covers read for nothing.** The covers of rows a list only
  went past are no longer read once it rests: a cover is read when the
  list rests on its row or beside it (about 10 ms each). Five flings
  caught and turned back on Albums (1,761 albums) read 30 covers instead
  of 59, pushed none out of the cache instead of 23, and held the loop
  for covers 1.7 ms at most instead of 9.3.
- **Pictures drawn in place reach the screen whole.** A pressed row, a
  cover that lands, and Now Playing's seek bar, time, cover and texts
  are written where the panel's refresh won't meet them, in one go.
  With an MP3 decoding, the refresh came on the line being written in
  124 of 367 such pictures before (half old, half new for a refresh),
  and the decoder cut into 81 of 379; in none of 365, and none of 377,
  now.
- **A save no longer lands in a scroll.** The queue's file, the Opus
  cache and the play log wait while a list moves or a finger is on the
  screen (the queue's file for the audio's busy moments too, but never
  past 30 s behind the queue). With an album added and a list flung,
  the queue's save came 2 s after the add, in the fling; now it comes
  53 ms after the list rests, and the fling's frames came at most
  15.4 ms apart instead of 31.0. Where you are in a track is saved apart
  from the card and waits for nothing, and a power-off still saves it
  all.
- **Now Playing's waveform no longer flashes** a plain line before its
  bars: at a track change the bars stay until the new track's shape
  comes (half a second at most), a repaint waits for the shape, and a
  file with no length in its header no longer takes the bars down and
  up again as it is read.
- **Also:** the card reads and writes about 3 % faster, each block's
  check made by the chip's own routine (1.01 MB/s instead of 0.98 in
  the firmware's 4 KB writes). The lists' rules moved into code tested
  on a computer, and the Output tab's and the Library's pages and the
  console's commands into pieces of their own, with nothing meant to
  change (below). The console has new figures (`spk_late=`, the
  speaker's buffers released late; `btc_stack_free=`) and a bench of
  the card's writes (`gx`).
- **The new messages** (42 of them). The equalizer's 18 and the coach
  card's 3 new words for A and C are in all ten languages: one is the
  mStream app's own word ("Equalizer", as its translations have it),
  the other 20 were translated by Claude agents in the nine languages
  other than English, their fit measured on a computer. No native
  speaker has read them yet. The search's 20 (its keys' and the Search
  keys setting's) are in English in every language for now, and "DJ" is
  the same in all of them. The coach card's 4 tips for the old previous
  and next clicks are gone.
- Tested on a Core2 v1.3 (2026-11-27 to 2026-12-03), each change beside
  the code before it, mostly in a silent test mode through the console
  and a scripted finger, on the 1 TB music card (19,671 tracks, 1,761
  albums), the queue and its place as found after every session: the
  lists' flings, catches, drags and turns with nothing playing and with
  an MP3 decoding; the pictures put in place; the queue's save under a
  fling (a 39-track queue); the rail's buttons, with screenshots; the
  Library's, the stats', the Queue's and Output's screens the same pixel
  for pixel after the pages were taken apart (31 of 31); the card's
  reads and writes by the chip's routine (two sweeps of 8 MB writes, a
  start's walk of 2,554 folders, a minute of MP3); each with the numbers
  given here. Then by hand, the console only read: the volume's buttons
  and its minus and plus in four sessions of quick presses (on trial
  builds of that change, 2026-11-30); fast flings with an MP3 on the
  speaker, its task as before and raised (2026-12-01 and 03); FLAC and
  MP3 on the speaker at 30 to 90 % volume with flings, twelve volume
  clicks and five presses of the rail's arrows, no buffer late; and the
  equalizer for 7 minutes on Bluetooth headphones, on its merged code
  (60 taps on its page, 21 saves, 20 changes while 4 minutes streamed,
  with no underrun and nothing clipped).
  **Not checked on the Core2 for this release:** the Library's search
  and the Search keys setting, on any of the four keyboards (built and
  tested on a computer only: never opened on a Core2); the equalizer
  after a restart with a curve saved, with a band at -12, and with the
  Dance tab, a weak link or 160 MHz; B's hold since its click went off
  on Now Playing; the waveform's bar and the pictures put in place, by
  eye; a long press on a list row and the Queue's selection mode since
  the lists and pages were taken apart (the host tests and reviews hold
  them); the lists' new pace over Bluetooth, and more than four swipes
  back and forth in a row; the Opus cache's save waiting its turn; the
  new texts in the nine other languages on the screen; the update from
  the published 0.15.0 and going back to it (no release-wide check was
  run for 0.16.0); and a long listening session.
- **The firmware is a little bigger:** about 4.78 MB, up from 4.70 MB
  in 0.15.0, most of it the Library's search with its four keyboards
  (34.5 KB), the equalizer (16.6 KB) and the card's write bench and
  faster check (15.2 KB) (76 % of the space it has on the flash, 75 %
  before). The steps below are the same.
- **The update from 0.15.0** keeps the settings, the paired headphones,
  the queue, the library and the listening stats (their files are the
  same: no rebuild). Its first start adds the two new settings, the
  search keys on Letters and the equalizer Off, and changes nothing else
  that is saved (from the code: not tried on the Core2 from the
  published 0.15.0). A and C are the volume from then on (above). From
  older versions, read their notes too.
- **Going back to 0.15.0 later** keeps the settings, the paired
  headphones, the queue, the library and the listening stats. 0.15.0
  finds settings newer than its own, leaves them as they are and reads
  those it knows: there is no search or equalizer there (the headphones
  play without it), A and C skip tracks again and B plays and pauses on
  Now Playing. The search keys and the equalizer's curve stay saved, and
  0.16.0 finds them as they were when it comes back (from the code: not
  tried on the Core2).

## Hardware

- **Tested:** M5Stack Core2 **v1.3** (AXP192 power chip).
- **Untested** (it should work; reports welcome, with a photo of Output >
  About > Device info): the original Core2 (v1.0), the Core2 for AWS, and
  the Core2 v1.1 (AXP2101 power chip).
- Other M5Stack devices (Basic, Fire, Tough, CoreS3) are not supported.

## Install

{{INSTALL_LINE}}

Or with [esptool](https://docs.espressif.com/projects/esptool/)
(`pip install esptool`; add `-p PORT` if it doesn't find the Core2):

- **First install** over other firmware (M5Stack's demo, UIFlow): erase
  first, which also clears what that firmware left behind.

  ```
  esptool --chip esp32 erase-flash
  esptool --chip esp32 -b 921600 write-flash 0x0 {{FULL_BIN}}
  ```

- **Update** (keeps the settings, the paired headphones, the touch
  calibration and where you were): the same file, without erasing.

  ```
  esptool --chip esp32 -b 921600 write-flash 0x0 {{FULL_BIN}}
  ```

The settings sit above everything the image writes, so an update never
touches them.

**If your Core2 keeps restarting after installing, flash the
`-dio-full.bin` instead (same firmware, slower flash mode):**

```
esptool --chip esp32 -b 921600 write-flash 0x0 {{DIO_FULL_BIN}}
```

The firmware runs the flash in QIO, 4 data lines instead of 2, which
makes the lists, the dance and MP3 decoding faster. M5Stack ships the
Core2 in DIO, and only one Core2 (v1.3) has been tried in QIO. A unit
whose flash can't take it restarts over and over, but it still takes a
USB flash (the download mode is in the chip's ROM), and the DIO image
keeps the settings like any update. Please say so in the issues, with
which Core2 it is.

**No port shows up?** Use a USB-C cable that carries data (some only
charge), and install the USB serial driver: a Core2 has a CH9102 or a
CP2104 chip, depending on when it was made. Both drivers are under "USB
Driver" at [docs.m5stack.com/en/download](https://docs.m5stack.com/en/download);
if unsure, install both. On Linux, add yourself to the `dialout` group.

## The microSD card

- The player reads **FAT32** cards with an **MBR** partition table
  ("Master Boot Record"). Cards of 64 GB and up come exFAT, and a card a
  Mac erased whole gets a GPT ("GUID Partition Map"): the player doesn't
  mount those and says what it found ("This card is exFAT", "This card
  is NTFS", "This card uses GPT", "Can't read this card").
- **The player can format it** (since 0.14.0): put the card in, tap
  **Format...** under that message, then hold the red **Hold to erase**
  for 2 seconds. It restarts and makes the card FAT32 on an MBR with an
  empty `/music`. Formatting erases the whole card, the listening stats
  with it: copy anything on it off first.
- Or format it on a computer (check the disk you pick is the card). Up
  to 32 GB (and not GPT), the computer's own Format, FAT32, does it.
  Over 32 GB, or a GPT card:
  - **Windows 11** updated since May 2026 (KB5089549): in a Terminal run
    as administrator, `format X: /FS:FAT32 /Q /V:MUSIC` (`X:` the card's
    letter). File Explorer's Format still stops at 32 GB.
  - **Windows 10**, or when `format` answers "The volume is too big for
    FAT32": Ridgecrop's free **FAT32 Format** (`guiformat.exe`, or
    `winget install -e --id Ridgecrop.guiformat`).
  - **A GPT card on Windows** stays GPT through both: make it MBR first.
    In that Terminal, `diskpart`, then `list disk` (the card by its size),
    `select disk N`, `clean` (it erases the selected disk: check N twice),
    `convert mbr`, `create partition primary`, `assign`, `exit`; cancel
    Windows' offer to format it, then format it as above.
  - **macOS:** Disk Utility, View > Show All Devices, select the card
    itself, Erase: Format **MS-DOS (FAT)**, Scheme **Master Boot Record**.
    Or `sudo diskutil eraseDisk FAT32 MUSIC MBRFormat /dev/diskN`
    (`diskutil list` finds N).
  - **Linux:** `lsblk` to find the card (`/dev/sdX`, or `/dev/mmcblk0`
    whose partition is `/dev/mmcblk0p1`), unmount it
    (`sudo umount /dev/sdX1`), then
    `sudo parted /dev/sdX --script mklabel msdos mkpart primary fat32 4MiB 100%`
    and `sudo mkfs.fat -F 32 -s 64 -n MUSIC /dev/sdX1`.
  - Not the **SD Card Formatter**: over 32 GB it makes exFAT.
- Put the music under **`/music`**, e.g. `/music/Artist/Album/01 - Title.mp3`.
  An album's cover is the `cover.jpg` (or `folder.jpg`) next to its tracks.
- Pair headphones from **Output > Pair new headphones**. The player never
  pairs with anything by itself.

## Known limits

- MP3, FLAC and Opus only (`.mp3`, `.flac`, `.opus`): no AAC/M4A, Ogg
  Vorbis or WAV. Surround Opus and Opus with frames under 10 ms are
  skipped with a note.
- Files from 8 to 48 kHz play, on the headphones and the speaker alike;
  88.2 kHz and higher are skipped with a message that names the rate.
- The tags name the artists and the albums but don't regroup them: the
  artists are the folders under `/music`, and each album folder is one
  album. No Genres view yet.
- Covers come from the image files in the album's folder: a cover inside
  the music files isn't shown yet, and neither is a progressive JPEG (the
  album shows a note instead).
- The queue holds up to 5,000 tracks.
- Text is drawn in Latin (Vietnamese and some rarer letters without
  their accents), Greek and Cyrillic, and Chinese, Japanese and Korean
  names from a built-in 16 px set (KS X 1001's Hangul, JIS X 0208,
  GB2312's level 1 and the kana; Han drawn the Japanese way, in the
  Chinese menus too). Other scripts (Hebrew, Arabic, Thai, Devanagari
  and others) and rarer characters show as `?`. The menus are in ten
  languages, nine of them machine translations no native speaker has
  read yet, Auto DJ's, the listening stats' and the equalizer's texts
  included; the Library's search and its Search keys setting are in
  English in every language for now. The serial console is in
  English, but for the lines that quote the screen. In three of Auto
  DJ's messages on two lines in Japanese and Chinese, shown only with
  an Auto DJ index, the first line touches the message's outline.
- **Auto DJ's matching, the waveforms and the mood filters need files
  only the transfer software writes:** the mStream terminal player's
  MP3 Player tab (its 0.16.0 and later) puts them on the card at a
  sync. On a card filled another way, Auto DJ adds random tracks from
  the library, Now Playing shows the plain line, the Albums list has no
  Filters row, and Auto DJ's Smart filters row is dim. With an index, tracks it doesn't
  cover are never picked and don't steer it. Its session (what steers
  it, what it avoids) and the DJ marks aren't kept across a restart; its
  switch and its settings are. Over a long session, Stay on seed
  repeats: a seed has at most 169 neighbours in the index, and once they
  have played, it starts again among them.
- **The mood filters go by the scores on the card.** A track without
  any (one mStream hasn't analysed, one from another mStream server, or
  one copied to the card or changed on it by hand since the card's last
  sync) never fits a filter, and an album with no scored track leaves
  the Albums list under any filter (12 of 1,747 on the 1 TB test card).
  An album is its folder, and it fits when more than half of its scored
  tracks on this card fit. mStream's apps count all of the album's songs
  on the server, so an album that is only partly on the card can fit
  here and not there, or the other way round. The scores are a copy:
  mStream's later changes to them reach the card with a later sync, not
  always the next one. Only the Albums list and Auto DJ filter: Artists
  and Folders always show everything. The Albums filter is forgotten at
  a restart; Auto DJ's is kept.
- **The listening stats are the card's.** They count only the plays
  from this card, whichever player made them, and live only on it: a
  format on the player (or `/.player` deleted) starts them again, and
  another card has its own. Days are UTC days until the player is told
  the time zone: in the evening west of UTC, or the morning east of it,
  "today" isn't the listener's. Plays made while the clock was unset
  count in the totals, Most played (All time) and Recently played, but
  in no day. A renamed or converted file is a new track to them: its
  old plays stay in the totals and leave the lists. Very heavy
  listening (over 4,096 tracks in a month, a track counted once for
  each day it played) shortens Most played's 30 days, which then says
  how many days it holds ("23 days"). Not played yet can very rarely
  hide an album with no play (at most about a 1 in 10,000 chance with
  20,000 tracks, more in a larger library, estimated; an album hidden
  this way stays hidden); it never shows a played one. Past 18,432
  albums the lists can't be counted ("Not enough memory right now").
  The stats wait for the card ("Waiting for the card...") for about a
  minute after a start, and on a fresh card or after a Rescan until the
  tags have been read: minutes for 20,000 tracks (3 to 6, estimated).
  Opening the Dance tab lets their lists go: they are counted again on
  the way back. A stats file the card can't read keeps the stats off,
  their row gone, until a disk check on a computer mends it; a damaged
  one is put aside as `stats.bad`, and counting starts again from the
  play history.
- The card taken out while the player runs and put back (music copied
  to it on a computer meanwhile) has its tag files, the Auto DJ index
  and the waveforms read again, but its folders aren't walked again
  until the next start: the new music shows up then. Put back while the
  player was working on the card in the background, it makes the player
  restart instead ("Card back: restarting"), and another card always
  does. The track that was playing when the card came out stops there.
- **A card with a part that can't be read** among the library's files
  can keep the player from its work on the card (no new music found, no
  tags read) at every start, until a disk check on a computer mends
  that part or the file there is removed; it plays from the library it
  saved meanwhile. If that file is the library's own
  (`/.player/library.idx`), each start also builds the library for the
  session, 12 to 17 s more at 19,412 tracks.
- No WiFi yet: syncing with an mStream server comes later.

## Files

| File | What it is |
|---|---|
| `{{FULL_BIN}}` | Everything in one image, written at 0x0: install or update |
| `{{DIO_FULL_BIN}}` | The same firmware with the flash in DIO (slower): only if the Core2 keeps restarting with the one above |
| `{{APP_BIN}}` | The app alone, at 0x10000 |
| `{{PARTS_ZIP}}` | The pieces (bootloader 0x1000, partition table 0x8000, boot_app0 0xe000, app 0x10000): unzip, then `esptool --chip esp32 write-flash @flash_args.txt` |
| `{{ELF_ZIP}}` | `firmware.elf` and `firmware.map`, for decoding a crash's backtrace |
| `{{DIO_ELF_ZIP}}` | The same for `{{DIO_FULL_BIN}}` |
| `LICENSE`, `THIRD-PARTY-NOTICES.md`, `{{LICENSES_ZIP}}` | The licences: below |
| `{{SOURCE_TAR}}` | The source this binary was built from: below |
| `SHA256SUMS` | `sha256sum -c SHA256SUMS` |

## Licence

Copyright (C) 2026 IrosTheBeggar. This firmware is free software under the
GNU General Public License, version 3 or (at your option) any later version
(`LICENSE`), and comes with NO WARRANTY. It also contains other people's
code, fonts and binary libraries under their own licences, listed in
`THIRD-PARTY-NOTICES.md` with the texts in `{{LICENSES_ZIP}}`.

Opus decoding uses libopus under the IETF royalty-free patent grants
(Xiph.Org [#1524](https://datatracker.ietf.org/ipr/1524/), Microsoft
[#1914](https://datatracker.ietf.org/ipr/1914/), Broadcom
[#1526](https://datatracker.ietf.org/ipr/1526/)). Separately, members of
the Vectis Opus patent pool (Dolby, Fraunhofer, NTT) assert patents
against makers of hardware that decodes Opus. If you sell devices with
this firmware installed, that may concern you.

The source for this binary is `{{SOURCE_TAR}}`, attached here: this
repository at the tag ({{SOURCE_URL}}), the ESP8266Audio (GPL) and
ESP32-A2DP checkouts the build used, and the parts of the Arduino-ESP32
core (LGPL) it compiled. The platform, ESP-IDF's prebuilt libraries and
the toolchain are named, with their versions, in `platformio.ini` and
`THIRD-PARTY-NOTICES.md`.

Built from commit {{COMMIT}} ({{DATE}}) by this repository's GitHub
Actions workflow (`.github/workflows/firmware.yml`).
